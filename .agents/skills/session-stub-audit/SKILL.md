---
name: session-stub-audit
description: >
  Prüft die Änderungen einer Code-Session (uncommitted Diff, neue Dateien oder letzte
  Commits) auf Stubs, Placeholder, nicht ausformulierte Funktionen, TODO/FIXME-Reste,
  No-op-Scaffolds und Dead Code. Verwenden, wenn nach einer längeren Arbeits- oder
  Agent-Session die eigenen Änderungen auf unfertige Stellen kontrolliert werden sollen
  – typische Formulierungen: „Session prüfen“, „Stubs finden“, „Placeholder suchen“,
  „Dead Code in meinen Änderungen“, „was ist noch nicht implementiert“, „unfertige
  Funktionen im Diff“. Nicht verwenden für allgemeines Code-Review, Bugsuche,
  Refactoring-Planung, Implementierung fehlender Features oder die Prüfung von Doku
  und Assets.
---

# Session-Stub-Audit

## Zweck

Nach längeren Sessions (besonders mit Agenten) bleiben regelmäßig unfertige Stellen
im Diff: Funktionen ohne echten Rumpf, `return false;`-Platzhalter, No-op-Scaffolds,
auskommentierter Code und verwaiste Symbole. Dieser Skill prüft gezielt die
Sessionänderungen auf solche Stellen, trennt echte Lücken von absichtlichen
Phasen-Scaffolds und liefert einen belegten Befund pro Fundstelle.

## Wann anwenden

Auslöser:

- Kontrolle des eigenen Session-Diffs vor dem Commit oder vor der Übergabe.
- Fragen wie „Sind in meinen Änderungen noch Stubs/Placeholder?“
- Verdacht auf Dead Code, der in dieser Session entstanden oder stehen geblieben ist.
- Nach einer langen Agenten-Session, wenn viele Dateien geändert wurden.

Nicht anwenden:

- Allgemeines Code-Review (Lesbarkeit, Architektur, Performance) ohne Stub-/Dead-Code-Fokus.
- Reine Fehlersuche an bekanntem Fehlverhalten.
- Implementieren oder Entfernen der Funde, wenn nicht ausdrücklich gewünscht.
- Prüfung von Doku-, Asset- oder Vendor-Dateien (nur als Kontext, nicht als Fund).

## Anleitung

1. **Umfang festlegen.** Nur die Sessionänderungen betrachten: `git status --short`,
   `git diff --stat HEAD`, `git diff HEAD`, bei Bedarf die letzten Commits der Session.
   Untracked Dateien einschließen. Vendor-/Generat-/Build-Ordner ausschließen.
2. **Raster anwenden.** Die Muster aus [`checklist.md`](./checklist.md) über die
   geänderten Dateien laufen lassen. Immer den Diff-Kontext lesen, nicht nur den Treffer.
3. **Jeden Treffer triagieren.** Kategorie aus der Checkliste vergeben: echter Stub,
   dokumentierter Phasen-Scaffold, legitimer No-op, Dead Code oder False Positive.
   Begründung anhand von Code und Aufrufstellen, nicht nur anhand des Kommentars.
4. **Dead Code verifizieren.** Vor einem Dead-Code-Befund nach Aufrufen suchen
   (gleiche und andere Dateien, auch Callbacks, Interfaces, Reflection, Tests). Nur
   melden, was nach dieser Prüfung wirklich unerreichbar oder ungenutzt ist.
5. **Befundbericht erstellen.** Format aus der Checkliste: Schweregrad, Datei:Zeile,
   Kategorie, Beleg/Snippet, Auswirkung, konkreter nächster Schritt. Keine Funde
   erfinden; unbelegte Verdachtsfälle als „zu prüfen“ markieren.
6. **Nur auf Wunsch ändern.** Standardmäßig nur berichten. Wenn der Nutzer das
   Bereinigen verlangt, zuerst Befund bestätigen, dann Fix oder Entfernung umsetzen
   und Build/Tests erneut laufen lassen.

## Ressourcen

- [`checklist.md`](./checklist.md) – Suchmuster, Ausschlüsse, Triage-Kategorien,
  Dead-Code-Prüfung und Berichtsvorlage. Vor jedem Lauf einmal heranziehen.
