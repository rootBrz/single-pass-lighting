"""Small D3D9 shader-assembly emulator (vs/ps 2.x and 3.0), for checking rebuilt shaders against the shipped ones.

Runs the disassembler's listing (dis.exe output) over N inputs at once with numpy. Covers the instructions the
Lighting30 shaders use. Branch conditions must be uniform across the N inputs (they compare constants here).
Inputs and outputs are keyed by semantic: 'texcoord3', 'color0', 'position', 'normal0', ...
"""
import re

import numpy as np

_DEFAULT_SEMANTIC = {'dcl': 'color', 'dcl_weight': 'blendweight', 'dcl_blend': 'blendindices'}
_SWIZ = {'x': 0, 'y': 1, 'z': 2, 'w': 3, 'r': 0, 'g': 1, 'b': 2, 'a': 3}
_SRC = re.compile(r'^(-?)(\|?)([a-zA-Z]+)(\d*)(?:\[([^\]]+)\])?(_abs)?(?:\.([xyzw]+))?\|?$')


def _parse_src(text):
    text = text.strip()
    rel = None
    m = re.match(r'^(-?)(\|?)c\[a(?:0)?\.([xyzw]) \+ (\d+)\]\|?(?:\.([xyzw]+))?$', text)
    if m:  # c[a.x + 52]
        neg, ab, comp, base, sw = m.groups()
        return dict(neg=bool(neg), abs=bool(ab), file='c', index=int(base), rel=_SWIZ[comp], swiz=_swiz(sw))
    m = _SRC.match(text)
    if not m:
        raise ValueError('source: ' + text)
    neg, bar, file, index, rel, suffix, sw = m.groups()
    ab = bar or suffix  # |r3.w| or, from newer Wine, r3_abs.w
    if rel:
        raise ValueError('relative source not supported: ' + text)
    return dict(neg=bool(neg), abs=bool(ab), file=file, index=int(index) if index else 0, rel=None, swiz=_swiz(sw))


def _swiz(sw):
    if not sw:
        return [0, 1, 2, 3]
    s = [_SWIZ[c] for c in sw]
    return (s + [s[-1]] * 4)[:4]


def _parse_dst(text):
    m = re.match(r'^([a-zA-Z]+)(\d*)(?:\.([xyzw]+))?$', text.strip())
    if not m:
        raise ValueError('destination: ' + text)
    file, index, mask = m.groups()
    return dict(file=file, index=int(index) if index else 0, mask=[_SWIZ[c] for c in (mask or 'xyzw')])


