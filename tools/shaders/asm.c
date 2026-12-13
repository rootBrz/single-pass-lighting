// Assembles D3D9 shader assembly with D3DXAssembleShader (run under wine).
// Build: i686-w64-mingw32-gcc -O1 asm.c -o asm.exe ; Usage: wine asm.exe in.asm out.bin
// The disassembler's output needs edits first: "def c0, 1.0, ..." (comma, plain floats),
// dcl_blendweight / dcl_blendindices, a0 for the address register.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
typedef HRESULT (WINAPI *Asm)(const char*, UINT, const void*, void*, DWORD, void**, void**);
int main(int argc, char** argv) {
    HMODULE m = LoadLibraryA("d3dx9_43.dll");
    Asm a = (Asm)GetProcAddress(m, "D3DXAssembleShader");
    FILE* f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char* s = calloc(n + 1, 1); fread(s, 1, n, f); fclose(f);
    void **code = 0, **err = 0;
    typedef void* (WINAPI *Ptr)(void*); typedef DWORD (WINAPI *Sz)(void*);
    if (a(s, n, 0, 0, 0, (void**)&code, (void**)&err) < 0) { printf("asm fail: %s\n", err ? (char*)((Ptr)(*(void***)err)[3])(err) : "?"); return 1; }
    void** vt = *(void***)code;
    FILE* o = fopen(argv[2], "wb"); fwrite(((Ptr)vt[3])(code), 1, ((Sz)vt[4])(code), o); fclose(o);
    return 0;
}
