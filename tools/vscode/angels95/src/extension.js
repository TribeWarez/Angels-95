'use strict';

const vscode = require('vscode');
const fs = require('fs');
const path = require('path');
const { getModel, invalidate } = require('./cache');
const { buildSymbols } = require('./symbols');
const { collect } = require('./diagnostics');
const { StructureProvider } = require('./tree');
const { provideHover, provideCodeLenses } = require('./assist');
const Build = require('./build');
const ozone = require('./ozone');
const Navigation = require('./navigation');
const Docs = require('./docs');
const D = require('./data');

const LANGS = ['ozls', 'ozpawn', 'ozmat'];
const VALIDATE_DELAY = 150;

let diagnostics;
let provider;
let buildOutput;
let buildStatus;
let gameStatus;
let buildRunProvider;
let buildProcess = null;
let docsPanel = null;
let docsActiveId = 'overview';
let extensionRoot = '';
const buildState = {
  building: false,
  succeeded: false,
  failed: false,
  reason: ''
};
const timers = new Map();

function isTarget(document) {
  return !!document && LANGS.indexOf(document.languageId) >= 0;
}

function validate(document) {
  if (!isTarget(document)) return;
  diagnostics.set(document.uri, collect(getModel(document)));
}

function schedule(document) {
  if (!isTarget(document)) return;
  const key = document.uri.toString();
  if (timers.has(key)) clearTimeout(timers.get(key));
  timers.set(key, setTimeout(() => {
    timers.delete(key);
    if (document.isClosed) return;
    validate(document);
    if (provider) provider.refresh();
  }, VALIDATE_DELAY));
}

function clearTimer(uri) {
  const key = uri.toString();
  if (timers.has(key)) {
    clearTimeout(timers.get(key));
    timers.delete(key);
  }
}

async function openAt(uriLike, line) {
  const uri = uriLike && uriLike.scheme ? uriLike : vscode.Uri.parse(String(uriLike));
  const document = await vscode.workspace.openTextDocument(uri);
  const editor = await vscode.window.showTextDocument(document, { preview: false });
  const pos = new vscode.Position(Math.max(0, line | 0), 0);
  editor.selection = new vscode.Selection(pos, pos);
  editor.revealRange(new vscode.Range(pos, pos), vscode.TextEditorRevealType.InCenterIfOutsideViewport);
}

/* ------------------------------------------------- definition / docs */

function lineTextAt(document, line) {
  return document.lineAt(line).text;
}

async function resolveDefinitionRef(ref, document) {
  if (!ref || !ref.name) return null;
  if (ref.kind === 'label') {
    const model = getModel(document);
    const re = new RegExp('^\\s*' + ref.name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '\\s*:(?!:)');
    if (model.actions) {
      for (const hook of model.actions.hooks) {
        for (const line of hook.body) {
          if (re.test(line.text)) {
            return new vscode.Location(document.uri,
              new vscode.Range(line.line, 0, line.line, line.text.length));
          }
        }
      }
    }
    return null;
  }
  if (ref.kind === 'def') {
    let entries = await provider.ensureWorkspaceIndex();
    let hit = entries.find((e) => e.name === ref.name);
    if (!hit) {
      // The workspace index may have been cached before a file appeared.
      provider.invalidateWorkspaceIndex();
      entries = await provider.ensureWorkspaceIndex();
      hit = entries.find((e) => e.name === ref.name);
    }
    if (!hit) {
      // Filename fallback for defs whose file matches the def name.
      const files = await vscode.workspace.findFiles(`**/${ref.name}.ozls`);
      if (files && files.length) {
        return new vscode.Location(files[0], new vscode.Range(0, 0, 0, 0));
      }
    }
    if (hit) {
      return new vscode.Location(hit.uri,
        new vscode.Range(hit.line, 0, hit.line, 0));
    }
    const pawns = await provider.ensurePawnIndex();
    const pawn = pawns.find((e) => e.name === ref.name);
    if (pawn) {
      return new vscode.Location(pawn.uri,
        new vscode.Range(pawn.line, 0, pawn.line, 0));
    }
    return null;
  }
  if (ref.kind === 'world') {
    let files = await vscode.workspace.findFiles(`GameData/Worlds/${ref.name}/World.ozone`);
    if (!files.length) files = await vscode.workspace.findFiles(`**/GameData/Worlds/${ref.name}/World.ozone`);
    if (!files.length) files = await vscode.workspace.findFiles(`**/Worlds/${ref.name}/World.ozone`);
    if (files.length) {
      return new vscode.Location(files[0], new vscode.Range(0, 0, 0, 0));
    }
    return null;
  }
  return null;
}

