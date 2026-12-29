#pragma once
// Serialize installation across processes.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "kernelrest.h"

#ifndef INSTALL_LOCK
#define INSTALL_LOCK_ROOT "/data/" APP_FILE
#define INSTALL_LOCK INSTALL_LOCK_ROOT "/run/install.lock"
#define INSTALL_LOCK_MS 20000
#endif

static int g_install_lock = -1;
static void install_unlock(void) {
    if (g_install_lock >= 0) close(g_install_lock);
    g_install_lock = -1;
}
static void install_lock(void) {
    if (g_install_lock >= 0) return;
    mkdir(INSTALL_LOCK_ROOT, 0777), mkdir(INSTALL_LOCK_ROOT "/run", 0777);
    if ((g_install_lock = open(INSTALL_LOCK, O_RDWR | O_CREAT, 0666)) < 0) { printf("install lock: no file (%s), going on without it\n", strerror(errno)); return; }
    for (int ms = 0; flock(g_install_lock, LOCK_EX | LOCK_NB); ms += 100) {
        if (errno != EWOULDBLOCK || ms >= INSTALL_LOCK_MS) { printf("install lock: %s after %d ms, going on\n", errno == EWOULDBLOCK ? "still taken" : strerror(errno), ms); install_unlock(); return; }
        if (!ms) printf("install lock: another process holds the lock, waiting for it\n");
        nap(100);
    }
}
