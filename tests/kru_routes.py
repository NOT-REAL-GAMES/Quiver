"""Input scripts and isolated game assets for bench_kru.py."""
import os
from pathlib import Path
import shutil
import signal
import subprocess
from types import SimpleNamespace

from qbsp_smoke import brush

# Position, pitch/yaw/roll, and live buttons per quarter of the route. The
# published Deck notes name the routes but don't contain input recordings.
# These are new paths through the same landmarks in hld_e1m1.
GUS = ((316, 1336, 32, -14, 58, 0), ('moveright left',) * 4)
HLD = {
    'rooftop': ((456, 560, 416, 28, 128, 0), ('left',) * 4),
    'door': ((-48, 1144, 32, 0, 90, 0), ('forward', 'forward use', 'forward use', 'forward')),
    'gus-flashlight': GUS,
    'spawn': (None, ('',) * 4),
    'accident': ((92, 480, 32, -6, 58, 0), ('forward', 'forward', 'left', 'left')),
    'tunnel': ((-224, 360, 64, 0, 140, 0), ('left',) * 4),
    'shaft': ((360, 440, -380, -15, 270, 0), ('forward', 'forward', 'forward', 'forward')),
    'shelf': ((48, -1120, 96, 0, 85, 0), ('moveright',) * 4),
    'gus': GUS,
}
STRESS = {
    'dense': ((-192, -112, 48, 0, 0, 0), ('moveleft',) * 4),
    'lights': ((-192, 0, 48, 0, 0, 0), ('',) * 4),
    'ecs32768': ((-480, 0, 32, 0, 0, 0), ('',) * 4),
}
SCENES = {**HLD, **STRESS}


def map_name(scene):
    return 'hld_e1m1' if scene in HLD else scene


def input_script(scene, frames):
    """Exactly one wait per fixed simulation tick, including the last one."""
    # Normalize the route's length for quick pilot runs and longer captures.
    distance, turn = {
        'rooftop': (0, 180), 'door': (236, 0), 'accident': (168, 64),
        'tunnel': (0, 100), 'shaft': (300, 0), 'shelf': (160, 0),
        'dense': (224, 0), 'gus': (270, 96), 'gus-flashlight': (270, 96),
    }.get(scene, (0, 0))
    speed = min(180, distance * 72 / frames)
    commands = [f'cl_forwardspeed {speed:g}', f'cl_sidespeed {speed:g}']
    held = set()
    for i, keys in enumerate(SCENES[scene][1]):
        down = set(keys.split())
        commands += ['-' + key for key in sorted(held - down)]
        commands += ['+' + key for key in sorted(down - held)]
        held = down
        rate = (0.4, 1.6, 1.4, 0.6)[i] if scene == 'rooftop' else 1
        commands.append(f'cl_yawspeed {turn * 72 * rate / frames:g}')
        commands += ['wait'] * ((i + 1) * frames // 4 - i * frames // 4)
    commands += ['-' + key for key in sorted(held)]
    return '\n'.join(commands)


def room(scene, wad):
    walls = [(-256, -200, -16, 256, 200, 0), (-256, -200, 144, 256, 200, 160),
             (-256, -200, 0, -240, 200, 144), (240, -200, 0, 256, 200, 144),
             (-240, -200, 0, 240, -184, 144), (-240, 184, 0, 240, 200, 144)]
    if scene == 'dense':
        for row, x in enumerate((-96, -16, 64, 144)):
            walls += [(x, y, 0, x + 2, y + 2, 104 + row * 8)
                      for y in range(-168 + row * 3, 168, 16)]
            walls += [(x + 4, -164, 0, x + 28, 164, 8 + row * 8)]
    text = '{\n"classname" "worldspawn"\n"wad" "' + str(wad) + '"\n'
    text += ''.join(brush(*box) for box in walls) + '}\n'
    text += '{\n"classname" "info_player_start"\n"origin" "-192 0 32"\n}\n'
    if scene == 'lights':
        text += ('{\n"classname" "prop_dynamic"\n"origin" "0 -104 64"\n"velocity" "0 24 0"\n'
                 + brush(-8, -16, -32, 8, 16, 32) + '}\n')
        lights = [(x, y) for x in (-150, -120, -90, -60) for y in (-120, -40, 40, 120)]
    else:
        lights = [(-160, 0), (20, 100), (120, -100)]
    for x, y in lights:
        text += f'{{\n"classname" "light"\n"origin" "{x} {y} 126"\n"light" "520"\n}}\n'
    return text


def compile_room(binary, work, scene):
    src = work / 'id1/maps' / f'{scene}.map'
    bsp = src.with_suffix('.bsp')
    src.write_text(room(scene, Path(__file__).resolve().parents[1] / 'Misc/editor_defaults.wad'))
    with src.with_suffix('.build.log').open('w') as log:
        for cmd in (('qbsp', '-bsp2', '-nopercent', '-leaktest', src, bsp),
                    ('vis', '-fast', '-threads', '2', bsp), ('light', '-threads', '2', bsp)):
            subprocess.run([binary, '--quiver-map-tool', *cmd], cwd=work, check=True,
                           stdout=log, stderr=subprocess.STDOUT)


def prepare_assets(work, paks, hld=None):
    (work / 'id1/maps').mkdir(parents=True)
    (work / 'user').mkdir()
    for pak in paks:
        (work / 'id1' / pak.name.lower()).symlink_to(pak)
    if hld:
        (work / 'hld/maps').mkdir(parents=True)
        for folder in ('characters', 'dialogue', 'models', 'parts', 'progs', 'scripts', 'sound', 'textures'):
            if (hld / folder).is_dir():
                (work / 'hld' / folder).symlink_to(hld / folder)


def build_hld(args, root, paks):
    """Extract the real editor package, including its compiled BSPX geometry."""
    import bench_meshlets as bench
    work = root / 'compile'
    prepare_assets(work, paks, args.hld)
    for suffix in ('.map', '.nodes.json'):
        src = args.hld / 'maps' / ('hld_e1m1' + suffix)
        shutil.copy2(src, work / 'hld/maps' / src.name)
    shutil.copy2(args.hld / 'progs.dat', work / 'hld/progs.dat')
    (work / 'id1/boot.cfg').write_text(bench.BOOT.replace('map start', 'editor_open hld_e1m1\neditor_play'))
    config = SimpleNamespace(binary=args.binary, width=1024, height=640, game='hld',
                             validation=False, timeout=args.timeout)
    engine = bench.Engine(config, work)
    try:
        engine.wait(lambda t: 'Scripted playtest started' in t)
        package, = work.glob('__quiver_editor_*')
        bsp, = (package / 'maps').glob('*.bsp')
        shutil.copy2(bsp, root / 'hld_e1m1.bsp')
        shutil.copy2(package / 'progs.dat', root / 'progs.dat')
        shutil.copy2(bsp.with_suffix('.nodes.json'), root / 'hld_e1m1.nodes.json')
    finally:
        # The editor captures the benchmark's usual F12 key. Only the
        # isolated editor and its own child processes belong to this run.
        pid = engine.process.pid
        children = Path(f'/proc/{pid}/task/{pid}/children')
        if children.exists():
            for child in children.read_text().split():
                try:
                    os.kill(int(child), signal.SIGTERM)
                except ProcessLookupError:
                    pass
        if engine.process.poll() is None:
            engine.process.terminate()
            engine.process.wait(timeout=10)
        engine.close()
