#pragma once

#include <cstdlib>
#include <iostream>
#include <ostream>

#include <doctest/doctest.h>

// Where a test case says what it could not check (a reference, an asset or the graphics card is absent). It fails there, unless
// GLASSIER_TESTS_ALLOW_SKIP is set: a machine without them says so once, and none passes without having looked.
inline std::ostream& Unverified() {
    if (std::getenv("GLASSIER_TESTS_ALLOW_SKIP") == nullptr) FAIL_CHECK("not verified: what this case needs is absent (GLASSIER_TESTS_ALLOW_SKIP lets it pass)");
    return std::cout;
}
