/* PC mods (.asi / .dll) for GTA VI on the PS5. Based on VIModLoader by flashierpeak (GPL-3.0). */
#include "name.h"
#define MODS_FOLDER APP_FILE "/mods" /* the same in /data and on a USB drive */
#define MODS_HOME "/data/" MODS_FOLDER
#define DATA_HOME MODS_HOME "/." APP_FILE
#define LOG_HOME "/data/" APP_FILE "/logs"
#define SAY_PATH LOG_HOME "/" APP_FILE ".log"
#define SAY_MODS LOG_HOME "/" APP_FILE
#define SAVES_DIR DATA_HOME "/saves"
#define MODE_PATH DATA_HOME "/mode.txt"
#define ASSETS_PATH DATA_HOME "/pictures.pak"
#define CONVERTED_HOME DATA_HOME "/converted"
#define DISK_PATH DATA_HOME "/files.pak"
#define LOOSE_FILE DATA_HOME "/loose.txt"
#define LOOSE_EXTRA DATA_HOME "/ask.txt"
#define LOOSE_ROOT MODS_HOME "/" /* only this is shown to the game (gamebox.h) */
#define ROWS_OFF DATA_HOME "/rows_off.txt"
#include "loader.c"
