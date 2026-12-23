'use strict';

const vscode = require('vscode');
const { getModel } = require('./cache');
const D = require('./data');
const Nav = require('./navigation');

const WORD_RE = /[$@A-Za-z_][$\w.]*/;
const OZMAT_WORD_RE = /[A-Za-z_][A-Za-z0-9_.-]*/;

function hoverResult(blocks, range) {
  const text = blocks.filter(Boolean).join('\n\n');
  if (!text) return null;
  const md = new vscode.MarkdownString(text);
  md.isTrusted = true;
  return new vscode.Hover(md, range);
}

function wordAt(document, position, pattern) {
  const range = document.getWordRangeAtPosition(position, pattern || WORD_RE);
  if (!range) return null;
  return { word: document.getText(range), range };
}

function plural(n, one, many) {
  return `${n} ${n === 1 ? one : (many || one + 's')}`;
}

function variableDoc(word) {
  if (word === '$result') {
    return '**`$result`** — output slot for `rtflag` and `get_worldflag`.';
  }
  if (/^\$flag\d+$/.test(word)) {
    return '**Toggle flag** — 0..63. Read with `rtflag`, write with `wtflag`, flip with `toggle_flag`.';
  }
  return '**Script variable.** Resolution order: float `var` → int `var` → toggle flag → external stat (`$health`, `$mana`, `$ammo`, …) → 0.';
}

