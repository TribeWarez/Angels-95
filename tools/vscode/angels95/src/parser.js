'use strict';

const {
  ENTITY_TYPES, TOP_KEYS, BLOCK_KEYS, KNOWN_HOOKS, OPCODES,
  NUMERIC_CFG_KEYS, BOOL_CFG_KEYS, INT_CFG_KEYS, CFG_KEYS
} = require('./data');

const NUMBER_RE = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?$/;
const VEC3_RE = /^\(\s*[+-]?(?:\d+\.?\d*|\.\d+)\s*[,;]\s*[+-]?(?:\d+\.?\d*|\.\d+)\s*[,;]\s*[+-]?(?:\d+\.?\d*|\.\d+)\s*\)$/;

/** Remove // and # comments, but only at a token start and never inside a quoted string. */
function stripComments(line) {
  let inString = false;
  for (let i = 0; i < line.length; i++) {
    const c = line[i];
    if (c === '"') {
      inString = !inString;
      continue;
    }
    if (inString) continue;
    if (c === '#' || (c === '/' && line[i + 1] === '/')) {
      if (i === 0 || /\s/.test(line[i - 1])) return line.slice(0, i);
    }
  }
  return line;
}

function braceDelta(line) {
  let depth = 0;
  let inString = false;
  for (let i = 0; i < line.length; i++) {
    const c = line[i];
    if (c === '"') {
      inString = !inString;
      continue;
    }
    if (inString) continue;
    if (c === '{') depth++;
    else if (c === '}') depth--;
  }
  return depth;
}

function problem(list, line, severity, message) {
  list.push({ line, severity, message });
}

function classifyValue(value) {
  if (value === '') return 'float';
  if (value.startsWith('(')) return 'vec3';
  if (NUMBER_RE.test(value)) return 'float';
  return 'string';
}

/* --------------------------------------------------------------------- .ozls */

