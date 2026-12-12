#!/usr/bin/env python3
"""CPU-only checks for Split Radiance/KRU measurement and scoring."""
from types import SimpleNamespace
import unittest

import bench_kru as bench
import kru_routes as routes


class Benchmark(unittest.TestCase):
    def test_sizes(self):
        for device, size, scale, grid in [('desktop', (1920, 1080), 1, (960, 540)),
                                           ('deck', (1280, 800), .2, (128, 80)),
                                           ('deck', (1280, 800), .4, (256, 160))]:
            for mode in bench.MODES:
                spec = bench.settings(device, mode, scale)
                self.assertEqual(spec['display'], size)
                self.assertEqual(spec['raster'], spec['input'] if mode in ('plain', 'temporal') else size)
                baseline = size if device == 'desktop' else (256, 160)
                self.assertEqual(spec['grid'], baseline if mode in ('native', 'repeat') else grid)
        self.assertEqual(bench.settings('deck', 'spatial', .333)['divisor'], 6)

    def test_paired_percentages(self):
        def run(median, tail):
            return dict(whole_frame_gpu=dict(median_ms=median, p95_ms=tail))
        rows = [dict(native=run(10, 20), plain=run(11, 21)),
                dict(native=run(1, 5), plain=run(2, 6)),
                dict(native=run(20, 30), plain=run(19, 31))]
        out = bench.summarize(rows, 'plain')
        self.assertAlmostEqual(out['median_ms']['median_paired_percent'], 10)
        self.assertAlmostEqual(out['p95_ms']['median_paired_percent'], 5)
        self.assertAlmostEqual(out['p95_ms']['median_headroom_ms'], 0)
        self.assertEqual(out['median_ms']['status'], 'pilot')
        out = bench.summarize([dict(native=run(10, 20), plain=run(10.4, 20.5))] * 5, 'plain')
        self.assertEqual(out['median_ms']['status'], 'over')
        self.assertEqual(out['p95_ms']['status'], 'within')
        self.assertEqual(bench.summarize(rows * 2, 'plain')['median_ms']['status'], 'repeat')
        edge = bench.summarize([dict(native=run(1, 2), plain=run(1.03, 2.1))] * 5, 'plain')
        self.assertTrue(all(value['status'] == 'within' for value in edge.values()))

    def test_report_keeps_limitations(self):
        def sample(ms, missed):
            probes = dict(probes=[1, 2, 3, 4, missed, 50])
            return dict(whole_frame_gpu=dict(median_ms=ms, p95_ms=ms), before=probes, after=probes)
        rows = [dict(native=sample(10, 7), temporal=sample(8, 0))]
        case = dict(pairs=rows, summary=dict(temporal=bench.summarize(rows, 'temporal')),
                    limitation='Gus animation playback unconfirmed')
        table = bench.comparison_table(dict(complete=True, diagnostic=True, scenes=dict(gus=case)))
        self.assertIn('Diagnostic only', table)
        self.assertIn('-20.00% (pilot)', table)
        self.assertIn('7 dropped probes', table)
        self.assertIn(case['limitation'], table)

    def test_gus_playback(self):
        state = dict(backend='ray-query', sources=(7, 2, 0, 2, 0, 0))
        text = '''Viewpos: (316 1336 32) -14 58 0
"mapname" is "hld_e1m1"
"cl_flashlight" is "1"
EDICT     7:
model          progs/gus.mdx
EDICT     8:
entity 8: graph other.mdxgraph
'''
        self.assertFalse(bench.verify_workload('gus-flashlight', text, state)['gus_playback'])
        self.assertTrue(bench.verify_workload('gus-flashlight', text + 'entity 7: graph gus.mdxgraph\n', state)['gus_playback'])
        with self.assertRaises(RuntimeError):
            bench.verify_workload('gus', text, state)

    def test_ecs_updates(self):
        state = dict(backend='ray-query', sources=(16, 0, 0, 256, 32512, 0))
        text = '''Viewpos: (-480 0 32) 0 0 0
"mapname" is "ecs32768"
"cl_flashlight" is "0"
ECS stress: active=1 entities=32768 ticks=63 updates=2064384 failures=0
ECS ripple: visuals=32768 script_mean_ms=3.011 time=2.147222 transport=local_snapshot
ECS visuals: local=32768 capacity=32768 revision=78 batched=1
ECS visual 0: -510.000 -254.000 161.484 size 0 0 0
ECS direct-shadow selected=32768 omitted=0; GI selected=256 omitted=32512
'''
        self.assertEqual(bench.verify_workload('ecs32768', text, state)['ticks'], 63)
        for key, bad in [('ticks=63', 'ticks=64'), ('161.484', '160.000'), ('selected=32768', 'selected=256')]:
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                bench.verify_workload('ecs32768', text.replace(key, bad), state)

    def test_inputs(self):
        for scene in routes.SCENES:
            spec = bench.settings('desktop', 'temporal', 1)
            commands = bench.script(scene, spec, SimpleNamespace(frames=137, warmup=48, gpu_stages=True))
            body = commands.split('gpu_frame_time start\n')[1].split('gpu_frame_time stop')[0].splitlines()
            self.assertEqual(body.count('wait'), 137)
            self.assertEqual({s[1:] for s in body if s.startswith('+')}, {s[1:] for s in body if s.startswith('-')})
            self.assertFalse(any(c.startswith(('screenshot', 'radiance_stats', 'map ', 'setpos ')) for c in body))
        self.assertEqual(routes.room('lights', 'wad').count('"classname" "light"'), 16)
        self.assertGreater(routes.room('dense', 'wad').count(' stone1 '), 6 * 80)

    def test_reject_invalid_gpu(self):
        spec = bench.settings('desktop', 'temporal', 1)
        text = '''KRU stats: requested=temporal active=temporal raster=960x540 input=960x540 display=1920x1080 frames=102 resolved=102 presented=102 phases=15 resets=0 fallback=0 split=102
GPU frame time: 100 samples, 1.1 ms mean
GPU frame median: 1.0 ms (100/100 samples)
GPU frame p95: 1.2 ms (100/100 samples)
'''
        self.assertEqual(bench.verify_timing(text, spec, 102)['whole_frame_gpu']['samples'], 100)
        for key, bad in [('active=temporal', 'active=plain'), ('phases=15', 'phases=3'), ('resets=0', 'resets=1'),
                         ('split=102', 'split=100'), ('fallback=0', 'fallback=1'), ('presented=102', 'presented=99'),
                         ('resolved=102', 'resolved=0'), ('100/100', '99/100'), ('1920x1080', '1280x720'),
                         ('p95', 'p90'), ('median', 'mean'), ('1.0 ms', '0 ms')]:
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                bench.verify_timing(text.replace(key, bad), spec, 102)
        with self.assertRaises(RuntimeError):
            bench.verify_timing(text, spec, 102, stages=True)

    def test_reject_invalid_split(self):
        spec = bench.settings('deck', 'spatial', .4)
        text = '''Radiance: requested=1 active=1 backend=ray-query quality=0
Radiance: GI normal_bias=0.1 depth_aa=0 depth_samples=1
Radiance: split cascades (r_radiance 2) recorded=1 spacing=4
Radiance: split indirect=cascades
Radiance: split probes per cascade 12 4 2 1 (capacity 32768 8192 4096 1024) dropped=0 rays=430
Radiance: lights=3 emissive=0 emissive_omitted=0 dynamic=8 omitted=0 overflow=0
Radiance: receiver scale requested=0.4 active=0.2 divisor=5
Radiance: receiver filter requested=texture active=texture
Radiance: reduced receiver requested=1 active=1 checkerboard requested=0 active=0
Radiance: receiver frames reduced=40 full=2
'''
        self.assertEqual(bench.verify_split(text, spec)['probes'][-1], 430)
        for key, bad in [('recorded=1', 'recorded=0'), ('r_radiance 2', 'r_radiance 1'), ('rays=430', 'rays=0'),
                         ('dropped=0', 'dropped=1'), ('active=texture', 'active=full'), ('divisor=5', 'divisor=2.5'),
                         ('depth_aa=0', 'depth_aa=1'), ('requested=0 active=0', 'requested=1 active=1')]:
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                bench.verify_split(text.replace(key, bad), spec)


if __name__ == '__main__':
    unittest.main()
