// The library a_needs.asi brings with it. Its name sorts after the mod that imports from it.
int lib_value(void) { return 42; }
int lib_by_number(void) { return 7; }
int __stdcall DllMain(void* a, unsigned reason, void* b) { return 1; }