class Shader:
    def __init__(self, listing):
        self.defs = {}
        self.inputs = {}   # register name -> semantic
        self.outputs = {}  # register name -> semantic
        self.code = []
        self.kind = None
        for raw in listing.splitlines():
            line = raw.strip()
            if not line or line.startswith('====') or line.startswith('//') or not (line.isascii() and line.isprintable()):
                continue
            if re.match(r'^(vs|ps)_\d_\w+$', line):
                self.kind, self.major = line[:2], int(line[3])
                continue
            op, _, rest = line.partition(' ')
            args = [a.strip() for a in rest.split(',')] if rest else []
            if op == 'def':
                reg, value = rest.split('=') if '=' in rest else (args[0], ','.join(args[1:]))
                self.defs[int(reg.strip()[1:])] = [float(v) for v in value.split(',')]
            elif op == 'defi':
                reg, value = rest.split('=')
                self.defis = getattr(self, 'defis', {})
                self.defis[reg.strip()] = [int(v) for v in value.split(',')]
            elif op.startswith('dcl'):
                self._dcl(op, args[0])
            else:
                self.code.append((op, args))

    def _dcl(self, op, reg):
        reg = reg.split('.')[0]
        if reg[0] == 's':
            return
        base = op.split('_')[0:2]
        name = '_'.join(base) if len(base) > 1 else base[0]
        semantic = _DEFAULT_SEMANTIC.get(name, name[4:] if name.startswith('dcl_') else None)
        semantic = re.sub(r'_(pp|centroid)', '', semantic)
        if self.kind == 'ps' and self.major < 3:  # t# are texcoords, v# colours
            semantic = 'texcoord' + reg[1:] if reg[0] == 't' else 'color' + reg[1:]
        if not re.search(r'\d$', semantic):
            semantic += '0'
        (self.outputs if reg[0] == 'o' else self.inputs)[reg] = semantic

    def run(self, inputs, constants, texture, n):
        """inputs: semantic -> (n,4); constants: (256,4) floats. Returns (outputs by semantic, killed mask)."""
        c = np.array(constants, dtype=np.float64)
        for i, v in self.defs.items():
            c[i] = v
        regs = {}
        for reg, sem in self.inputs.items():
            regs[reg] = np.array(inputs[sem], dtype=np.float64).reshape(n, 4)
            if self.kind == 'ps' and self.major < 3 and reg[0] == 'v':
                regs[reg] = np.clip(regs[reg], 0.0, 1.0)  # Direct3D 9 clamps colour inputs before ps_3_0
        killed = np.zeros(n, dtype=bool)
        out = {}

        def get(src):
            f = src['file']
            if f == 'c':
                if src['rel'] is not None:
                    idx = np.rint(regs['a0'][:, src['rel']]).astype(int) + src['index']
                    v = c[idx]
                else:
                    v = np.broadcast_to(c[src['index']], (n, 4))
            else:
                name = 'a0' if f == 'a' else f + str(src['index'])
                v = regs.get(name)
                if v is None:
                    v = np.zeros((n, 4))
            v = v[:, src['swiz']]
            if src['abs']:
                v = np.abs(v)
            return -v if src['neg'] else v

        def put(dst, value, sat):
            if sat:
                value = np.clip(value, 0.0, 1.0)
            f = dst['file']
            name = {'oPos': 'oPos', 'oC': 'oC0', 'a': 'a0'}.get(f, None)
            name = name or (f + str(dst['index']))
            if f == 'oC':
                name = 'oC' + str(dst['index'])
            cur = regs.setdefault(name, np.zeros((n, 4)))
            for k in dst['mask']:
                cur[active, k] = value[active, k]

        def scalar(v):  # replicate swizzle: first selected component
            return v[:, 0:1]

        pc = 0
        code = self.code
        loops = []  # [start pc, iterations left]
        active = np.ones(n, bool)  # lanes inside every open if/else
        branches = []  # [(lanes active at the if, its condition)]
        while pc < len(code):
            op, args = code[pc]
            pc += 1
            base, *mods = op.split('_')
            sat = 'sat' in mods
            if base == 'rep':
                count = self.defis[args[0].split('.')[0]][0]
                if count <= 0:
                    pc = self._skip_to(pc, 'rep', 'endrep')
                else:
                    loops.append([pc, count])
                continue
            if base == 'endrep':
                loops[-1][1] -= 1
                if loops[-1][1] > 0:
                    pc = loops[-1][0]
                else:
                    loops.pop()
                continue
            if base == 'break':
                a, b = get(_parse_src(args[0]))[:, 0], get(_parse_src(args[1]))[:, 0]
                cond = {'lt': a < b, 'ge': a >= b, 'gt': a > b, 'le': a <= b, 'eq': a == b, 'ne': a != b}[mods[0]]
                if cond.min() != cond.max():
                    raise ValueError('divergent break')
                if cond[0]:
                    pc = self._skip_to(loops.pop()[0], 'rep', 'endrep')
                continue
            if base in ('if', 'else', 'endif'):
                # Both sides run, each writing only its lanes, so per-pixel branches work as on a GPU.
                if base == 'if':
                    a, b = get(_parse_src(args[0]))[:, 0], get(_parse_src(args[1]))[:, 0]
                    cond = {'lt': a < b, 'ge': a >= b, 'gt': a > b, 'le': a <= b, 'eq': a == b, 'ne': a != b}[mods[0]]
                    branches.append((active, cond))
                    active = active & cond
                elif base == 'else':
                    active = branches[-1][0] & ~branches[-1][1]
                else:
                    active = branches.pop()[0]
                continue
            dst = _parse_dst(args[0])
            src = [get(_parse_src(a)) for a in args[1:]]
            if base == 'texkill':
                v = get(_parse_src(args[0]))
                killed |= active & (v[:, :4] < 0).any(axis=1)
                continue
            if base == 'mov' or base == 'mova':
                r = src[0]
            elif base == 'add':
                r = src[0] + src[1]
            elif base == 'mul':
                r = src[0] * src[1]
            elif base == 'mad':
                r = src[0] * src[1] + src[2]
            elif base == 'dp3':
                r = np.repeat((src[0][:, :3] * src[1][:, :3]).sum(1, keepdims=True), 4, 1)
            elif base == 'dp4':
                r = np.repeat((src[0] * src[1]).sum(1, keepdims=True), 4, 1)
            elif base == 'dp2add':
                r = np.repeat((src[0][:, :2] * src[1][:, :2]).sum(1, keepdims=True) + scalar(src[2]), 4, 1)
            elif base == 'max':
                r = np.maximum(src[0], src[1])
            elif base == 'min':
                r = np.minimum(src[0], src[1])
            elif base == 'slt':
                r = (src[0] < src[1]).astype(np.float64)
            elif base == 'abs':
                r = np.abs(src[0])
            elif base == 'frc':
                r = src[0] - np.floor(src[0])
            elif base == 'cmp':
                r = np.where(src[0] >= 0, src[1], src[2])
            elif base == 'lrp':
                r = src[0] * src[1] + (1 - src[0]) * src[2]
            elif base == 'nrm':
                v = src[0][:, :3]
                length = np.sqrt((v * v).sum(1, keepdims=True))
                with np.errstate(divide='ignore', invalid='ignore'):
                    r = np.concatenate([v / length, np.ones((n, 1))], 1)
            elif base in ('rcp', 'rsq', 'exp', 'log', 'pow'):
                x = scalar(src[0])
                with np.errstate(divide='ignore', invalid='ignore', over='ignore'):
                    if base == 'rcp':
                        r = np.where(x == 0, np.inf, 1 / np.where(x == 0, 1, x))
                    elif base == 'rsq':
                        ax = np.abs(x)
                        r = np.where(ax == 0, np.inf, 1 / np.sqrt(np.where(ax == 0, 1, ax)))
                    elif base == 'exp':
                        r = np.exp2(x)
                    elif base == 'log':
                        r = np.log2(np.abs(x))
                    else:
                        r = np.power(np.abs(x), scalar(src[1]))
                r = np.repeat(r, 4, 1)
            elif base == 'texld':
                sampler = int(args[2].strip()[1:])
                r = texture(sampler, src[0])
            else:
                raise ValueError('unsupported instruction: ' + op)
            put(dst, r, sat)
        for reg, sem in self.outputs.items():
            out[sem] = regs.get(reg, np.zeros((n, 4)))
        if self.kind == 'ps':
            out['color0'] = regs.get('oC0', np.zeros((n, 4)))
        elif self.major < 3:
            for name, sem in [('oPos', 'position0'), ('oD0', 'color0'), ('oD1', 'color1')]:
                if name in regs:
                    out[sem] = regs[name]
            for k in range(8):
                if 'oT%d' % k in regs:
                    out['texcoord%d' % k] = regs['oT%d' % k]
        return out, killed

    def _skip_to(self, pc, open_op, close_op):
        depth = 0
        while pc < len(self.code):
            op = self.code[pc][0]
            pc += 1
            if op == open_op:
                depth += 1
            elif op == close_op:
                if depth == 0:
                    return pc
                depth -= 1
        raise ValueError('unbalanced ' + open_op)
