'use strict';

/*
 * Headless smoke test for both extensions. It stubs the `vscode` module so the
 * pure parsing/symbol logic can be exercised without launching an editor.
 *
 *   node tools/vscode/test/smoke.js
 */

const fs = require('fs');
const os = require('os');
const path = require('path');
const Module = require('module');

/* ------------------------------------------------------------- vscode stub */

class Position {
  constructor(line, character) { this.line = line; this.character = character; }
}
class Range {
  constructor(a, b, c, d) {
    if (a instanceof Position) { this.start = a; this.end = b; }
    else { this.start = new Position(a, b); this.end = new Position(c, d); }
  }
}
class Selection extends Range {
  constructor(anchor, active) {
    super(anchor, active);
    this.anchor = anchor;
    this.active = active || anchor;
  }
}
class Location {
  constructor(uri, range) { this.uri = uri; this.range = range; }
}
class DocumentSymbol {
  // Real VS Code DocumentSymbol takes 5 constructor args; `children` is a property.
  constructor(name, detail, kind, range, selectionRange) {
    this.name = name; this.detail = detail; this.kind = kind;
    this.range = range; this.selectionRange = selectionRange;
    this.children = [];
  }
}
class Diagnostic {
  constructor(range, message, severity) {
    this.range = range; this.message = message; this.severity = severity;
  }
}
class CodeLens {
  constructor(range, command) { this.range = range; this.command = command; }
}
class Hover {
  constructor(contents, range) { this.contents = contents; this.range = range; }
}
class MarkdownString {
  constructor(value) { this.value = value || ''; }
}
class ThemeIcon {
  constructor(id) { this.id = id; }
}
class EventEmitter {
  constructor() { this.event = () => ({ dispose() {} }); }
  fire() {}
  dispose() {}
}
class TreeItem {
  constructor(label, collapsible) { this.label = label; this.collapsibleState = collapsible; }
}

const stub = {
  Position,
  Range,
  Selection,
  Location,
  DocumentSymbol,
  Diagnostic,
  CodeLens,
  Hover,
  MarkdownString,
  ThemeIcon,
  TreeItem,
  EventEmitter,
  SymbolKind: {
    File: 0, Module: 1, Namespace: 2, Package: 3, Class: 4, Method: 5, Property: 6,
    Field: 7, Constructor: 8, Enum: 9, Interface: 10, Function: 11, Variable: 12,
    Constant: 13, String: 14, Number: 15, Boolean: 16, Array: 17, Object: 18,
    Key: 19, Null: 20, EnumMember: 21, Struct: 22, Event: 23, Operator: 24,
    TypeParameter: 25
  },
  DiagnosticSeverity: { Error: 0, Warning: 1, Information: 2, Hint: 3 },
  TreeItemCollapsibleState: { None: 0, Collapsed: 1, Expanded: 2 },
  StatusBarAlignment: { Left: 1, Right: 2 },
  ViewColumn: { Active: -1, Beside: -2, One: 1, Two: 2 },
  Uri: {
    file: (p) => ({ scheme: 'file', fsPath: p, toString: () => 'file:///' + p.replace(/\\/g, '/') }),
    parse: (s) => ({ scheme: 'file', fsPath: s, toString: () => String(s) })
  },
  workspace: {
    workspaceFolders: [],
    asRelativePath: (p) => String(p && p.fsPath ? p.fsPath : p),
    findFiles: async () => [],
    fs: { readFile: async () => new Uint8Array() },
    getConfiguration: () => ({
      get: (key, def) => (key === 'outline.grouped' ? stub.outlineGrouped === true : def)
    }),
    textDocuments: [],
    openTextDocument: async () => { throw new Error('not available in the smoke test'); },
    createFileSystemWatcher: () => ({ onDidCreate: () => ({ dispose() {} }), onDidDelete: () => ({ dispose() {} }), onDidChange: () => ({ dispose() {} }), dispose() {} }),
    onDidChangeWorkspaceFolders: () => ({ dispose() {} }),
    registerTextDocumentContentProvider: () => ({ dispose() {} }),
    onDidOpenTextDocument: () => ({ dispose() {} }),
    onDidChangeTextDocument: () => ({ dispose() {} }),
    onDidCloseTextDocument: () => ({ dispose() {} }),
    onDidSaveTextDocument: () => ({ dispose() {} })
  },
  window: {
    activeTextEditor: undefined,
    createTreeView: () => ({ dispose() {} }),
    onDidChangeActiveTextEditor: () => ({ dispose() {} }),
    showTextDocument: async () => ({}),
    createOutputChannel: () => ({ append() {}, appendLine() {}, clear() {}, show() {}, dispose() {} }),
    createStatusBarItem: () => ({ text: '', tooltip: '', command: '', show() {}, hide() {}, dispose() {} }),
    createWebviewPanel: () => ({
      title: '',
      webview: { html: '', onDidReceiveMessage: () => ({ dispose() {} }) },
      onDidDispose: () => ({ dispose() {} }),
      reveal() {},
      dispose() {}
    }),
    showInformationMessage: async () => undefined,
    showWarningMessage: async () => undefined,
    showErrorMessage: async () => undefined
  },
  languages: {
    createDiagnosticCollection: () => ({ set() {}, delete() {}, dispose() {} }),
    registerDocumentSymbolProvider: () => ({ dispose() {} }),
    registerHoverProvider: () => ({ dispose() {} }),
    registerCodeLensProvider: () => ({ dispose() {} }),
    registerDefinitionProvider: () => ({ dispose() {} })
  },
  commands: {
    registerCommand: () => ({ dispose() {} }),
    executeCommand: async () => undefined
  }
};

const originalLoad = Module._load;
Module._load = function (request, parent, isMain) {
  if (request === 'vscode') return stub;
  return originalLoad.call(this, request, parent, isMain);
};

/* ----------------------------------------------------------------- helpers */

const ROOT = path.resolve(__dirname, '..', '..', '..');
let failures = 0;
let checks = 0;

function check(condition, message) {
  checks++;
  if (!condition) {
    failures++;
    console.error('FAIL: ' + message);
  }
}

function fakeDocument(text, languageId, name) {
  const lines = text.split(/\r?\n/);
  return {
    uri: stub.Uri.file(name || 'memory://' + languageId),
    languageId,
    version: 1,
    lineCount: lines.length,
    isClosed: false,
    getText: (range) => {
      if (!range) return text;
      if (range.start.line === range.end.line) {
        return (lines[range.start.line] || '').slice(range.start.character, range.end.character);
      }
      return lines.slice(range.start.line, range.end.line + 1).join('\n');
    },
    lineAt: (line) => ({
      text: lines[line] || '',
      range: new Range(line, 0, line, (lines[line] || '').length)
    }),
    getWordRangeAtPosition: (position, pattern) => {
      const line = lines[position.line] || '';
      const re = new RegExp(pattern.source, 'g');
      let m;
      while ((m = re.exec(line)) !== null) {
        if (m.index <= position.character && position.character <= m.index + m[0].length) {
          return new Range(position.line, m.index, position.line, m.index + m[0].length);
        }
        if (m.index > position.character) break;
      }
      return undefined;
    }
  };
}

function read(rel) {
  return fs.readFileSync(path.join(ROOT, rel), 'utf8');
}

function flatten(symbols, out) {
  out = out || [];
  for (const s of symbols) {
    out.push(s);
    if (s.children) flatten(s.children, out);
  }
  return out;
}

