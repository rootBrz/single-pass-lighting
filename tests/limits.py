"""Hands tools/shaders/limits.py one tiny shader per rule it checks: the good one must pass, each bad one be caught."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../tools/shaders'))
from limits import check

XYZW, XXXX = 0xE4, 0x00
R, V, C, OC, S = 0, 1, 2, 8, 10


def reg(kind, number):
    return 1 << 31 | (kind & 7) << 28 | (kind & 0x18) << 8 | number


def dst(kind, number, mask=0xF, sat=0):
    return reg(kind, number) | mask << 16 | sat << 20


def src(kind, number, swizzle=XYZW, modifier=0):
    return reg(kind, number) | swizzle << 16 | modifier << 24


def op(code, *params):
    return [code | len(params) << 24, *params]


MOV, ADD, RCP, NRM, POW, IFC, ENDIF, TEXLD = 1, 2, 6, 36, 32, 41, 43, 66
START = op(31, 1 << 31 | 5, dst(V, 0)) + op(31, 1 << 31 | 1 << 16 | 5, dst(V, 1)) + op(31, 1 << 31 | 2 << 27, dst(S, 0))
INIT = op(MOV, dst(R, 0), src(V, 0))
END = op(MOV, dst(OC, 0), src(R, 0))
BRANCH = op(IFC, src(R, 0, XXXX), src(C, 0, XXXX))


def broken(*parts):
    tokens = [0xFFFF0300, *START, *sum(parts, []), 0x0000FFFF]
    return check(struct.pack('<%dI' % len(tokens), *tokens))[1]


assert broken(INIT, op(ADD, dst(R, 0), src(R, 0), src(C, 1)), END) == []
for expect, parts in {
    'constant register': [INIT, op(ADD, dst(R, 0), src(C, 0), src(C, 1)), END],
    'input register': [INIT, op(ADD, dst(R, 0), src(V, 0), src(V, 1)), END],
    'instruction slots': [INIT, *[op(ADD, dst(R, 0), src(R, 0), src(R, 0))] * 512, END],
    'with abs and some without': [INIT, op(MOV, dst(R, 1), src(C, 0)), op(MOV, dst(R, 1), src(C, 0, XYZW, 11)), END],
    'writes a register it reads': [INIT, op(NRM, dst(R, 0, 7), src(R, 0)), END],
    'needs one component': [INIT, op(RCP, dst(R, 0), src(R, 0)), END],
    'has _sat': [INIT, op(TEXLD, dst(R, 0, 0xF, 1), src(V, 0), src(S, 0)), END],
    'inside a branch': [INIT, BRANCH, op(TEXLD, dst(R, 0), src(V, 0), src(S, 0)), op(ENDIF), END],
    'never written on some path': [INIT, BRANCH, op(MOV, dst(R, 1), src(V, 0)), op(ENDIF), op(MOV, dst(R, 0), src(R, 1)), END],
    'undeclared components of v2': [op(MOV, dst(R, 0), src(V, 2)), END],
    'undeclared s1': [op(TEXLD, dst(R, 0), src(V, 0), src(S, 1)), END],
    'register 224 of type 2': [INIT, op(ADD, dst(R, 0), src(R, 0), src(C, 224)), END],
    'register 10 of type 1': [op(31, 1 << 31 | 2 << 16 | 5, dst(V, 10)), INIT, END],
    'all of its colour': [INIT, op(MOV, dst(OC, 0, 7), src(R, 0))],
}.items():
    found = broken(*parts)
    assert len(found) == 1 and expect in found[0], (expect, found)
assert 'writes a register' in broken(
    INIT, op(POW, dst(R, 0), src(R, 0, XXXX), src(R, 0, XXXX)), END)[0]
print('limits: PASS')
