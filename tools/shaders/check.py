"""Checks the rebuilt Lighting30 shaders against the shipped ones with emu.py.

check.py <stock listing dir> <new listing dir>
Listings are dis.exe output named <shader>.asm (SM3001.pso.asm, ...).
- Converted shaders (same code, 3.0 registers) must give the same outputs as stock; a converted vertex shader's fog
  (texcoord7.w) must equal stock's with clip z replaced by w, clamped to 0-1 (conv.py fog_from_w). The environment
  map shaders' is texcoord4.x, not clamped.
- The environment map pixel shaders must match stock with c11.y at 0. With c11.y at 1 (env_map.py), vertex
  and pixel shaders run together must match SLS2050/SLS2051 with SLS2057/SLS2058, times the fog fade (texcoord4.x).
- Rebuilt light shaders must match stock for 0-3 point lights (all stock reads) and, past that, add each extra
  light exactly as a separate stock-style term would. Vertex colours reach outside 0-1, which stock's ps_2_x clamps. With c21.w negative (converted geometry), the specular of
  SM3001/SM3011 must instead be what ShadowLightShader's passes add up to: SLS2017 for the default light, SLS2055,
  SLS2053 and SLS2051 for groups of 3, 2 and 1 point lights, or SLS2034 for exactly two without a glow map.
"""
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Shader  # noqa: E402

N = 4000
REBUILT = ['SM3000.pso', 'SM3001.pso', 'SM3010.pso', 'SM3011.pso']
SPECULAR = ['SM3001.pso', 'SM3011.pso']
SPECULAR_PASSES = [2017, 2034, 2051, 2053, 2055]
ENV_MAP_PIXEL = {'SM3024.pso': 'SLS2057.pso', 'SM3025.pso': 'SLS2058.pso'}
ENV_MAP_VERTEX = {'SM3012.vso': 'SLS2050.vso', 'SM3013.vso': 'SLS2050.vso',
                  'SM3014.vso': 'SLS2051.vso', 'SM3015.vso': 'SLS2051.vso'}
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
        if sem.startswith('color') and shader.kind == 'ps':
            out[sem] = rng.uniform(-4, 5, size=(N, 4))  # extrapolated at a triangle's edge: must act as clamped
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
    c[21] = [*rng.uniform(0, 1, 3), 1]
    c[22] = unit(1)[0]
    c[22, 3] = rng.uniform(0, 2)
    for k in range(19):
        c[23 + 2 * k, :3] = rng.uniform(0, 1.5, 3)
        c[24 + 2 * k] = [*rng.uniform(-150, 150, 3), rng.uniform(40, 300)]
    return c


def compare(name, a_shader, b_shader, c, ins, tol, fog=None):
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
        if fog and sem == fog[0]:
            x, y = np.delete(x, fog[1], 1), np.delete(y, fog[1], 1)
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


