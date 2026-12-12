#!/usr/bin/env python3
"""Walk into a hinged brush beside a thin wall. Requires Vulkan, SDL and Quake PAKs."""
import argparse
import json
import math
from pathlib import Path
import re
import subprocess
import tempfile

import bench_meshlets as bench
from qbsp_smoke import brush
from smoke_box3d import ROOT, entity, fields, vector


def room(binary, work, name, x, limit, direction):
    walls = [(-144, -144, -16, 144, 144, 0), (-144, -144, 128, 144, 144, 144),
             (-144, -144, 0, -128, 144, 128), (128, -144, 0, 144, 144, 128),
             (-128, -144, 0, 128, -128, 128), (-128, 128, 0, 128, 144, 128),
             (-128, -8, 0, -5, 8, 128), (64, -8, 0, 128, 8, 128),
             (-11, 8, 0, -5, 128, 128)]
    src = work / 'id1/maps' / (name + '.map')
    entities = [
        entity({'classname': 'worldspawn', 'wad': ROOT / 'Misc/editor_defaults.wad'}, *(brush(*box) for box in walls)),
        entity({'classname': 'info_player_start', 'origin': f'{x} {-96 * direction} 32', 'angle': 90 if direction > 0 else 270}),
        entity({'classname': 'light', 'origin': '0 0 110', 'light': 500}),
    ]
    components = [
        {'type': 'Transform', 'origin': [0, 0, 50]},
        {'type': 'Interactable', 'kind': 'grab'},
        {'type': 'PhysicsJoint', 'joint': 'revolute', 'axis': [0, 0, 1], 'limits': sorted([0, limit]),
         'enableLimit': True, 'mass': 40, 'damping': 1, 'stopPlayer': 'limits'},
        {'type': 'Model', 'mins': [0, -4, -48], 'maxs': [56, 4, 48]},
    ]
    # Exercise the node's own collision as well as a brush driven by it.
    if name != 'lower':
        entities.append(entity({'classname': 'prop_movable'}, brush(0, -4, 2, 56, 4, 98)))
        components.append({'type': 'Geometry', 'ref': '*1'})
    src.write_text('\n'.join(entities) + '\n')
    src.with_suffix('.nodes.json').write_text(json.dumps({'version': 2, 'nodes': [{'id': 1, 'name': 'door', 'components': components}]}))
    subprocess.run([binary, '--quiver-map-tool', 'qbsp', '-bsp2', '-nopercent', '-leaktest', src, src.with_suffix('.bsp')],
                   cwd=work, check=True, stdout=subprocess.DEVNULL)


def walk(engine, name, fps, direction, expected):
    start = len(engine.text())
    engine.cmd(f'host_framerate {1 / fps}\nmap {name}')
    engine.wait(lambda t: 'CL_SignonReply: 4' in t, start)
    door = next(n for n, e in fields(engine.cmd('edicts')).items() if e.get('classname') == 'node_entity')
    steps = int(fps * 1.15)
    forward = 48 if name == 'strafe' else steps
    commands = 'wait\n' * 8 + '+forward\n' + 'wait\nedict 1\n' * forward + '-forward\n'
    if name == 'strafe':
        commands += '+moveleft\n' + 'wait\nedict 1\n' * (steps - forward) + '-moveleft\n'
    log = engine.cmd(commands)
    assert 'player is stuck' not in log and 'Unstuck.' not in log, name
    positions = [vector(v) for v in re.findall(r"^origin\s+'([^']+)'", log, re.M)]
    assert len(positions) == steps, name
    for x, y, z in positions:
        # A 16-wide player must stay to the right of the wall at x=-5.
        assert x >= 3 and abs(z - 24) < 0.2, (name, x, y, z)
    x, y, _ = positions[-1]
    yaw = vector(fields(engine.cmd(f'edict {door}'))[door].get('angles', '0 0 0'))[1]
    assert abs(yaw - expected) < 3, (name, yaw)
    if name == 'clear':
        assert y > 56, (name, y)
    elif name == 'pivot':
        # The near end of the 90 degree leaf runs across this lane at y=0.
        assert -8.5 < y <= -8, (name, x, y)
    else:
        # The player may slide along the stopped leaf, never through it.
        angle = math.radians(abs(expected))
        gap = (x - 8) * math.sin(angle) - (direction * y + 8) * math.cos(angle) - 4
        assert -0.2 < gap < 0.5, (name, x, y, gap)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--basedir', type=Path, required=True)
    parser.set_defaults(width=640, height=480, timeout=60, validation=False, fixed_ticks=True)
    args = parser.parse_args()
    args.binary = args.binary.resolve()
    source = args.basedir.resolve()
    if (source / 'id1').is_dir():
        source /= 'id1'
    # Map name, walk lane, door limit, approach direction, tick rate, final yaw.
    cases = [('pivot', 9, 90, 1, 72, 90), ('strafe', 16, 90, 1, 72, 90), ('upper', 22, 45, 1, 72, 45),
             ('lower', 18, -30, -1, 30, -30), ('closed', 22, 90, -1, 72, 0), ('clear', 30, 90, 1, 72, 90)]
    with tempfile.TemporaryDirectory(prefix='quiver-hinge-') as temp:
        work = Path(temp)
        (work / 'id1/maps').mkdir(parents=True)
        (work / 'user').mkdir()
        for pak in source.iterdir():
            if re.fullmatch(r'pak\d+\.pak', pak.name.lower()):
                (work / 'id1' / pak.name.lower()).symlink_to(pak)
        (work / 'id1/boot.cfg').write_text(bench.BOOT)
        for name, x, limit, direction, _, _ in cases:
            room(args.binary, work, name, x, limit, direction)
        engine = bench.Engine(args, work)
        try:
            engine.wait(lambda t: 'CL_SignonReply: 4' in t)
            for name, _, _, direction, fps, expected in cases:
                walk(engine, name, fps, direction, expected)
                print(f'PASS: {name} at {fps} Hz')
        finally:
            engine.close()


if __name__ == '__main__':
    main()
