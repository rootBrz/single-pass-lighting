"""Turns a dis.exe listing of a vs_2_0 / ps_2_x shader into assembler source (asm.exe), optionally as 3.0.

Direct3D 9 pairs a ps_3_0 pixel shader only with a vs_3_0 vertex shader, so every shipped shader that shares a
pass with a rebuilt ps_3_0 one is converted too. So are the passes drawn over those (environment map, actor shadow
receivers): Direct3D 9 does not promise that a vs_2_0 and a vs_3_0 shader give the same depth, and an overlay that
misses by a bit flickers. The conversion keeps every instruction and only renames
registers: ps t#/v# inputs become v# with texcoord/color semantics, vs oPos/oD#/oT# outputs become o# with
the same semantics, and writes to oD# saturate: 2.0 clamps colour outputs to 0-1, 3.0 leaves o# as written (a vertex
colour out of range then spreads over its triangles: a black streak on NVN_RockCanyon11). Pixel shader colour inputs
are clamped and centroid for the same reason: ps_2_x clamps v# to 0-1, and with multisampling a triangle seen almost
edge-on extrapolates it far out of range at its edge.
With --sm3 a vertex shader's fog distance is also taken from clip-space (x, y, w) instead of (x, y, z): stock
clip z is view depth minus about the near distance, but with a reversed depth projection (LOD Flicker Fix) it
is near 0 for distant points, and the fog is lost except where x and y grow (zoom). w is view depth either way.
The fog weight saturates too: ShadowLightShader sends it through oD1, which clamps, while Lighting30 sends it through
oT7. Nearer than the fog start it is exp(power * log(0)), whose value is up to the driver. The environment map shaders
send 1 - weight through oT4.x, as ShadowLightShader's do; that stays as it is.
Usage: conv.py in.asm out.asm [--sm3]
"""
import re
import sys

_DCL = {'dcl_weight': 'dcl_blendweight', 'dcl_blend': 'dcl_blendindices'}
_NO_OPERANDS = {'else', 'endif', 'endrep', 'endloop', 'break', 'ret', 'nop'}


def fog_from_w(body):
    """Stock: dp4 o0.w, c, src / dp4 rP.xyz / dp3 rD, rP, rP (fog distance) / mov o0.xyz, rP. Older Wine prints
    source registers with .xyzw, newer without."""
    w = next(re.match(r'^dp4 o0\.w, (\S+), (\S+)$', l) for l in body if l.startswith('dp4 o0.w,'))
    m = next(i for i, l in enumerate(body) if l.startswith('mov o0.xyz,'))
    clip = re.match(r'^mov o0\.xyz, (r\d+)(?:\.xyzw)?$', body[m]).group(1)
    d = max(i for i in range(m)
            if re.match(r'^dp3 r\d+\.[xyzw], %s(?:\.xyzw)?, %s(?:\.xyzw)?$' % (clip, clip), body[i]))
    source = w.group(2).split('.')[0]
    assert not any(l.split(' ')[1].startswith(source) for l in body[body.index(w.group(0)) + 1:d] if ' ' in l), source
    fog = [i for i, l in enumerate(body) if re.match(r'^exp o\d\.w,', l)]
    if fog:
        assert len(fog) == 1, fog
        body[fog[0]] = body[fog[0]].replace('exp', 'exp_sat', 1)
    else:
        assert sum(bool(re.match(r'^add o\d\.x, -r\d+', l)) for l in body) == 1, 'no fog output'
    body[d:m + 1] = ['mov o0.xyz, %s.xyzw' % clip, 'dp4 %s.z, %s, %s' % (clip, w.group(1), w.group(2)), body[d]] + \
        body[d + 1:m]


def convert(listing, sm3):
    lines = [l.strip() for l in listing.splitlines()
             if l.strip() and not l.startswith('====') and l.isascii() and l.isprintable()]
    # Newer Wine can print stray bytes after the code.
    lines = lines[:1] + [l for l in lines[1:] if ' ' in l or l in _NO_OPERANDS]
    header = lines[0]
    kind = header[:2]
    body = []
    rename = {}
    decls = []
    clamps = []
    if sm3 and kind == 'ps':
        index = 0
        for l in lines[1:]:
            m = re.match(r'^dcl(_pp)?(_centroid)?\s+([tv])(\d)$', l.split('.')[0])
            if m:
                _, centroid, file, n = m.groups()
                semantic = ('texcoord' if file == 't' else 'color') + n
                rename[file + n] = 'v%d' % index
                if file == 'v':
                    centroid = '_centroid'
                    rename['v' + n] = 'r%d' % (31 - int(n))
                    assert not re.search(r'\b%s\b' % rename['v' + n], listing), rename['v' + n] + ' is in use'
                    mask = l.partition('.')[2]  # the declared components: the vertex shader may write no others
                    clamps.append('mov_sat %s, v%d' % (rename['v' + n] + ('.' + mask if mask else ''), index))
                decls.append('dcl_%s%s v%d' % (semantic, centroid or '', index))
                index += 1
    if sm3 and kind == 'vs':
        used = sorted(set(re.findall(r'\bo(Pos|D\d|T\d)\b', listing)), key=lambda s: (s != 'Pos', s))
        for i, reg in enumerate(used):
            semantic = 'position' if reg == 'Pos' else ('color' if reg[0] == 'D' else 'texcoord') + reg[1]
            rename['o' + reg] = 'o%d' % i
            decls.append('dcl_%s o%d' % (semantic, i))
    for l in lines[1:]:
        op = l.split(' ')[0]
        if op == 'def':
            reg, values = re.split(r'\s*[=,]\s*', l[4:], maxsplit=1)  # Wine: "def c1 = x, ..." or "def c1, x, ..."
            body.append('def %s, %s' % (reg.strip(), ', '.join(repr(float(v)) for v in values.split(','))))
            continue
        if sm3 and kind == 'ps' and re.match(r'^dcl(_pp)?(_centroid)?\s+[tv]\d', l):
            continue
        if op in _DCL:
            l = _DCL[op] + l[len(op):]
        l = re.sub(r'\ba\.', 'a0.', l)
        l = re.sub(r'\bc(\d+)\[a0\.([xyzw])\]', r'c[a0.\2 + \1]', l)  # newer Wine prints c52[a0.y]
        l = re.sub(r'\bc\[a0\.([xyzw]) \+ (\d+)\]', r'c\2[a0.\1]' if sm3 else r'c[a0.\1 + \2]', l)
        if sm3 and kind == 'vs' and re.match(r'^\w+ oD\d', l):
            l = re.sub(r'^(\w+)', r'\1_sat', l, count=1)
        if rename:
            l = re.sub(r'\b(o(?:Pos|D\d|T\d)|[tv]\d)\b', lambda m: rename.get(m.group(1), m.group(1)), l)
        body.append(l)
    if sm3:
        header = kind + '_3_0'
        # dcl of inputs/samplers must precede code; put the new ones after the existing dcl block.
        first_code = next(i for i, l in enumerate(body) if not l.startswith(('def', 'dcl')))
        body[first_code:first_code] = decls + clamps
        if kind == 'vs' and any(l.startswith('mov o0.xyz,') for l in body):
            fog_from_w(body)
    elif header.endswith('_2_1'):
        header = kind + '_2_x'
    return '\n'.join([header] + body) + '\n'


if __name__ == '__main__':
    src, dst = sys.argv[1], sys.argv[2]
    open(dst, 'w').write(convert(open(src, errors='replace').read(), '--sm3' in sys.argv[3:]))
