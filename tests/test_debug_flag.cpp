// Host-side tests for src/debug_flag.hpp. No DeepStream, GStreamer or Azure dependencies.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -o /tmp/test_debug_flag tests/test_debug_flag.cpp && /tmp/test_debug_flag
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include "../src/debug_flag.hpp"

int main() {
    // Default is off: with DEBUG unset or false, debug-only events stay silent.
    assert(debug_enabled() == false);

    set_debug_enabled(true);
    assert(debug_enabled() == true);

    set_debug_enabled(false);
    assert(debug_enabled() == false);

    std::printf("test_debug_flag: all tests passed\n");
    return 0;
}