function checkRanges(symbols, label) {
  for (const s of symbols) {
    if (!s.children) continue;
    for (const c of s.children) {
      check(c.range.start.line >= s.range.start.line && c.range.end.line <= s.range.end.line,
        `${label}: child '${c.name}' range is outside parent '${s.name}'`);
    }
    checkRanges(s.children, label);
  }
}

/* ------------------------------------------------------------------ grammars */

function testGrammars() {
  const grammarFiles = [
    '../angels95/syntaxes/ozone.tmLanguage.json',
    '../angels95/syntaxes/ozls.tmLanguage.json',
    '../angels95/syntaxes/ozpawn.tmLanguage.json',
    '../angels95/syntaxes/ozmat.tmLanguage.json'
  ];

  let compiled = 0;

  function walk(node, where) {
    if (!node || typeof node !== 'object') return;
    if (Array.isArray(node)) {
      node.forEach((v, i) => walk(v, `${where}[${i}]`));
      return;
    }
    for (const key of Object.keys(node)) {
      const value = node[key];
      if ((key === 'match' || key === 'begin' || key === 'end') && typeof value === 'string') {
        // Oniguruma's (?i:...) group has no JS equivalent; translate for the check.
        const js = value.replace(/\(\?i:/g, '(?:');
        try {
          new RegExp(js);
          compiled++;
        } catch (err) {
          check(false, `${where}.${key} is not a valid regex: ${err.message}`);
        }
      } else {
        walk(value, `${where}.${key}`);
      }
    }
  }

  for (const rel of grammarFiles) {
    const grammar = JSON.parse(fs.readFileSync(path.join(__dirname, rel), 'utf8'));
    check(!!grammar.scopeName, `${rel} must declare a scopeName`);
    check(!!grammar.patterns, `${rel} must declare patterns`);
    walk(grammar.repository, rel);

    if (grammar.scopeName === 'source.ozls') {
      // The nested-region structure is load-bearing: a top-level opcode rule
      // would colour stat keys such as `damage`/`heal` as opcodes.
      check(!JSON.stringify(grammar.patterns).includes('#opcode'),
        'opcodes must not be a top-level ozls pattern');
      check(!JSON.stringify(grammar.repository['stats-block'].patterns).includes('#opcode'),
        'the stats region must not include opcodes');
      check(JSON.stringify(grammar.repository['script-line'].patterns).includes('#opcode'),
        'action bodies must include opcodes');
      check(!!grammar.repository['actions-block'] && !!grammar.repository['hook-block'],
        'actions/hook regions must exist');
      check(!!grammar.repository['entity-extends'], 'entity-extends grammar rule must exist');
      const headerRegex = grammar.repository['entity-header-valid'].match;
      for (const t of ['item', 'gearset', 'gearrules', 'equipslot', 'hudelement', 'gearfit',
        'character', 'dialogue', 'quest', 'catalog', 'loot', 'gather', 'route', 'hub']) {
        check(headerRegex.includes(t), `ozls grammar should accept entity type '${t}'`);
      }
      check(/title\|description\|abstract/.test(grammar.repository['top-keys'].match),
        'ozls grammar should highlight title/description/abstract top-level keys');
    }

    if (grammar.scopeName === 'source.ozmat') {
      check(!!grammar.repository['directive-node-texture'] &&
            !!grammar.repository['directive-node-normal'] &&
            !!grammar.repository['directive-output'] &&
            !!grammar.repository['directive-baked'],
        'ozmat grammar must expose the material directives');
      check(JSON.stringify(grammar.patterns).includes('#channel') &&
            JSON.stringify(grammar.patterns).includes('#unset'),
        'ozmat grammar must highlight channel suffixes and unset gates');
    }
  }
  check(compiled > 50, `expected to compile the grammar regexes, only saw ${compiled}`);
}

function testSnippets() {
  const files = [
    ['../angels95/snippets/ozls.json', ['ozls-weapon', 'ozls-skill', 'ozls-armor', 'ozls-trigger', 'ozls-event', 'ozls-gameui',
      'ozls-extends', 'ozls-item', 'ozls-gear-piece', 'ozls-gearset', 'ozls-gearrules', 'ozls-equipslot', 'ozls-hudelement', 'stat-gear']],
    ['../angels95/snippets/ozmat.json', ['ozmat', 'ozmat-material', 'ozmat-node', 'ozmat-output', 'ozmat-bake', 'ozmat-baked']]
  ];
  for (const [rel, required] of files) {
    const json = JSON.parse(fs.readFileSync(path.join(__dirname, rel), 'utf8'));
    const prefixes = new Set();
    for (const [name, snippet] of Object.entries(json)) {
      check(typeof snippet.prefix === 'string' && snippet.prefix.length > 0,
        `${rel}: snippet '${name}' must declare a prefix`);
      check(Array.isArray(snippet.body) && snippet.body.length > 0,
        `${rel}: snippet '${name}' must declare a body`);
      check(!prefixes.has(snippet.prefix), `${rel}: duplicate snippet prefix '${snippet.prefix}'`);
      prefixes.add(snippet.prefix);
    }
    for (const p of required) {
      check(prefixes.has(p), `${rel}: missing snippet prefix '${p}'`);
    }
  }
}

/* -------------------------------------------------------------------- tree */

async function testTree() {
  const { StructureProvider } = require('../angels95/src/tree.js');
  const provider = new StructureProvider();

  const text = read('GameData/Global/Gun/Pistol_01/Pistol_01.ozls');
  const document = fakeDocument(text, 'ozls', 'Pistol_01.ozls');
  stub.window.activeTextEditor = { document };

  const roots = await provider.getChildren();
  check(roots.length >= 1, 'tree should expose the active document root');
  check(roots.some((r) => String(r.label).indexOf('pistol_01') >= 0), 'tree root should name the entity');

  for (const root of roots) {
    provider.getTreeItem(root);
    for (const child of root.children || []) {
      provider.getTreeItem(child);
      for (const grandchild of child.children || []) provider.getTreeItem(grandchild);
    }
  }

  const pawns = await provider.ensurePawnIndex();
  check(Array.isArray(pawns), 'pawn index should resolve');
  stub.window.activeTextEditor = undefined;

  // Active .ozmat document + Materials workspace index.
  const matText = read('GameData/Materials/RustyMetal.ozmat');
  stub.window.activeTextEditor = {
    document: fakeDocument(matText, 'ozmat', 'GameData/Materials/RustyMetal.ozmat')
  };
  const matRoots = await provider.getChildren();
  check(matRoots.some((r) => String(r.label).includes('RustyMetal')),
    'tree root should name the active .ozmat material');

  const origFind = stub.workspace.findFiles;
  const origRead = stub.workspace.fs.readFile;
  stub.workspace.findFiles = async (pattern) => {
    if (String(pattern).includes('ozmat')) {
      return [stub.Uri.file('GameData/Materials/RustyMetal.ozmat')];
    }
    return [];
  };
  stub.workspace.fs.readFile = async () => Buffer.from(matText);
  provider.invalidateWorkspaceIndex();
  const materialRoots = await provider.getChildren();
  check(materialRoots.some((r) => r.label === 'Materials'),
    'tree should expose the workspace Materials index');
  stub.workspace.findFiles = origFind;
  stub.workspace.fs.readFile = origRead;
  provider.invalidateWorkspaceIndex();
  stub.window.activeTextEditor = undefined;
}

/* ------------------------------------------------------------------- ozone */

function testOzone() {
  const ozone = require('../angels95/src/ozone.js');
  const { parseDocument } = require('../angels95/src/ozone-parser.js');

  const text = read('GameData/Worlds/TestMap/World.ozone');
  const doc = fakeDocument(text, 'ozone', 'TestMap/World.ozone');

  const parsed = parseDocument(text);
  const boxes = parsed.filter((l) => l.kind === 'box').length;
  check(boxes === 230, `TestMap should parse 230 box brushes, got ${boxes}`);
  check(parsed.filter((l) => l.kind === 'unknown').length === 0, 'TestMap must have no unknown primitives');

  const symbols = ozone._test.buildSymbols(doc);
  check(symbols.length >= 3, 'TestMap outline should have World + geometry + entity groups');
  checkRanges(symbols, 'ozone');
  const names = flatten(symbols).map((s) => s.name);
  check(names.some((n) => /^(?:add |sub |intersect |deresc )?box \(/.test(n)), 'flat outline should contain individual box brushes');
  check(names.filter((n) => /^(?:add |sub |intersect |deresc )?box \(/.test(n)).length === 230, 'flat outline should contain all 230 boxes');
  check(names.some((n) => n.includes('Level Info')), 'outline should contain Level Info');
  check(names.some((n) => n.includes('Player Start')), 'outline should contain Player Start');

  // The opt-in grouped mode still works.
  stub.outlineGrouped = true;
  const groupedSymbols = ozone._test.buildSymbols(doc);
  checkRanges(groupedSymbols, 'ozone grouped');
  const groupedNames = flatten(groupedSymbols).map((s) => s.name);
  check(groupedNames.some((n) => n.startsWith('Brushes: box')), 'grouped outline should group box brushes');
  check(groupedNames.some((n) => n === 'Level Info'), 'grouped outline should contain Level Info');
  const boxGroup = groupedSymbols.find((s) => s.name.startsWith('Brushes: box'));
  check(boxGroup && Array.isArray(boxGroup.children) && boxGroup.children.length === 230,
    'grouped OZONE outline category must expose expandable children');
  check(boxGroup && boxGroup.children.every((c) => c instanceof DocumentSymbol),
    'OZONE outline group children should be DocumentSymbols');
  stub.outlineGrouped = false;

  const diags = ozone._test.validate(doc);
  check(diags.length === 0, `TestMap should produce no ozone diagnostics, got ${diags.length}`);

  // flags= hover decodes the bitmask
  const flagLine = parsed.find((l) => l.kwargs && l.kwargs.flags);
  const flagSpan = flagLine.tokens.find((t) => t.text === 'flags=16');
  const hover = ozone._test.hoverFor(flagLine, flagSpan);
  check(!!hover, 'flags= hover should return content');
  check(hover && hover.value.indexOf('SURF_COLLISION_PROXY') >= 0, 'flags=16 hover should name SURF_COLLISION_PROXY');

  // Deliberate authoring traps
  const bad = [
    '// not a real comment',
    'portal TargetWorld 0 0 0',
    'add box 0 0 0 1 1 1 0 flags=0x8',
    'add box 0 0 0 1 1 1 0 surfAlpha=0.5',
    'add box 0 0 0 1 1 1 0 flags=16',
    'pickup rifle_01 0 0 1 respawn=30',
    'light point 0 0 3 255 255 255 1',
    'trigger MyVol 0 0 0 2 2 2 once'
  ].join('\n');
  const badDoc = fakeDocument(bad, 'ozone', 'bad.ozone');
  const badDiags = ozone._test.validate(badDoc);
  const messages = badDiags.map((d) => d.message).join('\n');
  check(/Not a comment/.test(messages), 'a // line should be reported as not-a-comment');
  check(/6 box numbers/.test(messages), 'a short portal should be reported');
  check(/not a decimal integer/.test(messages), 'flags=0x8 should be reported');
  check(/respawn=` is not parsed|respawn= is not parsed/.test(messages), 'respawn= should be reported');
  check(/radius 0/.test(messages), 'a point light without a radius should be reported');

  // Deprecated surface kwargs are scoped + hovered, not turned into Problems entries.
  const deprecated = parseDocument('add box 0 0 0 1 1 1 0 surfAlpha=0.5')[0];
  const deprecatedSpan = deprecated.tokens.find((t) => t.text === 'surfAlpha=0.5');
  const deprecatedHover = ozone._test.hoverFor(deprecated, deprecatedSpan);
  check(deprecatedHover && /not parsed by the engine/.test(deprecatedHover.value),
    'surfAlpha= hover should say it is not parsed');

  console.log(`ozone: ${checks - failures}/${checks} checks passed so far`);
}

/* -------------------------------------------------------------------- ozls */

function testOzls() {
  const ozls = require('../angels95/src/extension.js');
  const assist = require('../angels95/src/assist.js');

  const text = read('GameData/Global/Gun/Pistol_01/Pistol_01.ozls');
  const doc = fakeDocument(text, 'ozls', 'Pistol_01.ozls');
  const model = ozls._test.getModel(doc);

  check(model.entity && model.entity.name === 'pistol_01', 'entity name should parse');
  check(model.entity && model.entity.type === 'weapon', 'entity type should parse');
  check(model.entity && model.entity.validType, 'weapon should be a known type');
  // RPG defs under GameData/Global/Npc are real LightningScript entity types.
  const npcText = read('GameData/Global/Npc/Characters/npc_quartermaster.ozls');
  const npcModel = ozls._test.getModel(fakeDocument(npcText, 'ozls', 'npc_quartermaster.ozls'));
  check(npcModel.entity && npcModel.entity.type === 'character' && npcModel.entity.validType,
    'character should be a known LightningScript entity type');
  check(npcModel.problems.length === 0,
    `npc_quartermaster.ozls should be clean, got ${npcModel.problems.length}`);
  const rpgTypes = ['dialogue', 'quest', 'catalog', 'loot', 'gather', 'route', 'hub'];
  for (const t of rpgTypes) {
    const rpgModel = ozls._test.getModel(fakeDocument(
      `entity "rpg_test" : ${t} {\n    stats {\n        value = 1\n    }\n}\n`, 'ozls', t + '.ozls'));
    check(rpgModel.entity && rpgModel.entity.validType && rpgModel.problems.length === 0,
      `${t} should be a known LightningScript entity type`);
  }
  const npcDir = path.join(ROOT, 'GameData/Global/Npc');
  const npcFiles = fs.readdirSync(npcDir, { recursive: true }).filter((f) => f.endsWith('.ozls'));
  let npcProblems = 0;
  for (const f of npcFiles) {
    const m = ozls._test.getModel(fakeDocument(read('GameData/Global/Npc/' + f), 'ozls', String(f)));
    if (!m.entity || !m.entity.validType || m.problems.length) {
      npcProblems++;
      console.error(`  RPG def ${f} reported: ${m.problems.map((p) => p.message).join('; ')}`);
    }
  }
  check(npcFiles.length >= 50 && npcProblems === 0,
    `all ${npcFiles.length} RPG defs should parse cleanly, saw ${npcProblems} with problems`);
  check(model.stats && model.stats.entries.length > 10, 'weapon stats should parse');
  check(model.actions && model.actions.hooks.length === 2, 'weapon should expose 2 action hooks');
  check(model.problems.length === 0, `Pistol_01.ozls should be clean, got ${model.problems.length}`);

  const symbols = ozls._test.buildSymbolsFor(doc);
  checkRanges(symbols, 'ozls');
  const flat = flatten(symbols);
  check(flat.some((s) => s.name === 'stats'), 'outline should contain a stats node');
  check(flat.some((s) => s.name === 'on_fire'), 'outline should contain on_fire');
  check(flat.some((s) => s.name === 'damage'), 'outline should contain the damage stat');

  // Hover + CodeLens
  const lines = text.split(/\r?\n/);
  const damageLine = model.stats.entries.find((e) => e.key === 'damage').line;
  const damageHover = assist.provideHover(doc, new Position(damageLine, lines[damageLine].indexOf('damage') + 2));
  check(damageHover && /Damage per hit/.test(damageHover.contents.value),
    'hovering a stat key should explain it');
  check(damageHover && /Open Angels95 documentation/.test(damageHover.contents.value),
    'hovering a component should offer a documentation link');

  const hookLine = model.actions.hooks[0].line;
  const hookHover = assist.provideHover(doc, new Position(hookLine, lines[hookLine].indexOf('on_fire') + 2));
  check(hookHover && /ranged shot/.test(hookHover.contents.value),
    'hovering on_fire should explain the hook');

  const lenses = assist.provideCodeLenses(doc);
  check(lenses.some((l) => /^\d+ stats$/.test(l.command.title)), 'code lens should show the stat count');
  check(lenses.some((l) => /^\d+ actions$/.test(l.command.title)), 'code lens should show the action count');
  check(lenses.some((l) => /^\d+ lines?$/.test(l.command.title)), 'code lens should show per-hook line counts');

  // The vec3 trap: `vec3 colour = (1,2,3)` aborts the block.
  const trap = [
    'entity "Trap" : weapon {',
    '    stats {',
    '        vec3 color = (1, 2, 3)',
    '        damage = 5',
    '    }',
    '    actions {',
    '        on_world.load {',
    '            say "never fires"',
    '        }',
    '    }',
    '}'
  ].join('\n');
  const trapModel = ozls._test.getModel(fakeDocument(trap, 'ozls', 'trap.ozls'));
  const trapMessages = trapModel.problems.map((p) => p.message).join('\n');
  check(/vec3.*not valid/i.test(trapMessages), 'a vec3 prefix should be reported');
  check(/can NEVER fire/.test(trapMessages), 'an action name with a dot should be reported');

  // Unknown top-level key (the historical model_height bug).
  const unknown = 'entity "X" : upgrade {\n    model_height = 3.0\n}\n';
  const unknownModel = ozls._test.getModel(fakeDocument(unknown, 'ozls', 'unknown.ozls'));
  check(unknownModel.problems.some((p) => /Unknown top-level key 'model_height'/.test(p.message)),
    'model_height outside stats should be reported');

  // Unquoted stat values with a space truncate; quoted values keep spaces.
  const spaced = 'entity "X" : weapon {\n    stats {\n        fire_sound = my gun.wav\n    }\n}\n';
  const spacedModel = ozls._test.getModel(fakeDocument(spaced, 'ozls', 'spaced.ozls'));
  check(spacedModel.problems.some((p) => /containing a space/.test(p.message)),
    'an unquoted spaced stat value should be reported');
  const quotedSpaced = 'entity "X" : weapon {\n    stats {\n        fire_sound = "my gun.wav"\n    }\n}\n';
  const quotedSpacedModel = ozls._test.getModel(fakeDocument(quotedSpaced, 'ozls', 'quoted.ozls'));
  check(quotedSpacedModel.problems.length === 0,
    'a quoted stat value with spaces should be accepted');

  // New .ozls definitions: stat docs, stat prefixes, on_emit hook.
  const data = require('../angels95/src/data.js');
  check(/view-model/.test(data.STAT_DOCS.viewmodel_fov || '') &&
        /depth/.test(data.STAT_DOCS.viewmodel_depth || '') &&
        !!data.STAT_DOCS.slot_rects && !!data.STAT_DOCS.defense &&
        !!data.STAT_DOCS.max_health_bonus && !!data.STAT_DOCS.requires,
    'new .ozls stat docs must be present');
  check(data.KNOWN_HOOKS.has('on_emit') && !!data.HOOK_DOCS.on_emit,
    'on_emit must be a known hook with docs');

  const prefixDoc = fakeDocument(
    'entity "X" : weapon {\n    stats {\n        viewmodel_custom = 1\n    }\n}\n',
    'ozls', 'prefix.ozls');
  const prefixModel = ozls._test.getModel(prefixDoc);
  const prefixLines = prefixDoc.getText().split(/\r?\n/);
  const pLine = prefixModel.stats.entries.find((e) => e.key === 'viewmodel_custom').line;
  const prefixHover = assist.provideHover(prefixDoc,
    new Position(pLine, prefixLines[pLine].indexOf('viewmodel_custom') + 2));
  check(prefixHover && /viewmodel_/.test(prefixHover.contents.value),
    'unknown stat keys should resolve a documented prefix family');

  const eventText = read('GameData/Game/Angels95/Events/Event_ShowMessage.ozls');
  const eventDoc = fakeDocument(eventText, 'ozls', 'Event_ShowMessage.ozls');
  const eventModel = ozls._test.getModel(eventDoc);
  check(eventModel.problems.length === 0,
    `Event_ShowMessage.ozls should be clean, got ${eventModel.problems.length}`);
  const eventLines = eventText.split(/\r?\n/);
  const emitLine = model.actions ? eventLines.findIndex((l) => l.includes('on_emit')) : -1;
  const emitHover = emitLine >= 0
    ? assist.provideHover(eventDoc, new Position(emitLine, eventLines[emitLine].indexOf('on_emit') + 2))
    : null;
  check(emitHover && /event/i.test(emitHover.contents.value), 'on_emit hover should explain the hook');

  // New data-driven definitions in GameData/Global/Defs.
  const defsDir = path.join(ROOT, 'GameData/Global/Defs');
  const defFiles = fs.readdirSync(defsDir, { recursive: true }).filter((f) => f.endsWith('.ozls'));
  check(defFiles.length >= 50, `expected the Defs folder to hold the gear/HUD defs, saw ${defFiles.length}`);
  let defProblems = 0;
  for (const f of defFiles) {
    const m = ozls._test.getModel(fakeDocument(read('GameData/Global/Defs/' + f), 'ozls', f));
    if (m.problems.length) {
      defProblems += m.problems.length;
      console.error(`Defs/${f}: ${m.problems.map((p) => p.message).join('; ')}`);
    }
  }
  check(defProblems === 0, `GameData/Global/Defs should parse clean, got ${defProblems} problem(s)`);

  const gearPieceText = read('GameData/Global/Defs/Gear/GearPiece.ozls');
  const gearPieceDoc = fakeDocument(gearPieceText, 'ozls', 'GearPiece.ozls');
  const gearPieceModel = ozls._test.getModel(gearPieceDoc);
  check(gearPieceModel.entity && gearPieceModel.entity.type === 'armor' &&
        gearPieceModel.entity.validType, 'GearPiece should keep the armor type');
  check(gearPieceModel.entity && gearPieceModel.entity.parent === 'InventoryItem',
    'extends "InventoryItem" should parse as parent');
  check(gearPieceModel.properties.some((p) => p.key === 'abstract' && p.value === 'true'),
    'abstract = true top-level key should parse');
  check(gearPieceDoc.getText().includes('extends "InventoryItem"'), 'fixture check');

  const hudText = read('GameData/Global/Defs/HUD/Hud_Theme.ozls');
  const hudDoc = fakeDocument(hudText, 'ozls', 'Hud_Theme.ozls');
  const hudModel = ozls._test.getModel(hudDoc);
  check(hudModel.entity && hudModel.entity.type === 'hudelement' && hudModel.entity.validType,
    'hudelement should be a known entity type');
  check(hudModel.entity && hudModel.entity.parent === 'HudElement', 'Hud_Theme should extend HudElement');
  check(hudModel.stats && hudModel.stats.entries.some((e) => e.key === 'panel_bg' && e.valueKind === 'vec3'),
    'HUD theme vec3 colours should parse as vec3 stats');

  const slotText = read('GameData/Global/Defs/EquipSlots/Slot_Armor.ozls');
  const slotModel = ozls._test.getModel(fakeDocument(slotText, 'ozls', 'Slot_Armor.ozls'));
  check(slotModel.entity && slotModel.entity.type === 'equipslot' &&
        slotModel.entity.parent === 'EquipSlot', 'equipslot/extends should parse');
  check(slotModel.properties.some((p) => p.key === 'title' && p.value === '"Body"'),
    'top-level title should parse');

  const itemText = read('GameData/Global/Defs/Items/Item_ArmorBundle.ozls');
  const itemModel = ozls._test.getModel(fakeDocument(itemText, 'ozls', 'Item_ArmorBundle.ozls'));
  check(itemModel.entity && itemModel.entity.type === 'item' && itemModel.entity.validType &&
        itemModel.entity.parent === 'InventoryItem', 'item/extends should parse');
  check(itemModel.properties.some((p) => p.key === 'description' && /Restores 1 armor point/.test(p.value)),
    'top-level description should keep spaces when quoted');

  const gearHoverText = read('GameData/Global/Defs/Gear/GearPiece.ozls');
  const gearHoverDoc = fakeDocument(gearHoverText, 'ozls', 'GearPiece.ozls');
  const gearHoverLines = gearHoverText.split(/\r?\n/);
  const extendsLine = gearHoverLines.findIndex((l) => l.includes('extends'));
  const extendsHover = assist.provideHover(gearHoverDoc,
    new Position(extendsLine, gearHoverLines[extendsLine].indexOf('extends') + 2));
  check(extendsHover && /inheritance clause/i.test(extendsHover.contents.value),
    'hovering extends should explain inheritance');
  const absLine = gearHoverLines.findIndex((l) => /^\s*abstract\s*=/.test(l));
  const absHover = assist.provideHover(gearHoverDoc, new Position(absLine, 5));
  check(absHover && /base-only/i.test(absHover.contents.value),
    'hovering abstract should explain abstract defs');

  const gearStatsText = read('GameData/Global/Gear/Body/Enforcer_Cuirass.ozls');
  const gearStatsDoc = fakeDocument(gearStatsText, 'ozls', 'Enforcer_Cuirass.ozls');
  const gearStatsLines = gearStatsText.split(/\r?\n/);
  const bonusLine = gearStatsLines.findIndex((l) => /^\s*bonus_armor\s*=/.test(l));
  const bonusHover = assist.provideHover(gearStatsDoc, new Position(bonusLine, 10));
  check(bonusHover && /flat armor/i.test(bonusHover.contents.value),
    'hovering a gear bonus stat should explain it');

  const badExtends = 'entity "Bad" : armor extends Base {\n}\n';
  const badExtendsModel = ozls._test.getModel(fakeDocument(badExtends, 'ozls', 'Bad.ozls'));
  check(badExtendsModel.problems.some((p) => /extends.*quoted/i.test(p.message)),
    'an unquoted extends parent should be reported');

  // Pawn defs
  const pawn = read('GameData/Pawn/PawnDefs/Walker.cfg');
  const pawnDoc = fakeDocument(pawn, 'ozpawn', 'Walker.cfg');
  const pawnModel = ozls._test.getModel(pawnDoc);
  check(pawnModel.root.entries.length > 15, 'Walker.cfg should expose its keys');
  check(pawnModel.problems.length === 0, 'Walker.cfg should be clean');

  const pawnLines = pawn.split(/\r?\n/);
  const speedLine = pawnLines.findIndex((l) => /^speed\s*=/.test(l));
  const pawnHover = assist.provideHover(pawnDoc, new Position(speedLine, 1));
  check(pawnHover && /speed=/.test(pawnHover.contents.value),
    'hovering a pawn-def key should explain it');

  const badPawn = 'name=Broken\nspeed=fast\nmaxHealth=10.5\n';
  const badPawnModel = ozls._test.getModel(fakeDocument(badPawn, 'ozpawn', 'Broken.cfg'));
  const badPawnMessages = badPawnModel.problems.map((p) => p.message).join('\n');
  check(/speed = fast.*not a number/.test(badPawnMessages), 'a non-numeric speed should be reported (client crash)');
  check(/must be an integer/.test(badPawnMessages), 'a fractional maxHealth should be reported');

  console.log(`all: ${checks - failures}/${checks} checks passed`);
}

/* ------------------------------------------------------------------- ozmat */

function testOzmat() {
  const ozmat = require('../angels95/src/extension.js');
  const assist = require('../angels95/src/assist.js');
  const parser = require('../angels95/src/parser.js');

  const text = read('GameData/Materials/RustyMetal.ozmat');
  const doc = fakeDocument(text, 'ozmat', 'GameData/Materials/RustyMetal.ozmat');
  const model = ozmat._test.getModel(doc);

  check(model.kind === 'ozmat', 'ozmat model kind should be ozmat');
  check(model.version === 1, 'ozmat header version should parse');
  check(model.material && model.material.name === 'RustyMetal', 'material name should parse');
  check(model.nodes.length === 4, `RustyMetal should have 4 nodes, got ${model.nodes.length}`);
  check(model.outputs.length === 2, `RustyMetal should have 2 set gates, got ${model.outputs.length}`);
  check(model.bake.width === 256 && model.bake.height === 256, 'bake size should parse');
  check(model.hash === '1df05febbf353f6f', 'bake hash should parse');
  check(model.problems.length === 0, `RustyMetal.ozmat should be clean, got ${model.problems.length}`);

  const symbols = ozmat._test.buildSymbolsFor(doc);
  checkRanges(symbols, 'ozmat');
  const flat = flatten(symbols);
  check(flat.some((s) => s.name.includes('RustyMetal')), 'material outline should name the material');
  check(flat.some((s) => s.name === 'base' && /texture/.test(s.detail)), 'outline should contain texture nodes');
  check(flat.some((s) => s.name === 'mix' && /multiply/.test(s.detail)), 'outline should contain multiply nodes');
  check(flat.some((s) => s.name === 'diffuse'), 'outline should contain output gates');

  const lines = text.split(/\r?\n/);
  const matLine = model.material.line;
  const matHover = assist.provideHover(doc,
    new Position(matLine, lines[matLine].indexOf('material') + 2));
  check(matHover && /graph name/.test(matHover.contents.value), 'hovering material should explain the name binding');

  const mixLine = model.nodes.find((n) => n.id === 'mix').line;
  const mixHover = assist.provideHover(doc,
    new Position(mixLine, lines[mixLine].indexOf('multiply') + 2));
  check(mixHover && /per-channel product/.test(mixHover.contents.value),
    'hovering multiply should explain the node type');

  const diffuseLine = model.outputLines.find((o) => o.gate === 'diffuse').line;
  const diffuseHover = assist.provideHover(doc,
    new Position(diffuseLine, lines[diffuseLine].indexOf('diffuse') + 2));
  check(diffuseHover && /base colour/.test(diffuseHover.contents.value),
    'hovering a gate should explain the output');

  const lenses = assist.provideCodeLenses(doc);
  check(lenses.some((l) => /^\d+ nodes$/.test(l.command.title)), 'ozmat code lens should show the node count');
  check(lenses.some((l) => /^\d+ outputs$/.test(l.command.title)), 'ozmat code lens should show the output count');
  check(lenses.some((l) => /^\d+x\d+ bake$/.test(l.command.title)), 'ozmat code lens should show the bake size');

  // Channel selector parsing + unset gates.
  const chModel = parser.parseOzmat([
    'ozmat 1',
    'material "Channels"',
    'node t texture "a.png"',
    'node c constant 1 0.5 0.25 1',
    'node m multiply t c',
    'output diffuse m.r',
    'output alpha -',
    'output emissive t.l',
    'bake 64 64',
    'hash abc',
    'baked "a.png" - "-"'
  ].join('\n'));
  check(chModel.problems.length === 0, `channel graph should parse clean, got ${chModel.problems.length}`);
  const diffOut = chModel.outputs.find((o) => o.gate === 'diffuse');
  check(diffOut && diffOut.source === 'm' && diffOut.channel === 'r', 'output source channel suffix should parse');
  check(chModel.outputLines.some((o) => o.gate === 'alpha' && o.unset), 'output - should mark a gate unset');

  // Deliberately broken file exercises the engine parse errors.
  const broken = [
    'ozmat 1',
    'material "Broken"',
    'node a texture',
    'node b multiply a c',
    'node c normal b',
    'node a constant 1 2 3 4',
    'output bogus a',
    'output diffuse zz',
    'output alpha a.x',
    'bake x 0',
    'frobnicate'
  ].join('\n');
  const brokenModel = parser.parseOzmat(broken);
  const messages = brokenModel.problems.map((p) => p.message).join('\n');
  check(/texture node needs a path/.test(messages), 'a texture node without a path should be reported');
  check(/duplicate node id 'a'/.test(messages), 'a duplicate node id should be reported');
  check(/cycle through node/.test(messages), 'a node cycle should be reported');
  check(/unknown gate 'bogus'/.test(messages), 'an unknown gate should be reported');
  check(/gate 'diffuse' references unknown node 'zz'/.test(messages),
    'an output referencing a missing node should be reported');
  check(/bad bake size/.test(messages), 'a non-numeric bake size should be reported');
  check(/unknown directive 'frobnicate'/.test(messages), 'an unknown directive should be reported');

  const commentTrap = parser.parseOzmat([
    'ozmat 1',
    'material "M"',
    'node t texture "a // b"',
    'output diffuse t',
    'hash abc',
    'baked a b c'
  ].join('\n'));
  check(commentTrap.problems.some((p) => /quoted token contains " \/\/"/.test(p.message)),
    'a trailing // inside a quoted path should be reported (stripped before tokenizing)');

  console.log(`ozmat: ${checks - failures}/${checks} checks passed so far`);
}

function testNavigationDocs() {
  const Nav = require('../angels95/src/navigation.js');
  const MD = require('../angels95/src/markdown.js');
  const Docs = require('../angels95/src/docs.js');
  const parser = require('../angels95/src/parser.js');
  const extPath = path.join(ROOT, 'tools/vscode/angels95');

  const text = [
    'entity "Gear_Child" : armor extends "GearPiece" {',
    '    title = "Child"',
    '    abstract = true',
    '    stats {',
    '        drop_def = EnergyCrystal',
    '        starting_weapon = pistol_01',
    '        world = Sektor_01_SilentPines',
    '        bonus_armor = 25',
    '    }',
    '    actions {',
    '        on_collect {',
    '            spawn_pawn "Walker" 0 0 0',
    '            change_world "Dust_Ravine"',
    '            goto done',
    '            done:',
    '            say "ok"',
    '        }',
    '    }',
    '}'
  ].join('\n');
  const lines = text.split(/\r?\n/);
  const model = parser.parseOzls(text);
  const at = (line, needle, plus) => {
    const col = lines[line].indexOf(needle) + (plus === undefined ? 1 : plus);
    return Nav.classifyWord(model, line, lines[line], col);
  };

  const headerEntity = at(0, 'entity');
  check(headerEntity && headerEntity.id === 'keyword:entity', 'entity keyword should classify to keyword:entity');
  const headerType = at(0, 'armor');
  check(headerType && headerType.id === 'type:armor', 'entity type should classify to type:armor');
  const headerParent = at(0, 'GearPiece');
  check(headerParent && headerParent.id === 'def:GearPiece' && headerParent.ref &&
        headerParent.ref.kind === 'def' && headerParent.ref.name === 'GearPiece',
    'extends parent should classify as a def reference');
  const titleKey = at(1, 'title');
  check(titleKey && titleKey.id === 'top:title', 'top-level title should classify to top:title');
  const absKey = at(2, 'abstract');
  check(absKey && absKey.id === 'top:abstract', 'abstract should classify to top:abstract');
  const dropKey = at(4, 'drop_def');
  check(dropKey && dropKey.id === 'stat:drop_def', 'stat key should classify to stat:drop_def');
  const dropVal = at(4, 'EnergyCrystal');
  check(dropVal && dropVal.id === 'def:EnergyCrystal' && dropVal.ref && dropVal.ref.kind === 'def',
    'drop_def value should be a def reference');
  const worldVal = at(6, 'Sektor_01_SilentPines');
  check(worldVal && worldVal.id === 'world:Sektor_01_SilentPines' && worldVal.ref &&
        worldVal.ref.kind === 'world', 'world stat value should be a world reference');
  const bonusKey = at(7, 'bonus_armor');
  check(bonusKey && bonusKey.id === 'stat:bonus_armor', 'gear stat key should classify to stat:bonus_armor');
  const hookName = at(10, 'on_collect');
  check(hookName && hookName.id === 'hook:on_collect', 'action block name should classify to hook:on_collect');
  const opcode = at(11, 'spawn_pawn');
  check(opcode && opcode.id === 'opcode:spawn_pawn', 'opcode should classify to opcode:spawn_pawn');
  const spawnDef = at(11, 'Walker');
  check(spawnDef && spawnDef.id === 'def:Walker' && spawnDef.ref && spawnDef.ref.kind === 'def',
    'spawn_pawn argument should be a def reference');
  const worldAction = at(12, 'Dust_Ravine');
  check(worldAction && worldAction.id === 'world:Dust_Ravine' && worldAction.ref &&
        worldAction.ref.kind === 'world', 'change_world argument should be a world reference');
  const jumpLabel = at(13, 'done');
  check(jumpLabel && jumpLabel.ref && jumpLabel.ref.kind === 'label' && jumpLabel.ref.name === 'done',
    'goto argument should be a label reference');
  const sayOp = at(15, 'say');
  check(sayOp && sayOp.id === 'opcode:say', 'say should classify to opcode:say');

  const defMd = require('../angels95/src/extension.js')._test.defMarkdown(model, 'Gear_Child.ozls');
  check(/Gear_Child/.test(defMd) && /extends/.test(defMd) && /GearPiece/.test(defMd) &&
        /Stat/.test(Docs.componentMarkdown('stat:bonus_armor', { extensionPath: extPath })),
    'def markdown should include name/type/parent/stats');

  const html = MD.renderMarkdown('# Title\n\n- one\n- two\n\n| A | B |\n|---|---|\n| x | y |\n\n```\ncode <x>\n```\n\n**bold** and `inline`');
  check(/<h1>Title<\/h1>/.test(html) && /<ul><li>one<\/li><li>two<\/li><\/ul>/.test(html) &&
        /<table><thead><tr><th>A<\/th><th>B<\/th><\/tr><\/thead>/.test(html) &&
        /<pre><code>code &lt;x&gt;<\/code><\/pre>/.test(html) &&
        /<strong>bold<\/strong>/.test(html) && /<code>inline<\/code>/.test(html),
    'markdown renderer should handle headings, lists, tables, code and inline styles');

  const catalog = Docs.buildCatalog([{ name: 'Gear_Child', type: 'armor', rel: 'GameData/Test/Gear_Child.ozls' }]);
  for (const id of ['overview', 'wiki:lightning', 'wiki:hierarchy', 'type:armor', 'stat:bonus_armor',
    'hook:on_fire', 'opcode:spawn_pawn', 'top:title', 'keyword:extends', 'def:Gear_Child']) {
    check(catalog.some((c) => c.id === id), `docs catalog should contain ${id}`);
  }
  const typeDoc = Docs.componentMarkdown('type:armor', { extensionPath: extPath });
  check(/Equippable armor/.test(typeDoc) && /Generic reference/.test(typeDoc),
    'type docs should include the specific doc and the generic Wiki excerpt');
  const statDoc = Docs.componentMarkdown('stat:bonus_armor', { extensionPath: extPath });
  check(/flat armor/i.test(statDoc), 'stat docs should include the schema description');
  const opDoc = Docs.componentMarkdown('opcode:spawn_pawn', { extensionPath: extPath });
  check(/spawn_pawn/.test(opDoc) && /Generic reference/.test(opDoc),
    'opcode docs should include description and generic Wiki reference');
  const overview = Docs.componentMarkdown('overview', { extensionPath: extPath });
  check(/LightningScript Reference/.test(overview),
    'overview docs should include the copied Wiki LightningScript reference');
  const page = Docs.renderPage({
    activeId: 'stat:bonus_armor',
    catalog,
    markdown: statDoc,
    title: 'bonus_armor'
  });
  check(/<input id="search"/.test(page) && /data-id="type:armor"/.test(page) &&
        /Angels95 Docs/.test(page) && /<h1>/.test(page) && /Content-Security-Policy/.test(page),
    'documentation HTML should render sidebar, search and content');

  console.log(`navigation/docs: ${checks - failures}/${checks} checks passed so far`);
}

async function testBuildHelpers() {
  const B = require('../angels95/src/build.js');
  const pkg = JSON.parse(read('tools/vscode/angels95/package.json'));

  check(B.findBuildRoot([{ uri: { fsPath: ROOT } }]) === ROOT,
    'findBuildRoot should locate the workspace build.cmd');
  check(B.findBuildRoot([{ uri: { fsPath: path.join(ROOT, 'tools') } }]) === null,
    'findBuildRoot should ignore folders without build.cmd');

  const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'angels95-build-'));
  try {
    fs.writeFileSync(path.join(temp, 'build.cmd'), '@echo off\r\nexit /b 0\r\n');
    check(B.findBuildRoot([{ fsPath: path.join(temp, 'missing') }, temp]) === temp,
      'findBuildRoot should accept a matching folder later in the list');
  } finally {
    fs.rmSync(temp, { recursive: true, force: true });
  }

  check(JSON.stringify(B.splitArgs('fast debug "skip data" \'x y\'')) ===
        JSON.stringify(['fast', 'debug', 'skip data', 'x y']),
    'splitArgs should preserve quoted arguments');
  check(B.windowsBuildCommand('C:/Program Files/Angels 95/build.cmd', ['fast']) ===
        '"C:/Program Files/Angels 95/build.cmd" fast',
    'windowsBuildCommand should quote script and argument paths');
  check(B.gameExecutablePath('G:/repo', 'win32') === path.join('G:/repo', 'System', 'Angels95.exe'),
    'Windows game executable should be System/Angels95.exe');
  check(B.gameExecutablePath('G:/repo', 'linux') === path.join('G:/repo', 'System', 'Angels95'),
    'Linux game executable should be System/Angels95');

  const cmds = (pkg.contributes.commands || []).map((c) => c.command);
  check(pkg.name === 'angels95', 'unified extension should be named angels95');
  check((pkg.contributes.languages || []).some((l) => l.id === 'ozone') &&
        (pkg.contributes.languages || []).some((l) => l.id === 'ozls') &&
        (pkg.contributes.languages || []).some((l) => l.id === 'ozpawn') &&
        (pkg.contributes.languages || []).some((l) => l.id === 'ozmat'),
    'unified extension should contribute ozone, ozls, ozpawn and ozmat languages');
  check((pkg.contributes.grammars || []).length === 4 &&
        (pkg.contributes.snippets || []).length === 4,
    'unified extension should contribute all four grammars and snippet sets');
  check(!!pkg.contributes.configuration.properties['angels95Ozone.outline.grouped'],
    'OZONE grouped-outline setting should be contributed');
  check(fs.existsSync(path.join(ROOT, 'tools/vscode/angels95/README.md')) &&
        fs.existsSync(path.join(ROOT, 'tools/vscode/angels95/media/screenshots/ozone-outline.png')),
    'extension README and screenshot assets should be packaged');
  check(cmds.includes('angels95.build') && cmds.includes('angels95.startGame') &&
        cmds.includes('angels95.runGame'),
    'package.json should contribute the build, startGame and runGame commands');
  check(cmds.includes('angels95.jumpToDefinition') &&
        cmds.includes('angels95.jumpToDocumentation') &&
        cmds.includes('angels95.openDoc'),
    'package.json should contribute the definition and documentation commands');
  check((pkg.contributes.menus['editor/context'] || []).some((m) => m.command === 'angels95.jumpToDefinition') &&
        (pkg.contributes.menus['editor/context'] || []).some((m) => m.command === 'angels95.jumpToDocumentation'),
    'editor context menu should expose Jump to Definition and Jump to Documentation for .ozls');
  check((pkg.contributes.menus['editor/title'] || []).some((m) => m.command === 'angels95.jumpToDocumentation'),
    'editor title should expose the documentation button for .ozls');
  const titleMenus = (pkg.contributes.menus && pkg.contributes.menus['editor/title']) || [];
  const buildMenu = titleMenus.find((m) => m.command === 'angels95.build');
  const gameMenu = titleMenus.find((m) => m.command === 'angels95.startGame');
  check(!!buildMenu && /angels95Workspace/.test(buildMenu.when) && /!angels95Building/.test(buildMenu.when),
    'Build floating button should show for an Angels95 workspace when not building');
  check(!!gameMenu && /angels95BuildSucceeded/.test(gameMenu.when) &&
        /!angels95Building/.test(gameMenu.when),
    'Start Game floating button should show after a successful build');
  check((pkg.activationEvents || []).includes('workspaceContains:build.cmd') &&
        (pkg.activationEvents || []).includes('onView:angels95BuildRun'),
    'extension should activate when the workspace contains build.cmd or the Build & Run view opens');
  check(!!pkg.contributes.configuration.properties['angels95.build.args'] &&
        !!pkg.contributes.configuration.properties['angels95.game.args'],
    'build/game argument settings should be contributed');
  const panelContainers = (pkg.contributes.viewsContainers &&
    pkg.contributes.viewsContainers.panel) || [];
  check(panelContainers.some((c) => c.id === 'angels95Panel'),
    'a dockable Angels95 panel container should be contributed');
  check(((pkg.contributes.views && pkg.contributes.views.angels95Panel) || [])
        .some((v) => v.id === 'angels95BuildRun'),
    'panel container should expose the Build & Run view');
  check(fs.existsSync(path.join(ROOT, 'tools/vscode/angels95/media/angels95.svg')),
    'panel container icon asset should exist');

  // Activation smoke test with the stubbed vscode module.
  const ext = require('../angels95/src/extension.js');
  const subscriptions = [];
  const actTemp = fs.mkdtempSync(path.join(os.tmpdir(), 'angels95-ws-'));
  fs.writeFileSync(path.join(actTemp, 'build.cmd'), '@echo off\r\n');
  fs.mkdirSync(path.join(actTemp, 'System'), { recursive: true });
  fs.writeFileSync(path.join(actTemp, 'System',
    process.platform === 'win32' ? 'Angels95.exe' : 'Angels95'), '');
  stub.workspace.workspaceFolders = [{ uri: { fsPath: actTemp } }];
  const contextKeys = {};
  const origExec = stub.commands.executeCommand;
  stub.commands.executeCommand = async (cmd, key, value) => {
    if (cmd === 'setContext') contextKeys[key] = value;
  };
  try {
    ext.activate({ subscriptions });
    check(contextKeys.angels95Workspace === true, 'activation should detect the build.cmd workspace');
    check(contextKeys.angels95BuildSucceeded === true,
      'activation should show Start Game when System/Angels95.exe already exists');
    check(subscriptions.length > 0, 'activation should register disposables');
    const treeProvider = ext._test.getBuildRunProvider();
    const items = treeProvider.getChildren();
    check(items.length >= 4 && items.some((i) => i.label === 'Build') &&
          items.some((i) => i.label === 'Start Game'),
      'Build & Run pane should expose clickable Build and Start Game rows');
    const buildItem = items.find((i) => i.label === 'Build');
    check(buildItem && buildItem.command && buildItem.command.command === 'angels95.build',
      'Build pane row should invoke angels95.build');

    // --- Jump to Definition / Documentation against a stubbed workspace ---
    const gearPieceText = read('GameData/Global/Defs/Gear/GearPiece.ozls');
    const gearPieceUri = stub.Uri.file('GameData/Global/Defs/Gear/GearPiece.ozls');
    const origFind = stub.workspace.findFiles;
    const origRead = stub.workspace.fs.readFile;
    stub.workspace.findFiles = async (pattern) => {
      if (String(pattern).includes('*.ozls') && !String(pattern).includes('GearPiece.ozls')) {
        return [gearPieceUri];
      }
      return [];
    };
    stub.workspace.fs.readFile = async (uri) => {
      if (uri && uri.fsPath === gearPieceUri.fsPath) return Buffer.from(gearPieceText);
      return new Uint8Array();
    };
    const defText = 'entity "Gear_Enforcer" : armor extends "GearPiece" {\n    stats {\n        bonus_armor = 1\n    }\n}\n';
    const defLines = defText.split(/\r?\n/);
    const defDoc = fakeDocument(defText, 'ozls', 'Gear_Enforcer.ozls');

    const parentLoc = await ext._test.provideDefinition(defDoc,
      new Position(0, defLines[0].indexOf('GearPiece') + 2));
    const gearEntityLine = gearPieceText.split(/\r?\n/).findIndex((l) => /^\s*entity\s+/.test(l));
    check(parentLoc && parentLoc.uri && parentLoc.uri.fsPath === gearPieceUri.fsPath &&
          parentLoc.range.start.line === gearEntityLine,
      'Go to Definition on an extends parent should resolve its .ozls def');

    const extendsLoc = await ext._test.provideDefinition(defDoc,
      new Position(0, defLines[0].indexOf('extends') + 2));
    check(extendsLoc && extendsLoc.uri && extendsLoc.uri.fsPath === gearPieceUri.fsPath,
      'Go to Definition on the extends keyword should resolve the parent def');

    const typeLoc = await ext._test.provideDefinition(defDoc,
      new Position(0, defLines[0].indexOf('armor') + 2));
    check(typeLoc && typeLoc.uri && String(typeLoc.uri.toString()).includes('angels95-def') &&
          String(typeLoc.uri.toString()).includes(encodeURIComponent('type:armor')),
      'Go to Definition on an entity type should return its virtual definition page');

    const statLoc = await ext._test.provideDefinition(defDoc,
      new Position(2, defLines[2].indexOf('bonus_armor') + 2));
    check(statLoc && statLoc.uri && String(statLoc.uri.toString()).includes('angels95-def'),
      'Go to Definition on a property/stat key should return its virtual definition page');

    check(ext._test.normalizeDocArg(encodeURIComponent(JSON.stringify(['type:armor']))) === 'type:armor' &&
          ext._test.normalizeDocArg(JSON.stringify(['stat:damage'])) === 'stat:damage',
      'hover command-link arguments encoded as a JSON array should decode to the component id');

    // Docs command should open the exact key under the cursor, not overview.
    const savedCreatePanel = stub.window.createWebviewPanel;
    const panels = [];
    stub.window.createWebviewPanel = () => {
      const p = {
        title: '',
        webview: { html: '', onDidReceiveMessage: () => ({ dispose() {} }) },
        onDidDispose: () => ({ dispose() {} }),
        reveal() {},
        dispose() {}
      };
      panels.push(p);
      return p;
    };
    const statPos = new Position(2, defLines[2].indexOf('bonus_armor') + 2);
    stub.window.activeTextEditor = {
      document: defDoc,
      selection: new Selection(statPos, statPos)
    };
    await ext._test.jumpToDocumentationCommand();
    const statPanel = panels[panels.length - 1];
    check(statPanel && /doc-link active" data-id="stat:bonus_armor"/.test(statPanel.webview.html) &&
          /<code>bonus_armor<\/code>/.test(statPanel.webview.html),
      'Jump to Documentation should open the exact stat key entry');
    await ext._test.jumpToDocumentationCommand(encodeURIComponent(JSON.stringify(['type:armor'])));
    const typePanel = panels[panels.length - 1];
    check(typePanel && /doc-link active" data-id="type:armor"/.test(typePanel.webview.html) &&
          /Entity type: <code>armor<\/code>/.test(typePanel.webview.html),
      'Jump to Documentation from a hover link should open the requested type entry');

    stub.window.activeTextEditor = undefined;
    stub.window.createWebviewPanel = savedCreatePanel;
    stub.workspace.findFiles = origFind;
    stub.workspace.fs.readFile = origRead;
  } finally {
    stub.commands.executeCommand = origExec;
    stub.workspace.workspaceFolders = [];
    ext.deactivate();
    fs.rmSync(actTemp, { recursive: true, force: true });
  }

  console.log(`build helpers: ${checks - failures}/${checks} checks passed so far`);
}

(async () => {
  try {
    testGrammars();
    testSnippets();
    testNavigationDocs();
    await testBuildHelpers();
    testOzone();
    testOzls();
    testOzmat();
    await testTree();
  } catch (err) {
    failures++;
    console.error(err && err.stack ? err.stack : err);
  }

  if (failures) {
    console.error(`\n${failures} check(s) failed.`);
    process.exit(1);
  }
  console.log('\nOK');
})();
