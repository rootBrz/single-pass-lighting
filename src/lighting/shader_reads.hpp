// The constant registers a Direct3D 9 shader (2.0 or 3.0 bytecode) reads, for the debug view's register audit
// (register_audit.cpp). Pure: no Direct3D, so tests/shader_reads.sh runs it on shader files.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <cstdint>

namespace lighting {

struct ShaderReads {
    static constexpr uint32_t kRegisters = 256;
    static constexpr uint32_t kMaxIndexed = 8;
    bool read[kRegisters];          // float constants an instruction names
    bool defined[kRegisters];       // float constants the shader sets itself (def): nothing uploads them
    uint16_t indexed[kMaxIndexed];  // base registers of reads through an address register (the bone palette)
    uint32_t indexedCount;
    uint32_t hash;                  // FNV-1a of the bytecode, to match a log line to a shader file
};

namespace shader_reads {

constexpr uint32_t kOpDef = 81, kOpDcl = 31, kOpDefI = 48, kOpDefB = 47; // D3DSIO_DEF, DCL, DEFI, DEFB
constexpr uint32_t kRegConst = 2;

// Opcodes with no destination parameter: every parameter is a source.
inline bool HasNoDestination(uint32_t op) {
    switch (op) {
    case 0: case 25: case 26: case 27: case 28: case 29: case 30: case 38: case 39: case 40: case 41: case 42:
    case 43: case 44: case 45: case 96:
        return true;
    default:
        return false;
    }
}

// Registers the second source covers: m4x4 4, m4x3 3, m3x4 4, m3x3 3, m3x2 2.
inline uint32_t MatrixRows(uint32_t op) {
    constexpr uint8_t rows[] = {4, 3, 4, 3, 2}; // opcodes 20..24
    return op >= 20 && op <= 24 ? rows[op - 20] : 1;
}

} // namespace shader_reads

// Fills out from the bytecode: a 2.0 or 3.0 vertex or pixel shader. Returns false when it is neither.
inline bool ParseShaderReads(const uint32_t* code, size_t words, ShaderReads& out) {
    out = {};
    if (words < 2 || (code[0] >> 16 != 0xFFFE && code[0] >> 16 != 0xFFFF) || (code[0] >> 8 & 0xFF) < 2)
        return false;
    out.hash = 2166136261u;
    for (size_t i = 0; i < words; ++i)
        out.hash = (out.hash ^ code[i]) * 16777619u;
    auto type = [](uint32_t token) { return (token >> 28 & 7) | (token >> 8 & 0x18); };
    for (size_t at = 1; at < words;) {
        const uint32_t token = code[at], op = token & 0xFFFF;
        if (op == 0xFFFF)
            break;
        const size_t size = op == 0xFFFE ? 1 + (token >> 16 & 0x7FFF) : 1 + (token >> 24 & 0xF);
        if (op == 0xFFFE || op == shader_reads::kOpDcl || op == shader_reads::kOpDefI || op == shader_reads::kOpDefB ||
            at + size > words) {
            at += size;
            continue;
        }
        if (op == shader_reads::kOpDef) {
            const uint32_t dest = code[at + 1];
            if (type(dest) == shader_reads::kRegConst && (dest & 0x7FF) < ShaderReads::kRegisters)
                out.defined[dest & 0x7FF] = true;
            at += size;
            continue;
        }
        size_t param = at + 1;
        uint32_t source = shader_reads::HasNoDestination(op) ? 0 : ~0u; // ~0u: the next parameter is the destination
        while (param < at + size) {
            const uint32_t p = code[param++];
            if (p & 0x2000) // relative addressing: one more token names the address register
                ++param;
            if (source == ~0u) {
                source = 0;
                continue;
            }
            if (type(p) == shader_reads::kRegConst && (p & 0x7FF) < ShaderReads::kRegisters) {
                const uint32_t reg = p & 0x7FF;
                if (p & 0x2000) {
                    if (out.indexedCount < ShaderReads::kMaxIndexed)
                        out.indexed[out.indexedCount++] = static_cast<uint16_t>(reg);
                } else {
                    const uint32_t rows = source == 1 ? shader_reads::MatrixRows(op) : 1;
                    for (uint32_t r = 0; r < rows && reg + r < ShaderReads::kRegisters; ++r)
                        out.read[reg + r] = true;
                }
            }
            ++source;
        }
        at += size;
    }
    for (uint32_t r = 0; r < ShaderReads::kRegisters; ++r)
        if (out.defined[r])
            out.read[r] = false;
    return true;
}

} // namespace lighting
