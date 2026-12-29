// clang++ -std=c++17 -Wall -Wextra tests/people_rules_test.cpp -o /tmp/people_rules_test && /tmp/people_rules_test
#include <assert.h>
#include <stdio.h>

#include "../port/pe/people_rules.h"

using namespace vp::pe;

int main() {
    assert(ammo_that_fits(100, 30, -1) == 70);   // "as many as fit"
    assert(ammo_that_fits(100, 100, -1) == 0);   // full
    assert(ammo_that_fits(100, 130, -1) == 0);   // over the limit already: never a negative give
    assert(ammo_that_fits(100, 30, 12) == 12);
    assert(ammo_that_fits(100, 95, 12) == 5);
    assert(ammo_that_fits(-1, 30, 12) == 12);    // no limit
    assert(ammo_that_fits(-1, 30, -1) == 0);

    uint32_t gone = 0, tried = 0;
    assert(!wheel_again(gone, tried, true, 1000, 3000, 5000) && gone == 0);
    assert(!wheel_again(gone, tried, false, 1000, 3000, 5000) && gone == 1000);  // just gone: it may only have been put away
    assert(!wheel_again(gone, tried, true, 2000, 3000, 5000) && gone == 0);      // back: the wait starts anew
    assert(!wheel_again(gone, tried, false, 3000, 3000, 5000));
    assert(wheel_again(gone, tried, false, 6000, 3000, 5000) && tried == 6000);
    assert(!wheel_again(gone, tried, false, 6250, 3000, 5000));                  // one try every AGAIN_MS
    assert(wheel_again(gone, tried, false, 11000, 3000, 5000));
    gone = tried = 0;
    assert(!wheel_again(gone, tried, false, 0xFFFFFF00u, 3000, 5000));           // the clock wraps
    assert(wheel_again(gone, tried, false, 0xFFFFFF00u + 3000, 3000, 5000));
    puts("people rules: ok");
}