function parseOzls(text) {
  const source = text.replace(/^\uFEFF/, '');
  const lines = source.split(/\r?\n/);
  const model = {
    kind: 'ozls',
    entity: null,
    properties: [],
    stats: null,
    actions: null,
    variants: null,
    problems: [],
    closed: true
  };

  if (text.charCodeAt(0) === 0xfeff) {
    problem(model.problems, 0, 'warning',
      'UTF-8 BOM detected. LightningScriptParser does not strip a BOM, so the first token becomes "\\uFEFFentity" and the whole file is rejected. Save as UTF-8 without BOM.');
  }

  let depth = 0;
  let state = 'outside';
  let currentHook = null;
  let currentVariant = null;
  let secondEntity = false;
  let headerReported = false;

  for (let i = 0; i < lines.length; i++) {
    const raw = lines[i].replace(/\r$/, '');
    const code = stripComments(raw).trim();
    const startDepth = depth;
    const endDepth = startDepth + braceDelta(stripComments(raw));
    const isClose = /^\}+$/.test(code);

    // --- entity header -------------------------------------------------
    if (startDepth === 0 && /^\s*entity\b/.test(code)) {
      const hm = /^\s*entity\s+"([^"]*)"\s*:\s*([A-Za-z0-9_.]+)(?:\s+(extends)(?:\s+("[^"]*"|[^\s{]+))?)?\s*\{?/.exec(code);
      if (!model.entity) {
        if (hm) {
          let parent = '';
          let hasExtends = !!hm[3];
          let extendsValid = !hasExtends;
          if (hasExtends) {
            const rawParent = hm[4];
            if (rawParent === undefined || rawParent === '') {
              problem(model.problems, i, 'error',
                "`extends` needs a quoted def name: `extends \"BaseDef\"`.");
            } else if (!(rawParent.startsWith('"') && rawParent.endsWith('"'))) {
              problem(model.problems, i, 'error',
                "`extends` needs a quoted def name. LightningScriptParser reads the parent with ReadString, so an unquoted name leaves `parent` empty.");
            } else {
              parent = rawParent.slice(1, -1);
              if (!parent) {
                problem(model.problems, i, 'error', '`extends` needs a non-empty quoted def name.');
              } else {
                extendsValid = true;
              }
            }
          }
          model.entity = {
            name: hm[1],
            type: hm[2],
            parent,
            hasExtends,
            extendsValid,
            line: i,
            lineCount: 1,
            validType: ENTITY_TYPES.has(hm[2])
          };
          if (!model.entity.validType) {
            problem(model.problems, i, 'error',
              `Unknown entity type '${hm[2]}'. LightningScriptParser marks the def UNKNOWN and ParseAll drops it.`);
          }
          if (!hm[1]) {
            problem(model.problems, i, 'error', 'The entity name must be a non-empty quoted string.');
          }
        } else {
          problem(model.problems, i, 'error',
            'Malformed entity header. Expected: entity "Name" : type { — the name must be double-quoted.');
          model.entity = {
            name: '?', type: 'UNKNOWN', parent: '', hasExtends: false, extendsValid: true,
            line: i, lineCount: 1, validType: false
          };
        }
        state = 'entity';
      } else if (!secondEntity) {
        secondEntity = true;
        problem(model.problems, i, 'info',
          'A second entity block is ignored: one .ozls file holds exactly one def.');
        state = 'ignored';
      }
      depth = endDepth;
      continue;
    }

    if (!model.entity) {
      if (code && !headerReported) {
        headerReported = true;
        problem(model.problems, i, 'error',
          'File does not start with `entity "Name" : type {`. LightningScriptParser returns an empty def.');
      }
      depth = endDepth;
      continue;
    }

    if (state === 'ignored') {
      depth = endDepth;
      continue;
    }

    // --- block closes -------------------------------------------------
    if (isClose) {
      if (state === 'actions') {
        if (currentHook && endDepth <= currentHook.depth) currentHook = null;
        if (endDepth <= 1) {
          state = 'entity';
          currentHook = null;
        }
      } else if (state === 'variants') {
        if (currentVariant && endDepth <= currentVariant.depth) currentVariant = null;
        if (endDepth <= 1) {
          state = 'entity';
          currentVariant = null;
        }
      } else if (state === 'stats' && endDepth <= 1) {
        state = 'entity';
      }
      depth = endDepth;
      continue;
    }

    // --- entity body (depth 1) ---------------------------------------
    if (state === 'entity' && startDepth === 1) {
      const block = /^(stats|actions|variants)\s*\{/.exec(code);
      if (block) {
        const name = block[1];
        if (name === 'stats') {
          if (model.stats) {
            problem(model.problems, i, 'info', 'A second `stats` block REPLACES the first one.');
          }
          model.stats = { line: i, entries: [] };
        } else if (name === 'actions') {
          model.actions = model.actions || { line: i, hooks: [] };
        } else {
          model.variants = model.variants || { line: i, variants: [] };
        }
        state = name === 'stats' ? 'stats' : name === 'actions' ? 'actions' : 'variants';
        depth = endDepth;
        continue;
      }

      const kv = /^([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*)$/.exec(code);
      if (kv) {
        const key = kv[1];
        const value = kv[2];
        if (!TOP_KEYS.has(key)) {
          problem(model.problems, i, 'warning',
            `Unknown top-level key '${key}'. The .ozls body parser warns and DROPS it — put custom fields inside stats { }.`);
        }
        if ((key === 'title' || key === 'description') && value &&
            !/^".*"$/.test(value) && /\s/.test(value)) {
          problem(model.problems, i, 'warning',
            `Top-level '${key}' has unquoted spaces. LightningScriptParser reads one token with ReadToken, so only '${value.split(/\s+/)[0]}' is stored; quote the value to keep spaces.`);
        }
        model.properties.push({ key, value, line: i });
        depth = endDepth;
        continue;
      }

      if (code && !/^\{/.test(code)) {
        const token = code.split(/\s+/)[0];
        if (token === 'extends') {
          problem(model.problems, i, 'error',
            '`extends "BaseDef"` belongs in the entity header before `{` (e.g. `entity "Child" : type extends "Base" {`).');
        } else {
          problem(model.problems, i, 'warning',
            `Unexpected token '${token}' at entity-body level. Only top-level keys and stats/actions/variants blocks are valid here.`);
        }
      }
      depth = endDepth;
      continue;
    }

    // --- stats --------------------------------------------------------
    if (state === 'stats' && startDepth === 2) {
      if (code.startsWith('vec3')) {
        problem(model.problems, i, 'error',
          'A `vec3` prefix is not valid. Write `name = (r, g, b)`; the parser sees key `vec3`, expects `=`, and ABORTS the rest of the stats block.');
        depth = endDepth;
        continue;
      }
      const kv = /^([^\s{}=:]+)\s*=\s*(.*)$/.exec(code);
      if (!kv) {
        if (code) {
          problem(model.problems, i, 'warning',
            'Expected `key = value` inside stats { }. A missing `=` stops the block and loses every later stat.');
        }
        depth = endDepth;
        continue;
      }
      const key = kv[1];
      const value = kv[2];
      const valueKind = classifyValue(value);
      if (valueKind === 'vec3' && !VEC3_RE.test(value)) {
        problem(model.problems, i, 'error',
          `Malformed vec3 for '${key}'. The parser skips THIS value (leaves it unset) and keeps parsing. Use (r, g, b) or (r,g,b).`);
      }
      const quotedValue = /^"[^"\n]*"$/.test(value);
      if (valueKind === 'string' && !quotedValue && /\s/.test(value)) {
        problem(model.problems, i, 'warning',
          `Stat '${key}' has an unquoted value containing a space. LightningScriptParser stops at the first whitespace, so only '${value.split(/\s+/)[0]}' is stored; quote the value to keep spaces.`);
      }
      model.stats.entries.push({ key, value, line: i, valueKind });
      depth = endDepth;
      continue;
    }

    // --- actions ------------------------------------------------------
    if (state === 'actions') {
      if (currentHook && startDepth >= currentHook.depth + 1) {
        if (code && code !== '{' && !/^\}+\s*$/.test(code)) {
          const first = code.split(/\s+/)[0];
          const isLabel = /^[A-Za-z_][A-Za-z0-9_]*:(?!:)/.test(code);
          const isVarAssign = /^\$[A-Za-z_][A-Za-z0-9_]*\s*(?:[-+*/])?=/.test(code);
          if (!isLabel && !isVarAssign && /^[A-Za-z_][A-Za-z0-9_]*$/.test(first) && !OPCODES.has(first)) {
            problem(model.problems, i, 'info',
              `Unknown opcode '${first}'. LightningScriptContext warns 'unknown opcode' at runtime and skips the line.`);
          }
          currentHook.body.push({ text: code, line: i, opcode: isLabel ? '(label)' : isVarAssign ? '$assign' : first });
        }
        depth = endDepth;
        continue;
      }

      if (startDepth === 2) {
        const hook = /^("([^"]*)"|([A-Za-z0-9_.-]+))\s*\{/.exec(code);
        if (hook) {
          const name = hook[2] !== undefined ? hook[2] : hook[3];
          if (!/^[A-Za-z0-9_]+$/.test(name)) {
            problem(model.problems, i, 'warning',
              `Action name '${name}' is not a valid script label. A name containing '.' or '-' can NEVER fire: labels must match [A-Za-z0-9_]+.`);
          } else if (!KNOWN_HOOKS.has(name) && !/^on_/.test(name)) {
            problem(model.problems, i, 'info',
              `Action '${name}' is a custom label. It only runs if something does goto/jump to it or emits the matching event.`);
          }
          currentHook = { name, line: i, depth: startDepth, body: [] };
          model.actions.hooks.push(currentHook);
        } else if (code) {
          problem(model.problems, i, 'warning',
            'Expected an action block: `name {` inside actions { }.');
        }
        depth = endDepth;
        continue;
      }
    }

    // --- variants -----------------------------------------------------
    if (state === 'variants') {
      if (currentVariant && startDepth >= currentVariant.depth + 1) {
        const kv = /^([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*)$/.exec(code);
        if (kv) {
          if (kv[1] !== 'mesh_override' && kv[1] !== 'texture_override') {
            problem(model.problems, i, 'warning',
              `Unknown variant key '${kv[1]}'. Variants silently ignore anything except mesh_override / texture_override.`);
          }
          currentVariant.keys.push({ key: kv[1], value: kv[2], line: i });
        }
        depth = endDepth;
        continue;
      }
      if (startDepth === 2) {
        const vm = /^("([^"]*)"|([A-Za-z0-9_]+))\s*\{/.exec(code);
        if (vm) {
          currentVariant = { name: vm[2] !== undefined ? vm[2] : vm[3], line: i, depth: startDepth, keys: [] };
          model.variants.variants.push(currentVariant);
        }
        depth = endDepth;
        continue;
      }
    }

    depth = endDepth;
  }

  if (model.entity) {
    model.entity.lineCount = lines.length - model.entity.line;
    if (depth !== 0) {
      model.closed = false;
      problem(model.problems, model.entity.line, 'warning', 'Unclosed block: the file ends before every `}` is closed.');
    }
  }

  return model;
}

