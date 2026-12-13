// Checks FindForeignShader on a Data\Shaders\Loose folder in the working directory. The argument is the file the
// check must report, or "none". Build and run: tests/shader_files.sh
#include "lighting/shader_files.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    assert(argc == 2);
    const char* foreign = lighting::FindForeignShader();
    const bool none = !strcmp(argv[1], "none");
    assert(none ? !foreign : foreign && !strcmp(foreign, argv[1]));
    std::printf("shader_files %s: PASS\n", argv[1]);
    return 0;
}
