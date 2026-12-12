#pragma once
#include "catalog.h"
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#include "options.h"
static const char *config_path;
static char foreground[256];
typedef struct {
    int swipe[4];
    bool drag, enabled, automatic, selected;
} Settings;
// Replace the snapshot only on startup or explicit reload. Keep exact package
// names as consecutive NUL-terminated strings for allocation-free focus changes.
static char *apps;
static inline bool selected(const char *pkg) {
    for (const char *p = apps; p && *p; p += strlen(p) + 1)
        if (!strcmp(p, pkg))
            return true;
    return false;
}
static Settings load_settings(void) {
    Settings s = {.swipe = DEFAULT_SWIPES, .drag = true, .automatic = true};
    free(apps);
    apps = NULL;
    opt = INITIAL_OPTIONS;
    FILE *f = config_path ? fopen(config_path, "r") : NULL;
    if (!f)
        return s;
    char line[256], id[4][32];
    int active, drag, automatic, used = 0;
    if (fgets(line, sizeof line, f) && sscanf(line, "%1d %1d %31s %31s %31s %31s %*1d %*1d %1d v2%n",
        &active, &drag, id[0], id[1], id[2], id[3], &automatic, &used) == 7 && used && line[used] == '\n') {
        s.automatic = automatic == 1;
        s.drag = drag == 1;
        s.enabled = active == 1;
        for (int i = 0; i < 4; i++)
            for (size_t a = 0; a < COUNT(actions); a++)
                if (!strcmp(id[i], actions[a]))
                    s.swipe[i] = a;
        size_t size;
        FILE *list = open_memstream(&apps, &size);
        while (list && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *value = strchr(line, '=');
            if (value) {
                *value++ = 0;
                char *end;
                long n = strtol(value, &end, 10);
                if (end != value && !*end)
                    set_option(&opt, line, n);
            } else if (*line)
                fwrite(line, strlen(line) + 1, 1, list);
        }
        if (list)
            fclose(list);
    }
    fclose(f);
    return s;
}
static const int modifiers[] = {KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_LEFTCTRL, KEY_RIGHTCTRL,
                                KEY_LEFTALT,   KEY_RIGHTALT,   KEY_LEFTMETA, KEY_RIGHTMETA};
static inline bool is_modifier(int code) {
    for (size_t i = 0; i < COUNT(modifiers); i++)
        if (modifiers[i] == code)
            return true;
    return false;
}
// EV_KEY codes are Linux values. Only the matching HID scan, never Linux key 177,
// identifies the B1 key on this keyboard.
typedef struct {
    unsigned scan;
    int mapped;
    bool left, extra;
} CommandKey;
static int translate(CommandKey *c, int code, int value) {
    bool special =
        c->scan == 0x000700b1 || (c->mapped == code && c->extra && value == 0 && !c->scan);
    c->scan = 0;
    if (!opt.cmd || (!special && code != KEY_LEFTMETA))
        return code;
    bool before = c->left || c->extra;
    if (special) {
        c->extra = value != 0;
        c->mapped = code;
    } else
        c->left = value != 0;
    return before == (c->left || c->extra) ? -1 : KEY_LEFTMETA;
}
