#!/usr/bin/env python3
"""The example examples/zx-spectrum: the ZX Spectrum clone Sizif-512 rev. E1 (Eugene Lozovoy, MIT) from its KiCad project.

    python3 tools/zx/sizif_example.py <ctrlboard-cli> <zx-sizif-512> <kicad-packages3D> [output folder]

<zx-sizif-512>      a clone of github.com/UzixLS/zx-sizif-512
<kicad-packages3D>  the STEP models of KiCad 10
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


class Agent:
    """Speaks with ctrlboard-cli mcp."""

    def __init__(self, cli):
        self.run = subprocess.Popen([cli, 'mcp'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.count = 0
        self.ask('initialize', {'protocolVersion': '2024-11-05', 'capabilities': {}, 'clientInfo': {'name': 'sizif_example', 'version': '1'}})

    def ask(self, method, params):
        self.count += 1
        self.run.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.count, 'method': method, 'params': params}) + '\n')
        self.run.stdin.flush()
        return json.loads(self.run.stdout.readline())

    def call(self, tool, **arguments):
        answer = self.ask('tools/call', {'name': tool, 'arguments': arguments})
        if 'error' in answer or answer['result'].get('isError'):
            raise RuntimeError(tool + ': ' + json.dumps(answer)[:500])
        return answer['result'].get('structuredContent')


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    cli, source, models = (os.path.abspath(p) for p in sys.argv[1:4])
    out = sys.argv[4] if len(sys.argv) > 4 else os.path.join(HERE, '..', '..', 'examples', 'zx-spectrum')
    os.makedirs(out, exist_ok=True)
    board = os.path.join(os.path.abspath(out), 'sizif-512.ctrlboard')
    project = os.path.join(source, 'pcb', 'rev.E1', 'sizif512.kicad_pro')

    # The power socket J1 names a model of a library that is not there; KiCad has one for its very footprint.
    copy = os.path.join(out, 'import')
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(os.path.dirname(project), copy)
    pcb = os.path.join(copy, 'sizif512.kicad_pcb')
    text = open(pcb, encoding='utf-8').read()
    at = text.index('(model "${MYLIBPATH}/smisioto/walter/conn_misc.3dshapes/dc_socket.wrl"')
    end = text.index('\n    )', at) + 6
    text = text[:at] + '(model "${KICAD10_3DMODEL_DIR}/Connector_BarrelJack.3dshapes/BarrelJack_Horizontal.step"\n      (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0))\n    )' + text[end:]
    open(pcb, 'w', encoding='utf-8').write(text)
    environment = dict(os.environ, KICAD10_3DMODEL_DIR=models)
    subprocess.run([cli, 'import-project', os.path.join(copy, 'sizif512.kicad_pro'), '-o', board], check=True, env=environment)
    shutil.rmtree(copy)

    agent = Agent(cli)
    agent.call('board_open', path=board)
    # Pin 2 of the regulator U2 and its tab are one inside the part: the board leaves the join to it.
    for found in agent.call('drc_check')['violations']:
        if found['type'] == 'unconnected' and 'U2.2 is not connected to U2.2' in found['message']:
            agent.call('drc_exclude', type='unconnected', x=found['at'][0], y=found['at'][1])
    agent.call('board_save', path=board)
    report = agent.call('drc_check')
    print({k: report[k] for k in ('errors', 'warnings', 'excluded', 'unconnected')})
    shutil.copy(os.path.join(source, 'LICENSE'), os.path.join(out, 'LICENSE-MIT.txt'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
