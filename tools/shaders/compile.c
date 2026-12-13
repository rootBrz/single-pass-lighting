/* compile.c: compiles one HLSL file with Microsoft's d3dcompiler_43.dll, run under wine with the native DLL
   (32-bit, from the DirectX June 2010 runtime) next to the program.
   Usage: compile.exe <file.hlsl> <entry> <target> <out.bin> [NAME=VALUE...] */
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef HRESULT(WINAPI* CompileFn)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR,
                                   UINT, UINT, ID3DBlob**, ID3DBlob**);

int main(int argc, char** argv) {
    if (argc < 5 || argc > 5 + 15) {
        fprintf(stderr, "usage: compile <file.hlsl> <entry> <target> <out> [NAME=VALUE...]\n");
        return 2;
    }
    HMODULE dll = LoadLibraryA("d3dcompiler_43.dll");
    CompileFn compile = dll ? (CompileFn)GetProcAddress(dll, "D3DCompile") : NULL;
    if (!compile) {
        fprintf(stderr, "d3dcompiler_43.dll: D3DCompile not found\n");
        return 1;
    }
    FILE* in = fopen(argv[1], "rb");
    if (!in) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    fseek(in, 0, SEEK_END);
    long size = ftell(in);
    fseek(in, 0, SEEK_SET);
    char* text = malloc(size);
    if (!text || fread(text, 1, size, in) != (size_t)size)
        return 1;
    fclose(in);
    D3D_SHADER_MACRO macros[16] = {{0}};
    for (int i = 5; i < argc; ++i) {
        char* eq = strchr(argv[i], '=');
        if (eq)
            *eq = 0;
        macros[i - 5].Name = argv[i];
        macros[i - 5].Definition = eq ? eq + 1 : "1";
    }
    ID3DBlob* code = NULL;
    ID3DBlob* errors = NULL;
    HRESULT hr = compile(text, size, argv[1], macros, NULL, argv[2], argv[3], D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code,
                         &errors);
    if (errors) {
        fputs((const char*)errors->lpVtbl->GetBufferPointer(errors), stderr);
        errors->lpVtbl->Release(errors);
    }
    if (FAILED(hr)) {
        fprintf(stderr, "compile failed: 0x%08lx\n", (unsigned long)hr);
        return 1;
    }
    FILE* out = fopen(argv[4], "wb");
    if (!out)
        return 1;
    fwrite(code->lpVtbl->GetBufferPointer(code), 1, code->lpVtbl->GetBufferSize(code), out);
    fclose(out);
    return 0;
}
