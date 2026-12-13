// Disassembles D3D9 shader bytecode files with D3DXDisassembleShader (run under wine).
// Build: i686-w64-mingw32-gcc -O1 dis.c -o dis.exe ; Usage: wine dis.exe file.pso ...
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
typedef HRESULT (WINAPI *Dis)(const DWORD*, BOOL, const char*, void**);
int main(int argc, char** argv) {
    HMODULE m = LoadLibraryA("d3dx9_43.dll");
    Dis d = (Dis)GetProcAddress(m, "D3DXDisassembleShader");
    for (int a = 1; a < argc; ++a) {
        FILE* f = fopen(argv[a], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        DWORD* b = malloc(n); fread(b, 1, n, f); fclose(f);
        void** out = 0;
        if (d(b, FALSE, 0, (void**)&out) < 0) { printf("fail %s\n", argv[a]); continue; }
        typedef void* (WINAPI *Ptr)(void*); // ID3DXBuffer: QI, AddRef, Release, GetBufferPointer, GetBufferSize
        void** vt = *(void***)out;
        printf("==== %s\n%s\n", argv[a], (char*)((Ptr)vt[3])(out));
    }
    return 0;
}