function definitionDocUri(id) {
  return vscode.Uri.parse('angels95-def:' + encodeURIComponent(id));
}

async function definitionDocContent(uri) {
  const s = typeof uri === 'string' ? uri : uri.toString();
  let raw = s.replace(/^angels95-def:\/?/i, '');
  try { raw = decodeURIComponent(raw); } catch { /* keep */ }
  const id = Docs.isDocId(raw) ? raw : 'overview';
  let entries = [];
  try { entries = await provider.ensureWorkspaceIndex(); } catch { entries = []; }
  const markdown = Docs.componentMarkdown(id, { extensionPath: extensionRoot, entries });
  return `${markdown}\n\n---\n\nUse **Angels95: Jump to Documentation** for the searchable right-pane docs viewer.\n`;
}

async function provideDefinition(document, position) {
  if (!document || document.languageId !== 'ozls') return null;
  try {
    const model = getModel(document);
    const lineText = lineTextAt(document, position.line);
    const comp = Navigation.classifyWord(model, position.line, lineText, position.character);
    if (!comp) return null;
    if (comp.ref) return await resolveDefinitionRef(comp.ref, document);
    // Built-in language components (types, stats/properties, keywords, hooks,
    // opcodes) have no workspace file: give Go to Definition a read-only
    // virtual definition page instead of returning nothing.
    if (Docs.isDocId(comp.id)) {
      return new vscode.Location(definitionDocUri(comp.id), new vscode.Range(0, 0, 0, 0));
    }
    return null;
  } catch {
    return null;
  }
}

async function jumpToDefinitionCommand() {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== 'ozls') {
    vscode.window.showInformationMessage('Angels95: open an .ozls file and place the cursor on a reference first.');
    return;
  }
  const pos = editor.selection.active;
  const model = getModel(editor.document);
  const lineText = lineTextAt(editor.document, pos.line);
  const comp = Navigation.classifyWord(model, pos.line, lineText, pos.character);
  if (!comp) {
    vscode.window.showInformationMessage('Angels95: no definition found for this component.');
    return;
  }
  if (!comp.ref) {
    // Types, properties/stats, keywords and opcodes are schema components:
    // open their definition entry in the documentation viewer.
    if (Docs.isDocId(comp.id)) {
      await openDocumentation(comp.id);
    } else {
      vscode.window.showInformationMessage('Angels95: no definition found for this component.');
    }
    return;
  }
  const loc = await resolveDefinitionRef(comp.ref, editor.document);
  if (!loc) {
    if (comp.fallbackId && Docs.isDocId(comp.fallbackId)) {
      await openDocumentation(comp.fallbackId);
    } else {
      vscode.window.showInformationMessage('Angels95: no definition found for this component.');
    }
    return;
  }
  try {
    const doc = await vscode.workspace.openTextDocument(loc.uri);
    const ed = await vscode.window.showTextDocument(doc, { preview: false });
    if (ed) {
      ed.selection = new vscode.Selection(loc.range.start, loc.range.start);
      ed.revealRange(loc.range, vscode.TextEditorRevealType.InCenterIfOutsideViewport);
    }
  } catch (err) {
    vscode.window.showErrorMessage(`Angels95: could not open definition: ${err && err.message ? err.message : err}`);
  }
}

