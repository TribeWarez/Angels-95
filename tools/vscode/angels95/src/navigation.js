'use strict';

// Pure cursor -> component classification for .ozls Jump to Definition and
// Jump to Documentation. No `vscode` dependency so the smoke test can exercise
// it headlessly.

const D = require('./data');

// Stat keys whose (comma-separated) value names another entity def.
const STAT_DEF_REFS = new Set([
  'drop_def', 'starting_weapon', 'requires', 'target',
  'sector', 'next', 'objectives', 'missions', 'sectors',
  'allowed_spawn_pawns', 'allowed_weapons', 'game'
]);
const STAT_WORLD_REFS = new Set(['world']);

const ACTION_DEF_OPS = new Set(['spawn_pawn', 'grant_item', 'spawn_pickup', 'emit_event', 'objective']);
const ACTION_WORLD_OPS = new Set(['change_world']);

const HEADER_KEYWORDS = new Set(['entity', 'extends']);
const BLOCK_KEYWORDS = new Set(['stats', 'actions', 'variants']);
const TOKEN_RE = /\$?[A-Za-z_][A-Za-z0-9_.-]*/g;

let lastHover = null;

function setLastHover(entry) {
  lastHover = entry ? Object.assign({}, entry) : null;
}

function getLastHover() {
  return lastHover;
}

function tokenAt(lineText, character) {
  TOKEN_RE.lastIndex = 0;
  let m;
  while ((m = TOKEN_RE.exec(lineText)) !== null) {
    const start = m.index;
    const end = start + m[0].length;
    if (character >= start && character <= end) return { word: m[0], start, end };
    if (start > character) break;
  }
  return null;
}

function make(id, kind, word, ref, fallbackId) {
  return {
    id,
    kind,
    word,
    ref: ref || null,
    fallbackId: fallbackId || null
  };
}

function statRefFor(key, word) {
  if (STAT_DEF_REFS.has(key)) return { kind: 'def', name: word };
  if (STAT_WORLD_REFS.has(key)) return { kind: 'world', name: word };
  return null;
}

function classifyWord(model, lineIndex, lineText, character) {
  const tok = tokenAt(lineText, character);
  if (!tok) return null;
  const word = tok.word;
  const ent = model && model.entity;
  const eq = lineText.indexOf('=');
  const beforeEq = eq >= 0 && character <= eq;

  // --- entity header -------------------------------------------------
  if (ent && ent.line === lineIndex) {
    if (word === 'entity') return make('keyword:entity', 'keyword', word);
    if (word === 'extends') {
      // `extends` itself is the inheritance keyword; F12 / command should still
      // jump to the parent def (while the hover docs link stays on `extends`).
      return make('keyword:extends', 'keyword', word,
        ent.parent ? { kind: 'def', name: ent.parent } : null, `type:${ent.type}`);
    }
    if (ent.parent && word === ent.parent) {
      return make(`def:${word}`, 'def', word, { kind: 'def', name: word }, `type:${ent.type}`);
    }
    if (word === ent.name) {
      return make(`def:${word}`, 'def', word, { kind: 'def', name: word }, `type:${ent.type}`);
    }
    if (word === ent.type || D.ENTITY_TYPES.has(word)) return make(`type:${word}`, 'type', word);
  }

  // --- actions --------------------------------------------------------
  if (model && model.actions) {
    const hookDecl = model.actions.hooks.find((h) => h.line === lineIndex);
    if (hookDecl && word === hookDecl.name) return make(`hook:${hookDecl.name}`, 'hook', word);

    const body = model.actions.hooks.find((h) =>
      h.body && h.body.some((b) => b.line === lineIndex));
    if (body) {
      const trimmed = lineText.trim();
      const first = trimmed.split(/\s+/)[0] || '';
      const labelMatch = /^([A-Za-z_][A-Za-z0-9_]*)\s*:(?!:)/.exec(trimmed);
      if (labelMatch && word === labelMatch[1]) return make('keyword:label', 'label', word);
      if (first === word && D.OPCODES.has(word)) return make(`opcode:${word}`, 'opcode', word);
      if (D.OPCODES.has(word)) return make(`opcode:${word}`, 'opcode', word);
      if (word.startsWith('$')) return make(`variable:${word}`, 'variable', word);
      if (/^on_[A-Za-z0-9_]+$/.test(word)) return make(`hook:${word}`, 'hook', word);
      if (ACTION_DEF_OPS.has(first) && word !== first) {
        return make(`def:${word}`, 'def', word, { kind: 'def', name: word }, 'keyword:opcode');
      }
      if (ACTION_WORLD_OPS.has(first) && word !== first) {
        return make(`world:${word}`, 'world', word, { kind: 'world', name: word }, `opcode:${first}`);
      }
      if ((first === 'goto' || first === 'jump') && word !== first) {
        return make('keyword:label', 'label', word, { kind: 'label', name: word }, `opcode:${first}`);
      }
      if (D.HOOK_DOCS[word]) return make(`hook:${word}`, 'hook', word);
      if (D.STAT_DOCS[word]) return make(`stat:${word}`, 'stat', word);
    }
  }

  // --- stats block ----------------------------------------------------
  if (model && model.stats) {
    const stat = model.stats.entries.find((e) => e.line === lineIndex);
    if (stat) {
      if (word === stat.key || beforeEq) return make(`stat:${stat.key}`, 'stat', word);
      const ref = statRefFor(stat.key, word);
      if (ref) {
        if (ref.kind === 'def') {
          return make(`def:${word}`, 'def', word, ref, `stat:${stat.key}`);
        }
        return make(`world:${word}`, 'world', word, ref, `stat:${stat.key}`);
      }
      if (D.ENTITY_TYPES.has(word)) return make(`type:${word}`, 'type', word);
      return make(`stat:${stat.key}`, 'stat', word);
    }
  }

  // --- top-level properties -------------------------------------------
  if (model) {
    const prop = model.properties.find((p) => p.line === lineIndex);
    if (prop) return make(`top:${prop.key}`, 'top', word);
  }

  // --- block keywords / generic fallbacks -----------------------------
  if (BLOCK_KEYWORDS.has(word)) return make(`keyword:${word}`, 'keyword', word);
  if (HEADER_KEYWORDS.has(word)) return make(`keyword:${word}`, 'keyword', word);
  if (word.startsWith('$')) return make(`variable:${word}`, 'variable', word);
  if (D.OPCODES.has(word)) return make(`opcode:${word}`, 'opcode', word);
  if (D.ENTITY_TYPES.has(word)) return make(`type:${word}`, 'type', word);
  if (D.TOP_KEYS.has(word)) return make(`top:${word}`, 'top', word);
  if (D.HOOK_DOCS[word] || /^on_[A-Za-z0-9_]+$/.test(word)) return make(`hook:${word}`, 'hook', word);
  if (D.STAT_DOCS[word]) return make(`stat:${word}`, 'stat', word);
  const prefix = Object.keys(D.STAT_PREFIXES).find((p) => word.startsWith(p));
  if (prefix) return make(`stat:${word}`, 'stat', word);
  return null;
}

module.exports = {
  tokenAt,
  classifyWord,
  setLastHover,
  getLastHover,
  STAT_DEF_REFS,
  STAT_WORLD_REFS,
  ACTION_DEF_OPS,
  ACTION_WORLD_OPS
};
