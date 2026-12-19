// Template for tests/test_<snake_name>.cpp. Replace <Type>, <layer>, and the test bodies.
// Register the test by adding <snake_name> to TD_TESTS in CMakeLists.txt.
#include "TestCheck.h"
#include <iostream>

#include "td/<layer>/<Type>.h"

void testNormalCase() {
    // Arrange a typical input, act, and CHECK the expected value with explicit units.
    CHECK(true);
}

void testInvariantHolds() {
    // The invariant documented in the header (e.g. "direction is unit length").
    CHECK(true);
}

void testDegenerateInput() {
    // Zero, empty, boundary, or limit values. Remember Release builds compile out asserts.
    CHECK(true);
}

int main() {
    std::cout << "Running <Type> tests...\n";

    std::cout << "  normal case... ";
    testNormalCase();
    std::cout << "PASS\n";

    std::cout << "  invariant holds... ";
    testInvariantHolds();
    std::cout << "PASS\n";

    std::cout << "  degenerate input... ";
    testDegenerateInput();
    std::cout << "PASS\n";

    std::cout << "All <Type> tests passed.\n";
    return 0;
}
