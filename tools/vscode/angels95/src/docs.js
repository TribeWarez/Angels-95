'use strict';

// Documentation catalog + markdown pages for the right-side documentation
// viewer. Generic language docs are copied from Wiki/ into docs/ beside this
// extension's package.json so the panel works in a packaged install too.

const fs = require('fs');
const path = require('path');
const D = require('./data');
const md = require('./markdown');

const KEYWORD_DOCS = {
  entity: '**`entity`** — file header: `entity "Name" : type [extends "Base"] { ... }`. One def per file; the name is a quoted string BEFORE the colon.',
  extends: D.EXTENDS_DOC,
  stats: '**`stats { }`** — flat `key = value` pairs and `key = (r, g, b)` vec3 tuples. There is no `vec3` prefix keyword.',
  actions: '**`actions { }`** — one `name { ... }` block per hook. Action names become script labels and must match `[A-Za-z0-9_]+`.',
  variants: '**`variants { }`** — named tiers selected by the player level (`lvlN`, highest tier <= player level). Only `mesh_override` and `texture_override` are read.',
  label: '**Script label** — `name:` inside an action block. `goto name` / `jump name` targets it.',
  variable: '**Script variable** — `$name` resolves in order: float `var` -> int `var` -> toggle flag (`$flag0..63`) -> external stat (`$health`, `$mana`, `$ammo`, ...) -> 0.'
};

function readWiki(extensionPath, file) {
  try {
    return fs.readFileSync(path.join(extensionPath || '', 'docs', file), 'utf8');
  } catch {
    return '';
  }
}