def specular_error(name, new, reference):
    """New shader minus itself with the specular off, against the stock passes (reference: number -> shader) with a
    black base texture. The stock normal map is sampler 1 in the combined passes and 0 in the specular-only ones."""
    def norm(v):
        return v / np.linalg.norm(v, axis=1, keepdims=True)

    def wide(v, w=1.0):
        return np.concatenate([v, np.broadcast_to(np.asarray(w, float).reshape(-1, 1), (N, 1))], 1)

    clamped = faded = over = 0

    def black_base(sampler, uv):
        return np.tile([0, 0, 0, 1.0], (N, 1)) if sampler == 0 else texture(sampler, uv)

    for lights in (0, 1, 2, 3, 4, 5, 19):
        c = constants(lights)
        c[3] = [1, 0, 0, 0]
        c[20, 2] = rng.uniform(2, 8)
        c[21, 3] = -1
        c[21, :3] *= 4  # HDR light colours, so that the clamp is reached
        c[23:61:2, :3] *= 4
        ins = inputs_for(new)
        ins['texcoord7'][:, 3] = 0
        # Perpendicular axes: ShadowLightShader measures the distance to a light in tangent space.
        x, y = (ins['texcoord%d' % k][:, :3] for k in (3, 4))
        z = np.cross(x, y)
        for semantic, axis in (('texcoord3', x), ('texcoord4', np.cross(z, x)), ('texcoord5', z)):
            ins[semantic] = wide(norm(axis))
        off = c.copy()
        off[22, 3] = 0
        got = (new.run(ins, c, texture, N)[0]['color0'] - new.run(ins, off, texture, N)[0]['color0'])[:, :3]
        axes = [norm(ins['texcoord%d' % k][:, :3]) for k in (3, 4, 5)]
        position = ins['texcoord6'][:, :3]

        def tangent(v):
            return np.stack([(axis * v).sum(1) for axis in axes], 1)

        view = norm(tangent(c[1, :3] - position))
        terms = [(c[21, :3] * c[20, 3], tangent(np.broadcast_to(c[22, :3], (N, 3))))]
        sun = terms[0]
        for k in range(lights):
            to_light = c[24 + 2 * k, :3] - position
            terms.append((c[23 + 2 * k, :3], norm(tangent(to_light)), tangent(to_light), c[24 + 2 * k, 3]))
        n = norm(2 * (texture(1, ins['texcoord0'])[:, :3] - 0.5))
        expect = 0
        black = np.zeros((N, 4))
        k = np.zeros((256, 4))
        k[1, 3] = 1
        k[3, :3] = sun[0]
        k[27] = [1, 0, c[20, 2], 0]
        points = terms[1:]
        if lights == 2 and name == 'SM3001.pso':
            k[2, 3] = 3
            ins2 = {'texcoord0': ins['texcoord0'], 'color0': black, 'color1': black, 'texcoord1': wide(position),
                    'texcoord2': wide(sun[1]), 'texcoord5': wide(view + sun[1])}
            for j, (color, direction, _, _) in enumerate(points):
                k[4 + j, :3] = color
                k[19 + j] = c[24 + 2 * j]
                ins2['texcoord%d' % (3 + j)] = wide(direction)
                ins2['texcoord%d' % (6 + j)] = wide(view + direction)
            expect = reference[2034].run(ins2, k, black_base, N)[0]['color0'][:, :3] * c[22, 3]
            over += (expect > c[22, 3]).sum()
        else:
            expect = reference[2017].run({'texcoord0': ins['texcoord0'], 'color0': black, 'color1': black,
                                          'texcoord1': wide(sun[1]), 'texcoord3': wide(norm(view + sun[1]))},
                                         k, black_base, N)[0]['color0'][:, :3] * c[22, 3]
            while points:
                group, points = points[:3], points[3:]
                shader = reference[{3: 2055, 2: 2053, 1: 2051}[len(group)]]
                pins = {'texcoord0': ins['texcoord0']}
                for (color, direction, to_light, radius), slot, dir_in, half_in in zip(
                        group, (3, 4, 5), ('texcoord1', 'texcoord2', 'texcoord5'),
                        ('texcoord3', 'texcoord4', 'texcoord6')):
                    k[slot] = [*color, 1]
                    pins[dir_in] = wide(to_light, radius)
                    pins[half_in] = wide(view + direction)
                term = shader.run(pins, k, lambda _, uv: texture(1, uv), N)[0]['color0'][:, :3]
                clamped += (term == 1).sum()
                expect = expect + term * c[22, 3]
        for _, direction, *_ in terms:
            faded += ((n * direction).sum(1) <= 0.2).sum()
        diff = (np.abs(expect - got) / (1 + np.abs(expect))).max()
        if not diff <= 2e-4:
            return '%s lights=%d: specular differs from stock passes by %.3g' % (name, lights, diff)
    if not clamped or not faded or (name == 'SM3001.pso' and not over):
        return '%s: specular check never reached the clamp or the fade' % name
    return None


