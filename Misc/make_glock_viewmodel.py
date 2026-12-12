#!/usr/bin/env python3
"""Bake HLD's rigged Glock export and its shot animation into the engine pack."""
import argparse
from math import cos, radians, sin
from pathlib import Path
from struct import iter_unpack, pack, pack_into, unpack_from

OUTPUT = Path(__file__).parent / 'vq_pak/progs/v_glock.mdx'
ROLL = radians(-15)
SCALE = 5.0
TRAVEL = 2.55


def rotate(x, y, z):
    # The export faces +Y. Roll about the view's +X axis, keeping yaw straight.
    return y, -x * cos(ROLL) - z * sin(ROLL), -x * sin(ROLL) + z * cos(ROLL)


def position(x, y, z):
    # Keep the artist's scale across exports. In Quake, right is -Y.
    x, y, z = rotate(x, y - 1.65, z - 1)
    return 12 + SCALE * x, -4.75 + SCALE * y, -4 + SCALE * z


def chunk(kind, data):
    return pack('<4sI', kind, len(data)) + data + bytes(-len(data) % 4)


def vector(values):
    return '( ' + ' '.join(f'{v:.7g}' for v in values) + ' )'


def animation(root, hammer, flash, points):
    # MD5 base frames are parent-local. Only the hammer's X channel moves.
    tag = tuple(a - b for a, b in zip(flash, root))
    bounds = []
    for distance in (0, TRAVEL):
        axes = list(zip(*((x - weight * distance, y, z) for (x, y, z), weight in points)))
        bounds.append(f'    {vector(map(min, axes))} {vector(map(max, axes))}')
    return f"""MD5Version 10
numFrames 2
numJoints 3
frameRate 10
numAnimatedComponents 1

hierarchy {{
    "Bone" -1 0 0
    "hammer" -1 1 0
    "tag_flash" 0 0 0
}}
bounds {{
{bounds[0]}
{bounds[1]}
}}
baseframe {{
    {vector(root)} ( 0 0 0 )
    {vector(hammer)} ( 0 0 0 )
    {vector(tag)} ( 0 0 0 )
}}
frame 0 {{ {hammer[0]:.7g} }}
frame 1 {{ {hammer[0] - TRAVEL:.7g} }}
"""


def make_model(source):
    magic, version, count, flags = unpack_from('<4sIII', source)
    if (magic, version, flags) != (b'QMDX', 1, 0):
        raise ValueError('Expected a Quiver MDX v1 export')
    offset, surfaces, bones, table = 16, [], [], b''
    for _ in range(count):
        kind, size = unpack_from('<4sI', source, offset)
        data = source[offset + 8:offset + 8 + size]
        offset += 8 + size + (-size % 4)
        if len(data) != size:
            raise ValueError('Truncated MDX chunk')
        if kind == b'SURF':
            surfaces.append(bytearray(data))
        elif kind == b'STRS':
            table = data
        elif kind == b'JNTS':
            bones = list(iter_unpack('<Ii7f', data[4:]))
        elif kind != b'INFO':
            raise ValueError('Expected the Glock export without morphs')
    if [table[b[0]:].split(b'\0', 1)[0] for b in bones] != [b'Bone', b'hammer'] or len(surfaces) != 3:
        raise ValueError('Expected Bone, hammer and three Glock surfaces')
    root, hammer = (position(*b[2:5]) for b in bones)

    strings = bytearray(b'\0')

    def name(text):
        index = len(strings)
        strings.extend(text.encode() + b'\0')
        return index

    points = []
    for i, surface in enumerate(surfaces):
        _, _, n, triangles, weights, flags = unpack_from('<6I', surface)
        size = 24 + n * (32 + 6 * weights) + triangles * 12
        if not n or not triangles or weights not in (4, 8) or flags or len(surface) != size:
            raise ValueError('Expected a complete surface without tangents')
        pack_into('<2I', surface, 0, name(f'Glock.{i}'), name(f'progs/v_glock_{i:02}'))
        vertices = list(iter_unpack('<3f', surface[24:24 + n * 12]))
        if i == 0:
            xs, ys, zs = zip(*vertices)
            flash = position((min(xs) + max(xs)) / 2, max(ys), (min(zs) + max(zs)) / 2)
        indexes = 24 + n * 32
        values = indexes + n * weights * 2
        for j, vertex in enumerate(vertices):
            point = position(*vertex)
            ids = unpack_from(f'<{weights}H', surface, indexes + j * weights * 2)
            amounts = unpack_from(f'<{weights}f', surface, values + j * weights * 4)
            points.append((point, sum(w for bone, w in zip(ids, amounts) if bone == 1)))
            pack_into('<3f', surface, 24 + j * 12, *point)
            normal = 24 + (n + j) * 12
            pack_into('<3f', surface, normal, *rotate(*unpack_from('<3f', surface, normal)))
        # The two mirrored meshes in the Blender export have reversed winding.
        if i in (1, 2):
            for at in range(len(surface) - triangles * 12, len(surface), 12):
                a, b, c = unpack_from('<3I', surface, at)
                pack_into('<3I', surface, at, a, c, b)

    # Retain the artist's weights. The effect marker stays on the fixed root.
    if not any(weight > 0 for _, weight in points):
        raise ValueError('The hammer bone has no vertex weights')
    joints = pack('<IIi7f', 3, name('Bone'), -1, *root, 0, 0, 0, -1)
    joints += pack('<Ii7f', name('hammer'), -1, *hammer, 0, 0, 0, -1)
    joints += pack('<Ii7f', name('tag_flash'), 0, *flash, 0, 0, 0, -1)
    header = pack('<4sIII', b'QMDX', 1, 2 + len(surfaces), 0)
    model = (header + chunk(b'STRS', strings) + chunk(b'JNTS', joints) +
             b''.join(chunk(b'SURF', surface) for surface in surfaces))
    return model, animation(root, hammer, flash, points)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='HLD progs/glock.mdx')
    args = parser.parse_args()
    model, clip = make_model(args.source.read_bytes())
    OUTPUT.write_bytes(model)
    OUTPUT.with_suffix('.md5anim').write_text(clip)
