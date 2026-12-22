// libFuzzer target; built with -DCBRIDGE_BUILD_FUZZER=ON (Clang only).
#include <cstdlib>

#include "fuzz_fill_body.hpp"
extern "C" int LLVMFuzzerTestOneInput(const unsigned char* data, std::size_t size) {
    if (!fuzz_fill(data, size)) std::abort();
    return 0;
}