function defMarkdown(model, relPath) {
  const ent = model && model.entity;
  if (!ent) return '# Unknown definition\n\nThis file has no parsable entity header.';
  const lines = [];
  lines.push(`# \`${ent.name}\``);
  lines.push(`**Type:** \`${ent.type}\`${ent.parent ? ` — extends \`${ent.parent}\`` : ''}`);
  if (!ent.validType) lines.push('**Warning:** unknown entity type (the def is marked UNKNOWN and dropped).');
  if (relPath) lines.push(`**Source:** \`${relPath}\``);
  if (model.properties.length) {
    lines.push('', '## Properties', '');
    for (const p of model.properties) {
      const doc = D.TOP_KEY_DOCS[p.key] ? ` — ${D.TOP_KEY_DOCS[p.key]}` : '';
      lines.push(`- **\`${p.key}\`** = \`${p.value}\`${doc}`);
    }
  }
  if (model.stats && model.stats.entries.length) {
    lines.push('', '## stats', '');
    for (const e of model.stats.entries) {
      let doc = D.STAT_DOCS[e.key];
      if (!doc) {
        const prefix = Object.keys(D.STAT_PREFIXES).find((p) => e.key.startsWith(p));
        doc = prefix ? D.STAT_PREFIXES[prefix] : '';
      }
      lines.push(`- **\`${e.key}\`** = \`${e.value}\`${doc ? ` — ${doc}` : ''}`);
    }
  }
  if (model.actions && model.actions.hooks.length) {
    lines.push('', '## actions', '');
    for (const h of model.actions.hooks) {
      const doc = D.HOOK_DOCS[h.name] || 'Action block.';
      lines.push(`- **\`${h.name}\`** — ${doc} (${h.body.length} line${h.body.length === 1 ? '' : 's'})`);
    }
  }
  if (model.variants && model.variants.variants.length) {
    lines.push('', '## variants', '');
    for (const v of model.variants.variants) {
      lines.push(`- **\`${v.name}\`** — ${v.keys.map((k) => `${k.key} = ${k.value}`).join(', ') || '(empty)'}`);
    }
  }
  if (model.problems.length) {
    lines.push('', '## Problems', '');
    for (const p of model.problems) lines.push(`- line ${p.line + 1} (${p.severity}): ${p.message}`);
  }
  return lines.join('\n');
}

function ensureDocsPanel() {
  if (docsPanel) return docsPanel;
  docsPanel = vscode.window.createWebviewPanel(
    'angels95.docs',
    'Angels95 Docs',
    { viewColumn: vscode.ViewColumn.Beside, preserveFocus: true },
    { enableScripts: true, retainContextWhenHidden: true }
  );
  docsPanel.onDidDispose(() => { docsPanel = null; });
  docsPanel.webview.onDidReceiveMessage((message) => {
    if (message && message.type === 'select' && typeof message.id === 'string') {
      openDocumentation(message.id).catch(() => {});
    }
  });
  return docsPanel;
}

async function openDocumentation(id) {
  const panel = ensureDocsPanel();
  let targetId = typeof id === 'string' && id ? id : docsActiveId || 'overview';
  if (!Docs.isDocId(targetId)) targetId = 'overview';
  const entries = await provider.ensureWorkspaceIndex();
  let defDoc = null;

  if (targetId.startsWith('def:')) {
    const name = targetId.slice(4);
    const entry = entries.find((e) => e.name === name);
    let document = null;
    if (entry) {
      try { document = await vscode.workspace.openTextDocument(entry.uri); } catch { document = null; }
    }
    if (!document && vscode.window.activeTextEditor && vscode.window.activeTextEditor.document.languageId === 'ozls') {
      const active = vscode.window.activeTextEditor.document;
      const model = getModel(active);
      if (model.entity && model.entity.name === name) document = active;
    }
    if (document) {
      const model = getModel(document);
      defDoc = defMarkdown(model, entry ? entry.rel : vscode.workspace.asRelativePath(document.uri));
    } else {
      // If the reference is not a workspace def, fall back to a stat/type doc if available.
      targetId = 'overview';
    }
  }

  const catalog = Docs.buildCatalog(entries);
  const markdown = Docs.componentMarkdown(targetId, {
    extensionPath: extensionRoot,
    entries,
    defMarkdown: defDoc
  });
  docsActiveId = targetId;
  panel.title = `Angels95 Docs — ${Docs.labelFor(targetId, catalog)}`;
  panel.webview.html = Docs.renderPage({
    activeId: targetId,
    catalog,
    markdown,
    title: Docs.labelFor(targetId, catalog)
  });
  if (panel.reveal) panel.reveal(vscode.ViewColumn.Beside, true);
}

