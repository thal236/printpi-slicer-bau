# pp8: Filamentwechsel je Schicht an Druckern mit mehreren Düsen, gemischte Düsengrößen an H3C/P3C

Stand: begonnen (Entwurf, Pull Request gegen `claude/pp7`). Noch nichts gebaut und nichts belegt; **nichts am Drucker
geprüft**. Dieser Bericht wird mit jedem Teilschritt ergänzt.

Teile des Auftrags:

1. Filamentwechsel ab einer Schicht (`--ereignisse`, Typ `ToolChange`) an H2C, H2D, H2D Pro, X2D, H3C, P3C, mit und
   ohne `--duesen`.
2. Verschiedene Düsengrößen samt eigener Schichthöhe je Düse an H3C und P3C (`"modus": "mehrdurchmesser"`).
3. Mehrere Ereignisse, Pause und Wechsel in derselben Schicht, Wechsel in einem Höhenbereich, Wechsel mit variabler
   Schichthöhe.