/* -------------------------------------------------------------------- .ozmat */

function ozmatTrim(s) {
  return String(s).replace(/^[ \t\r\n]+/, '').replace(/[ \t\r\n]+$/, '');
}

function tokenizeOzmatLine(line) {
  const out = [];
  let i = 0;
  while (i < line.length) {
    while (i < line.length && /\s/.test(line[i])) i++;
    if (i >= line.length) break;
    if (line[i] === '"') {
      i++;
      let tok = '';
      while (i < line.length && line[i] !== '"') tok += line[i++];
      if (i < line.length) i++;
      out.push(tok);
      continue;
    }
    let tok = '';
    while (i < line.length && !/\s/.test(line[i])) tok += line[i++];
    out.push(tok);
  }
  return out;
}

function ozmatFloat(s) {
  const m = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?/.exec(String(s));
  if (!m) return null;
  const v = Number(m[0]);
  return Number.isFinite(v) ? v : null;
}

function ozmatInt(s) {
  const m = /^[+-]?\d+/.exec(String(s));
  if (!m) return null;
  const v = Number(m[0]);
  return Number.isFinite(v) ? v : null;
}

function splitOzmatChannel(tok) {
  const dot = tok.lastIndexOf('.');
  if (dot < 0 || dot + 1 >= tok.length) return { source: tok, channel: '' };
  const tail = tok.slice(dot + 1);
  if (tail.length !== 1) return { source: tok, channel: '' };
  const c = tail[0].toLowerCase();
  if (c === 'r' || c === 'g' || c === 'b' || c === 'a' || c === 'l') {
    return { source: tok.slice(0, dot), channel: c };
  }
  return { source: tok, channel: '' };
}

