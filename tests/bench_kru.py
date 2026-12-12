#!/usr/bin/env python3
"""Compare TENT/KRU to native in deterministic, live Split Radiance gameplay.

Requires the Vulkan client, Linux, SDL development headers and Quake
data. See docs/bench-kru.md. No demo playback, sleeps or screenshots during
measurement. --frames counts live simulation ticks, one per displayed frame.
"""
import argparse
import json
import math
from pathlib import Path
import re
import shutil
import statistics
import subprocess
from types import SimpleNamespace

import bench_radiance as rc
import kru_routes as routes

MODES = ('native', 'repeat', 'matched', 'plain', 'spatial', 'temporal')
LIMITS = {'median_ms': 3, 'p95_ms': 5}
STAGE = re.compile(r'GPU ([\w ]+) stage: (\d+) samples, ([\d.]+) ms mean, '
                   r'(?:([\d.]+) ms median, )?([\d.]+) ms p95 \((\d+)/(\d+) samples\)')
SPLIT = re.compile(r'split probes per cascade (\d+) (\d+) (\d+) (\d+) \(capacity [\d ]+\) dropped=(\d+) rays=(\d+)')


def settings(device, mode, scale):
    display = (1280, 800) if device == 'deck' else (1920, 1080)
    native = mode in ('native', 'repeat', 'matched')
    base = display if native else tuple(x // 2 for x in display)
    raster = display if mode == 'spatial' else base
    if mode == 'matched':
        scale /= 2
    elif native:
        scale = .2 if device == 'deck' else 1
    # Match the runtime's rounding of approximate fractions such as 0.333.
    def snap(value):
        return next((target for target in (1.5, 2, 3, 4) if abs(value - target) <= .0025 * target), value)
    divisor = snap(1 / scale)
    if mode == 'spatial':
        divisor = snap(2 * divisor)
    cvars = dict(vid_fsaa=0, vid_vsync=0, host_maxfps=0, host_framerate=1 / 72, host_timescale=0,
                 r_width=0 if native else base[0], r_height=0 if native else base[1],
                 r_upscalefilter=1 if native else 2, r_tent=2 if mode in ('spatial', 'temporal') else 0,
                 r_kru_tent=1 if mode == 'spatial' else 2, r_tent_lighting=0, r_radiance=2,
                 r_radiance_checkerboard=0, r_radiance_depth_aa=0, r_radiance_receiver_filter=1,
                 r_radiance_full_light=1, r_radiance_deferred=1, r_radiance_resolution_scale=scale,
                 r_radiance_receiver_diagnostics=0, r_radiance_quality=0, r_radiance_batch_shadows=1,
                 viewsize=120, cl_alwaysrun=0, cl_flashlight_battery=0)
    if device == 'deck':
        cvars.update(r_radiance_split_spacing=8, r_radiance_split_stride=3, r_radiance_upscale_blur=0,
                     r_godrays=1, r_godrays_steps=3, r_godrays_shading_rate=2, r_lensflare_ghost=0)
    return dict(path='native' if native else mode, raster=raster, input=base, display=display,
                grid=tuple(math.ceil(x / divisor - 1e-7) for x in raster), divisor=divisor, cvars=cvars)


def require(pattern, text):
    match = re.search(pattern, text)
    if not match:
        raise RuntimeError(f'missing expected output {pattern!r}')
    return match


def verify_timing(text, expected, frames, stages=False):
    gpu = rc.parse_gpu(text)
    # At stop the last DOUBLE_BUFFERED frames are still in flight. The
    # renderer only reports the query slots that have passed their fence.
    samples = frames - 2
    if any(gpu.get(k) != samples for k in ('samples', 'median_samples', 'total_samples',
                                          'p95_samples', 'p95_total_samples')):
        raise RuntimeError(f'incomplete GPU timing for {frames} frames: {gpu}')
    if not (0 < gpu['mean_ms'] < math.inf and 0 < gpu['median_ms'] <= gpu['p95_ms'] < math.inf):
        raise RuntimeError(f'invalid frame timings: {gpu}')
    line = require(r'KRU stats: ([^\r\n]+)', text)[1]
    actual = dict(re.findall(r'(\w+)=(\S+)', line))
    path = expected['path']
    reconstruction = frames if path != 'native' else 0
    wanted = dict(requested=path, active=path, frames=frames, resolved=reconstruction,
                  presented=reconstruction, phases=15 if path == 'temporal' else 0,
                  resets=0, fallback=0, split=frames)
    for name in ('raster', 'input', 'display'):
        wanted[name] = '%dx%d' % expected[name]
    for name, value in wanted.items():
        if actual.get(name) != str(value):
            raise RuntimeError(f'expected {name}={value}, got {line}')
    readings = {}
    if stages:
        for name, count, mean, median, p95, stored, total in STAGE.findall(text):
            if set(map(int, (count, stored, total))) != {samples}:
                raise RuntimeError(f'incomplete {name} timestamps')
            readings[name] = dict(samples=samples, mean_ms=float(mean),
                                  median_ms=float(median) if median else None, p95_ms=float(p95))
        required = {'world', 'entities', 'receiver_light'}
        if reconstruction:
            required.update(('KRU', 'KRU preparation', 'KRU splat', 'KRU resolve', 'KRU display'))
        if not required.issubset(readings):
            raise RuntimeError(f'missing stage timings: {required - readings.keys()}')
    return dict(whole_frame_gpu=gpu, mode_stats=actual, stages=readings)


def verify_split(text, expected, *, allow_drops=False):
    backend = rc.verify_state(text, 'radiance', 'auto', requested_quality=0)
    if backend not in ('software', 'ray-query'):
        raise RuntimeError('no active lighting backend')
    require(r'split cascades \(r_radiance 2\) recorded=1\b', text)
    require(r'split indirect=cascades\b', text)
    require(r'depth_aa=0\s', text)
    require(r'receiver filter requested=texture active=texture', text)
    probes = tuple(map(int, require(SPLIT, text).groups()))
    if not sum(probes[:4]) or (probes[4] and not allow_drops) or not probes[5]:
        raise RuntimeError(f'missing or dropped Split work: {probes}')
    reduced = int(expected['divisor'] > 1)
    if tuple(map(int, require(rc.RECEIVER_STATE, text).groups())) != (reduced, reduced, 0, 0):
        raise RuntimeError('unexpected receiver fallback or checkerboarding')
    scales = (expected['cvars']['r_radiance_resolution_scale'], 1 / expected['divisor'], expected['divisor'])
    if not all(math.isclose(float(a), b, rel_tol=1e-5)
               for a, b in zip(require(rc.RECEIVER_SCALE, text).groups(), scales)):
        raise RuntimeError(f'expected requested/active scale and divisor {scales}')
    source = require(r'lights=(\d+) emissive=(\d+) emissive_omitted=(\d+) dynamic=(\d+) omitted=(\d+) overflow=(\d+)', text)
    counts = tuple(map(int, source.groups()))
    return dict(backend=backend, probes=probes, sources=counts, receiver=rc.receiver_frames(text))


def verify_workload(scene, text, state):
    pose = tuple(map(int, require(rc.VIEWPOS, text).groups()))
    require(r'"mapname" is "' + routes.map_name(scene) + '"', text)
    flashlight = int(scene == 'gus-flashlight')
    require(fr'"cl_flashlight" is "{flashlight}"', text)
    workload = dict(pose=pose, flashlight=flashlight, backend=state['backend'], sources=state['sources'])
    if scene == 'lights':
        if state['sources'][0] != 16 or state['sources'][3:5] != (1, 0):
            raise RuntimeError(f'expected 16 lights and a moving shadow caster: {state["sources"]}')
        brushes = [entity for entity in re.split(r'\nEDICT\s+\d+:', text)
                   if re.search(r'(?m)^classname\s+prop_dynamic\s*$', entity)]
        if len(brushes) != 1:
            raise RuntimeError('missing or ambiguous moving brush')
        brush = brushes[0]
        workload['prop_y'] = float(require(r"origin\s+'\s*[-\d.]+\s+([-\d.]+)", brush)[1])
    elif scene == 'ecs32768':
        require(r'ECS visuals: local=32768\b', text)
        ticks, updates = map(int, require(r'ECS stress: active=1 entities=32768 ticks=(\d+) updates=(\d+) failures=0\b', text).groups())
        if not ticks or updates != ticks * 32768:
            raise RuntimeError('incomplete animated marker updates')
        time = float(require(r'ECS ripple: visuals=32768 .*time=([\d.]+) transport=local_snapshot', text)[1])
        x, y, z = map(float, require(r'ECS visual 0: ([-\d.]+) ([-\d.]+) ([-\d.]+)', text).groups())
        expected = 160 + 24 * math.sin(time * math.tau / 3 - math.hypot(x, y) * math.tau / 256)
        if not math.isclose(z, expected, abs_tol=.01):
            raise RuntimeError(f'wrong ripple position at {time}: {z} vs {expected}')
        workload.update(ticks=ticks, shadows=tuple(map(int, require(
            r'ECS direct-shadow selected=(\d+) omitted=(\d+); GI selected=(\d+) omitted=(\d+)', text).groups())))
        if workload['shadows'][:2] != (32768, 0):
            raise RuntimeError('incomplete ECS direct shadow coverage')
    elif scene.startswith('gus'):
        edicts = re.split(r'\nEDICT\s+(\d+):', text)
        gus = [number for number, fields in zip(edicts[1::2], edicts[2::2])
               if re.search(r'(?m)^model\s+progs/gus\.mdx\s*$', fields)]
        if len(gus) != 1:
            raise RuntimeError('missing or ambiguous Gus entity')
        playback = re.search(fr'(?m)^entity {gus[0]}: (graph .+|.+, [\d.]+ of [\d.]+ s.*)$', text)
        workload['gus_playback'] = bool(playback and 'waiting for its model' not in playback[1])
        if not state['sources'][3]:
            raise RuntimeError('Gus route has no dynamic shadow casters')
    return workload


def verify_run(scene, text, expected, args):
    parts = re.split(r'(?m)^BENCH_(?:COVERAGE|BEFORE|TIMING|AFTER)[ \t]*\r?\n', text)
    if len(parts) != 5 or 'CL_SignonReply: 4' not in parts[0]:
        raise RuntimeError('missing local server signon or benchmark checkpoint')
    _, details, before, timed, after = parts
    result = verify_timing(timed, expected, args.frames, args.gpu_stages)
    viewport = require(r'estimated receiver coverage frame=\d+ viewport=(\d+)x(\d+) divisor=(\S+)', details)
    blocks = require(r'receiver blocks total=(\d+) empty=(\d+)', details)
    covered = int(require(r'receiver pixels covered=(\d+)', details)[1])
    if (tuple(map(int, viewport.groups()[:2])) != expected['raster'] or
            not math.isclose(float(viewport[3]), expected['divisor'], rel_tol=1e-5) or
            int(blocks[1]) != math.prod(expected['grid']) or int(blocks[2]) >= int(blocks[1]) or not covered):
        raise RuntimeError(f'wrong receiver viewport, divisor or coverage: {details}')
    result['coverage'] = dict(pixels=covered, blocks=int(blocks[1]), empty=int(blocks[2]))
    for key, value in expected['cvars'].items():
        actual = require(fr'"{key}" is "([^"]+)"', before)[1]
        if not math.isclose(float(actual), value, rel_tol=1e-5):
            raise RuntimeError(f'expected {key}={value}, got {actual}')
    workload = []
    for label, state in (('before', before), ('after', after)):
        rc.verify_receiver_diagnostics_off(state)
        result[label] = verify_split(state, expected, allow_drops=args.allow_drops)
        workload.append(verify_workload(scene, state, result[label]))
    result['workload'] = workload
    counts = rc.verify_receiver_frames(result['before']['receiver'], result['after']['receiver'], expected['divisor'] > 1)
    if sum(counts['delta'].values()) != args.frames:
        raise RuntimeError(f'missing receiver submissions: {counts}')
    start, end = workload
    pose = routes.SCENES[scene][0]
    # Walking routes can settle onto the ground and automatically level pitch.
    if pose and any(abs(start['pose'][i] - pose[i]) > 1 for i in (0, 1, 4)):
        raise RuntimeError(f'wrong starting view on {scene}: {start["pose"]}')
    if scene == 'lights' and not (-160 < start['prop_y'] < end['prop_y'] < 160 and
                                  math.isclose(end['prop_y'] - start['prop_y'], args.frames / 3, abs_tol=.2)):
        raise RuntimeError(f'brush did not cross the room: {workload}')
    if scene == 'ecs32768' and end['ticks'] - start['ticks'] != args.frames:
        raise RuntimeError('ripple tick count does not match submitted frame count')
    if scene not in ('spawn', 'lights', 'ecs32768') and start['pose'] == end['pose']:
        raise RuntimeError(f'camera did not move on {scene}')
    return result


def summarize(rows, mode):
    summary = {}
    for metric, limit in LIMITS.items():
        pairs = [(row['native']['whole_frame_gpu'][metric], row[mode]['whole_frame_gpu'][metric]) for row in rows]
        changes = [100 * (candidate / native - 1) for native, candidate in pairs]
        margins = [native * (1 + limit / 100) - candidate for native, candidate in pairs]
        delta = [candidate - native for native, candidate in pairs]
        interval = rc.paired_bootstrap(delta, changes)['change_percent']
        # A decimal ratio of 1.03 can round to slightly above 3 percent.
        threshold = limit + 1e-10
        summary[metric] = dict(paired_percent=changes, median_paired_percent=statistics.median(changes),
                               median_headroom_ms=statistics.median(margins), bootstrap_95_percent=interval,
                               status=('pilot' if len(rows) < 5 else 'within' if interval[1] <= threshold
                                       else 'over' if interval[0] > threshold else 'repeat'))
    return summary


def comparison_table(report):
    """Show each limit independently, even when the run cannot qualify a device."""
    label = 'Diagnostic only' if report['diagnostic'] or not report['complete'] else 'Timing comparison'
    lines = [f'# {label}', '',
             'Changes are relative to native no-AA GPU time. Negative values are faster. '
             'Limits are +3% for median and +5% for p95. See results.json for intervals and raw pairs.', '',
             '| Scene | Mode | Pairs | Median | p95 | Observations |',
             '| --- | --- | ---: | ---: | ---: | --- |']
    for scene, case in report['scenes'].items():
        for mode, metrics in case.get('summary', {}).items():
            notes = [case['limitation']] if case.get('limitation') else []
            drops = max(sample[boundary]['probes'][4] for row in case['pairs']
                        for sample in (row['native'], row[mode]) for boundary in ('before', 'after'))
            if drops:
                notes.append(f'up to {drops} dropped probes')
            times = [f"{metrics[key]['median_paired_percent']:+.2f}% ({metrics[key]['status']})"
                     for key in LIMITS]
            lines.append(f"| {scene} | {mode} | {len(case['pairs'])} | {times[0]} | {times[1]} | {', '.join(notes)} |")
    return '\n'.join(lines) + '\n'


def script(scene, expected, args):
    cvars = expected['cvars']
    commands = [f'{key} {value:.10g}' for key, value in cvars.items()]
    commands += [f'cl_flashlight {int(scene == "gus-flashlight")}', 'vid_restart', 'wait'] + ['wait'] * 5
    # The signon hook runs the rest of the script at a fixed simulation tick.
    commands += [f'map {routes.map_name(scene)}', 'echo BENCH_LOADED']
    pose = routes.SCENES[scene][0]
    if pose:
        commands += ['setpos ' + ' '.join(map(str, pose)), 'wait', 'wait']
        if scene in ('door', 'gus', 'gus-flashlight', 'accident', 'dense'):
            commands.append('noclip 0')
    commands += ['r_radiance_receiver_diagnostics 1'] + ['wait'] * 8
    commands += ['echo BENCH_COVERAGE', 'kru_stats', 'radiance_stats', 'r_radiance_receiver_diagnostics 0']
    commands += ['wait'] * args.warmup
    snapshot = ['mapname', 'viewpos', 'cl_flashlight', 'r_radiance_receiver_diagnostics', 'radiance_stats']
    if scene in ('lights', 'gus', 'gus-flashlight'):
        snapshot += ['edicts', 'animgraph_info', 'anim_info']
    if scene == 'ecs32768':
        snapshot += ['ecs_stress_stats', 'ecs_visual_stats 0']
    commands += ['echo BENCH_BEFORE', 'kru_stats', *cvars, *snapshot, 'echo BENCH_TIMING']
    if args.gpu_stages:
        commands.append('gpu_stage_time start')
    commands += ['gpu_frame_time start', routes.input_script(scene, args.frames), 'gpu_frame_time stop']
    if args.gpu_stages:
        commands.append('gpu_stage_time stop')
    commands += ['echo BENCH_AFTER', *snapshot]
    return '\n'.join(commands)


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--basedir', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True, help='new output directory')
    parser.add_argument('--hld', type=Path, help='project directory with maps/hld_e1m1.map')
    parser.add_argument('--hld-bsp', type=Path, help='reuse an editor-built BSP instead of compiling it')
    parser.add_argument('--hld-progs', type=Path, help='matching F9 progs.dat for --hld-bsp')
    parser.add_argument('--hld-lighting', action='store_true',
                        help='use the HLD editor lighting overrides on every HLD method (HDR 0, hit lights 1, sky fallback 1)')
    parser.add_argument('--ripple-progs', type=Path, help='default: quiver_ripple/progs.dat next to executable')
    parser.add_argument('--scenes', nargs='+', choices=tuple(routes.SCENES), default=list(routes.SCENES))
    parser.add_argument('--modes', nargs='+', choices=MODES, default=['native', 'spatial', 'temporal'])
    parser.add_argument('--device', choices=('desktop', 'deck'), default='desktop')
    parser.add_argument('--scale', type=float, help='KRU lighting scale, default 1 on desktop and 0.2 on Deck')
    parser.add_argument('--split-spacing', type=float, help='set the same Split probe spacing on every path')
    parser.add_argument('--allow-drops', action='store_true', help='keep diagnostic timings if Split drops probes')
    parser.add_argument('--pairs', type=int, default=5)
    parser.add_argument('--frames', type=int, default=360)
    parser.add_argument('--warmup', type=int, default=144, help='untimed ticks after the coverage check')
    parser.add_argument('--timeout', type=float, default=240)
    parser.add_argument('--gpu-stages', action='store_true', help='diagnostic stage queries, separate from scoring')
    parser.add_argument('--no-detail', action='store_true', help='disable the narrow temporal filter for comparison')
    parser.add_argument('--no-tiling', action='store_true', help='use direct spatial preparation for comparison')
    parser.add_argument('--validation', action='store_true', help='requires a debug build or loader tracing with the validation layer enabled')
    parser.add_argument('--capture', action='store_true', help='save a PNG after each sample, outside the timer')
    parser.add_argument('--allow-existing', action='store_true', help='permit other vkQuake processes for diagnostics')
    parser.add_argument('--power-profile', help='record the measured device power settings')
    args = parser.parse_args()
    if args.scale is None:
        args.scale = .2 if args.device == 'deck' else 1
    if not .125 <= args.scale <= 1 or args.device == 'desktop' and args.scale != 1:
        parser.error('use scale 1 on desktop or 0.125 to 1 on Deck')
    if args.split_spacing is not None and not .5 <= args.split_spacing <= 256:
        parser.error('split spacing must be between 0.5 and 256')
    if len(set(args.scenes)) != len(args.scenes) or len(set(args.modes)) != len(args.modes) or 'native' not in args.modes:
        parser.error('list each scene and mode once, including native')
    if args.pairs < 1 or not 32 <= args.frames <= 4096 or not 8 <= args.warmup <= 4096 or not 0 < args.timeout < math.inf:
        parser.error('invalid pair, tick or timeout count')
    if 'lights' in args.scenes and args.frames + args.warmup > 720:
        parser.error('keep the lights test inside the crossing, at most 720 warmup + timed ticks')
    if set(args.scenes) & routes.HLD.keys() and not args.hld:
        parser.error('--hld is required for HLD gameplay')
    if args.hld_progs and not args.hld_bsp:
        parser.error('--hld-progs requires --hld-bsp')
    for name, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, name, value.resolve())
    return args


