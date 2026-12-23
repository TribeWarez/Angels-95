'use strict';

const vscode = require('vscode');

function rangeFor(line, text) {
  return new vscode.Range(line, 0, line, (text || '').length);
}

function symbol(name, detail, kind, line, children, endLine) {
  const start = rangeFor(line);
  const lastLine = endLine === undefined ? line : endLine;
  const end = rangeFor(lastLine);
  const range = new vscode.Range(start.start, end.end);
  const sym = new vscode.DocumentSymbol(name, detail, kind, range, start);
  if (children && children.length) sym.children = children;
  return sym;
}

function truncate(text, max) {
  const t = String(text == null ? '' : text);
  return t.length > max ? t.slice(0, max - 1) + '…' : t;
}

/* --------------------------------------------------------------------- .ozls */

function buildOzlsSymbols(model, document) {
  if (!model.entity) return [];
  const ent = model.entity;
  const lastLine = Math.max(ent.line, document.lineCount - 1);
  const children = [];

  if (model.properties.length) {
    const fields = model.properties.map((p) =>
      symbol(p.key, truncate(p.value, 60), vscode.SymbolKind.Field, p.line));
    children.push(symbol('Properties', `${fields.length}`, vscode.SymbolKind.Object, ent.line, fields,
      model.properties[model.properties.length - 1].line));
  }

  if (model.stats) {
    const fields = model.stats.entries.map((e) =>
      symbol(e.key, truncate(e.value, 60), vscode.SymbolKind.Field, e.line));
    const last = model.stats.entries.length
      ? model.stats.entries[model.stats.entries.length - 1].line
      : model.stats.line;
    children.push(symbol('stats', `${fields.length}`, vscode.SymbolKind.Object, model.stats.line, fields, last));
  }

  if (model.actions) {
    const hooks = model.actions.hooks.map((h) => {
      const endLine = h.body.length ? h.body[h.body.length - 1].line : h.line;
      const body = h.body.map((b) =>
        symbol(truncate(b.text, 80), b.opcode, vscode.SymbolKind.String, b.line));
      return symbol(h.name, `${h.body.length} line${h.body.length === 1 ? '' : 's'}`, vscode.SymbolKind.Method, h.line, body, endLine);
    });
    const last = model.actions.hooks.length
      ? (() => {
        const h = model.actions.hooks[model.actions.hooks.length - 1];
        return h.body.length ? h.body[h.body.length - 1].line : h.line;
      })()
      : model.actions.line;
    children.push(symbol('actions', `${hooks.length}`, vscode.SymbolKind.Object, model.actions.line, hooks, last));
  }

  if (model.variants) {
    const variants = model.variants.variants.map((v) => {
      const keys = v.keys.map((k) => symbol(k.key, truncate(k.value, 60), vscode.SymbolKind.Field, k.line));
      const lastKey = v.keys.length ? v.keys[v.keys.length - 1].line : v.line;
      return symbol(v.name, `${v.keys.length}`, vscode.SymbolKind.Object, v.line, keys, lastKey);
    });
    const last = model.variants.variants.length
      ? (() => {
        const v = model.variants.variants[model.variants.variants.length - 1];
        return v.keys.length ? v.keys[v.keys.length - 1].line : v.line;
      })()
      : model.variants.line;
    children.push(symbol('variants', `${variants.length}`, vscode.SymbolKind.Object, model.variants.line, variants, last));
  }

  if (model.problems.length) {
    const items = model.problems.map((p) =>
      symbol(truncate(p.message, 100), p.severity, vscode.SymbolKind.Event, p.line));
    children.push(symbol('Problems', `${items.length}`, vscode.SymbolKind.Object, ent.line, items,
      model.problems[model.problems.length - 1].line));
  }

  const detail = `${ent.type}${ent.parent ? ` extends "${ent.parent}"` : ''}${ent.validType ? '' : ' (unknown type)'}`;
  const root = symbol(`"${ent.name}"`, detail, vscode.SymbolKind.Class, ent.line, children, lastLine);
  return [root];
}

/* --------------------------------------------------------------------- .ozmat */

function ozmatNodeDetail(n) {
  switch (n.type) {
    case 'texture': return `texture "${n.path || ''}"`;
    case 'constant': return `constant ${(n.color || [1, 1, 1, 1]).join(' ')}`;
    case 'multiply': return `multiply ${n.a || ''} ${n.b || ''}`;
    case 'normal': return `normal ${n.source || ''} ${n.strength === undefined ? 1 : n.strength}`;
    default: return String(n.type || '?');
  }
}

