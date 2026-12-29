// What the test DLLs share: every case leaves a trace of letters, and says which trace Windows leaves.
#pragma once
extern "C" {
extern char g_trace[];
void say(char c);
struct Case { const char* name; const char* want; void (*run)(); };
}
#define EXPORT extern "C" __declspec(dllexport)
