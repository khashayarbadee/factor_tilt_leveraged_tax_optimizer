#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "talsopt/version.hpp"
#include <doctest/doctest.h>
TEST_CASE("Version") {
    CHECK(talsopt::kVersion == "0.2.0");
}
