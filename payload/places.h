#pragma once
/* Where the mods lie: two folders of equal rank, on the console and on every USB drive. */
#include "modfolder.h"

#define USB_DRIVES 8
#define MOD_KINDS 2
#define MOD_ROOTS (MOD_KINDS * (USB_DRIVES + 1))
static const char* const kKinds[MOD_KINDS] = {"asi", "dll"};

static int mod_roots(const char* out[MOD_ROOTS]) {
    static char path[MOD_ROOTS][64];
    int n = 0;
    for (int drive = -1; drive < USB_DRIVES; drive++)
        for (int k = 0; k < MOD_KINDS; k++) {
            if (drive < 0) snprintf(path[n], sizeof path[n], MODS_HOME "/%s", kKinds[k]);
            else snprintf(path[n], sizeof path[n], "/mnt/usb%d/" MODS_FOLDER "/%s", drive, kKinds[k]);
            if (drive < 0 || is_folder(path[n])) out[n] = path[n], n++;
        }
    return n;
}

#define README_IS ": PC mods for GTA VI on the PS5"
static const char kReadme[] =
    APP_NAME " " APP_VERSION README_IS "\r\n"
    "\r\n"
    "What to copy\r\n"
    "- Unpack the mod on your computer and copy its .asi or .dll file here.\r\n"
    "- The folder with the same name as the file goes beside it: Example.asi and Example/.\r\n"
    "- A mod that comes as folders named mods, plugins, scripts or packages: make one folder with the name of the mod here and put them into it.\r\n"
    "- A Lua mod, that is a folder with a main.lua in it, goes here as it is. ViceMenu.asi or ViceLua.asi runs it.\r\n"
    "- Not needed: installers, .exe files, ViceHook.dll, vise_core.dll, xinput1_4.dll.\r\n"
    "- The folders asi and dll are equal, a file works in either of them. A USB drive works too: " MODS_FOLDER "/asi and " MODS_FOLDER "/dll on the drive.\r\n"
    "- Mods start with the game. After a change close the game and open it again.\r\n"
    "\r\n"
    "On and off\r\n"
    "- " SWITCHES_PATH " has one line per mod: write on or off behind its name.\r\n"
    "- A mod that closes the game is switched off by itself, its line then says crashed. Write on to try it again.\r\n"
    "- " STATE_PATH " says what became of every mod.\r\n"
    "\r\n"
    "What a mod saves\r\n"
    "- Settings and other files that a mod writes go into its own folder here, as on a PC. What belongs to no mod is in " SAVES_DIR ".\r\n"
    "\r\n"
    "Logs\r\n"
    "- " SAY_PATH ", and one file per mod in " SAY_MODS "/\r\n"
    "\r\n"
    APP_NAME " is " APP_ORIGIN ".\r\n";

/* there is none, or one of ours, of whatever version: a mod may have brought its own */
static int readme_may(const char* path) {
    char line[96] = "";
    FILE* const f = fopen(path, "rb");
    if (!f) return errno == ENOENT;
    const int ours = fgets(line, sizeof line, f) && !strncmp(line, APP_NAME " ", sizeof APP_NAME) && strstr(line, README_IS);
    fclose(f);
    return ours;
}
static void make_places(void) {
    char path[128];
    for (int k = 0; k < MOD_KINDS; k++) {
        snprintf(path, sizeof path, MODS_HOME "/%s", kKinds[k]), make_folders(path);
        snprintf(path, sizeof path, MODS_HOME "/%s/README.txt", kKinds[k]);
        FILE* const f = readme_may(path) ? fopen(path, "wb") : 0;
        if (f) fputs(kReadme, f), fclose(f);
    }
    make_folders(SAVES_DIR), make_folders(SAY_MODS);
}
