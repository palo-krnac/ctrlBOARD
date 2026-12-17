# Doplnky

Doplnok je váš vlastný program, ktorý pracuje s doskou otvorenou v ctrlBOARDe. Môže byť napísaný v čomkoľvek,
čo sa dá spustiť na príkazovom riadku (Python, Node.js, PowerShell, skompilovaný program). S doskou sa rozpráva
cez **MCP** – tie isté nástroje, ktoré používajú AI agenti a `ctrlboard-cli mcp`. Čo doplnok zmení, sa hneď
ukáže na doske a dá sa vrátiť späť (Ctrl+Z).

Doplnky sa spravujú v **Nástroje → Doplnky → Správca doplnkov…**. Nainštalované doplnky sú v tom istom
menu a spúšťajú sa jedným kliknutím. Ich výpis (chybový výstup) sa ukáže v okne správcu.

## Čo je doplnok

Priečinok so súborom `plugin.json` a so súbormi programu:

```json
{
  "id": "board-stamp",
  "name": "Board Stamp",
  "description": "Napíše na potlač meno dosky a dnešný dátum.",
  "version": "1.0",
  "author": "Meno",
  "command": ["python3", "stamp.py"],
  "command_windows": ["python", "stamp.py"]
}
```

- `id` – písmená, číslice, bodky, pomlčky a podčiarkovníky; je to aj meno priečinka po inštalácii.
- `command` – program a jeho argumenty (pole alebo jeden reťazec). Slovo, ktoré je menom súboru doplnku
  (`stamp.py`, `bin/tool`), sa doplní na úplnú cestu; ostatné (`python3`, `node`) sa hľadajú v PATH.
- `command_windows`, `command_macos`, `command_linux` – príkaz pre daný systém, ak sa líši.
- Doplnok sa spúšťa v svojom priečinku; premenné prostredia `CTRLBOARD_PLUGIN` (id) a
  `CTRLBOARD_PLUGIN_FOLDER` (priečinok).

## Ako sa doplnok rozpráva s doskou

Doplnok píše na **štandardný výstup** jednu požiadavku JSON-RPC 2.0 na riadok a na **štandardnom vstupe**
dostane jednu odpoveď na riadok. Najprv `initialize`, potom `tools/list` (zoznam nástrojov s popisom) a
`tools/call`. Na **chybový výstup** píše, čo má vidieť používateľ. Keď doplnok skončí, okno ukáže jeho
návratový kód.

```python
import json, sys

def call(i, method, params):
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": i, "method": method, "params": params}) + "\n")
    sys.stdout.flush()
    return json.loads(sys.stdin.readline())

call(1, "initialize", {})
info = call(2, "tools/call", {"name": "board_info", "arguments": {}})
print(info["result"]["content"][0]["text"][:200], file=sys.stderr)
```

Celý príklad je v [examples/plugins/board-stamp](../examples/plugins/board-stamp). Doplnok sa dá vyskúšať aj
bez okna: `ctrlboard-cli mcp` má na vstupe a výstupe to isté.

## Inštalácia a bezpečnosť

- **Inštalovať z priečinka…** skopíruje priečinok doplnku do priečinka doplnkov (Otvoriť priečinok
  doplnkov). Novšia verzia nahradí staršiu.
- Doplnok je program, ktorý beží s vašimi právami. Pred prvým spustením sa ctrlBOARD opýta; voľba „pri tejto
  verzii sa už nepýtať“ platí, kým sa `plugin.json` nezmení.
- Iný priečinok doplnkov určí premenná prostredia `CTRLBOARD_PLUGINS`.
