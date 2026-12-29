// Not imported: a_needs.asi asks for it with LoadLibrary before its turn.
__declspec(dllexport) int late_value(void) { return 9; }
int __stdcall DllMain(void* a, unsigned reason, void* b) { return 1; }