function parseOzmat(text) {
  const source = text.replace(/^\uFEFF/, '');
  const lines = source.split(/\r?\n/);
  const model = {
    kind: 'ozmat',
    version: 1,
    headerLine: null,
    material: null,
    nodes: [],
    outputs: [],
    outputLines: [],
    bake: { width: 256, height: 256, line: null, explicit: false },
    positions: [],
    hash: '',
    hashLine: null,
    baked: { diffuse: '', normal: '', emissive: '', line: null },
    problems: []
  };

  if (text.charCodeAt(0) === 0xfeff) {
    problem(model.problems, 0, 'warning',
      'UTF-8 BOM detected. OzMaterial::Parse does not strip a BOM, so the first token is not "ozmat" and the file is rejected. Save as UTF-8 without BOM.');
  }

  const findNode = (id) => model.nodes.find((n) => n.id === id);
  const findOutput = (gate) => model.outputs.find((o) => o.gate === gate);
  let sawHeader = false;
  const pendingPos = [];

  for (let i = 0; i < lines.length; i++) {
    let line = ozmatTrim(lines[i].replace(/\r$/, ''));
    if (!line) continue;
    if (line.startsWith('//') || line.startsWith(';') || line.startsWith('#')) continue;

    if (/"[^"]* \/\/[^"]*"/.test(line)) {
      problem(model.problems, i, 'warning',
        'A quoted token contains " //". OzMaterial::Parse strips from the first " //" before tokenizing (even inside quotes), so the path is truncated.');
    }
    const cmt = line.indexOf(' //');
    if (cmt >= 0) line = ozmatTrim(line.slice(0, cmt));
    if (!line) continue;

    let quoteCount = 0;
    for (const ch of line) if (ch === '"') quoteCount++;
    if (quoteCount % 2 === 1) {
      problem(model.problems, i, 'warning',
        'Unterminated quoted string. Tokenize() keeps the rest of the line as the token.');
    }

    const tok = tokenizeOzmatLine(line);
    if (!tok.length) continue;

    const fail = (msg) => problem(model.problems, i, 'error', msg);

    if (!sawHeader) {
      if (tok[0] !== 'ozmat' || tok.length < 2) {
        fail("expected 'ozmat <version>'");
        sawHeader = true;
        model.headerLine = i;
        continue;
      }
      const ver = ozmatInt(tok[1]);
      if (ver === null || ver < 1) {
        fail('bad ozmat version');
      } else {
        model.version = ver;
      }
      sawHeader = true;
      model.headerLine = i;
      continue;
    }

    if (tok[0] === 'material') {
      if (tok.length < 2) {
        fail('material needs a name');
      } else {
        if (model.material) {
          problem(model.problems, i, 'info',
            'A second `material` directive replaces the earlier graph name.');
        }
        model.material = { name: tok[1], line: i };
      }
    } else if (tok[0] === 'node') {
      if (tok.length < 3) { fail('node needs <id> <type>'); continue; }
      if (findNode(tok[1])) { fail(`duplicate node id '${tok[1]}'`); continue; }
      const type = tok[2];
      const node = { id: tok[1], type, line: i };
      if (type === 'texture') {
        if (tok.length < 4 || tok[3] === '') fail('texture node needs a path');
        node.path = tok.length >= 4 ? tok[3] : '';
      } else if (type === 'constant') {
        if (tok.length < 6) fail('constant needs r g b a');
        node.color = [1, 1, 1, 1];
        for (let c = 0; c < 4; c++) {
          if (tok.length < 4 + c) continue;
          const v = ozmatFloat(tok[3 + c]);
          if (v === null) fail('bad constant component');
          else node.color[c] = v;
        }
      } else if (type === 'multiply') {
        if (tok.length < 5) fail('multiply needs two node ids');
        node.a = tok[3] || '';
        node.b = tok[4] || '';
      } else if (type === 'normal') {
        if (tok.length < 4) fail('normal needs a source node id');
        node.source = tok[3] || '';
        node.strength = 1.0;
        if (tok.length >= 5) {
          const st = ozmatFloat(tok[4]);
          if (st === null) fail('bad normal strength');
          else node.strength = st <= 0.0 ? 1.0 : st;
        }
      } else {
        fail(`unknown node type '${type}'`);
        node.unknown = true;
      }
      model.nodes.push(node);
    } else if (tok[0] === 'output') {
      if (tok.length < 3) { fail('output needs <gate> <source>'); continue; }
      const gate = tok[1];
      if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(gate) ||
          !['diffuse', 'alpha', 'normal', 'emissive'].includes(gate)) {
        fail(`unknown gate '${gate}'`);
        continue;
      }
      if (findOutput(gate)) { fail(`duplicate gate '${gate}'`); continue; }
      if (tok[2] === '-' || tok[2] === 'none') {
        model.outputLines.push({ gate, source: '', channel: '', unset: true, line: i });
        continue;
      }
      const sc = splitOzmatChannel(tok[2]);
      model.outputs.push({ gate, source: sc.source, channel: sc.channel, line: i });
      model.outputLines.push({ gate, source: sc.source, channel: sc.channel, unset: false, line: i });
    } else if (tok[0] === 'bake') {
      if (tok.length < 3) {
        fail('bake needs <width> <height>');
      } else {
        const w = ozmatInt(tok[1]);
        const h = ozmatInt(tok[2]);
        if (w === null || h === null) {
          fail('bad bake size');
        } else {
          const cw = Math.min(4096, Math.max(1, w));
          const ch = Math.min(4096, Math.max(1, h));
          if (cw !== w || ch !== h) {
            problem(model.problems, i, 'warning',
              `Bake size clamped to ${cw}x${ch} (valid range is 1..4096).`);
          }
          model.bake = { width: cw, height: ch, line: i, explicit: true };
        }
      }
    } else if (tok[0] === 'pos') {
      if (tok.length < 4) {
        fail('pos needs <node-id> <x> <y>');
      } else {
        const x = ozmatInt(tok[2]);
        const y = ozmatInt(tok[3]);
        if (x === null || y === null) fail('bad pos coordinates');
        else pendingPos.push({ id: tok[1], x, y, line: i });
      }
    } else if (tok[0] === 'hash') {
      if (tok.length >= 2) {
        model.hash = tok[1];
        model.hashLine = i;
      }
    } else if (tok[0] === 'baked') {
      if (tok.length < 4) {
        problem(model.problems, i, 'warning',
          '`baked` needs <albedo> <normal> <emissive>; fewer than three paths are ignored by the parser.');
      } else {
        model.baked = {
          diffuse: tok[1] === '-' ? '' : tok[1],
          normal: tok[2] === '-' ? '' : tok[2],
          emissive: tok[3] === '-' ? '' : tok[3],
          line: i
        };
      }
    } else {
      fail(`unknown directive '${tok[0]}'`);
    }
  }

  if (!sawHeader) {
    problem(model.problems, 0, 'error', "missing 'ozmat <version>' header");
  }

  // Layout hints apply after parsing, so a `pos` may appear before its node.
  for (const p of pendingPos) {
    const node = findNode(p.id);
    if (node) { node.px = p.x; node.py = p.y; model.positions.push(p); }
    else {
      problem(model.problems, p.line, 'info',
        `pos references unknown node '${p.id}'; ignored (layout hints are tolerant).`);
    }
  }

  // References must resolve, same order/messages as OzMaterial::Parse.
  for (const o of model.outputs) {
    if (!findNode(o.source)) {
      problem(model.problems, o.line, 'error',
        `gate '${o.gate}' references unknown node '${o.source}'`);
    }
  }
  for (const n of model.nodes) {
    const check = (ref, line) => {
      if (!ref) return;
      if (!findNode(ref)) {
        problem(model.problems, line, 'error',
          `node '${n.id}' references unknown node '${ref}'`);
      }
    };
    if (n.type === 'multiply') { check(n.a, n.line); check(n.b, n.line); }
    if (n.type === 'normal') check(n.source, n.line);
  }

  // Cycles would recurse until the evaluator gives up; report the node.
  {
    const state = new Map();
    let cycleReported = false;
    const visit = (id) => {
      const s = state.get(id) || 0;
      if (s === 1) {
        if (!cycleReported) {
          cycleReported = true;
          problem(model.problems, (findNode(id) || { line: 0 }).line, 'error',
            `cycle through node '${id}'`);
        }
        return false;
      }
      if (s === 2) return true;
      state.set(id, 1);
      const n = findNode(id);
      if (n) {
        if (n.type === 'multiply') {
          if ((n.a && !visit(n.a)) || (n.b && !visit(n.b))) return false;
        } else if (n.type === 'normal') {
          if (n.source && !visit(n.source)) return false;
        }
      }
      state.set(id, 2);
      return true;
    };
    for (const n of model.nodes) {
      if (!visit(n.id)) break;
    }
  }

  // Runtime-facing hints (not parse errors in OzMaterial::Parse, but
  // MaterialRegistry rejects or flags the material without them).
  if (!model.material) {
    problem(model.problems, model.headerLine === null ? 0 : model.headerLine, 'info',
      'No `material` name: MaterialRegistry falls back to the file stem.');
  }
  if (!model.hash) {
    problem(model.problems, model.material ? model.material.line : (model.headerLine || 0), 'warning',
      'No `hash` line: MaterialRegistry marks this material stale until it is baked in AngelEd.');
  }
  if (!model.baked.diffuse && !model.baked.normal && !model.baked.emissive) {
    problem(model.problems, model.bake.line === null ? (model.material ? model.material.line : 0) : model.bake.line, 'warning',
      'No baked maps: MaterialRegistry rejects the material until it is baked in AngelEd (Tools -> Bake All Materials).');
  }

  return model;
}

