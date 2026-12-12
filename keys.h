#pragma once
#include "catalog.h"
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#include "options.h"
static const char *config_path;
static char foreground[256];
typedef struct {
    int swipe[4];
    bool drag, enabled, automatic, selected;
} Settings;
static Settings load_settings(void) {
    Settings s = {.swipe = {1, 2, 3, 4}, .drag = true, .automatic = true};
    if (!config_path)
        return s;
    FILE *f = fopen(config_path, "r");
    if (!f)
        return s;
    char line[1024], id[4][32];
    int active, drag, automatic = 1;
    Options updated = INITIAL_OPTIONS;
    if (fgets(line, sizeof line, f) && sscanf(line, "%d %d %31s %31s %31s %31s %*d %*d %d", &active,
                                              &drag, id[0], id[1], id[2], id[3], &automatic) >= 6) {
        s.automatic = automatic == 1;
        s.drag = drag == 1;
        s.enabled = active == 1;
        for (int i = 0; i < 4; i++)
            for (size_t a = 0; a < COUNT(actions); a++)
                if (!strcmp(id[i], actions[a].id))
                    s.swipe[i] = a;
    }
    while (fgets(line, sizeof line, f)) {
        char name[64];
        int value;
        line[strcspn(line, "\r\n")] = 0;
        if (sscanf(line, "%63[^=]=%d", name, &value) == 2)
            set_option(&updated, name, value);
        else if (foreground[0] && !strcmp(line, foreground))
            s.selected = true;
    }
    opt = updated;
    fclose(f);
    return s;
}
enum Route { NONE, LOCAL, REMOTE };
static const int modifiers[] = {KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_LEFTCTRL, KEY_RIGHTCTRL,
                                KEY_LEFTALT,   KEY_RIGHTALT,   KEY_LEFTMETA, KEY_RIGHTMETA};
typedef struct {
    enum Route dest[KEY_CNT];
} Keyboard;
static void output(enum Route, int, int);
static bool is_modifier(int code) {
    for (size_t i = 0; i < COUNT(modifiers); i++)
        if (modifiers[i] == code)
            return true;
    return false;
}
static void release_keys(Keyboard *k) {
    // Finish ordinary keys with their original modifier state before releasing modifiers.
    for (int code = 0; code < KEY_CNT; code++)
        if (k->dest[code] && !is_modifier(code))
            output(k->dest[code], code, 0);
    for (size_t i = 0; i < COUNT(modifiers); i++) {
        int m = modifiers[i];
        if (k->dest[m])
            output(k->dest[m], m, 0);
    }
    memset(k, 0, sizeof *k);
}
// One destination for the entire press, including repeats and release.
// LOCAL is only used to emulate B1 on a device that cannot remap it natively.
static void route(Keyboard *k, enum Route to, int code, int value) {
    if (code < 0 || code >= KEY_CNT)
        return;
    if (value == 1) {
        if (k->dest[code])
            return;
        k->dest[code] = to;
    } else {
        to = k->dest[code];
        if (!to || (value == 2 && is_modifier(code)))
            return;
        if (!value)
            k->dest[code] = NONE;
    }
    output(to, code, value);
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
