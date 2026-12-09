# Gives the pins of the symbols in boards made earlier their types (see pintypes.py).
#   python3 retype.py ../ctrl32-eval-s3.ctrlboard ...
import json, re, sys
from pintypes import pin_type


def retype(sheet):
    changed = 0
    for part in sheet.get('symbols', []):
        reference = part.get('reference', '')
        if reference.startswith('#'):
            continue  # power symbols keep what they are
        prefix = re.match(r'[A-Za-z]+', reference)
        prefix = prefix.group(0) if prefix else 'U'
        for pin in part['symbol']['pins']:
            kind = pin_type(part['symbol']['name'], pin.get('name', ''), prefix)
            if pin.get('type') != kind:
                pin['type'] = kind
                changed += 1
    for box in sheet.get('sheets', []):
        changed += retype(box['schematic'])
    return changed


for path in sys.argv[1:]:
    with open(path) as file:
        text = file.read()
    board = json.loads(text)
    count = retype(board['schematic'])
    with open(path, 'w') as file:
        json.dump(board, file, indent=1 if text.startswith('{\n ') else None, ensure_ascii=False)
        file.write('\n')
    print(path, count)