function ozmatChannelSuffix(ch) {
  return ch ? `.${ch}` : '';
}

function buildOzmatSymbols(model, document) {
  const lastLine = Math.max(0, document.lineCount - 1);
  const children = [];
  const materialLine = model.material ? model.material.line : (model.headerLine === null ? 0 : model.headerLine);

  const addGroup = (name, items, kind) => {
    if (!items.length) return;
    const start = Math.min(...items.map((it) => it.range.start.line));
    const end = Math.max(...items.map((it) => it.range.end.line));
    const group = symbol(name, `${items.length}`, kind || vscode.SymbolKind.Object, start, items, end);
    children.push(group);
  };

  if (model.nodes.length) {
    addGroup('Nodes', model.nodes.map((n) =>
      symbol(n.id, truncate(ozmatNodeDetail(n), 70), vscode.SymbolKind.Field, n.line)));
  }

  if (model.outputLines.length) {
    addGroup('Outputs', model.outputLines.map((o) => {
      const target = o.unset ? '(unset)' : `${o.source}${ozmatChannelSuffix(o.channel)}`;
      return symbol(o.gate, truncate(target, 70), vscode.SymbolKind.Field, o.line);
    }));
  }

  const bakeItems = [];
  if (model.bake && model.bake.line !== null) {
    bakeItems.push(symbol(`bake ${model.bake.width}x${model.bake.height}`, 'bake size',
      vscode.SymbolKind.Constant, model.bake.line));
  }
  if (model.hash) {
    bakeItems.push(symbol('hash', truncate(model.hash, 40), vscode.SymbolKind.Constant,
      model.hashLine === null ? materialLine : model.hashLine));
  }
  if (model.baked && model.baked.line !== null) {
    const b = model.baked;
    const detail = [b.diffuse || '-', b.normal || '-', b.emissive || '-'].join(' | ');
    bakeItems.push(symbol('baked', truncate(detail, 70), vscode.SymbolKind.Field, b.line));
  }
  if (bakeItems.length) addGroup('Bake', bakeItems);

  if (model.problems.length) {
    const items = model.problems.map((p) =>
      symbol(truncate(p.message, 100), p.severity, vscode.SymbolKind.Event, p.line));
    const start = Math.min(...items.map((it) => it.range.start.line));
    const end = Math.max(...items.map((it) => it.range.end.line));
    children.push(symbol('Problems', `${items.length}`, vscode.SymbolKind.Object, start, items, end));
  }

  const rootName = model.material ? `"${model.material.name}"` : '(unnamed material)';
  const rootDetail = `ozmat ${model.version}`;
  const root = new vscode.DocumentSymbol(
    rootName,
    rootDetail,
    vscode.SymbolKind.Class,
    new vscode.Range(0, 0, lastLine, 0),
    rangeFor(materialLine)
  );
  if (children.length) root.children = children;
  return [root];
}

/* ---------------------------------------------------------------------- .cfg */

function buildPawnSymbols(model) {
  const roots = [];
  if (model.root.entries.length) {
    const fields = model.root.entries.map((e) =>
      symbol(e.key, truncate(e.value, 60), vscode.SymbolKind.Field, e.line));
    roots.push(symbol('(root)', `${fields.length}`, vscode.SymbolKind.Object, model.root.line, fields,
      model.root.entries[model.root.entries.length - 1].line));
  }
  for (const section of model.sections) {
    const fields = section.entries.map((e) =>
      symbol(e.key, truncate(e.value, 60), vscode.SymbolKind.Field, e.line));
    const last = section.entries.length ? section.entries[section.entries.length - 1].line : section.line;
    roots.push(symbol(section.name || '(unnamed section)', `${fields.length}`, vscode.SymbolKind.Namespace, section.line, fields, last));
  }
  if (model.problems.length) {
    const items = model.problems.map((p) =>
      symbol(truncate(p.message, 100), p.severity, vscode.SymbolKind.Event, p.line));
    roots.push(symbol('Problems', `${items.length}`, vscode.SymbolKind.Object, 0, items,
      model.problems[model.problems.length - 1].line));
  }
  return roots;
}

function buildSymbols(model, document) {
  if (!model) return [];
  if (model.kind === 'ozpawn') return buildPawnSymbols(model);
  if (model.kind === 'ozmat') return buildOzmatSymbols(model, document);
  return buildOzlsSymbols(model, document);
}

module.exports = { buildSymbols };
