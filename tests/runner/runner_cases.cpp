// Test cases for the self-test of the test runner (check_runner.cmake). Two of
// them fail on purpose.
#include "rakit_test.hpp"

TEST_CASE("passing case") {
    int two = 2;
    CHECK(two == 2);
    REQUIRE(two + two == 4);
}

TEST_CASE("failing checks") {
    int one = 1;
    CHECK(one == 2);
    CHECK(one == 3);
}

TEST_CASE("failing require") {
    int one = 1;
    REQUIRE(one == 2);
    bool reached_after_require = true;
    CHECK(!reached_after_require);
}