function normalizeDocArg(arg) {
  while (Array.isArray(arg)) arg = arg[0];
  if (arg && typeof arg === 'object' && typeof arg.id === 'string') return arg.id;
  if (typeof arg !== 'string') return null;
  let s = arg.trim();
  if (!s) return null;
  // Command links arrive as URL-encoded JSON: either ["id"] (spread by VS
  // Code) or a single "id" string. Decode both forms.
  if (/%5B|%22|%3A/i.test(s)) {
    try { s = decodeURIComponent(s); } catch { /* keep */ }
  }
  if (s.startsWith('[') && s.endsWith(']')) {
    try { return normalizeDocArg(JSON.parse(s)); } catch { return null; }
  }
  if (s.startsWith('"') && s.endsWith('"')) {
    try { return normalizeDocArg(JSON.parse(s)); } catch { /* keep */ }
  }
  return s;
}

async function resolveDocIdFromComp(comp) {
  if (!comp) return null;
  let id = comp.id;
  if (id.startsWith('def:')) {
    const name = id.slice(4);
    let entries = [];
    try { entries = await provider.ensureWorkspaceIndex(); } catch { entries = []; }
    if (!entries.some((e) => e.name === name)) {
      if (comp.fallbackId && Docs.isDocId(comp.fallbackId)) id = comp.fallbackId;
    }
  }
  return Docs.isDocId(id) ? id : (comp.fallbackId && Docs.isDocId(comp.fallbackId) ? comp.fallbackId : null);
}

async function jumpToDocumentationCommand(arg) {
  let id = normalizeDocArg(arg);
  if (id && !Docs.isDocId(id)) id = null;

  if (!id) {
    const editor = vscode.window.activeTextEditor;
    if (editor && editor.document.languageId === 'ozls') {
      const model = getModel(editor.document);
      const pos = editor.selection.active;
      const lineText = lineTextAt(editor.document, pos.line);
      const comp = Navigation.classifyWord(model, pos.line, lineText, pos.character);
      id = await resolveDocIdFromComp(comp);
    }
  }
  if (!id) {
    const last = Navigation.getLastHover();
    if (last) id = await resolveDocIdFromComp(last);
  }
  if (!id) id = 'overview';
  await openDocumentation(id);
}

/* ------------------------------------------------------------ build / run */

function setContext(key, value) {
  try {
    return Promise.resolve(vscode.commands.executeCommand('setContext', key, value)).catch(() => {});
  } catch {
    return Promise.resolve();
  }
}

function workspaceRoots() {
  const folders = vscode.workspace.workspaceFolders || [];
  return folders.map((f) => Build.folderPath(f)).filter(Boolean);
}

function findWorkspaceRoot() {
  return Build.findBuildRoot(workspaceRoots());
}

function configValue(key, fallback) {
  try {
    const v = vscode.workspace.getConfiguration('angels95').get(key, fallback);
    return v === undefined ? fallback : v;
  } catch {
    return fallback;
  }
}

function updateBuildUi() {
  const hasRoot = !!findWorkspaceRoot();
  setContext('angels95Workspace', hasRoot);
  setContext('angels95Building', buildState.building);
  setContext('angels95BuildSucceeded', buildState.succeeded);

  if (buildStatus) {
    if (!hasRoot) {
      buildStatus.hide();
    } else {
      if (buildState.building) {
        buildStatus.text = '$(sync~spin) Angels95: Building...';
        buildStatus.tooltip = 'Click to show the build output';
        buildStatus.command = 'angels95.showBuildOutput';
      } else if (buildState.failed) {
        buildStatus.text = '$(error) Angels95: Build failed';
        buildStatus.tooltip = buildState.reason || 'Click to show the build output';
        buildStatus.command = 'angels95.showBuildOutput';
      } else {
        buildStatus.text = '$(tools) Build Angels95';
        buildStatus.tooltip = 'Run build.cmd and assemble System/';
        buildStatus.command = 'angels95.build';
      }
      buildStatus.show();
    }
  }

  if (gameStatus) {
    if (hasRoot && buildState.succeeded && !buildState.building) {
      gameStatus.text = '$(play) Start Game';
      gameStatus.tooltip = 'Run System/Angels95.exe from the repo root';
      gameStatus.command = 'angels95.startGame';
      gameStatus.show();
    } else {
      gameStatus.hide();
    }
  }

  if (buildRunProvider) buildRunProvider.refresh();
}

