#!/usr/bin/env python3
"""Exercise unsaved Scripts tabs and a persisted QuakeC project via SDL input.

Requires a Linux Vulkan display, SDL headers, the staged game/editor tools and
local Quake PAKs. Use --binary build/vkquake --basedir /path/to/quake.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import tempfile

import bench_meshlets as bench
from editor_capture import Capture, SHIM


LAUNCHED = 'Scripted playtest started'
FAILED = 'Script compilation failed'
STALE = 'Map or script changed while compiling'


# Feed editor_capture's scripted SDL events through the harness's nonblocking
# pipe. Only the editor consumes them. The child must not replay the edits.
def input_shim():
    start = SHIM.index('        script = fopen(')
    end = SHIM.index('    }', start)
    source = SHIM[:start] + '''
        const char *fd = getenv("BENCH_KEY_FD");
        if (fd) {
            script = fdopen(atoi(fd), "r");
            unsetenv("BENCH_KEY_FD");
        }
''' + SHIM[end:]
    return source.replace('    char line[512];', '    if (script) clearerr(script);\n    char line[256];')


def prepare_game(args, work):
    (work / 'user').mkdir()
    game = work / 'id1'
    (game / 'scripts').mkdir(parents=True)
    (game / 'maps').mkdir()
    paks = args.basedir / 'id1' if (args.basedir / 'id1').is_dir() else args.basedir
    for pak in paks.iterdir():
        if re.fullmatch(r'pak\d+\.pak', pak.name.lower()):
            (game / pak.name.lower()).symlink_to(pak.resolve())
    if not (game / 'pak0.pak').is_file():
        raise RuntimeError(f'no pak0.pak in {paks}')

    src = game / 'src'
    shutil.copytree(args.binary.parent / 'id1-quakec', src)
    (src / 'entities').mkdir()
    doors = src / 'entities/doors.qc'
    (src / 'doors.qc').rename(doors)
    manifest = src / 'progs.src'
    manifest.write_text(manifest.read_text().replace('doors.qc', 'entities/doors.qc'))
    world = game / 'scripts/demo.qs'
    world.write_text('// Scripts workspace smoke test\n')
    # The failed second selection must keep the first project's index and
    # preference, even after restarting the editor.
    unsupported = game / 'unsupported'
    unsupported.mkdir()
    (unsupported / 'progs.src').write_text('progs.dat\nmain.qc\n')
    (unsupported / 'main.qc').write_text('#include "missing.qc"\n')
    commands = ('editor_new\neditor_script scripts/demo.qs\n'
                'editor_qc_project src/progs.src\neditor_qc_project unsupported\necho WORKSPACE_READY')
    (game / 'boot.cfg').write_text(bench.BOOT.replace('map start', commands))
    return {p: p.read_bytes() for p in (world, doors, manifest)}


def send(engine, actions):
    start = len(engine.text())
    script = ('\n'.join(actions.lines) + '\n').encode()
    if os.write(engine.key, script) != len(script):
        raise RuntimeError('incomplete input script')
    return start


def playtest_child(engine):
    pid = engine.process.pid
    for number in Path(f'/proc/{pid}/task/{pid}/children').read_text().split():
        try:
            argv = Path(f'/proc/{number}/cmdline').read_bytes().split(b'\0')
        except FileNotFoundError:
            continue
        if b'-quiver-editor-playtest' in argv:
            return int(number)
    return None


def verify_sources(originals):
    for path, contents in originals.items():
        if path.read_bytes() != contents:
            raise RuntimeError(f'playtest overwrote {path}')


def packages(engine):
    return {p for root in (engine.work, engine.work / 'user')
            for p in root.glob('__quiver_editor_*') if p.is_dir()}


def wait_for_cleanup(engine):
    # The compiler or child may still be returning when its status is logged.
    paths = ('project.qs', 'sources', 'quiverscript/generated.qc')
    engine.wait(lambda _: not any((p / name).exists() for p in packages(engine) for name in paths))


def build(engine, keys, expected, runtime_messages=()):
    before = packages(engine)
    start = send(engine, keys)
    log = engine.wait(lambda text: text if any(s in text for s in (LAUNCHED, FAILED, STALE)) else None, start)
    if expected not in log:
        raise RuntimeError(f'expected {expected!r}:\n{log[-1600:]}')
    if expected != LAUNCHED:
        if LAUNCHED in log or playtest_child(engine):
            raise RuntimeError('invalid or obsolete buffer launched a stale playtest')
        wait_for_cleanup(engine)
        return log

    new = packages(engine) - before
    if len(new) != 1:
        raise RuntimeError(f'expected one new isolated playtest package, found {new}')
    package = new.pop()
    child = engine.wait(lambda _: playtest_child(engine))
    engine.wait(lambda text: 'player entered the game' in text, start)
    if runtime_messages:
        engine.wait(lambda text: all(msg in text.split(LAUNCHED, 1)[-1] for msg in runtime_messages), start)
    progs = (package / 'progs.dat').read_bytes()
    doors = (package / 'sources/entities/doors.qc').read_bytes()
    world = package / 'project.qs'
    script = world.read_bytes() if world.exists() else None
    os.kill(child, signal.SIGTERM)
    engine.wait(lambda text: 'Scripted playtest ended' in text or 'Scripted playtest failed' in text, start)
    wait_for_cleanup(engine)
    return progs, doors, script


def exercise(engine, originals):
    args = engine.args
    ready = engine.wait(lambda log: log if 'WORKSPACE_READY' in log else None)
    if 'New 3D sector map' not in ready or 'World script updated' not in ready or 'source files' not in ready:
        raise RuntimeError(f'could not select world script and QuakeC project:\n{ready[-1200:]}')
    if 'main.qc:1: Unsupported preprocessor directive' not in ready:
        raise RuntimeError('unsupported project was not rejected when opening it')

    # A call in the map script needs a declaration that exists only in the
    # other dirty tab. Accepting completion tests the live cross-file index.
    keys = Capture(args.binary, args.basedir, warmup=3)
    keys.key('F4').chord('ctrl+end')
    # Escape dismisses just the suggestion, so Tab now inserts a literal tab.
    keys.text('void quiver_map_start() {').chord('ctrl+space').key('esc').key('tab')
    keys.text('localcmd("echo QS_EDIT\\n"); ').text('remove_this!')
    keys.chord('ctrl+o').text('entities/doors.qc').key('enter')
    keys.chord('ctrl+end').chord('ctrl+home')
    keys.text('void() workspace_qc = { ').text('localcmd("echo QC_EDIT\\n"); };').key('enter')
    # After visiting the map, undo on the world tab must remove its own last
    # edit even though the QuakeC tab was edited more recently.
    keys.key('F4').key('F4').chord('ctrl+tab').chord('ctrl+z')
    keys.text('workspace_q').chord('ctrl+space').key('tab').text('(); }')
    keys.chord('ctrl+space').key('F9')  # F9 must also work over the completion popup.
    progs, qc, qs = build(engine, keys, LAUNCHED, ('QS_EDIT', 'QC_EDIT'))
    world = engine.work / 'id1/scripts/demo.qs'
    doors = originals[engine.work / 'id1/src/entities/doors.qc']
    expected_qs = originals[world] + b'void quiver_map_start() {\tlocalcmd("echo QS_EDIT\\n"); workspace_qc(); }'
    expected_qc = b'void() workspace_qc = { localcmd("echo QC_EDIT\\n"); };\n' + doors
    if qs != expected_qs or qc != expected_qc:
        raise RuntimeError(f'wrong snapshots: {qs!r}, {qc[:150]!r}')
    if not all(value in progs for value in (b'QS_EDIT', b'QC_EDIT', b'quiver_map_start')):
        raise RuntimeError('progs.dat does not include both unsaved buffers')
    verify_sources(originals)

    # A second F9 with a broken in-memory script must not launch the old build.
    bad = Capture(args.binary, args.basedir, warmup=3)
    bad.chord('ctrl+home').text('void broken( {').key('F9')
    if 'scripts/demo.qs:1:' not in build(engine, bad, FAILED):
        raise RuntimeError('world script error was not mapped back to the editable file')
    verify_sources(originals)

    # Save only the repaired world script, leaving the QuakeC tab dirty.
    # Deliver F9 and a new QC edit in the same SDL poll, after the snapshot
    # and before the next compiler poll, regardless of compiler speed.
    save = Capture(args.binary, args.basedir, warmup=3)
    save.chord('ctrl+z').chord('ctrl+s').chord('ctrl+tab')
    save.lines.extend(['key 1 F9', 'key 0 F9', 'text /* changed after F9 */'])
    build(engine, save, STALE)
    verify_sources({**originals, world: expected_qs})


def quakec_only(engine, originals):
    # No project command this session. The same game must remember its
    # manifest, and a new sector map has no attached .qs.
    args = engine.args
    engine.wait(lambda text: 'QC_ONLY_READY' in text)
    keys = Capture(args.binary, args.basedir, warmup=3)
    keys.key('F4').chord('ctrl+o').text('entities/doors.qc').key('enter')
    keys.chord('ctrl+home').text('void() workspace_only = { ').text('bprint("QC_ONLY"); };').key('enter')
    keys.text('void() bad = { not_found(); };').key('enter').chord('ctrl+home').key('F9')
    log = build(engine, keys, FAILED)
    if not re.search(r'entities/doors\.qc:2:.*error.*not_found', log):
        raise RuntimeError(f'missing nested QuakeC diagnostic:\n{log[-1600:]}')

    # Switch away before clicking the diagnostic. The inserted comment must
    # land at the start of the offending line in the original dirty tab.
    repair = Capture(args.binary, args.basedir, warmup=3)
    repair.chord('ctrl+o').text('scripts/demo.qs').key('enter')
    repair.click(110, args.height - 10).text('//').key('F9')
    progs, qc, qs = build(engine, repair, LAUNCHED)
    doors = originals[engine.work / 'id1/src/entities/doors.qc']
    if qc != (b'void() workspace_only = { bprint("QC_ONLY"); };\n'
              b'//void() bad = { not_found(); };\n' + doors):
        raise RuntimeError(f'diagnostic did not select the failing file and line: {qc[:150]!r}')
    if qs is not None or b'QS_EDIT' in progs or b'QC_ONLY' not in progs:
        raise RuntimeError('QuakeC-only build did not use the active project on its own')
    verify_sources(originals)

    # Attach a brand new file through the toolbar without saving it first.
    new = Capture(args.binary, args.basedir, warmup=3)
    new.chord('ctrl+o').text('scripts/courtyard/gate.qs').key('enter')
    new.text('void quiver_map_start() {').text(' workspace_only(); }')
    new.click(455, 20).key('F9')
    progs, _, qs = build(engine, new, LAUNCHED)
    if qs != b'void quiver_map_start() { workspace_only(); }' or b'quiver_map_start' not in progs:
        raise RuntimeError('new world script did not participate in the playtest')
    if (engine.work / 'id1/scripts/courtyard/gate.qs').exists() or (engine.work / 'id1/progs.dat').exists():
        raise RuntimeError('F9 wrote into the game directory')
    verify_sources(originals)


def run_editor(args, work, scenario, originals):
    engine = bench.Engine(args, work)
    try:
        scenario(engine, originals)
    except Exception:
        print((work / 'output.log').read_text(errors='replace')[-2400:])
        raise
    finally:
        if engine.process.poll() is None:
            child = playtest_child(engine)
            if child:
                try:
                    os.kill(child, signal.SIGTERM)
                except ProcessLookupError:
                    pass
            engine.process.terminate()
            try:
                engine.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                engine.process.kill()
                engine.process.wait()
        engine.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--basedir', type=Path, required=True)
    parser.add_argument('--timeout', type=float, default=90)
    parser.add_argument('--validation', action='store_true')
    args = parser.parse_args()
    args.binary = args.binary.resolve()
    args.width, args.height = 1280, 720
    with tempfile.TemporaryDirectory(prefix='quiver-workspace-') as directory:
        work = Path(directory)
        originals = prepare_game(args, work)
        bench.SHIM = input_shim()
        run_editor(args, work, exercise, originals)
        (work / 'id1/boot.cfg').write_text(bench.BOOT.replace('map start', 'editor_new\necho QC_ONLY_READY'))
        run_editor(args, work, quakec_only, {p: p.read_bytes() for p in originals})
    print('PASS: tab editing, live completion, snapshot cleanup, failed and stale builds, '
          'persisted QuakeC-only project and diagnostic recovery')


if __name__ == '__main__':
    main()