/* ---------------------------------------------------------------------- .cfg */

function parsePawnDef(text) {
  const lines = text.split(/\r?\n/);
  const model = {
    kind: 'ozpawn',
    sections: [],
    root: { name: '', line: 0, entries: [] },
    problems: []
  };
  let current = model.root;

  for (let i = 0; i < lines.length; i++) {
    const raw = lines[i].replace(/\r$/, '');
    const trimmed = raw.trim();
    if (!trimmed) continue;
    if (trimmed.startsWith(';') || trimmed.startsWith('#')) continue;

    const section = /^\[([^\]]*)\]/.exec(trimmed);
    if (section) {
      current = { name: section[1], line: i, entries: [] };
      model.sections.push(current);
      continue;
    }

    const eq = raw.indexOf('=');
    if (eq < 0) {
      problem(model.problems, i, 'warning', 'Expected `key=value`.');
      continue;
    }
    const key = raw.slice(0, eq).trim();
    const value = raw.slice(eq + 1).trim();
    if (!key) continue;

    if (!CFG_KEYS.has(key)) {
      problem(model.problems, i, 'info', `Unknown pawn-def key '${key}'. The engine ignores it.`);
    }
    if (NUMERIC_CFG_KEYS.has(key) && value !== '' && !NUMBER_RE.test(value)) {
      problem(model.problems, i, 'error',
        `'${key} = ${value}' is not a number. The CLIENT and EDITOR use std::stof without a try/catch, so a bad value terminates the process; the server logs and keeps the default.`);
    }
    if (INT_CFG_KEYS.has(key) && value !== '' && !/^[+-]?\d+$/.test(value)) {
      problem(model.problems, i, 'error', `'${key}' must be an integer.`);
    }
    current.entries.push({ key, value, line: i });
  }

  const flat = model.root.entries.concat(...model.sections.map((s) => s.entries));
  if (!flat.some((e) => e.key === 'name' && e.value)) {
    problem(model.problems, 0, 'warning', 'No `name=` key. A pawn def without a name is skipped silently.');
  }

  return model;
}

function parseAny(text, languageId) {
  if (languageId === 'ozpawn') return parsePawnDef(text);
  if (languageId === 'ozmat') return parseOzmat(text);
  return parseOzls(text);
}

module.exports = {
  stripComments,
  braceDelta,
  parseOzls,
  parseOzmat,
  parsePawnDef,
  parseAny,
  tokenizeOzmatLine,
  splitOzmatChannel,
  NUMBER_RE,
  VEC3_RE
};
