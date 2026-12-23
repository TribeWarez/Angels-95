'use strict';

// Project build/run helpers for the Angels95 VS Code extension.
//
// The floating Build button invokes the repo's `build.cmd` (no args by
// default; `angels95.build.args` can pass e.g. `fast debug`). After a
// successful build the floating Start Game button launches the assembled
// `System/Angels95.exe` with the repo root as cwd (matching System/run.bat).

const fs = require('fs');
const path = require('path');
const cp = require('child_process');

function folderPath(folder) {
  if (!folder) return '';
  if (typeof folder === 'string') return folder;
  if (folder.uri && typeof folder.uri.fsPath === 'string') return folder.uri.fsPath;
  if (typeof folder.fsPath === 'string') return folder.fsPath;
  return '';
}

/** First workspace folder that contains build.cmd, or null. */
function findBuildRoot(folders, opts) {
  const exists = (opts && opts.existsSync) || fs.existsSync;
  for (const folder of Array.isArray(folders) ? folders : []) {
    const dir = folderPath(folder);
    if (!dir) continue;
    if (exists(path.join(dir, 'build.cmd'))) return dir;
  }
  return null;
}

/** Split a configured argument string, preserving quoted arguments. */
function splitArgs(text) {
  const out = [];
  if (!text) return out;
  const re = /"([^"]*)"|'([^']*)'|(\S+)/g;
  let m;
  while ((m = re.exec(String(text))) !== null) {
    const v = m[1] !== undefined ? m[1] : m[2] !== undefined ? m[2] : m[3];
    if (v !== '') out.push(v);
  }
  return out;
}

/** Path of the assembled game executable produced by build.cmd. */
function gameExecutablePath(root, platform) {
  const exe = (platform || process.platform) === 'win32' ? 'Angels95.exe' : 'Angels95';
  return path.join(root, 'System', exe);
}

function quoteWindowsArg(s) {
  return '"' + String(s).replace(/"/g, '""') + '"';
}

/**
 * Build the cmd.exe command line for build.cmd. Exported so the quoting can
 * be unit-tested (paths with spaces, arguments with spaces/flags).
 */
function windowsBuildCommand(script, args) {
  const parts = [quoteWindowsArg(script)];
  for (const arg of args || []) {
    const s = String(arg);
    parts.push(/[\s"&|<>^()]/.test(s) ? quoteWindowsArg(s) : s);
  }
  return parts.join(' ');
}

/** Spawn build.cmd in `root`; returns the ChildProcess. */
function spawnBuild(root, args, opts) {
  const script = path.join(root, 'build.cmd');
  const options = Object.assign({ cwd: root, windowsHide: true }, opts || {});
  const list = args || [];
  if (process.platform === 'win32') {
    const comspec = process.env.ComSpec || 'cmd.exe';
    // /s strips the outer quote pair so a script path containing spaces still
    // resolves to a single quoted command.
    const cmdLine = '"' + windowsBuildCommand(script, list) + '"';
    return cp.spawn(comspec, ['/d', '/s', '/c', cmdLine], Object.assign({}, options, {
      windowsVerbatimArguments: true
    }));
  }
  return cp.spawn(script, list, options);
}

/** Launch System/Angels95[.exe] detached, cwd = repo root. */
function launchGame(root, args, opts) {
  const exe = gameExecutablePath(root);
  if (!fs.existsSync(exe)) {
    const err = new Error(`Angels95 executable not found: ${exe}`);
    err.code = 'ENOGAME';
    throw err;
  }
  const options = Object.assign({ cwd: root, detached: true, stdio: 'ignore' }, opts || {});
  const child = cp.spawn(exe, args || [], options);
  if (typeof child.unref === 'function') child.unref();
  return child;
}

module.exports = {
  folderPath,
  findBuildRoot,
  splitArgs,
  gameExecutablePath,
  windowsBuildCommand,
  spawnBuild,
  launchGame
};