class BuildRunProvider {
  constructor() {
    this._onDidChangeTreeData = new vscode.EventEmitter();
    this.onDidChangeTreeData = this._onDidChangeTreeData.event;
  }

  refresh() {
    this._onDidChangeTreeData.fire();
  }

  dispose() {
    if (this._onDidChangeTreeData && this._onDidChangeTreeData.dispose) {
      this._onDidChangeTreeData.dispose();
    }
  }

  getTreeItem(element) {
    return element;
  }

  getChildren(element) {
    if (element) return [];
    const root = findWorkspaceRoot();
    if (!root) {
      return [this._item('Build & Run', 'No build.cmd in this workspace', 'warning', null,
        'Open the Angels95 repository to build and start the game')];
    }
    const args = Build.splitArgs(configValue('build.args', ''));
    const argText = args.length ? ' ' + args.join(' ') : '';
    let statusText = 'Not built';
    let statusIcon = 'info';
    if (buildState.building) {
      statusText = `Building${argText}...`;
      statusIcon = 'sync~spin';
    } else if (buildState.failed) {
      statusText = buildState.reason ? `Failed: ${buildState.reason}` : 'Failed';
      statusIcon = 'error';
    } else if (buildState.succeeded) {
      statusText = 'Ready: System/Angels95.exe';
      statusIcon = 'check';
    }
    return [
      this._item('Status', statusText, statusIcon, 'angels95.showBuildOutput',
        'Current build status (click to show build output)'),
      this._item('Build', `build.cmd${argText}`, buildState.building ? 'sync~spin' : 'tools',
        'angels95.build', 'Run build.cmd and assemble System/'),
      this._item('Start Game', buildState.succeeded ? 'System/Angels95.exe' : 'build first',
        'play', 'angels95.startGame', 'Launch System/Angels95.exe from the repo root'),
      this._item('Run Game', 'System/Angels95.exe (alias)', 'play', 'angels95.runGame',
        'Run Game alias for Start Game'),
      this._item('Build Output', 'Output -> Angels95 Build', 'output',
        'angels95.showBuildOutput', 'Show the build log')
    ];
  }

  _item(label, description, icon, command, tooltip) {
    const item = new vscode.TreeItem(label, vscode.TreeItemCollapsibleState.None);
    item.description = description;
    item.tooltip = tooltip || `${label} - ${description}`;
    item.iconPath = new vscode.ThemeIcon(icon);
    if (command) item.command = { command, title: label };
    return item;
  }
}

function refreshWorkspaceState() {
  const root = findWorkspaceRoot();
  if (!buildProcess) {
    const built = !!root && fs.existsSync(Build.gameExecutablePath(root));
    buildState.building = false;
    buildState.failed = false;
    buildState.reason = '';
    buildState.succeeded = built;
  }
  updateBuildUi();
  return root;
}

async function runBuild() {
  if (buildProcess) {
    vscode.window.showInformationMessage('Angels95 build is already running.');
    return;
  }
  const root = findWorkspaceRoot();
  if (!root) {
    vscode.window.showErrorMessage('Angels95: build.cmd was not found in the workspace.');
    return;
  }
  const args = Build.splitArgs(configValue('build.args', ''));
  const script = path.join(root, 'build.cmd');
  if (buildOutput) {
    buildOutput.clear();
    buildOutput.show(true);
    buildOutput.appendLine(`[build] ${script}${args.length ? ' ' + args.join(' ') : ''}`);
  }

  buildState.building = true;
  buildState.succeeded = false;
  buildState.failed = false;
  buildState.reason = '';
  updateBuildUi();

  let finished = false;
  const finish = (ok, reason) => {
    if (finished) return;
    finished = true;
    buildProcess = null;
    buildState.building = false;
    buildState.succeeded = ok;
    buildState.failed = !ok;
    buildState.reason = ok ? '' : (reason || '');
    updateBuildUi();
    if (ok) {
      if (buildOutput) buildOutput.appendLine('[build] Build succeeded. Start Game is ready.');
      vscode.window.showInformationMessage('Angels95 build finished. Start Game is ready.');
    } else {
      const detail = reason ? `: ${reason}` : '';
      if (buildOutput) buildOutput.appendLine(`[build] Build failed${detail}.`);
      vscode.window.showErrorMessage(`Angels95 build failed${detail}. See Output > Angels95 Build.`);
    }
  };

  try {
    const child = Build.spawnBuild(root, args);
    buildProcess = child;
    if (child.stdout) {
      child.stdout.on('data', (chunk) => {
        if (buildOutput) buildOutput.append(String(chunk));
      });
    }
    if (child.stderr) {
      child.stderr.on('data', (chunk) => {
        if (buildOutput) buildOutput.append(String(chunk));
      });
    }
    child.on('error', (err) => finish(false, err && err.message ? err.message : String(err)));
    child.on('close', (code, signal) => {
      if (code === 0) finish(true);
      else finish(false, code === null && signal ? `signal ${signal}` : `exit code ${code}`);
    });
  } catch (err) {
    finish(false, err && err.message ? err.message : String(err));
  }
}

