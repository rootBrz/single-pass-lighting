"""Marks shader files as Single Pass Lighting's: a comment token after the version token holding "SinglePassLighting" and
the set number. Direct3D skips comments; the plugin reads the mark to tell its shaders from another mod's (src/lighting/shader_files).
Already marked files are left alone.

mark.py <shader file>...
"""
import struct
import sys

# The number changes when the DLL and the shaders must change together, so a mix of releases is noticed: then change it
# in src/lighting/shader_files.cpp too. Releases up to 1.6 have none.
MARK = b'SinglePassLighting2'
PAYLOAD = MARK + b'\0' * (4 - len(MARK) % 4)  # whole dwords, zero-terminated


def mark(data):
    if data[8:8 + len(MARK)] == MARK:
        return data
    token = 0xFFFE | (len(PAYLOAD) // 4) << 16
    return data[:4] + struct.pack('<I', token) + PAYLOAD + data[4:]


if __name__ == '__main__':
    for path in sys.argv[1:]:
        data = open(path, 'rb').read()
        version = struct.unpack_from('<I', data)[0] >> 16
        if version not in (0xFFFE, 0xFFFF):  # vs / ps version token
            raise SystemExit('%s: not shader bytecode' % path)
        open(path, 'wb').write(mark(data))
