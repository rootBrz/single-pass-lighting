"""Lighting30 shadow receiver vertex shaders (SM3025-SM3028.vso) that work with and without LOD Flicker Fix.

LOD Flicker Fix reverses the depth range by changing the projection, which also reverses the light projection the
engine passes to shadow receivers (c8-c11 = transpose(world * light view * light projection), built in
ShadowSceneLight::MTRenderFrustumDepthMap, 0x00B9F780). It ships stock ShadowLightShader's receivers
(SLS2089/SLS2091.vso) with two changes:
- shadow depth oT1.z = w - z (c11 row minus c10 row), back to the depth the shadow map holds;
- the back-face fade oT2.w uses -c10, the light direction it reversed.
Without those, a converted surface takes an actor's shadow on the side facing the light; with them and without
LOD Flicker Fix, the same happens the other way round.

The patched shaders choose per draw. The light view is a proper rotation with x = right, y = up, z = direction, so
x cross y = -z in world space, and dot(cross(c8.xyz, c9.xyz), c10.xyz) = -P11 * P22 * P33 * det(world rotation).
LOD Flicker Fix changes only P33 and P43: the dot is negative with stock depth and positive with reversed depth.
shortcut: geometry with a mirroring world rotation (det < 0) gets the other choice; Gamebryo rotations are proper.

lodfix.py patch <stock listing> <out asm>
lodfix.py check <stock listing dir> <patched listing dir>   (emu.py: stock outputs with a stock light projection,
                                                           LOD Flicker Fix's two changes with a reversed one)
"""
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Shader  # noqa: E402

SHADERS = ['SM3025.vso', 'SM3026.vso', 'SM3027.vso', 'SM3028.vso']


def clean(text):
    lines = [l.strip() for l in text.splitlines()
             if l.strip() and not l.startswith('====') and l.isascii() and l.isprintable()]
    # dis.exe can print stray bytes after the code; every instruction has an operand.
    return lines[:1] + [l for l in lines[1:] if ' ' in l]


def patch(text):
    lines = clean(text)
    top = max(int(r) for r in re.findall(r'\br(\d+)', '\n'.join(lines)))
    s, t = 'r%d' % (top + 1), 'r%d' % (top + 2)  # s.x: 1 with reversed depth, s.y: +1 stock, -1 reversed
    out, done = [], []
    for l in lines:
        z = re.fullmatch(r'dp4 oT1\.z, (c\d+), (\w+)', l)
        w = re.fullmatch(r'dp4 oT1\.w, (c\d+), (\w+)', l)
        fade = re.fullmatch(r'nrm (r\d+)\.xyz, c10', l)
        if l.startswith('def '):
            # Wine's assembler takes no exponents.
            reg, *values = [v.strip() for v in l[4:].split(',')]
            out.append('def %s, %s' % (reg, ', '.join(repr(float(v)) for v in values)))
        elif fade:
            # vs_2_0 reads one constant register per instruction, hence c9 through t.
            out += ['mov %s.xyz, c9' % t,
                    'mul %s.xyz, c8.zxyw, %s.yzxw' % (s, t),
                    'mad %s.xyz, c8.yzxw, %s.zxyw, -%s' % (s, t, s),  # cross(c8, c9)
                    'dp3 %s.x, %s, c10' % (s, s),
                    'slt %s.y, %s.x, -%s.x' % (s, s, s),
                    'slt %s.x, -%s.x, %s.x' % (s, s, s),
                    'add %s.y, %s.y, -%s.x' % (s, s, s),
                    'mul %s.xyz, c10, %s.y' % (t, s),
                    'nrm %s.xyz, %s' % (fade.group(1), t)]
            done.append('fade')
        elif z:
            out.append('dp4 %s.x, %s, %s' % (t, z.group(1), z.group(2)))
            done.append('z')
        elif w:
            out += ['dp4 %s.y, %s, %s' % (t, w.group(1), w.group(2)),
                    'mul %s.x, %s.x, %s.y' % (t, t, s),
                    'mad oT1.z, %s.y, %s.x, %s.x' % (t, s, t),  # z, or w - z with reversed depth
                    'mov oT1.w, %s.y' % t]
            done.append('w')
        else:
            out.append(l)
    if done != ['fade', 'z', 'w']:  # s is set by the fade, before the depth uses it
        raise SystemExit('unexpected receiver shader: found %s' % done)
    return '\n'.join(out) + '\n'