def env_map_error(name, stock_dir, new_dir, new):
    """Runs the converted-geometry mode from the vertex to the pixel, against ShadowLightShader's own vertex and
    pixel shaders and its fog pass. Each vertex stands for a pixel."""
    vanilla = Shader(listing(os.path.join(stock_dir, ENV_MAP_PIXEL[name] + '.asm')))
    for vertex_name, vanilla_name in ENV_MAP_VERTEX.items():
        vertex = Shader(listing(os.path.join(new_dir, vertex_name + '.asm')))
        vanilla_vertex = Shader(listing(os.path.join(stock_dir, vanilla_name + '.asm')))
        ins = inputs_for(vanilla_vertex)
        ins['texcoord0'][:, 2:] = 0
        c = constants(3)
        c[44] = [4000, 5000, rng.uniform(0.5, 2), 0]  # fog range over the distances the inputs reach
        old = c.copy()
        old[14] = c[44]
        first = 0
        if vanilla_name == 'SLS2051.vso':
            ins['blendindices0'] = rng.integers(0, 18, size=(N, 4)) / 255.0
            first = 1
            old[1:5], old[9:12], old[44:98] = c[20:24], c[28:31], c[52:106]
        old[first + 2] = old[first + 3]  # fog from w (conv.py fog_from_w)
        pins = vertex.run(ins, c, texture, N)[0]
        old_pins = vanilla_vertex.run(ins, old, texture, N)[0]
        p = constants(3)
        p[11, 1] = 1
        q = p.copy()
        q[27] = p[11]
        q[27, 0] = 'color0' in vertex.inputs.values()  # multiply by the vertex colour
        q[1, 3] = p[3, 0]
        got = new.run(pins, p, texture, N)[0]['color0'][:, :3]
        expect = vanilla.run(old_pins, q, texture, N)[0]['color0'][:, :3] * pins['texcoord4'][:, :1]
        if not np.ptp(pins['texcoord4'][:, 0]) > 0.5 or not np.allclose(expect, got, rtol=1e-6, atol=1e-6):
            return '%s with %s: converted reflection differs from %s with %s by %.3g' % (
                name, vertex_name, ENV_MAP_PIXEL[name], vanilla_name, np.abs(expect - got).max())
    return None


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
        specular = name in SPECULAR
        counts = range(0, 4) if rebuilt else [3]
        for lights in counts:
            for trial in range(3):
                c = constants(lights)
                c[11, 1] = 0
                ins = inputs_for(stock)
                ins.update({k: v for k, v in inputs_for(new).items() if k not in ins})
                vertex = name.endswith('.vso')
                fog = (('texcoord4', 0) if name in ENV_MAP_VERTEX else ('texcoord7', 3)) if vertex else None
                err = compare('%s lights=%d' % (name, lights), stock, new, c, ins, 2e-4 if rebuilt else 1e-9, fog)
                if not err and vertex:
                    # Stock fog with its clip z row replaced by the w row (dp4 o0.w, cN) is the fog from w.
                    row = int(re.search(r'^dp4 o0\.w, c(\d+)', listing(os.path.join(new_dir, name + '.asm')),
                                        re.M).group(1))
                    from_w = c.copy()
                    from_w[row - 1] = c[row]
                    x = stock.run(ins, from_w, texture, N)[0][fog[0]][:, fog[1]]
                    if name not in ENV_MAP_VERTEX:
                        x = np.clip(x, 0, 1)
                    y = new.run(ins, c, texture, N)[0][fog[0]][:, fog[1]]
                    if not np.allclose(x, y, rtol=1e-9, atol=1e-9, equal_nan=True):
                        err = '%s: fog differs from stock fog from w' % name
                if not err and name in ENV_MAP_PIXEL:
                    err = env_map_error(name, stock_dir, new_dir, new)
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
        if specular:
            err = specular_error(name, new, {k: Shader(listing(os.path.join(stock_dir, 'SLS%d.pso.asm' % k)))
                                             for k in SPECULAR_PASSES})
            if err:
                failures.append(err)
        print('%-12s %s' % (name, 'rebuilt' if rebuilt else 'converted'), flush=True)
    for f in failures:
        print('FAIL', f)
    print('PASS' if not failures else '%d failures' % len(failures))
    return 0 if not failures else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2]))