async function startGame() {
  const root = findWorkspaceRoot();
  if (!root) {
    vscode.window.showErrorMessage('Angels95: build.cmd was not found in the workspace.');
    return;
  }
  const exe = Build.gameExecutablePath(root);
  if (!fs.existsSync(exe)) {
    buildState.succeeded = false;
    updateBuildUi();
    vscode.window.showWarningMessage(`Angels95: ${exe} was not found. Build the game first.`);
    return;
  }
  try {
    const args = Build.splitArgs(configValue('game.args', ''));
    Build.launchGame(root, args);
  } catch (err) {
    vscode.window.showErrorMessage(`Angels95: could not start the game: ${err && err.message ? err.message : err}`);
  }
}

function activate(context) {
  diagnostics = vscode.languages.createDiagnosticCollection('angels95-ozls');
  provider = new StructureProvider();
  extensionRoot = context.extensionPath || path.resolve(__dirname, '..');
  ozone.activate(context);
  buildOutput = vscode.window.createOutputChannel('Angels95 Build');
  buildStatus = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 101);
  gameStatus = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 100);
  if (buildStatus) buildStatus.hide();
  if (gameStatus) gameStatus.hide();
  buildRunProvider = new BuildRunProvider();

  const tree = vscode.window.createTreeView('angels95OzdStructure', {
    treeDataProvider: provider,
    showCollapseAll: true
  });
  const buildRunTree = vscode.window.createTreeView('angels95BuildRun', {
    treeDataProvider: buildRunProvider
  });

  context.subscriptions.push(diagnostics, tree, buildRunTree, buildOutput, buildRunProvider);
  if (buildStatus) context.subscriptions.push(buildStatus);
  if (gameStatus) context.subscriptions.push(gameStatus);

  context.subscriptions.push(
    vscode.languages.registerDocumentSymbolProvider(
      { language: 'ozls' },
      {
        provideDocumentSymbols(document) {
          return buildSymbols(getModel(document), document);
        }
      },
      { label: 'LightningScript' }
    ),
    vscode.languages.registerDocumentSymbolProvider(
      { language: 'ozpawn' },
      {
        provideDocumentSymbols(document) {
          return buildSymbols(getModel(document), document);
        }
      },
      { label: 'Pawn Def' }
    ),
    vscode.languages.registerDocumentSymbolProvider(
      { language: 'ozmat' },
      {
        provideDocumentSymbols(document) {
          return buildSymbols(getModel(document), document);
        }
      },
      { label: 'Material Graph' }
    ),
    vscode.languages.registerHoverProvider(
      { language: 'ozls' },
      { provideHover }
    ),
    vscode.languages.registerHoverProvider(
      { language: 'ozpawn' },
      { provideHover }
    ),
    vscode.languages.registerHoverProvider(
      { language: 'ozmat' },
      { provideHover }
    ),
    vscode.languages.registerDefinitionProvider(
      { language: 'ozls' },
      { provideDefinition }
    ),
    vscode.workspace.registerTextDocumentContentProvider('angels95-def', {
      provideTextDocumentContent: definitionDocContent
    }),
    vscode.languages.registerCodeLensProvider(
      { language: 'ozls' },
      { provideCodeLenses }
    ),
    vscode.languages.registerCodeLensProvider(
      { language: 'ozpawn' },
      { provideCodeLenses }
    ),
    vscode.languages.registerCodeLensProvider(
      { language: 'ozmat' },
      { provideCodeLenses }
    )
  );

  context.subscriptions.push(
    vscode.commands.registerCommand('angels95Ozd.refresh', () => {
      if (provider) provider.invalidateWorkspaceIndex();
      for (const document of vscode.workspace.textDocuments || []) validate(document);
      if (provider) provider.refresh();
    }),
    vscode.commands.registerCommand('angels95Ozd.reveal', openAt),
    vscode.commands.registerCommand('angels95Ozd.openWorkspaceDef', openAt),
    vscode.commands.registerCommand('angels95.build', runBuild),
    vscode.commands.registerCommand('angels95.startGame', startGame),
    vscode.commands.registerCommand('angels95.runGame', startGame),
    vscode.commands.registerCommand('angels95.showBuildOutput', () => {
      if (buildOutput) buildOutput.show();
    }),
    vscode.commands.registerCommand('angels95.jumpToDefinition', jumpToDefinitionCommand),
    vscode.commands.registerCommand('angels95.jumpToDocumentation', jumpToDocumentationCommand),
    vscode.commands.registerCommand('angels95.openDoc', jumpToDocumentationCommand)
  );

  refreshWorkspaceState();
  if (vscode.workspace.onDidChangeWorkspaceFolders) {
    context.subscriptions.push(vscode.workspace.onDidChangeWorkspaceFolders(() => {
      refreshWorkspaceState();
    }));
  }

  for (const document of vscode.workspace.textDocuments || []) validate(document);

  const watcher = vscode.workspace.createFileSystemWatcher('**/*.ozls');
  const pawnWatcher = vscode.workspace.createFileSystemWatcher('**/PawnDefs/*.cfg');
  const materialWatcher = vscode.workspace.createFileSystemWatcher('**/*.ozmat');
  context.subscriptions.push(
    watcher,
    pawnWatcher,
    materialWatcher,
    watcher.onDidCreate(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    watcher.onDidDelete(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    watcher.onDidChange(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    pawnWatcher.onDidCreate(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    pawnWatcher.onDidDelete(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    pawnWatcher.onDidChange(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    materialWatcher.onDidCreate(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    materialWatcher.onDidDelete(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    }),
    materialWatcher.onDidChange(() => {
      provider.invalidateWorkspaceIndex();
      provider.refresh();
    })
  );

  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument((document) => {
      validate(document);
      if (isTarget(document)) provider.refresh();
    }),
    vscode.workspace.onDidChangeTextDocument((e) => {
      if (isTarget(e.document)) {
        invalidate(e.document);
        schedule(e.document);
      }
    }),
    vscode.workspace.onDidCloseTextDocument((document) => {
      clearTimer(document.uri);
      diagnostics.delete(document.uri);
      if (isTarget(document)) provider.refresh();
    }),
    vscode.workspace.onDidSaveTextDocument((document) => {
      if (isTarget(document)) {
        provider.invalidateWorkspaceIndex();
        validate(document);
        provider.refresh();
      }
    }),
    vscode.window.onDidChangeActiveTextEditor(() => {
      if (provider) provider.refresh();
    })
  );
}

function deactivate() {
  for (const timer of timers.values()) clearTimeout(timer);
  timers.clear();
  if (docsPanel) {
    try { docsPanel.dispose(); } catch {}
    docsPanel = null;
  }
  if (diagnostics) diagnostics.dispose();
  ozone.deactivate();
}

module.exports = {
  activate,
  deactivate,
  _test: {
    validate,
    buildSymbolsFor: (document) => buildSymbols(getModel(document), document),
    getModel,
    refreshWorkspaceState,
    findWorkspaceRoot,
    runBuild,
    startGame,
    getBuildRunProvider: () => buildRunProvider,
    provideDefinition,
    resolveDefinitionRef,
    jumpToDefinitionCommand,
    jumpToDocumentationCommand,
    normalizeDocArg,
    definitionDocUri,
    definitionDocContent,
    openDocumentation,
    defMarkdown
  }
};
