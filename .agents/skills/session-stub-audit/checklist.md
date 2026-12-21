# Checkliste: Session-Stub-Audit

## 1. Umfang erfassen

```bash
git status --short
git diff --stat HEAD
git diff HEAD
# nur wenn die Session schon committet ist:
git log --oneline -n 5
git diff HEAD~N --stat
```

- Untracked Dateien separat auflisten (`git ls-files --others --exclude-standard`).
- Scope auf die geänderten Code-Dateien begrenzen.
- Immer ausschließen: `.git/`, `node_modules/`, `vendor/`, `build*/`, `dist/`,
  generierte Dateien sowie eingebundene Fremdbibliotheken (z. B. `miniz/`, `raygui/`,
  `plmpeg/`). Treffer dort nur als Kontext nennen, nie als Fund.

## 2. Suchmuster

Case-insensitive über die geänderten Dateien:

```bash
grep -nEi 'TODO|FIXME|XXX|HACK|STUB|SCAFFOLD|PLACEHOLDER|DUMMY|NO-?OP|NOT IMPLEMENTED|UNIMPLEMENTED|FOR NOW|LATER|PHASE [0-9]' <dateien>
grep -nE '\(void\)[a-zA-Z_]|return (false|true|nullptr|0|NULL|\{\});\s*(//|/\*)' <dateien>
grep -nE '\{[[:space:]]*\}|//[[:space:]]*(TODO|for now|later|placeholder|stub)' <dateien>
```

Zusätzlich gezielt prüfen:

- Funktionen mit leerem Rumpf oder nur einem Default-Return.
- Parameter/Variablen, die nur per `(void)x` „benutzt“ werden.
- Auskommentierte Codeblöcke (mehr als eine Zeile, codeartig).
- Symbole/Funktionen, die neu hinzugekommen sind, aber nirgends aufgerufen werden.
- Immer gleiche Fallback-Zweige oder „stale“ Kommentare, die alten Zustand beschreiben.
- Tests, die nur `EXPECT_TRUE(true)` oder `return;` enthalten.

## 3. Triage-Kategorien

| Kategorie | Erkennungsmerkmal | Umgang |
|---|---|---|
| **Echter Stub / Placeholder** | Funktion liefert nur Default, täuscht erfolgreiche Ausführung vor, `TODO` ohne Ticket/Kontext, UI zeigt Platzhalter | Melden, Schweregrad hoch/mittel |
| **Dokumentierter Phasen-Scaffold** | Explizit als `SCAFFOLD (Phase N)`/No-op gekennzeichnet, Aufrufer wissen davon, kein falsches Erfolgsversprechen | Als bewusst markieren, nicht als Bug zählen |
| **Legitimer No-op** | Absichtliches Ignorieren (z. B. gleiches Element, deaktiviertes Feature mit Kommentar, Schutz bei ungültigem Zustand) | Kein Fund oder niedrige Prio |
| **Dead Code** | Nach Aufruf-/Referenzsuche nicht erreichbar oder ungenutzt; verwaiste Zweige/Kommentare | Melden mit Nachweis der Suche |
| **False Positive** | Nur Kommentar erwähnt „placeholder“, Vendor-Code, Test-Fixture, Doku | Ausschließen und kurz notieren |

Wichtig: Ein Kommentar wie „placeholder“ ist kein Beweis für einen Defekt – und ein
fehlender Kommentar ist kein Beweis für fertigen Code. Den Rumpf und die Aufrufer lesen.

## 4. Dead Code verifizieren

1. Symbolname in der ganzen Codebasis suchen (inkl. Header, Tests, Skripte, Configs).
2. Aufruf über Funktionszeiger, Callbacks, Interfaces, Reflection oder Makros prüfen.
3. Bei Zweigen: Bedingung und erreichbare Zustände prüfen; nicht nur nach Text suchen.
4. Öffentliche API nur dann als tot melden, wenn keine internen/externen Nutzer sichtbar sind
   und der Nutzer bestätigt, dass keine externen Konsumenten existieren.
5. Auch prüfen, ob der „tote“ Code nicht eigentlich der noch fehlende Pfad ist
   (z. B. deaktivierter Branch, der auf eine Implementierung wartet).

## 5. Befundbericht

```markdown
## Session-Stub-Audit (Scope: <Diff/Commits/Dateien>)

### Zusammenfassung
- Geprüft: <n> Dateien, <m> Treffer
- Echte Stubs: <a> | Phasen-Scaffolds: <b> | Dead Code: <c> | False Positives: <d>

### Befunde
| Schweregrad | Datei:Zeile | Kategorie | Beleg | Nächster Schritt |
|---|---|---|---|---|
| Hoch | `Source/Foo.cpp:42` | Echter Stub | `return false; // TODO` | Implementieren oder als TODO mit Ticket markieren |

### Bewusst / kein Fund
- `<Datei:Zeile>` – <Begründung, z. B. dokumentierter Phase-0-Scaffold>

### Nicht verifiziert
- <Verdachtsfall + was zur Klärung fehlt>
```

Schweregrade: **Hoch** = Funktion täuscht Verhalten vor oder bricht Kernpfad;
**Mittel** = unfertige Funktion in genutztem Pfad, klar toter Code mit Risiko;
**Niedrig** = aufgeräumte Reste, Kommentar-TODOs ohne akuten Funktionsverlust.

## 6. Referenzbeispiele aus der Praxis

- `SCAFFOLD (Phase 0) … no-op stub` in Header + `(void)…; // referenced; no-op for now`
  in `.cpp`: dokumentierter Phasen-Scaffold, aber im Bericht als offene Lücke führen.
- `int unusedSelection = 0;` nur an eine Funktion durchgereicht: Kandidat für Dead Code,
  erst nach Suche aller Nutzer bewerten.
- UI-/Renderer-Ausgabe „placeholder in use“ mit Retry-Log: bewusster Fallback, kein Stub,
  solange der Retry-Pfad wirklich läuft.
- Treffer in `miniz.h`, `raygui.h`, `plmpeg.h`: Vendor-Code, immer ausschließen.
