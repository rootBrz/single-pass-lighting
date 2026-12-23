"""Fails when a 3.0 shader breaks a Direct3D 9 rule. Windows' Direct3D 9 rejects such a shader, or a GPU draws it wrong, but
DXVK, Wine and D3DXAssembleShader accept it, so it looks fine here (SM3024 and SM3025 in 1.7). Run by build.sh and
shaders/build.sh. The rules, from Microsoft's shader assembly reference unless marked:
- At most 512 instruction slots: more depends on the driver (MaxPixelShader30InstructionSlots).
- One constant and one input register per instruction (one read port each), three temporary ones.
- Constants are read all with abs or all without.
- nrm, crs, pow, m4x4: the result must not overwrite a source (pow: the exponent).
- rcp, rsq, exp, log, pow read one component. No _sat on texture reads, frc and sincos.
- No gradient (texld, dsx, dsy) and no colour output inside a dynamic branch.
- Inputs, outputs and samplers are declared; oC0 and the position are written whole.
- Register numbers in range (also found by Wine's tests on Windows): the assembler accepts too high ones.
- A vertex shader declares every component its pixel shaders declare and writes those they read (Shader Model 3 page).
- No position1 output: AMD's Windows driver fails to draw with it (Wine's tests).
- No temporary component is read before it is written (not on those pages: undefined, so GPUs differ).

limits.py <shader file>...
"""
import os
import struct
import sys

LIMIT = 512
# Slots by opcode (D3DSHADER_INSTRUCTION_OPCODE_TYPE), from Microsoft's vs_3_0 and ps_3_0 instruction tables. Anything not
# listed takes one. Declarations, def, defi, defb and comments take none.
SLOTS = {18: 2, 20: 4, 21: 3, 22: 4, 23: 3, 24: 2, 16: 3, 32: 3, 33: 2, 34: 3, 36: 3, 37: 8, 25: 2, 26: 3, 27: 3, 29: 2,
         38: 3, 39: 2, 40: 3, 41: 3, 45: 3, 65: 2, 90: 2, 91: 2, 92: 2, 93: 3, 95: 5, 96: 3}
DCL, DEF, FREE = 31, 81, {30, 31, 47, 48, 81}
TEXKILL, TEXLD, M4X4, NRM, CRS, POW = 65, 66, 20, 36, 33, 32
IF, ELSE, ENDIF = (40, 41), 42, 43
FLOW = {25, 26, 27, 28, 29, 30, 38, 39, 40, 41, 42, 43, 44, 45, 96}  # no destination
SCALAR = {6, 7, 14, 15, 32}  # rcp, rsq, exp, log, pow
READS = {8: 0b0111, 9: 0b1111, 20: 0b1111, 33: 0b0111, 36: 0b0111}  # dp3, dp4, m4x4, crs, nrm: whatever they write
KNOWN = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 18, 19, 20, 32, 33, 35, 36, 40, 41, 42, 43, 46, 65, 66, 88, 90,
         91, 92}
TEMP, INPUT, CONST, OUTPUT, COLOUR, SAMPLER = 0, 1, 2, 6, 8, 10  # register types
NAMES = {TEMP: 'temporary', INPUT: 'input', CONST: 'constant'}
RELATIVE = 0x2000
# Registers of each type: pixel, vertex.
COUNT = {TEMP: (32, 32), INPUT: (10, 16), CONST: (224, 256), OUTPUT: (0, 12), COLOUR: (4, 0), SAMPLER: (16, 4)}
# Shaders the engine draws together (pass table at 0x01200EDC).
PAIRS = [(('SM3000', 'SM3002', 'SM3003', 'SM3005'),
          ('SM3000', 'SM3001', 'SM3002', 'SM3003', 'SM3004', 'SM3006', 'SM3008', 'SM3009', 'SM3010', 'SM3011', 'SM3037')),
         (('SM3012', 'SM3013', 'SM3014', 'SM3015'), ('SM3024', 'SM3025')),
         (('SM3025', 'SM3026', 'SM3027', 'SM3028'), ('SM3029',))]


