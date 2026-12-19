"""Makes SM3029.pso, the Lighting30 actor shadow receivers' pixel shader (passes 0x1C4-0x1C7), read its own zero
where it read pixel c8.

cmp_pp r0.x, -c8.w, r1.y, r11.w takes the output alpha from the shadow alone (r1.y) when c8.w is 0, as
ShadowLightShader's receiver (SLS2156.pso) does, and from the base texture otherwise. Nothing in Lighting30 uploads
pixel c8, so the pass read whatever the previous shader left there. The shader's def c0 is (0.5, 1, 15, 0): reading
c0.w instead is c8.w = 0 on every draw, without a constant write the next shader could see.
Usage: receiver_alpha.py <stock SM3029.pso> <out SM3029.pso>
"""
import sys

# cmp_pp r0.x, -c8.w, r1.y, r11.w and the shader's def c0, as tokens.
CMP = bytes.fromhex('58000004' '00002180' '0800ffa1' '01005580' '0b00ff80')
DEF_C0 = bytes.fromhex('51000005' '00000fa0' '0000003f' '0000803f' '00007041' '00000000')
C8_W = bytes.fromhex('0800ffa1')  # -c8.w (register 8, const, .wwww, negated)
C0_W = bytes.fromhex('0000ffa1')  # -c0.w


def patch(shader):
    if shader.count(CMP) != 1 or DEF_C0 not in shader or shader.count(C8_W) != 1:
        raise SystemExit('unexpected stock SM3029.pso: the c8 alpha switch or def c0 not found')
    return shader.replace(CMP, CMP[:8] + C0_W + CMP[12:])


if __name__ == '__main__':
    open(sys.argv[2], 'wb').write(patch(open(sys.argv[1], 'rb').read()))
