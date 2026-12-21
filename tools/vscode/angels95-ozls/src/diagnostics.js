'use strict';

const vscode = require('vscode');

const SEVERITY = {
  error: vscode.DiagnosticSeverity.Error,
  warning: vscode.DiagnosticSeverity.Warning,
  info: vscode.DiagnosticSeverity.Information
};

function collect(model) {
  if (!model || !model.problems) return [];
  const isMaterial = model.kind === 'ozmat';
  const base = isMaterial ? 'ozmat' : model.kind === 'ozpawn' ? 'ozpawn' : 'ozls';
  return model.problems.map((p) => {
    const line = Math.max(0, p.line | 0);
    const range = new vscode.Range(line, 0, line, Number.MAX_SAFE_INTEGER);
    const d = new vscode.Diagnostic(range, p.message, SEVERITY[p.severity] || vscode.DiagnosticSeverity.Warning);
    d.source = isMaterial ? 'Angels95 Material Graph' : 'Angels95 LightningScript';
    if (p.severity === 'error') d.code = `${base}-error`;
    else if (p.severity === 'info') d.code = `${base}-note`;
    else d.code = `${base}-warning`;
    return d;
  });
}

module.exports = { collect };