function pawnHover(document, position, hit) {
  const line = document.lineAt(position.line).text;
  const kv = /^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=(.*)$/.exec(line);
  if (kv && kv[1] === hit.word) {
    const doc = D.CFG_KEY_DOCS[kv[1]];
    return hoverResult([
      `**${kv[1]}=** — ${doc || 'Unknown pawn-def key. The engine ignores it.'}`,
      doc ? `Current value: \`${kv[2].trim()}\`` : null,
      D.NUMERIC_CFG_KEYS.has(kv[1]) && kv[2].trim() !== '' && !/^[+-]?(?:\d+\.?\d*|\.\d+)$/.test(kv[2].trim())
        ? '**This value is not a number.** The client and editor use `std::stof` without a try/catch, so this terminates the process.'
        : null
    ], hit.range);
  }
  if (/^\s*\[/.test(line)) {
    return hoverResult([
      '**Roster section** — one section per character. The section name is the stable id stored in `System/PlayerProfiles.ini` and sent on the wire.',
      'Keys: `name`, `mesh`, `texture`, `mesh_type`, `portrait`, `bio`, `accent`, `anim_idle`, `anim_chase`.'
    ], hit.range);
  }
  if (D.CFG_KEY_DOCS[hit.word]) {
    return hoverResult([`**${hit.word}** — ${D.CFG_KEY_DOCS[hit.word]}`], hit.range);
  }
  return null;
}

function ozlsHover(document, position, hit) {
  const model = getModel(document);
  const word = hit.word;
  const line = document.lineAt(position.line).text;
  const blocks = [];

  // Entity header line.
  if (model.entity && model.entity.line === position.line) {
    if (word === 'entity') {
      blocks.push('**entity** — the file header. One def per file; the name is a quoted string BEFORE the colon.');
    } else if (word === model.entity.name) {
      blocks.push(`**${model.entity.name}** — def name. OZONE \`npc\`/\`pickup\`/\`zone name=\`/weapon names resolve against this.`);
    } else if (word === model.entity.type) {
      blocks.push(`**${model.entity.type}** — ${D.ENTITY_TYPE_DOCS[model.entity.type] || 'Unknown type; the def is dropped.'}`);
    } else if (word === 'extends' || (model.entity.parent && word === model.entity.parent)) {
      blocks.push(D.EXTENDS_DOC);
      if (model.entity.parent) {
        blocks.push(`This def extends **\`${model.entity.parent}\`**; unauthored fields inherit from it.`);
      }
    }
  }

  // stats / actions / variants block keywords.
  if (model.stats && model.stats.line === position.line && word === 'stats') {
    blocks.push('**stats { }** — flat `key = value` pairs. There is no `vec3` prefix: write `colour = (r, g, b)`.');
  }
  if (model.actions && model.actions.line === position.line && word === 'actions') {
    blocks.push('**actions { }** — one `name { … }` block per hook. Action names become script labels and must match `[A-Za-z0-9_]+`.');
  }
  if (model.variants && model.variants.line === position.line && word === 'variants') {
    blocks.push('**variants { }** — weapon tiers selected by player level. Only `mesh_override` and `texture_override` are read.');
  }

  // A stat key.
  const stat = model.stats && model.stats.entries.find((e) => e.line === position.line);
  if (stat && word === stat.key) {
    const exact = D.STAT_DOCS[stat.key];
    if (exact) {
      blocks.push(`**${stat.key}** — ${exact}`);
    } else {
      const prefix = Object.keys(D.STAT_PREFIXES).find((p) => stat.key.startsWith(p));
      if (prefix) {
        blocks.push(`**${stat.key}** — no exact schema entry; prefix \`${prefix}\`: ${D.STAT_PREFIXES[prefix]}`);
      } else {
        blocks.push(`**${stat.key}** — The parser accepts any stat key; this one has no editor schema entry.`);
      }
    }
    blocks.push(`Value: \`${stat.value || '(empty → float 0)'}\`  (${stat.valueKind})`);
  }

  // A top-level property key.
  const prop = model.properties.find((p) => p.line === position.line);
  if (prop && word === prop.key) {
    blocks.push(`**${prop.key}** — ${D.TOP_KEY_DOCS[prop.key] || 'Known top-level key.'}`);
    blocks.push(`Value: \`${prop.value}\``);
  }

  // A hook declaration.
  const hook = model.actions && model.actions.hooks.find((h) => h.line === position.line);
  if (hook && word === hook.name) {
    blocks.push(`**${hook.name}** — ${D.HOOK_DOCS[hook.name] || 'Action block. It runs only when something jumps to its label or emits a matching event.'}`);
    blocks.push(`${plural(hook.body.length, 'line')} in this action.`);
  }

  // An action body line.
  const bodyHook = model.actions && model.actions.hooks.find((h) => h.body.some((b) => b.line === position.line));
  if (bodyHook) {
    if (word.startsWith('$')) {
      blocks.push(variableDoc(word));
    } else if (D.OPCODE_DOCS[word]) {
      blocks.push(`**${word}** — ${D.OPCODE_DOCS[word]}`);
    } else if (D.HOOK_DOCS[word]) {
      blocks.push(`**${word}** — ${D.HOOK_DOCS[word]}  Referenced from this action.`);
    } else if (/^[A-Za-z_][A-Za-z0-9_]*$/.test(word) && line.trim().endsWith(word + ':')) {
      blocks.push(`**${word}** — script label. \`goto\`/\`jump ${word}\` targets it.`);
    }
  }

  // Variant names and override keys.
  if (model.variants) {
    const variant = model.variants.variants.find((v) => v.line === position.line);
    if (variant && word === variant.name) {
      blocks.push(`**Variant ${variant.name}** — selected by its \`lvlN\` prefix, highest tier <= player level.`);
    }
    for (const v of model.variants.variants) {
      for (const k of v.keys) {
        if (k.line === position.line && word === k.key) {
          blocks.push(k.key === 'mesh_override'
            ? '**mesh_override** — model path used for this tier.'
            : k.key === 'texture_override'
              ? '**texture_override** — texture path used for this tier.'
              : `**${k.key}** — variants ignore anything except \`mesh_override\` / \`texture_override\`.`);
        }
      }
    }
  }

  // Generic fallbacks (hovering a keyword anywhere).
  if (!blocks.length) {
    if (D.HOOK_DOCS[word]) blocks.push(`**${word}** — ${D.HOOK_DOCS[word]}`);
    else if (D.OPCODE_DOCS[word]) blocks.push(`**${word}** — ${D.OPCODE_DOCS[word]}`);
    else if (D.TOP_KEY_DOCS[word]) blocks.push(`**${word}** — ${D.TOP_KEY_DOCS[word]}`);
    else if (D.ENTITY_TYPE_DOCS[word]) blocks.push(`**${word}** — ${D.ENTITY_TYPE_DOCS[word]}`);
    else if (word.startsWith('$')) blocks.push(variableDoc(word));
  }

  const comp = Nav.classifyWord(model, position.line, line, position.character);
  if (comp) {
    Nav.setLastHover({
      id: comp.id,
      fallbackId: comp.fallbackId || null,
      word: comp.word,
      uri: document.uri && document.uri.toString ? document.uri.toString() : '',
      line: position.line
    });
    // VS Code spreads the decoded JSON array as command arguments.
    const arg = encodeURIComponent(JSON.stringify([comp.id]));
    blocks.push(`[Open Angels95 documentation](command:angels95.openDoc?${arg})`);
  }

  return blocks.length ? hoverResult(blocks, hit.range) : null;
}

/* --------------------------------------------------------------------- .ozmat */

const OZMAT_CHANNEL_NAMES = {
  r: 'red', g: 'green', b: 'blue', a: 'alpha', l: 'luminance'
};

function ozmatChannelDoc(ch) {
  const name = OZMAT_CHANNEL_NAMES[ch] || '?';
  return '**' + ch + '** — ' + name + ' channel selector. An `output` source `node.' +
    ch + '` extracts that channel (`.l` = luminance; anything else stays part of the node id).';
}

function insideOzmatQuote(line, character) {
  let open = -1;
  for (let i = 0; i < line.length; i++) {
    if (line[i] !== '"') continue;
    if (open < 0) open = i;
    else {
      if (character >= open && character <= i) return true;
      open = -1;
    }
  }
  return open >= 0 && character >= open;
}

function ozmatHover(document, position, hit, model) {
  const lineText = document.lineAt(position.line).text;
  const trimmed = lineText.trim();
  if (!trimmed || /^(\/\/|;|#)/.test(trimmed)) return null;

  const word = hit.word;
  const blocks = [];
  const first = /^([A-Za-z_][A-Za-z0-9_]*)/.exec(trimmed);
  const directive = first ? first[1] : '';
  const node = model.nodes.find((n) => n.line === position.line);
  const outLine = model.outputLines.find((o) => o.line === position.line);
  const inQuote = insideOzmatQuote(lineText, position.character);

  if (directive && word === directive && D.OZMAT_DIRECTIVE_DOCS[directive]) {
    blocks.push(D.OZMAT_DIRECTIVE_DOCS[directive]);
  }

  if (inQuote) {
    if (directive === 'material' && model.material) {
      blocks.push(`**"${model.material.name}"** — graph name. Bound from OZONE via \`material=<Name>\`, \`surfMaterial=<Name>\` or \`face<name>_material=<Name>\`.`);
    } else if (node && node.type === 'texture') {
      blocks.push(`**Texture path** — ${D.OZMAT_NODE_TYPE_DOCS.texture}`);
      blocks.push(`Current value: \`${node.path || ''}\``);
    } else if (model.baked && model.baked.line === position.line) {
      blocks.push('**Baked map path** — written by the editor bake. `-` leaves the map unset. `GameData/`-rooted paths resolve verbatim; a relative path resolves beside the `.ozmat`.');
    } else {
      blocks.push('**Quoted token** — double quotes keep spaces in asset names. There are no escapes; the token ends at the next `"`.');
    }
  }

  if (node) {
    if (word === node.id) {
      blocks.push(`**node \`${node.id}\`** — ${node.type} node defined on line ${node.line + 1}.`);
    } else if (word === node.type && D.OZMAT_NODE_TYPE_DOCS[node.type]) {
      blocks.push(D.OZMAT_NODE_TYPE_DOCS[node.type]);
    } else if (node.unknown && word === node.type) {
      blocks.push(`**${node.type}** — unknown node type. Valid types: texture, constant, multiply, normal.`);
    } else if (node.type === 'normal' && word === 'strength') {
      blocks.push('Normal `strength` — height scale (default 1.0; <= 0 falls back to 1.0).');
    }
  }

  if (outLine) {
    if (word === outLine.gate && D.OZMAT_GATE_DOCS[outLine.gate]) {
      blocks.push(D.OZMAT_GATE_DOCS[outLine.gate]);
    }
    const channelWord = outLine.channel ? `${outLine.source}.${outLine.channel}` : '';
    if (outLine.channel && (word === channelWord || word.endsWith(`.${outLine.channel}`))) {
      blocks.push(ozmatChannelDoc(outLine.channel));
    }
    if (!outLine.unset && (word === outLine.source || word === channelWord)) {
      const target = model.nodes.find((n) => n.id === outLine.source);
      if (target) {
        blocks.push(`**node \`${target.id}\`** — ${D.OZMAT_NODE_TYPE_DOCS[target.type] || target.type}`);
      }
    }
  }

  if (word === 'none') {
    blocks.push(D.OZMAT_LANGUAGE_DOCS.unset);
  }
  if (word.endsWith('.a') || word.endsWith('.r') || word.endsWith('.g') ||
      word.endsWith('.b') || word.endsWith('.l')) {
    const ch = word[word.length - 1];
    if (D.OZMAT_CHANNELS.has(ch)) blocks.push(ozmatChannelDoc(ch));
  }

  // A bare `-` is not a word for getWordRangeAtPosition; inspect the character.
  if (!blocks.length && lineText[position.character] === '-') {
    const before = position.character > 0 ? lineText[position.character - 1] : ' ';
    const after = position.character + 1 < lineText.length ? lineText[position.character + 1] : ' ';
    if (/\s/.test(before) && (/\s/.test(after) || after === undefined)) {
      blocks.push(D.OZMAT_LANGUAGE_DOCS.unset);
    }
  }

  // Reference to another node's id anywhere in the file.
  if (!blocks.length) {
    const ref = model.nodes.find((n) => n.id === word && n.line !== position.line);
    if (ref) {
      blocks.push(`**node \`${ref.id}\`** — referenced node (${ref.type}, defined on line ${ref.line + 1}).`);
    } else if (D.OZMAT_NODE_TYPE_DOCS[word]) {
      blocks.push(D.OZMAT_NODE_TYPE_DOCS[word]);
    } else if (D.OZMAT_GATE_DOCS[word]) {
      blocks.push(D.OZMAT_GATE_DOCS[word]);
    } else if (D.OZMAT_DIRECTIVE_DOCS[word]) {
      blocks.push(D.OZMAT_DIRECTIVE_DOCS[word]);
    }
  }

  return blocks.length ? hoverResult(blocks, hit.range) : null;
}

function provideHover(document, position) {
  const hit = wordAt(document, position, document.languageId === 'ozmat' ? OZMAT_WORD_RE : WORD_RE);
  if (!hit) return null;
  if (document.languageId === 'ozpawn') return pawnHover(document, position, hit);
  if (document.languageId === 'ozmat') return ozmatHover(document, position, hit, getModel(document));
  return ozlsHover(document, position, hit);
}

function provideCodeLenses(document) {
  const model = getModel(document);
  if (!model) return [];

  if (model.kind === 'ozpawn') {
    const entries = model.root.entries.concat(...model.sections.map((s) => s.entries));
    const name = entries.find((e) => e.key === 'name');
    if (!name) return [];
    return [new vscode.CodeLens(new vscode.Range(name.line, 0, name.line, 0), {
      title: `pawn: ${name.value}`,
      tooltip: 'Pawn def name',
      command: 'angels95Ozd.reveal',
      arguments: [document.uri, name.line]
    })];
  }

  if (model.kind === 'ozmat') {
    const uri = document.uri;
    const out = [];
    const add = (line, title, targetLine, tooltip) => {
      out.push(new vscode.CodeLens(new vscode.Range(line, 0, line, 0), {
        title,
        tooltip,
        command: 'angels95Ozd.reveal',
        arguments: [uri, targetLine === undefined ? line : targetLine]
      }));
    };
    const anchor = model.material ? model.material.line : (model.headerLine === null ? 0 : model.headerLine);
    add(anchor, plural(model.nodes.length, 'node'), anchor, 'Reveal the material graph');
    if (model.outputLines.length) {
      add(model.outputLines[0].line, plural(model.outputLines.length, 'output'), model.outputLines[0].line,
        'Reveal the output gates');
    }
    if (model.bake && model.bake.line !== null) {
      add(model.bake.line, `${model.bake.width}x${model.bake.height} bake`, model.bake.line,
        'Reveal the bake size');
    }
    return out;
  }

  if (!model.entity) return [];
  const uri = document.uri;
  const out = [];
  const add = (line, title, targetLine, tooltip) => {
    out.push(new vscode.CodeLens(new vscode.Range(line, 0, line, 0), {
      title,
      tooltip,
      command: 'angels95Ozd.reveal',
      arguments: [uri, targetLine === undefined ? line : targetLine]
    }));
  };

  if (model.stats) {
    add(model.stats.line, plural(model.stats.entries.length, 'stat'), model.stats.line,
      'Reveal the stats block');
  }
  if (model.actions) {
    add(model.actions.line, plural(model.actions.hooks.length, 'action'), model.actions.line,
      'Reveal the actions block');
    for (const h of model.actions.hooks) {
      add(h.line, plural(h.body.length, 'line'), h.line, `Reveal ${h.name}`);
    }
  }
  if (model.variants) {
    add(model.variants.line, plural(model.variants.variants.length, 'variant'), model.variants.line,
      'Reveal the variants block');
  }
  return out;
}

module.exports = { provideHover, provideCodeLenses };
