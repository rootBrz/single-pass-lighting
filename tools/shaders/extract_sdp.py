# Usage: extract_sdp.py <shaderpackageNNN.sdp> <out dir>
# Format: u32 magic, u32 count, u32 size, then per shader: char name[256], u32 length, bytecode.
import os, struct, sys
d = open(sys.argv[1], 'rb').read()
os.makedirs(sys.argv[2], exist_ok=True)
magic, count, size = struct.unpack_from('<III', d, 0)
o = 12
for _ in range(count):
    name = d[o:o + 256].split(b'\0')[0].decode('latin1')
    n = struct.unpack_from('<I', d, o + 256)[0]
    open(os.path.join(sys.argv[2], name), 'wb').write(d[o + 260:o + 260 + n])
    o += 260 + n