def check(data):
    """The slots a shader takes, the rules it breaks, and by semantic the components it declares and those
    it reads (pixel) or writes (vertex)."""
    code = struct.unpack('<%dI' % (len(data) // 4), data)
    if code[0] >> 16 not in (0xFFFE, 0xFFFF) or code[0] & 0xFFFF != 0x0300:
        raise SystemExit('not a 3.0 shader')
    pixel = code[0] >> 16 == 0xFFFF
    i, total, count, broken = 1, 0, 0, []
    declared, semantics, used, cube = {}, {}, {}, set()
    written, saved = {}, []  # components by (type, number); the state at each open if
    absolute = set()

    def bad(text):
        broken.append('instruction %d %s' % (count, text))

    def in_range(kind, number):
        if kind in COUNT and number >= COUNT[kind][not pixel]:
            bad('uses register %d of type %d, which does not exist' % (number, kind))

    def read(kind, number, mask):
        if kind == TEMP and mask & ~written.get((kind, number), 0):
            bad('reads components of r%d never written on some path' % number)
        elif kind == INPUT:
            used[number] = used.get(number, 0) | mask
            if mask & ~declared.get((kind, number), 0):
                bad('reads undeclared components of v%d' % number)
        elif kind == SAMPLER and (kind, number) not in declared:
            bad('reads undeclared s%d' % number)

    while code[i] != 0x0000FFFF:
        opcode = code[i] & 0xFFFF
        if opcode == 0xFFFE:  # comment
            i += 1 + (code[i] >> 16 & 0x7FFF)
            continue
        start, i = i, i + 1 + (code[i] >> 24 & 0xF)
        if opcode == DCL:
            usage, token = code[start + 1], code[start + 2]
            kind, number, mask = token >> 28 & 7 | token >> 8 & 0x18, token & 0x7FF, token >> 16 & 0xF
            declared[kind, number] = declared.get((kind, number), 0) | mask
            in_range(kind, number)
            if kind == SAMPLER:
                if usage >> 27 & 0xF != 2:
                    cube.add(number)
            elif kind == (INPUT if pixel else OUTPUT):
                semantics[usage & 0x1F, usage >> 16 & 0xF] = number
                if not pixel and usage & 0x1F == 0:
                    if usage >> 16 & 0xF:
                        bad('declares a position output other than position0')
                    else:
                        position = number
            continue
        if opcode in FREE:
            if opcode == DEF:
                in_range(CONST, code[start + 1] & 0x7FF)
            continue
        total += SLOTS.get(opcode, 1)
        count += 1
        if opcode not in KNOWN:
            bad('has opcode %d, which this check does not know: add it' % opcode)
            continue
        params, k = [], start + 1
        while k < i:
            token = code[k]
            params.append((token >> 28 & 7 | token >> 8 & 0x18, token & 0x7FF, code[k + 1] if token & RELATIVE else 0, token))
            k += 2 if token & RELATIVE else 1
        dest = None if opcode in FLOW or opcode == TEXKILL or not params else params[0]
        sources = params[1:] if dest else params

        for kind, number, _, _ in params:
            in_range(kind, number)
        for kind, ports in ((CONST, 1), (INPUT, 1), (TEMP, 3)):
            if len({p[:3] for p in sources if p[0] == kind}) > ports:
                bad('reads more than %d %s register%s' % (ports, NAMES[kind], 's' * (ports > 1)))
        absolute |= {(p[3] >> 24 & 0xF) in (11, 12) for p in sources if p[0] == CONST}
        if dest:
            clash = sources[1:] if opcode == POW else sources[:1] if opcode == M4X4 else sources
            if opcode in (NRM, CRS, POW, M4X4) and dest[:3] in [p[:3] for p in clash]:
                bad('writes a register it reads')
            if dest[3] >> 20 & 1 and opcode in (TEXLD, 19, 95, 93, 37):
                bad('has _sat, not allowed there')
        if saved and (opcode in (TEXLD, 91, 92) or dest and dest[0] in (COLOUR, 9)):
            bad('computes a gradient or writes an output inside a branch')

        mask = dest[3] >> 16 & 0xF if dest else 0
        for n, (kind, number, _, token) in enumerate(sources):
            swizzle = [token >> 16 + 2 * c & 3 for c in range(4)]
            if opcode == TEXKILL:
                read(kind, number, token >> 16 & 0xF)
                continue
            if opcode in SCALAR or opcode in IF:
                if len(set(swizzle)) > 1:
                    bad('needs one component')
                components = 1
            elif opcode == TEXLD:
                components = 0b0111 if sources[1][1] in cube else 0b0011
            elif opcode == 90:  # dp2add
                components = 0b0001 if n == 2 else 0b0011
            elif opcode == M4X4 and n == 1:
                components = 0b1111
            else:
                components = READS.get(opcode, mask)
            read(kind, number, sum({1 << swizzle[c] for c in range(4) if components >> c & 1}))
        if opcode in IF:
            saved.append([dict(written), None])
        elif opcode == ELSE:
            saved[-1][1], written = written, dict(saved[-1][0])
        elif opcode == ENDIF:
            before, other = saved.pop()
            other = before if other is None else other
            written = {r: written.get(r, 0) & other.get(r, 0) for r in written}
        elif dest:
            register = dest[:2]
            if dest[0] == OUTPUT and not pixel and mask & ~declared.get(register, 0):
                bad('writes undeclared components of o%d' % dest[1])
            if not dest[2]:
                written[register] = written.get(register, 0) | mask

    if total > LIMIT:
        broken.append('%d instruction slots, over %d' % (total, LIMIT))
    if len(absolute) > 1:
        broken.append('reads some constants with abs and some without')
    if written.get((COLOUR, 0) if pixel else (OUTPUT, position), 0) != 0xF:
        broken.append('does not write all of its colour or position')
    link = {semantic: (declared[INPUT if pixel else OUTPUT, number],
                       used.get(number, 0) if pixel else written.get((OUTPUT, number), 0))
            for semantic, number in semantics.items()}
    return total, broken, link


if __name__ == '__main__':
    results = {os.path.basename(path): check(open(path, 'rb').read()) for path in sys.argv[1:]}
    if not results:
        raise SystemExit('no shaders given')
    problems = ['%s: %s' % (name, rule) for name, (_, broken, _) in results.items() for rule in broken]
    for vertices, pixels in PAIRS:
        for v in vertices:
            for p in pixels:
                if v + '.vso' in results and p + '.pso' in results:
                    given = results[v + '.vso'][2]
                    for semantic, (declares, reads) in results[p + '.pso'][2].items():
                        declared, written = given.get(semantic, (0, 0))
                        if declares & ~declared or reads & ~written:
                            problems.append('%s.pso needs components of usage %d index %d that %s.vso does not supply' %
                                            (p, *semantic, v))
    print('\n'.join(problems) if problems else 'Direct3D 9 rules: ok, largest %d of %d instruction slots (%s)' %
          max((n, LIMIT, name) for name, (n, _, _) in results.items()))
    sys.exit(bool(problems))
