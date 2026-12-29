#pragma once
#ifdef __cplusplus
extern "C" {
#endif

struct PrepareHooks {
    void (*say)(const char* mod, const char* text); /* mod: the folder of the pack, "" = none */
    void (*notice)(const char* text);
    int (*off)(const char* entry); /* this entry of a mods folder is switched off */
};
enum PrepareState {
    PREPARE_SAME,
    PREPARE_WAIT,
    PREPARE_READY,
    PREPARE_MISSING,
    PREPARE_BAD,
};
void prepare_begin(const struct PrepareHooks* hooks, const char* store);
enum PrepareState prepare_look(const char* const* roots, int count, int may_work);
const char* prepare_folder(int i, int* over);
enum PrepareUse { PREPARE_USE, PREPARE_REFUSED, PREPARE_REPLACED }; /* replaced: a file of the PC, the folder has the one that was made of it */
int prepare_refused(const char* path);

#ifdef __cplusplus
}
#endif
