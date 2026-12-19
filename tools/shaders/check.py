"""Checks the rebuilt Lighting30 shaders against the shipped ones with emu.py.

check.py <stock listing dir> <new listing dir>
Listings are dis.exe output named <shader>.asm (SM3001.pso.asm, ...).
- Converted shaders (same code, 3.0 registers) must give the same outputs as stock; a converted vertex shader's fog
  (texcoord7.w) must equal stock's with clip z replaced by w (conv.py fog_from_w).
- Rebuilt light shaders must match stock for 0-3 point lights (all stock reads) and, past that, add each extra
  light exactly as a separate stock-style term would.
"""
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Shader  # noqa: E402

N = 4000
REBUILT = ['SM3000.pso', 'SM3001.pso', 'SM3003.pso', 'SM3010.pso', 'SM3011.pso']
rng = np.random.default_rng(7)


_NO_OPERANDS = {'else', 'endif', 'endrep', 'endloop', 'break', 'ret', 'nop'}


def listing(path):
    """A dis.exe listing as emu.py reads it. Newer Wine indents blocks, prints relative constants as c52[a0.y] and
    can print stray bytes after the code."""
    lines = []
    for l in open(path, errors='replace').read().splitlines():
        l = l.strip()
        if not l or l.startswith('====') or not (l.isascii() and l.isprintable()) or not l[0].isalpha():
            continue
        if ' ' not in l and l not in _NO_OPERANDS and not re.fullmatch(r'[vp]s_\d_\w+', l):
            continue
        lines.append(re.sub(r'\bc(\d+)\[a0?\.([xyzw])\]', r'c[a0.\2 + \1]', l))
    return '\n'.join(lines) + '\n'


def texture(sampler, coord):
    # Smooth stand-in texture so tiny coordinate differences give tiny colour differences.
    u, v = coord[:, 0:1], coord[:, 1:2]
    k = np.arange(4)[None, :]
    return 0.5 + 0.5 * np.sin(u * (1.3 + k) + v * (2.1 + 0.7 * k) + sampler * 0.9 + k)


def unit(n):
    v = rng.normal(size=(n, 4))
    v[:, :3] /= np.linalg.norm(v[:, :3], axis=1, keepdims=True)
    v[:, 3] = 1
    return v


def inputs_for(shader):
    out = {}
    for sem in shader.inputs.values():
        if sem.startswith('texcoord') or sem.startswith('color') or sem.startswith('blend'):
            out[sem] = rng.uniform(0.05, 0.95, size=(N, 4))
        else:
            out[sem] = np.concatenate([rng.uniform(-50, 50, size=(N, 3)), np.ones((N, 1))], 1)
    for sem in ('texcoord3', 'texcoord4', 'texcoord5'):
        out[sem] = unit(N) * rng.uniform(0.5, 2, size=(N, 1))
    out['texcoord6'] = np.concatenate([rng.uniform(-60, 60, size=(N, 3)), np.ones((N, 1))], 1)
    if 'blendindices0' in out:
        # D3DCOLOR indices: the skinned shaders scale by 765.01 (= 255 * 3) to a constant index.
        out['blendindices0'] = rng.integers(0, 50, size=(N, 4)) / 255.0
    return out


def constants(point_lights):
    c = rng.uniform(-1, 1, size=(256, 4))
    c[0] = rng.uniform(0, 0.4, 4)
    c[1, :3] = rng.uniform(-300, 300, 3)
    c[3] = [rng.choice([0.5, 1.0]), rng.uniform(0, 1), rng.uniform(0, 1), rng.uniform(0, 1)]
    c[20] = [1, point_lights, rng.uniform(2, 40), rng.uniform(0, 2)]
    c[21, :3] = rng.uniform(0, 1, 3)
    c[22] = unit(1)[0]
    c[22, 3] = rng.uniform(0, 2)
    for k in range(19):
        c[23 + 2 * k, :3] = rng.uniform(0, 1.5, 3)
        c[24 + 2 * k] = [*rng.uniform(-150, 150, 3), rng.uniform(40, 300)]
    return c