/** Slice a section starting at a heading matching `headingRe` until the next heading of same/higher level. */
function extractSection(markdown, headingRe) {
  const lines = String(markdown || '').split(/\r?\n/);
  let start = -1;
  let level = 0;
  for (let i = 0; i < lines.length; i++) {
    const m = /^(#{1,6})\s+(.*)$/.exec(lines[i]);
    if (m && headingRe.test(m[2])) {
      start = i;
      level = m[1].length;
      break;
    }
  }
  if (start < 0) return '';
  let end = lines.length;
  for (let i = start + 1; i < lines.length; i++) {
    const m = /^(#{1,6})\s+/.exec(lines[i]);
    if (m && m[1].length <= level) { end = i; break; }
  }
  return lines.slice(start, end).join('\n').trim();
}

function buildCatalog(entries) {
  const out = [];
  const seen = new Set();
  const add = (id, label, kind, detail) => {
    if (seen.has(id)) return;
    seen.add(id);
    out.push({ id, label, kind, detail: detail || '' });
  };

  add('overview', 'LightningScript Overview', 'Overview');
  add('wiki:lightning', 'Wiki: LightningScript', 'Wiki');
  add('wiki:hierarchy', 'Wiki: Game Hierarchy', 'Wiki');

  for (const t of [...D.ENTITY_TYPES].sort()) {
    add(`type:${t}`, t, 'Entity Types', (D.ENTITY_TYPE_DOCS[t] || '').slice(0, 90));
  }
  for (const k of [...D.TOP_KEYS].sort()) {
    add(`top:${k}`, k, 'Top-level Properties');
  }
  for (const k of ['entity', 'extends', 'stats', 'actions', 'variants', 'label', 'variable']) {
    add(`keyword:${k}`, k, 'Keywords');
  }
  for (const h of Object.keys(D.HOOK_DOCS).sort()) {
    add(`hook:${h}`, h, 'Action Hooks');
  }
  for (const o of Object.keys(D.OPCODE_DOCS)) {
    add(`opcode:${o}`, o, 'Opcodes');
  }
  for (const p of Object.keys(D.STAT_PREFIXES).sort()) {
    add(`stat:${p}`, `${p}*`, 'Stat Prefixes');
  }
  for (const s of Object.keys(D.STAT_DOCS).sort()) {
    add(`stat:${s}`, s, 'Stats');
  }
  const defs = Array.isArray(entries) ? entries.slice() : [];
  defs.sort((a, b) => (a.type || '').localeCompare(b.type || '') ||
    (a.name || '').localeCompare(b.name || ''));
  for (const e of defs) {
    add(`def:${e.name}`, e.name, 'Workspace Defs', e.type || '');
  }
  return out;
}

function isDocId(id) {
  if (typeof id !== 'string' || !id) return false;
  if (id === 'overview' || id === 'wiki:lightning' || id === 'wiki:hierarchy') return true;
  const m = /^(type|stat|hook|opcode|top|keyword|def|world):(.+)$/.exec(id);
  if (!m) return false;
  const kind = m[1];
  const key = m[2];
  if (kind === 'type') return D.ENTITY_TYPES.has(key);
  if (kind === 'stat') return !!D.STAT_DOCS[key] ||
    Object.keys(D.STAT_PREFIXES).some((p) => key.startsWith(p));
  if (kind === 'hook') return !!D.HOOK_DOCS[key] || /^on_[A-Za-z0-9_]+$/.test(key);
  if (kind === 'opcode') return !!D.OPCODE_DOCS[key];
  if (kind === 'top') return D.TOP_KEYS.has(key) && !!D.TOP_KEY_DOCS[key];
  if (kind === 'keyword') return !!KEYWORD_DOCS[key];
  if (kind === 'def' || kind === 'world') return /^[A-Za-z0-9_. -]+$/.test(key);
  return false;
}

function labelFor(id, catalog) {
  const hit = catalog && catalog.find((c) => c.id === id);
  if (hit) return hit.label;
  if (String(id).startsWith('def:')) return String(id).slice(4);
  if (String(id).startsWith('world:')) return String(id).slice(6);
  return id;
}

function componentMarkdown(id, opts) {
  opts = opts || {};
  const extPath = opts.extensionPath || '';
  const lightning = readWiki(extPath, 'LightningScript.md');
  const hierarchy = readWiki(extPath, 'Game-Hierarchy.md');

  const generic = (heading, source, fileLabel) => {
    if (!source) return '';
    const section = extractSection(source, heading);
    if (!section) return '';
    return `\n\n---\n\n## Generic reference (${fileLabel})\n\n${section}`;
  };
  const lightningRef = (re) => generic(re, lightning, 'Wiki/LightningScript.md');
  const hierarchyRef = (re) => generic(re, hierarchy, 'Wiki/Game-Hierarchy.md');

  if (id === 'overview' || id === 'wiki:lightning') {
    if (lightning) return lightning;
    return '# LightningScript\n\nGeneric Wiki documentation is not bundled in this build.';
  }
  if (id === 'wiki:hierarchy') {
    if (hierarchy) return hierarchy;
    return '# Game Hierarchy\n\nGeneric Wiki documentation is not bundled in this build.';
  }
  if (id.startsWith('type:')) {
    const type = id.slice(5);
    const doc = D.ENTITY_TYPE_DOCS[type] || 'Unknown entity type; the def is marked UNKNOWN and dropped.';
    let body = `# Entity type: \`${type}\`\n\n${doc}`;
    if (opts.entries && opts.entries.length) {
      const defs = opts.entries.filter((e) => e.type === type);
      if (defs.length) {
        body += '\n\n## Workspace defs of this type\n\n' +
          defs.map((d) => `- \`${d.name}\` — ${d.rel || ''}`).join('\n');
      }
    }
    body += lightningRef(/^Types$/);
    if (/^(game|campaign|sector|mission|objective|trigger|event)$/.test(type)) {
      body += hierarchyRef(/Data model|Hierarchy map/);
    }
    return body;
  }
  if (id.startsWith('stat:')) {
    const key = id.slice(5);
    const exact = D.STAT_DOCS[key];
    if (exact) {
      let body = `# Stat: \`${key}\`\n\n${exact}`;
      if (/^(game|campaign|sector|mission|objective|trigger|event)$/.test(key) ||
          ['modes', 'start_sector', 'save_enabled', 'sectors', 'missions', 'next', 'objectives', 'count'].includes(key)) {
        body += hierarchyRef(/Data model/);
      }
      return body + lightningRef(/Stats Block/);
    }
    const prefix = Object.keys(D.STAT_PREFIXES).find((p) => key.startsWith(p));
    if (prefix) {
      return `# Stat prefix: \`${prefix}\`\n\n**${key}** has no exact schema entry; it belongs to the \`${prefix}\` family.\n\n${D.STAT_PREFIXES[prefix]}` +
        lightningRef(/Stats Block/);
    }
    return `# Stat: \`${key}\`\n\nThe parser accepts any stat key; this one has no schema entry.\n\n` +
      (D.STAT_PREFIXES ? '' : '') + lightningRef(/Stats Block/);
  }
  if (id.startsWith('hook:')) {
    const hook = id.slice(5);
    const doc = D.HOOK_DOCS[hook] || 'Action block. It runs when something jumps to its label or emits the matching event.';
    return `# Action hook: \`${hook}\`\n\n${doc}` + lightningRef(/Action Blocks/);
  }
  if (id.startsWith('opcode:')) {
    const op = id.slice(6);
    const doc = D.OPCODE_DOCS[op] || 'LightningScript opcode.';
    return `# Opcode: \`${op}\`\n\n${doc}` + lightningRef(/Opcodes/);
  }
  if (id.startsWith('top:')) {
    const key = id.slice(4);
    const doc = D.TOP_KEY_DOCS[key] || 'Known top-level key.';
    return `# Top-level property: \`${key}\`\n\n${doc}` + lightningRef(/Entity Definition Format/);
  }
  if (id.startsWith('keyword:')) {
    const key = id.slice(8);
    const doc = KEYWORD_DOCS[key] || 'LightningScript keyword.';
    let body = `# Keyword: \`${key}\`\n\n${doc}`;
    if (key === 'entity' || key === 'extends') body += lightningRef(/Entity Definition Format/);
    else if (key === 'stats') body += lightningRef(/Stats Block/);
    else if (key === 'actions') body += lightningRef(/Action Blocks/);
    else if (key === 'variants') body += lightningRef(/Entity Definition Format/);
    else if (key === 'variable' || key === 'label') body += lightningRef(/Conditions/);
    return body;
  }
  if (id.startsWith('def:')) {
    const name = id.slice(4);
    if (opts.defMarkdown) return opts.defMarkdown;
    return `# Definition: \`${name}\`\n\nThis def was not found in the current workspace index.`;
  }
  if (id.startsWith('world:')) {
    const name = id.slice(6);
    return `# World: \`${name}\`\n\nWorld directory reference. The level lives at ` +
      `\`GameData/Worlds/${name}/World.ozone\` and its sky-zone script is normally ` +
      `\`GameData/Worlds/${name}/skyzone_*.ozls\`.`;
  }
  return `# Unknown component: \`${id}\`\n\nPick a component from the sidebar.`;
}

function renderPage(opts) {
  const catalog = opts.catalog || [];
  const activeId = opts.activeId || 'overview';
  const groups = new Map();
  for (const item of catalog) {
    if (!groups.has(item.kind)) groups.set(item.kind, []);
    groups.get(item.kind).push(item);
  }
  const nav = [...groups.entries()].map(([kind, items]) =>
    `<div class="group"><div class="group-title">${md.esc(kind)}</div>` +
    items.map((it) => `<button class="doc-link${it.id === activeId ? ' active' : ''}" data-id="${md.esc(it.id)}">` +
      `<span class="label">${md.esc(it.label)}</span>` +
      (it.detail ? `<span class="detail">${md.esc(it.detail)}</span>` : '') +
      '</button>').join('') + '</div>').join('');

  const content = md.renderMarkdown(opts.markdown || '');
  const title = opts.title || labelFor(activeId, catalog);
  return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; img-src data: https:;">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<style>
  :root { color-scheme: dark; }
  html, body { height: 100%; margin: 0; padding: 0; }
  body { display: flex; background: #071807; color: #d4e7d4; font-family: var(--vscode-font-family, 'Segoe UI', sans-serif); font-size: 13px; }
  aside { width: 260px; min-width: 210px; max-width: 45%; border-right: 1px solid #1d3a22; background: #081b09; display: flex; flex-direction: column; }
  .side-head { padding: 12px 12px 8px; font-size: 11px; letter-spacing: .12em; text-transform: uppercase; color: #81a672; }
  .search-wrap { padding: 0 10px 10px; }
  #search { width: 100%; box-sizing: border-box; background: #0c2410; color: #d4e7d4; border: 1px solid #234a2b; border-radius: 3px; padding: 5px 7px; outline: none; }
  #search:focus { border-color: #489830; }
  #nav { overflow-y: auto; flex: 1; padding: 0 6px 16px; }
  .group { margin-bottom: 10px; }
  .group-title { padding: 5px 6px; font-size: 10px; letter-spacing: .1em; text-transform: uppercase; color: #779c6c; }
  .doc-link { display: flex; flex-direction: column; width: 100%; text-align: left; border: 0; background: transparent; color: #c7dfc7; padding: 4px 8px; border-radius: 3px; cursor: pointer; font: inherit; }
  .doc-link:hover { background: #103318; }
  .doc-link.active { background: #19451f; color: #e8f5e8; }
  .doc-link .label { font-family: Consolas, 'Courier New', monospace; font-size: 12px; }
  .doc-link .detail { font-size: 10px; color: #7fa584; margin-top: 1px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  main { flex: 1; min-width: 0; overflow-y: auto; padding: 18px 26px 40px; }
  main h1 { font-size: 21px; color: #e6f2d8; border-bottom: 1px solid #234a2b; padding-bottom: 8px; }
  main h2 { font-size: 17px; color: #d5e8c8; margin-top: 24px; border-bottom: 1px solid #16351d; padding-bottom: 4px; }
  main h3 { font-size: 15px; color: #c7dfc7; margin-top: 20px; }
  main h4 { font-size: 13px; color: #b6d3ad; margin-top: 16px; }
  main p, main li { line-height: 1.55; }
  main code { font-family: Consolas, 'Courier New', monospace; background: #0e2a13; color: #b7e4a3; padding: 1px 4px; border-radius: 3px; font-size: 12px; }
  main pre { background: #0a200d; border: 1px solid #1d3a22; border-radius: 4px; padding: 10px 12px; overflow-x: auto; }
  main pre code { background: transparent; padding: 0; color: #c7dfc7; }
  main table { border-collapse: collapse; width: 100%; margin: 10px 0; font-size: 12px; }
  main th, main td { border: 1px solid #1d3a22; padding: 4px 7px; text-align: left; vertical-align: top; }
  main th { background: #0d2a13; color: #cfe6c2; }
  main tr:nth-child(even) td { background: #091f0c; }
  main blockquote { border-left: 3px solid #2f6a35; margin: 10px 0; padding: 4px 12px; color: #b3ceb0; background: #0a200d; }
  main a { color: #8fd6ff; }
  main hr { border: 0; border-top: 1px solid #1d3a22; margin: 22px 0; }
  .empty { color: #7fa584; font-style: italic; }
</style>
</head>
<body>
  <aside>
    <div class="side-head">Angels95 Docs</div>
    <div class="search-wrap"><input id="search" type="search" placeholder="Filter components…" aria-label="Filter components"></div>
    <div id="nav">${nav}</div>
  </aside>
  <main id="content">
    <div class="doc-title" style="display:none">${md.esc(title)}</div>
    ${content || '<p class="empty">No documentation available.</p>'}
  </main>
  <script>
    (function () {
      const vscode = acquireVsCodeApi();
      const search = document.getElementById('search');
      search.addEventListener('input', function () {
        const q = search.value.trim().toLowerCase();
        document.querySelectorAll('#nav .group').forEach(function (group) {
          let visible = 0;
          group.querySelectorAll('.doc-link').forEach(function (btn) {
            const hit = !q || btn.textContent.toLowerCase().indexOf(q) >= 0;
            btn.style.display = hit ? '' : 'none';
            if (hit) visible++;
          });
          group.style.display = visible ? '' : 'none';
        });
      });
      document.querySelectorAll('.doc-link').forEach(function (btn) {
        btn.addEventListener('click', function () {
          if (!btn.dataset.id) return;
          vscode.postMessage({ type: 'select', id: btn.dataset.id });
        });
      });
    })();
  </script>
</body>
</html>`;
}

module.exports = {
  KEYWORD_DOCS,
  readWiki,
  extractSection,
  buildCatalog,
  isDocId,
  labelFor,
  componentMarkdown,
  renderPage
};
