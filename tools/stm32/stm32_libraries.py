#!/usr/bin/env python3
"""Libraries of the STM32 microcontrollers from the KiCad 10 libraries: a library of symbols for each series
(fab_STM32_F4, fab_STM32_H7, ...) and one of the packages they use, with the 3D models (fab_STM32_packages).

    python3 tools/stm32/stm32_libraries.py <ctrlboard-cli> <kicad-symbols> <kicad-footprints> <models cache>

<kicad-symbols> and <kicad-footprints> are checkouts of KiCad 10's libraries (github.com/deepin-community mirrors
them: kicad-symbols, kicad-footprints); the STEP files of the packages are fetched from kicad-packages3d 10.0.0
once into the models cache. The symbols, footprints and models are KiCad's (CC-BY-SA 4.0 with the exception for
designs); ST's datasheets are linked from each part.
"""
import glob
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.join(HERE, '..', '..')
MODELS = 'https://raw.githubusercontent.com/deepin-community/kicad-packages3d/53e881c42ba93fdd041b9d1e5dc495a0f5214457/'
LICENSE = 'CC-BY-SA-4.0 with the KiCad library exception for designs'
SOURCE = 'KiCad 10 libraries (kicad-symbols, kicad-footprints, kicad-packages3D)'


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    cli, symbols, footprints, cache = sys.argv[1:5]
    os.makedirs(cache, exist_ok=True)
    out = os.path.join(REPO, 'libraries', 'ctrlLIBRARY')
    index = {}
    for line in open(os.path.join(REPO, 'tools', 'oh', 'kicad-packages3D-files.txt')):
        line = line.strip()
        index[os.path.basename(line).lower()] = line
    series = sorted(glob.glob(os.path.join(symbols, 'MCU_ST_STM32*.kicad_symdir')))
    used = {}  # footprint "Lib:Name" -> its file
    with tempfile.TemporaryDirectory() as work:
        for folder in series:
            name = 'fab_STM32_' + os.path.basename(folder)[len('MCU_ST_STM32'):-len('.kicad_symdir')]
            raw = os.path.join(work, name + '.ctrllib')
            subprocess.run([cli, 'convert-kicad', folder, '-o', raw, '--field', 'manufacturer=STMicroelectronics',
                            '--field', 'license=' + LICENSE, '--field', 'source=' + SOURCE], check=True, stdout=subprocess.DEVNULL)
            lib = json.load(open(raw))
            for text in glob.glob(os.path.join(folder, '*.kicad_sym')):
                for fp in re.findall(r'\(property "Footprint" "([^"]+)"', open(text, encoding='utf-8').read()):
                    if ':' in fp:
                        used[fp] = os.path.join(footprints, fp.split(':')[0] + '.pretty', fp.split(':')[1] + '.kicad_mod')
            # The symbols alone: their packages are in fab_STM32_packages.
            lib['footprints'] = []
            with open(os.path.join(out, name + '.ctrllib'), 'w', encoding='utf-8') as f:
                json.dump(lib, f, ensure_ascii=False, separators=(',', ':'))
            print(f'{name}: {len(lib["symbols"])} symbols')
        # The packages and their models.
        pretty = os.path.join(work, 'packages.pretty')
        os.makedirs(pretty)
        missing = []
        for fp, path in sorted(used.items()):
            if not os.path.exists(path):
                missing.append(fp)
                continue
            text = open(path, encoding='utf-8').read()
            with open(os.path.join(pretty, os.path.basename(path)), 'w', encoding='utf-8') as f:
                f.write(text)
            for model in re.findall(r'\(model\s+"?([^"\s()]+)', text):
                stem = os.path.splitext(os.path.basename(model))[0] + '.step'
                target = os.path.join(cache, stem)
                if os.path.exists(target) or stem.lower() not in index:
                    continue
                try:
                    with urllib.request.urlopen(MODELS + index[stem.lower()], timeout=120) as r:
                        data = r.read()
                    with open(target, 'wb') as f:
                        f.write(data)
                except Exception as error:
                    print(f'  model {stem}: {error}')
        # Packages KiCad draws without a model (most BGA and WLCSP of ST): made from the footprint by gen_packages.py.
        lacking = []
        for fp, path in sorted(used.items()):
            if not os.path.exists(path):
                continue
            models = [os.path.splitext(os.path.basename(m))[0] + '.step' for m in re.findall(r'\(model\s+"?([^"\s()]+)', open(path, encoding='utf-8').read())]
            if not models or not any(os.path.exists(os.path.join(cache, m)) for m in models):
                lacking.append(path)
        made = os.path.join(work, 'made')
        if lacking:
            subprocess.run([sys.executable, '-I', os.path.join(HERE, 'gen_packages.py'), *lacking, '-o', made], check=True, stdout=subprocess.DEVNULL)
        subprocess.run([cli, 'convert-kicad', pretty, '-o', os.path.join(out, 'fab_STM32_packages.ctrllib'), '--models', cache,
                        '--models', made,
                        '--field', 'license=' + LICENSE, '--field', 'source=' + SOURCE], check=True, stdout=subprocess.DEVNULL)
        lib = json.load(open(os.path.join(out, 'fab_STM32_packages.ctrllib')))
        print(f'fab_STM32_packages: {len(lib["footprints"])} footprints, {sum(1 for f in lib["footprints"] if f.get("model"))} with 3D')
        for fp in missing:
            print(f'  footprint not in KiCad: {fp}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