def prepare_hld(args, root, paks):
    if not args.hld_bsp:
        routes.build_hld(args, root, paks)
        return
    shutil.copy2(args.hld_bsp, root / 'hld_e1m1.bsp')
    nodes = args.hld_bsp.with_suffix('.nodes.json')
    shutil.copy2(nodes if nodes.is_file() else args.hld / 'maps/hld_e1m1.nodes.json', root / 'hld_e1m1.nodes.json')
    if args.hld_progs:
        shutil.copy2(args.hld_progs, root / 'progs.dat')
    else:
        tools = args.binary.parent
        subprocess.run([tools / 'quiverscript', 'build', '--script', args.hld / 'scripts/gus.qs',
                        '--game-dir', root, '--qcc', tools / 'fteqcc', '--qc-source', tools / 'id1-quakec'],
                       cwd=root, check=True)


def prepare_game(args, root, group, paks):
    work = root / group
    routes.prepare_assets(work, paks, args.hld if group == 'hld' else None)
    if group == 'hld':
        for name in ('hld_e1m1.bsp', 'hld_e1m1.nodes.json'):
            shutil.copy2(root / name, work / 'hld/maps' / name)
        shutil.copy2(root / 'progs.dat', work / 'hld/progs.dat')
        return 'hld'
    if group == 'ecs32768':
        (work / 'quiver_ripple').mkdir()
        progs = args.ripple_progs or args.binary.parent / 'quiver_ripple/progs.dat'
        shutil.copy2(progs, work / 'quiver_ripple/progs.dat')
        return 'quiver_ripple'
    for scene in args.scenes:
        if scene in ('dense', 'lights'):
            routes.compile_room(args.binary, work, scene)
    return None