def listing(path):
    # emu.py reads relative constants in the c[a0.y + 52] form; newer Wine prints c52[a0.y].
    text = '\n'.join(clean(open(path, errors='replace').read()))
    return re.sub(r'\bc(\d+)\[a0?\.([xyzw])\]', r'c[a0.\2 + \1]', text)


def rotation(rng):
    q, _ = np.linalg.qr(rng.normal(size=(3, 3)))
    return q * np.sign(np.linalg.det(q))


def light_rows(rng, reversed_depth):
    """c8-c11 as the engine builds them: world, then the light's view, then its orthographic projection."""
    world = np.eye(4)
    world[:3, :3] = rotation(rng) * rng.uniform(0.5, 2)
    world[:3, 3] = rng.uniform(-500, 500, 3)
    camera = rotation(rng)  # columns: direction, up, right
    view = np.eye(4)
    view[:3, :3] = camera[:, [2, 1, 0]].T
    view[:3, 3] = -view[:3, :3] @ rng.uniform(-500, 500, 3)
    size, near, far = rng.uniform(20, 256), 1.0, rng.uniform(300, 4000)
    proj = np.diag([1 / size, 1 / size, 1 / (far - near), 1.0])
    proj[2, 3] = -near / (far - near)
    if reversed_depth:  # LOD Flicker Fix: depth 1 - z
        proj[2, 2], proj[2, 3] = -proj[2, 2], 1 - proj[2, 3]
    return proj @ view @ world


def check(stock_dir, new_dir):
    rng = np.random.default_rng(11)
    n = 2000
    failures = []
    for name in SHADERS:
        stock, new = (Shader(listing(os.path.join(d, name + '.asm'))) for d in (stock_dir, new_dir))
        for trial in range(6):
            reversed_depth = trial % 2 == 1
            c = rng.uniform(-1, 1, size=(256, 4))
            c[8:12] = light_rows(rng, reversed_depth)
            ins = {}
            for sem in stock.inputs.values():
                if sem.startswith('blendindices'):
                    ins[sem] = rng.integers(0, 50, size=(n, 4)) / 255.0
                elif sem.startswith(('position', 'normal')):
                    ins[sem] = np.concatenate([rng.uniform(-50, 50, size=(n, 3)), np.ones((n, 1))], 1)
                else:
                    ins[sem] = rng.uniform(0.05, 0.95, size=(n, 4))
            a = stock.run(ins, c, None, n)[0]
            b = new.run(ins, c, None, n)[0]
            expect = dict(a)
            if reversed_depth:
                flipped = c.copy()
                flipped[10] = -c[10]
                expect['texcoord1'] = a['texcoord1'].copy()
                expect['texcoord1'][:, 2] = a['texcoord1'][:, 3] - a['texcoord1'][:, 2]
                expect['texcoord2'] = a['texcoord2'].copy()
                expect['texcoord2'][:, 3] = stock.run(ins, flipped, None, n)[0]['texcoord2'][:, 3]
            bad = [sem for sem in expect if sem not in b or not np.allclose(expect[sem], b[sem], rtol=1e-6, atol=1e-6)]
            if bad:
                failures.append('%s (%s depth): %s differ' % (name, 'reversed' if reversed_depth else 'stock',
                                                              ', '.join(bad)))
                break
        print('%-12s stock and reversed depth' % name, flush=True)
    for f in failures:
        print('FAIL', f)
    print('PASS' if not failures else '%d failures' % len(failures))
    return 0 if not failures else 1


if __name__ == '__main__':
    if sys.argv[1] == 'patch':
        open(sys.argv[3], 'w').write(patch(open(sys.argv[2], errors='replace').read()))
    else:
        sys.exit(check(sys.argv[2], sys.argv[3]))
