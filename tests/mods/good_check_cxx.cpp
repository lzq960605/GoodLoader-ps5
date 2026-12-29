// The one step of good_check that C cannot do: an exception thrown through functions with something to clean up, and caught by its type.
// No library of Microsoft's: _CxxThrowException and __CxxFrameHandler3 are what the system brings, the table of type_info stands in good_check.c.
struct Counts { int* n; ~Counts() { ++*n; } };
struct Thrown { int value; };
__attribute__((noinline)) static void deep(int left, int* n) {
    const Counts one{n};
    if (!left) throw Thrown{41};
    deep(left - 1, n);
}
extern "C" int good_check_throw() { // 4103: 41 came, 3 were cleaned up before
    int n = 0;
    try { deep(2, &n); }
    catch (const char*) { return -1; }
    catch (const Thrown& t) { return t.value * 100 + n; }
    return -2;
}
