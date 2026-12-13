"""LOD Flicker Fix versions of the Lighting30 shadow receiver vertex shaders (SM3025-SM3028.vso).

LOD Flicker Fix reverses the depth range by changing the projection, which also reverses the light projection the
engine passes to shadow receivers (c8-c11). It ships stock ShadowLightShader's receivers (SLS2089/SLS2091.vso) with
two changes, which this script makes to Lighting30's:
- shadow depth oT1.z = w - z (c11 row minus c10 row), back to the depth the shadow map holds;
- the back-face fade oT2.w uses -c10, the light direction it reversed.
Without those, a converted surface takes an actor's shadow on the side facing the light.

lodfix.py patch <stock listing> <out asm>
lodfix.py check <stock listing dir> <patched listing dir>   (emu.py: outputs equal stock's with those two changes)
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
    temp = 'r%d' % (max(int(r) for r in re.findall(r'\br(\d+)', '\n'.join(lines))) + 1)
    out, done = [], set()
    for l in lines:
        z = re.fullmatch(r'dp4 oT1\.z, (c\d+), (\w+)', l)
        w = re.fullmatch(r'dp4 oT1\.w, (c\d+), (\w+)', l)
        fade = re.fullmatch(r'nrm (r\d+)\.xyz, c10', l)
        if l.startswith('def '):
            # Wine's assembler takes no exponents.
            reg, *values = [v.strip() for v in l[4:].split(',')]
            out.append('def %s, %s' % (reg, ', '.join(repr(float(v)) for v in values)))
        elif z:
            out.append('dp4 %s.x, %s, %s' % (temp, z.group(1), z.group(2)))
            done.add('z')
        elif w:
            out += ['dp4 %s.y, %s, %s' % (temp, w.group(1), w.group(2)),
                    'add oT1.z, %s.y, -%s.x' % (temp, temp), 'mov oT1.w, %s.y' % temp]
            done.add('w')
        elif fade:
            out += ['mov %s, -c10' % temp, 'nrm %s.xyz, %s' % (fade.group(1), temp)]
            done.add('fade')
        else:
            out.append(l)
    if done != {'z', 'w', 'fade'}:
        raise SystemExit('unexpected receiver shader: found %s' % sorted(done))
    return '\n'.join(out) + '\n'


def listing(path):
    # emu.py reads relative constants in the c[a0.y + 52] form; newer Wine prints c52[a0.y].
    text = '\n'.join(clean(open(path, errors='replace').read()))
    return re.sub(r'\bc(\d+)\[a0?\.([xyzw])\]', r'c[a0.\2 + \1]', text)


def check(stock_dir, new_dir):
    rng = np.random.default_rng(11)
    n = 2000
    failures = []
    for name in SHADERS:
        stock, new = (Shader(listing(os.path.join(d, name + '.asm'))) for d in (stock_dir, new_dir))
        for trial in range(3):
            c = rng.uniform(-1, 1, size=(256, 4))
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
            flipped = c.copy()
            flipped[10] = -c[10]
            fade = stock.run(ins, flipped, None, n)[0]['texcoord2'][:, 3]
            expect = dict(a)
            expect['texcoord1'] = a['texcoord1'].copy()
            expect['texcoord1'][:, 2] = a['texcoord1'][:, 3] - a['texcoord1'][:, 2]
            expect['texcoord2'] = a['texcoord2'].copy()
            expect['texcoord2'][:, 3] = fade
            bad = [sem for sem in expect if sem not in b or not np.allclose(expect[sem], b[sem], rtol=1e-6, atol=1e-6)]
            if bad:
                failures.append('%s: %s differ' % (name, ', '.join(bad)))
                break
        print('%-12s lodfix' % name, flush=True)
    for f in failures:
        print('FAIL', f)
    print('PASS' if not failures else '%d failures' % len(failures))
    return 0 if not failures else 1


if __name__ == '__main__':
    if sys.argv[1] == 'patch':
        open(sys.argv[3], 'w').write(patch(open(sys.argv[2], errors='replace').read()))
    else:
        sys.exit(check(sys.argv[2], sys.argv[3]))
