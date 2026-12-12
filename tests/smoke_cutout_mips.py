#!/usr/bin/env python3
"""Check minified fence coverage at 320x240. Requires Vulkan, a display, Pillow and Quake data."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from PIL import Image

import bench_meshlets as bench
from smoke_cutout import GRATE, box


def make_map(maps, qbsp):
    # A black wall and a white grate with one strand every four texels on each axis.
    lumps, directory = bytearray(), bytearray()
    for name in (b'wall', GRATE.encode()):
        data = struct.pack('<16s6I', name, 16, 16, 40, 296, 360, 376)
        for size in (16, 8, 4, 2):
            if name == b'wall':
                data += bytes(size * size)
            else:
                data += bytes(15 if x % 4 == 1 or y % 4 == 1 else 255 for y in range(size) for x in range(size))
        directory += struct.pack('<iiiBBH16s', 12 + len(lumps), len(data), len(data), 0x44, 0, 0, name)
        lumps += data
    wad = maps / 'grid.wad'
    wad.write_bytes(struct.pack('<4sii', b'WAD2', 2, 12 + len(lumps)) + lumps + directory)

    # At 90 degrees and 2560 units, one pixel covers the entire 16x16 tile.
    walls = [box((-64, -1920, -1296), (2688, 1920, -1280)),
             box((-64, -1920, 1280), (2688, 1920, 1296)),
             box((-64, -1920, -1280), (-48, 1920, 1280)),
             box((2672, -1920, -1280), (2688, 1920, 1280)),
             box((-48, -1920, -1280), (2672, -1904, 1280)),
             box((-48, 1904, -1280), (2672, 1920, 1280))]
    fence = box((2560, -1792, -1152), (2564, 1792, 1152), faces={'-x': GRATE})
    source = maps / 'grid.map'
    source.write_text(f'{{\n"classname" "worldspawn"\n"wad" "{wad}"\n' + '\n'.join(walls) + '\n}\n'
                      '{\n"classname" "func_wall"\n' + fence + '\n}\n'
                      '{\n"classname" "info_player_start"\n"origin" "0 0 32"\n}\n')
    subprocess.run([qbsp, source, maps / 'grid.bsp'], cwd=maps, stdout=subprocess.DEVNULL, check=True)


def check(path):
    with Image.open(path) as image:
        if image.size != (320, 240):
            raise RuntimeError(f'Expected a 320x240 frame, got {image.size}')
        mask = image.convert('L').point(lambda x: 255 if x >= 128 else 0)
    # Exclude the panel edges. Each 4x4 cell has seven white texels and nine holes.
    tiles = [mask.crop((x, y, x + 16, y + 16)).histogram()[255] / 256
             for y in range(56, 184, 16) for x in range(64, 256, 16)]
    mean = sum(tiles) / len(tiles)
    print(f'Grate coverage {mean:.1%}, expected 43.75%, 16x16 blocks {min(tiles):.1%} to {max(tiles):.1%}')
    if abs(mean - 7 / 16) > .03 or min(tiles) < .3 or max(tiles) > .6:
        raise RuntimeError(f'Incorrect or patchy 320x240 cutout coverage: {path}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--qbsp', type=Path, required=True)
    parser.add_argument('--basedir', type=Path, required=True)
    parser.add_argument('--timeout', type=float, default=120)
    parser.add_argument('--validation', action='store_true')
    args = parser.parse_args()
    args.binary = args.binary.resolve()
    args.width, args.height = 320, 240
    src = args.basedir.resolve()
    if (src / 'id1').is_dir():
        src /= 'id1'
    pak = next((p for p in src.iterdir() if p.name.lower() == 'pak0.pak'), None)
    if not pak:
        parser.error(f'No pak0.pak in {src}')
    work = Path(tempfile.mkdtemp(prefix='quiver-cutout-mips-'))
    print(f'Isolated test directory: {work}', flush=True)
    (work / 'id1/maps').mkdir(parents=True)
    (work / 'user').mkdir()
    (work / 'id1/pak0.pak').symlink_to(pak)
    make_map(work / 'id1/maps', args.qbsp.resolve())
    settings = ('r_width 320\nr_height 240\nr_upscalefilter 0\nr_radiance 0\nvid_filter 0\n'
                'r_fullbright 1\nr_bloom 0\nr_dof 0\nfov 90\nmap grid')
    (work / 'id1/boot.cfg').write_text(bench.BOOT.replace('map start', settings))
    engine = bench.Engine(args, work)
    try:
        engine.wait(lambda text: 'CL_SignonReply: 4' in text)
        engine.cmd('viewsize 130\nr_drawviewmodel 0\ncrosshair 0\nsetpos 0 0 0 0 0 0\nwait\nwait\nwait')
        check(engine.photo('coverage'))
    finally:
        engine.close()


if __name__ == '__main__':
    main()
