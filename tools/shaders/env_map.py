"""Makes the environment map pixel shaders (SM3024, SM3025) reflect as ShadowLightShader's (SLS2057, SLS2058) do.

The plugin sets pixel c11.y per geometry (MarkEnvMap in src/game/shaders.cpp); at 0 the shader is stock's.
With c11.y at 1 (converted geometry):
- The normal map's tilt is scaled by 0.1, over the tangent axes as they come: ShadowLightShader's vertex shaders
  (SLS2050, SLS2051) scale the tangent and binormal by 0.1. Stock Lighting30 halves the tilt and normalizes the axes.
- The reflection fades with fog twice. ShadowLightShader fades it in the shader and then blends its separate fog pass
  over everything; Lighting30 fogs in the main pass, before the reflection is added.
Usage: env_map.py <assembler source from conv.py, edited in place>
"""
import re
import sys


def replace(text, pattern, result, expected=1):
    text, count = re.subn(pattern, result, text, flags=re.M)
    if count != expected:
        raise SystemExit('unexpected environment map shader: %d of %d matches for %s' % (count, expected, pattern))
    return text


def patch(text):
    replace(text, r'^def c0, -0\.5, 1\.0, 0\.5, 0\.5$', '')  # the constants used here and below
    if re.search(r'\bc1\b', text):
        raise SystemExit('unexpected environment map shader: c1 is in use')
    text = replace(text, r'^(def c0, .*)$', r'\1' '\n' 'def c1, 0.1, 1.0, 0.0, 0.0')
    # r2 is the tangent space normal, not read again after this.
    text = replace(text, r'^(mul_pp r0\.xyz, r2(?:\.xyzw)?, c0\.wzyx)$',
                   r'\1' '\n' 'mul_pp r2.xyz, r2, c1.xxyw' '\n' 'lrp_pp r0.xyz, c11.y, r2, r0')
    text = replace(text, r'^(nrm_pp r1\.xyz, (v[012])(?:\.xyzw)?)$',
                   r'\1' '\n' r'lrp_pp r1.xyz, c11.y, \2, r1', 3)
    return replace(text, r'^(mul_pp (r\d+)\.xyz, \2(?:\.xyzw)?, (v\d+\.x)x*)$',
                   r'\1' '\n' r'lrp_pp r1.w, c11.y, \3, c0.y' '\n' r'mul_pp \2.xyz, \2, r1.w')


if __name__ == '__main__':
    source = open(sys.argv[1]).read()
    open(sys.argv[1], 'w').write(patch(source))