def compare(name, a_shader, b_shader, c, ins, tol, skip_fog=False):
    a, ka = a_shader.run(ins, c, texture, N)
    b, kb = b_shader.run(ins, c, texture, N)
    if (ka != kb).any():
        return '%s: texkill differs on %d inputs' % (name, (ka != kb).sum())
    live = ~ka
    worst = 0.0
    for sem in a:
        if sem not in b:
            return '%s: output %s missing' % (name, sem)
        x, y = a[sem][live], b[sem][live]
        if skip_fog and sem == 'texcoord7':
            x, y = x[:, :3], y[:, :3]
        same = np.isclose(x, y, rtol=tol, atol=tol, equal_nan=True)
        with np.errstate(invalid='ignore'):
            diff = np.where(same, 0.0, np.nan_to_num(np.abs(x - y) / (1 + np.abs(x)), nan=1.0))
        worst = max(worst, float(diff.max()) if diff.size else 0.0)
    if worst > tol:
        return '%s: max relative difference %.3g' % (name, worst)
    return None


def glow_rgb(name, text):
    """Stock SM3010/SM3011 scale the glow colour by the glow map's red only (mad r2.xyz, r2, r3.x, c0); the rebuilt
    ones use its colour, as ShadowLightShader does (shaders/lighting30.hlsl). Keeps the sampled colour in r31 before
    r3.yzw are reused, and uses it there."""
    free = not re.search(r'\br31\b', text)
    text, loads = re.subn(r'^(texld r3(?:\.xyzw)?, t0\S*, s6)$', r'\1\nmov r31, r3', text, flags=re.M)
    text, uses = re.subn(r'^(mad_pp r2\.xyz, r2\S*, )r3\.x(?:xxx)?(, c0\S*)$', r'\1r31\2', text, flags=re.M)
    if not free or loads != 1 or uses != 1:
        raise SystemExit('unexpected stock %s: glow map load or use not found' % name)
    return text


def main(stock_dir, new_dir):
    failures = []
    names = sorted(f[:-4] for f in os.listdir(new_dir) if f.endswith('.asm'))
    for name in names:
        ref = listing(os.path.join(stock_dir, name + '.asm'))
        if name in ('SM3010.pso', 'SM3011.pso'):
            ref = glow_rgb(name, ref)
        stock = Shader(ref)
        new = Shader(listing(os.path.join(new_dir, name + '.asm')))
        rebuilt = name in REBUILT
        counts = range(0, 4) if rebuilt else [3]
        for lights in counts:
            for trial in range(3):
                c = constants(lights)
                ins = inputs_for(stock)
                ins.update({k: v for k, v in inputs_for(new).items() if k not in ins})
                vertex = name.endswith('.vso')
                err = compare('%s lights=%d' % (name, lights), stock, new, c, ins, 2e-4 if rebuilt else 1e-9, vertex)
                if not err and vertex:
                    # Stock fog with its clip z row replaced by the w row (dp4 o0.w, cN) is the fog from w.
                    row = int(re.search(r'^dp4 o0\.w, c(\d+)', listing(os.path.join(new_dir, name + '.asm')),
                                        re.M).group(1))
                    from_w = c.copy()
                    from_w[row - 1] = c[row]
                    x = stock.run(ins, from_w, texture, N)[0]['texcoord7'][:, 3]
                    y = new.run(ins, c, texture, N)[0]['texcoord7'][:, 3]
                    if not np.allclose(x, y, rtol=1e-9, atol=1e-9, equal_nan=True):
                        err = '%s: fog differs from stock fog from w' % name
                if err:
                    failures.append(err)
                    break
        if rebuilt:
            # Past stock's 3 point lights, each light must add the term stock adds for a light in a slot.
            # Light terms add linearly when fog is off (c3.z = c3.w = 0, fog factor 0), so
            # new(L1 L2 L3 L4) = stock(L1 L2 L3) + stock(L1 L2 L4) - stock(L1 L2).
            for trial in range(3):
                c = constants(4)
                c[3, 2:] = 0
                ins = inputs_for(new)
                ins['texcoord7'][:, 3] = 0
                got, killed = new.run(ins, c, texture, N)
                three = c.copy()
                three[20, 1] = 3
                swapped = three.copy()
                swapped[27:29] = c[29:31]
                two = c.copy()
                two[20, 1] = 2
                expect = sum(sign * stock.run(ins, cc, texture, N)[0]['color0'][:, :3]
                             for sign, cc in ((1, three), (1, swapped), (-1, two)))
                diff = (np.abs(expect - got['color0'][:, :3]) / (1 + np.abs(expect)))[~killed].max()
                if diff > 2e-4:
                    failures.append('%s: fourth light term differs by %.3g' % (name, diff))
                    break
        print('%-12s %s' % (name, 'rebuilt' if rebuilt else 'converted'), flush=True)
    for f in failures:
        print('FAIL', f)
    print('PASS' if not failures else '%d failures' % len(failures))
    return 0 if not failures else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2]))