def main():
    args = parse_args()
    import bench_meshlets as bench
    source = args.basedir / 'id1' if (args.basedir / 'id1').is_dir() else args.basedir
    paks = sorted(p for p in source.iterdir() if re.fullmatch(r'pak\d+\.pak', p.name.lower()))
    if not paks or not args.binary.is_file():
        raise RuntimeError('an existing executable and game PAKs are required')
    rc.ensure_no_game(args.allow_existing)
    root = args.output
    root.mkdir(parents=True, exist_ok=False)
    print(f'Results: {root}', flush=True)
    base_modes = {mode: settings(args.device, mode, args.scale) for mode in args.modes}
    for spec in base_modes.values():
        spec['cvars'].update(r_kru_tent_detail=int(not args.no_detail), r_kru_tent_tiled=int(not args.no_tiling))
        spec['cvars']['r_radiance_split_spacing'] = args.split_spacing or (8 if args.device == 'deck' else 4)
    report = dict(complete=False, args=vars(args), settings=base_modes, binary_sha256=rc.sha256(args.binary),
                  paks={str(p): rc.sha256(p) for p in paks}, scenes={}, sessions={},
                  diagnostic=(args.gpu_stages or args.validation or args.capture or args.pairs < 5 or args.allow_existing or
                              args.no_detail or args.no_tiling or args.allow_drops or not args.power_profile))

    def save():
        (root / 'results.json').write_text(json.dumps(report, indent=2, default=str, allow_nan=False) + '\n')

    save()
    groups = {}
    for scene in args.scenes:
        group = 'hld' if scene in routes.HLD else 'ecs32768' if scene == 'ecs32768' else 'rooms'
        groups.setdefault(group, []).append(scene)
    for group, scenes in groups.items():
        modes = base_modes
        if group == 'hld':
            prepare_hld(args, root, paks)
            if args.hld_lighting:
                modes = report['hld_settings'] = {
                    mode: dict(spec, cvars=dict(spec['cvars'], r_radiance_hdr=0,
                                               r_radiance_split_hit_lights=1, r_radiance_sky_fallback=1))
                    for mode, spec in base_modes.items()}
        game = prepare_game(args, root, group, paks)
        work = root / group
        startup = 'max_edicts 32800\nhost_framerate 0.01388888889\nr_rtshadows 0\n' + 'map ' + routes.map_name(scenes[0])
        (work / 'id1/boot.cfg').write_text(bench.BOOT.replace('map start', startup))
        width, height = modes['native']['display']
        route_file = work / 'id1/benchmark_route.cfg'
        route_file.write_text('echo BENCH_BOOT_READY\n')
        config = SimpleNamespace(binary=args.binary, width=width, height=height, timeout=args.timeout,
                                 validation=args.validation, game=game, fixed_ticks=True, on_signon=True)
        session = report['sessions'][group] = {'assets': {
            str(p.relative_to(work)): rc.sha256(p) for p in (work / (game or 'id1')).glob('**/*')
            if p.suffix in ('.bsp', '.dat', '.json') and p.is_file()}}
        engine = bench.Engine(config, work)
        try:
            engine.wait(lambda t: 'BENCH_BOOT_READY' in t)
            session['device'] = require(r'(?m)^Device: ([^\r\n]+)', engine.text())[1]
            session['driver'] = require(r'(?m)^Driver: ([^\r\n]+)', engine.text())[1]
            hardware = r'\bRTX 4080\b' if args.device == 'desktop' else r'\b(VANGOGH|Van Gogh|AMD Custom GPU (0405|0932))\b'
            if not re.search(hardware, session['device'], re.I):
                session['limitation'] = f'Unverified {args.device} hardware'
                report['diagnostic'] = True
            for scene in scenes:
                case = report['scenes'][scene] = dict(pairs=[], order=[])
                reference = None
                for pair in range(args.pairs):
                    row = {}
                    case['pairs'].append(row)
                    # All candidates share the same native reference in each
                    # pair. Swap which side of that reference they run on.
                    others = tuple(name for name in modes if name != 'native')
                    order = ('native', *others)
                    if pair % 2:
                        order = order[::-1]
                    case['order'].append(order)
                    for mode in order:
                        rc.ensure_no_game(args.allow_existing, engine.process.pid)
                        commands = script(scene, modes[mode], args)
                        (work / f'{scene}-{mode}.cfg').write_text(commands + '\n')
                        setup, route = commands.split('\necho BENCH_LOADED\n')
                        route_file.write_text(route + '\necho BENCH_FINISHED\n')
                        start = len(engine.text())
                        engine.cmd(setup)
                        output = engine.wait(lambda t: t if 'BENCH_FINISHED' in t else None, start)
                        (work / f'{scene}-{pair+1}-{mode}.log').write_text(output)
                        result = verify_run(scene, output, modes[mode], args)
                        if scene.startswith('gus') and not all(w['gus_playback'] for w in result['workload']):
                            if 'limitation' not in case:
                                case['limitation'] = 'Gus animation playback unconfirmed, camera motion only'
                                print(case['limitation'], flush=True)
                            report['diagnostic'] = True
                        if any(result[label]['probes'][4] for label in ('before', 'after')):
                            print(f'{scene} {mode} dropped Split probes, diagnostic only', flush=True)
                        if result['before']['backend'] != 'ray-query' or result['after']['backend'] != 'ray-query':
                            case['limitation'] = 'No hardware ray queries'
                            report['diagnostic'] = True
                        if reference is not None and reference != result['workload']:
                            raise RuntimeError(f'{scene} workload changed: {reference} vs {result["workload"]}')
                        reference = result['workload']
                        if args.capture:
                            result['screenshot'] = str(engine.photo(f'{scene}-{pair+1}-{mode}'))
                        row[mode] = result
                        gpu = result['whole_frame_gpu']
                        print(f'{scene} pair {pair+1} {mode}: {gpu["samples"]} frames, '
                              f'{gpu["median_ms"]} ms median, {gpu["p95_ms"]} ms p95', flush=True)
                        save()
                case['summary'] = {mode: summarize(case['pairs'], mode) for mode in others}
                save()
        finally:
            engine.close()
        output = engine.text() + (work / 'output.log').read_text(errors='replace')
        if re.search(r'VUID-|Validation Error|SYNC-HAZARD|hazard detected', output, re.I):
            raise RuntimeError(f'Vulkan errors, inspect {work}')
        if args.validation and not re.search(r'Using VK_LAYER_KHRONOS_validation|Inserted device layer "VK_LAYER_KHRONOS_validation"', output):
            raise RuntimeError('validation layer unavailable')
    if rc.sha256(args.binary) != report['binary_sha256']:
        raise RuntimeError('executable changed during the benchmark')
    report['complete'] = True
    save()
    (root / 'comparison.md').write_text(comparison_table(report))


if __name__ == '__main__':
    main()
