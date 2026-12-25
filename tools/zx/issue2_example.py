#!/usr/bin/env python3
"""The example examples/zx-spectrum/zx-spectrum-issue-2: the original board of the Sinclair ZX Spectrum 48K, Issue Two (1982),
redrawn in KiCad by V. Messina (github.com/efa/ZXSpectrumDocs, GPL-2.0): parts, their places and the print. That project
has no tracks and no schematic.

    python3 tools/zx/issue2_example.py <ctrlboard-cli> <ZXSpectrumDocs> <kicad-packages3D> [output folder]
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from sizif_example import Agent  # noqa: E402

# What the parts are. The KiCad file has the names of their footprints for values. Only what is written in the
# Spectrum's service documents; the others are left without a value.
PARTS = {'IC1': 'ULA (Ferranti)', 'IC2': 'Z80A', 'IC3': '74LS157', 'IC4': '74LS157', 'IC5': 'ROM 16K', 'IC14': 'LM1889N',
         'TR3': 'ZTX313', 'TR4': 'ZTX650', 'TR5': 'ZTX213', 'REG': '7805'}
PARTS.update({f'IC{n}': '4116' for n in range(6, 14)})
PARTS.update({f'IC{n}': '4532' for n in range(15, 23)})


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    cli, source, models = (os.path.abspath(p) for p in sys.argv[1:4])
    out = os.path.abspath(sys.argv[4] if len(sys.argv) > 4 else os.path.join(HERE, '..', '..', 'examples', 'zx-spectrum'))
    os.makedirs(out, exist_ok=True)
    board = os.path.join(out, 'zx-spectrum-issue-2.ctrlboard')
    project = os.path.join(source, 'ZX_Spectrum_i2', 'ZX_Spectrum_i2.kicad_pro')
    subprocess.run([cli, 'import-project', project, '-o', board], check=True, env=dict(os.environ, KICAD10_3DMODEL_DIR=models))
    agent = Agent(cli)
    agent.call('board_open', path=board)
    for part in agent.call('footprint_list')['footprints']:
        if part['value'] == part.get('footprint', part.get('name')) or part['reference'] in PARTS:
            agent.call('footprint_update', reference=part['reference'], value=PARTS.get(part['reference'], ''))
    agent.call('board_save', path=board)
    shutil.copy(os.path.join(source, 'LICENSE'), os.path.join(out, 'LICENSE-GPL-2.0.txt'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
