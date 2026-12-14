"""Lighting30 shadow receiver vertex shaders (SM3025-SM3028.vso) that work with and without LOD Flicker Fix.

LOD Flicker Fix reverses the depth range by changing the projection, which also reverses the light projection the
engine passes to shadow receivers (c8-c11 = transpose(world * light view * light projection), built in
ShadowSceneLight::MTRenderFrustumDepthMap, 0x00B9F780). It ships stock ShadowLightShader's receivers
(SLS2089/SLS2091.vso) with two changes:
- shadow depth oT1.z = w - z (c11 row minus c10 row), back to the depth the shadow map holds;
- the back-face fade oT2.w uses -c10, the light direction it reversed.
Without those, a converted surface takes an actor's shadow on the side facing the light; with them and without
LOD Flicker Fix, the same happens the other way round.

The patched shaders choose per draw. A view is a proper rotation with x = right, y = up, z = direction, so
x cross y = -z in world space. For the light (orthographic):
  dot(cross(c8.xyz, c9.xyz), c10.xyz) = -P11 * P22 * P33 * det(world rotation).
LOD Flicker Fix changes only P33 and P43. The world rotation's sign comes out of the camera rows the shader puts in
oPos (c0-c3, or c20-c23 when skinned; perspective, w row = view depth, which LOD Flicker Fix leaves alone):
  dot(cross(x row.xyz, y row.xyz), w row.xyz) = -P11 * P22 * det(world rotation).
Their product times -1 is negative with stock depth and positive with reversed depth, for mirrored geometry too.
Skinned receivers get world space positions and no world in either matrix, so bone mirroring drops out as well.

lodfix.py patch <stock listing> <out asm>
lodfix.py check <stock listing dir> <patched listing dir>   (emu.py: stock outputs with a stock light projection,
                                                           LOD Flicker Fix's two changes with a reversed one, for
                                                           proper and mirrored worlds)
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
    s, t, u = ('r%d' % (top + k) for k in (1, 2, 3))  # s.x: 1 with reversed depth, s.y: +1 stock, -1 reversed
    camera = dict(re.findall(r'^dp4 oPos\.([xyzw]), (c\d+), ', '\n'.join(lines), re.M))
    if sorted(camera) != list('wxyz'):
        raise SystemExit('unexpected receiver shader: oPos rows %s' % camera)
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
                    'mov %s.xyz, %s' % (t, camera['y']),
                    'mul %s.xyz, %s.zxyw, %s.yzxw' % (u, camera['x'], t),
                    'mad %s.xyz, %s.yzxw, %s.zxyw, -%s' % (u, camera['x'], t, u),  # cross(camera x, camera y)
                    'dp3 %s.x, %s, %s' % (u, u, camera['w']),
                    'mul %s.x, %s.x, -%s.x' % (s, s, u),  # the world rotation's sign cancels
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


def view(rng):
    camera = rotation(rng)  # columns: direction, up, right
    v = np.eye(4)
    v[:3, :3] = camera[:, [2, 1, 0]].T
    v[:3, 3] = -v[:3, :3] @ rng.uniform(-500, 500, 3)
    return v


def matrices(rng, reversed_depth, mirrored):
    """(c8-c11, camera rows) as the engine builds them: world, then the light's view and orthographic projection, or
    the camera's view and perspective projection. LOD Flicker Fix reverses both depths (z row -> w row - z row)."""
    world = np.eye(4)
    world[:3, :3] = rotation(rng) * rng.uniform(0.5, 2)
    if mirrored:
        flip = np.ones(3)
        flip[rng.integers(3)] = -1
        world[:3, :3] = world[:3, :3] @ np.diag(flip)  # det < 0
    world[:3, 3] = rng.uniform(-500, 500, 3)
    size, near, far = rng.uniform(20, 256), 1.0, rng.uniform(300, 4000)
    light = np.diag([1 / size, 1 / size, 1 / (far - near), 1.0])
    light[2, 3] = -near / (far - near)
    near, far, zoom = rng.uniform(5, 15), rng.uniform(1e4, 3e5), rng.uniform(0.5, 3)
    camera = np.zeros((4, 4))
    camera[0, 0], camera[1, 1] = zoom, zoom * rng.uniform(1.3, 1.8)
    camera[2, 2], camera[2, 3], camera[3, 2] = far / (far - near), -near * far / (far - near), 1
    for p in (light, camera) if reversed_depth else ():
        p[2] = p[3] - p[2]
    return light @ view(rng) @ world, camera @ view(rng) @ world


def check(stock_dir, new_dir):
    rng = np.random.default_rng(11)
    n = 2000
    failures = []
    for name in SHADERS:
        stock, new = (Shader(listing(os.path.join(d, name + '.asm'))) for d in (stock_dir, new_dir))
        rows = dict(re.findall(r'^dp4 oPos\.([xyzw]), c(\d+), ', listing(os.path.join(stock_dir, name + '.asm')), re.M))
        camera_rows = [int(rows[k]) for k in 'xyzw']
        for trial in range(8):
            reversed_depth, mirrored = trial % 2 == 1, trial % 4 >= 2
            c = rng.uniform(-1, 1, size=(256, 4))
            c[8:12], c[camera_rows] = matrices(rng, reversed_depth, mirrored)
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
                failures.append('%s (%s depth, %s world): %s differ' % (
                    name, 'reversed' if reversed_depth else 'stock', 'mirrored' if mirrored else 'proper', ', '.join(bad)))
                break
        print('%-12s stock and reversed depth, proper and mirrored world' % name, flush=True)
    for f in failures:
        print('FAIL', f)
    print('PASS' if not failures else '%d failures' % len(failures))
    return 0 if not failures else 1


if __name__ == '__main__':
    if sys.argv[1] == 'patch':
        open(sys.argv[3], 'w').write(patch(open(sys.argv[2], errors='replace').read()))
    else:
        sys.exit(check(sys.argv[2], sys.argv[3]))
