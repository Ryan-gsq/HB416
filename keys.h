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
    unsigned mask;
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
    if (fgets(line, sizeof line, f) &&
        sscanf(line, "%d %d %31s %31s %31s %31s %*d %*d %d", &active, &drag, id[0], id[1], id[2],
               id[3], &automatic) >= 6 &&
        fgets(line, sizeof line, f)) {
        s.automatic = automatic == 1;
        s.drag = drag == 1;
        s.enabled = active == 1;
        for (int i = 0; i < 4; i++)
            for (size_t a = 0; a < COUNT(actions); a++)
                if (!strcmp(id[i], actions[a].id))
                    s.swipe[i] = a;
        for (char *t = strtok(line, " \r\n"); t; t = strtok(NULL, " \r\n"))
            for (size_t i = 0; i < COUNT(shortcuts); i++)
                if (!strcmp(t, shortcuts[i].id))
                    s.mask |= 1u << i;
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
// REMOTE shields a selected shortcut from Android. PASSTHROUGH uses the same
// ordered RustDesk channel, keeping the normal logical key for unlisted chords.
enum Route { NONE, LOCAL, REMOTE, PASSTHROUGH, DROP };
static const int modifiers[] = {KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_LEFTCTRL, KEY_RIGHTCTRL,
                                KEY_LEFTALT,   KEY_RIGHTALT,   KEY_LEFTMETA, KEY_RIGHTMETA};
typedef struct {
    enum Route dest[KEY_CNT];
} Keyboard;
static void output(enum Route, int, int);
static int modbit(int code) {
    for (size_t i = 0; i < COUNT(modifiers); i++)
        if (modifiers[i] == code)
            return 1 << (i / 2);
    return 0;
}
static bool listed(unsigned mask, int mods, int key) {
    for (size_t i = 0; i < COUNT(shortcuts); i++) {
        if (shortcuts[i].code == key && shortcuts[i].mods == mods)
            return mask & (1u << i);
        if (!shortcuts[i].code && (mods & shortcuts[i].mods))
            return mask & (1u << i);
    }
    return false;
}
static void release_keys(Keyboard *k) {
    // Finish ordinary keys with their original modifier state before releasing modifiers.
    for (int code = 0; code < KEY_CNT; code++)
        if (k->dest[code] && !modbit(code))
            output(k->dest[code], code, 0);
    for (size_t i = 0; i < COUNT(modifiers); i++) {
        int m = modifiers[i];
        if (k->dest[m])
            output(k->dest[m], m, 0);
    }
    memset(k, 0, sizeof *k);
}
static void route(Keyboard *k, unsigned mask, bool rust, int code, int value) {
    if (code < 0 || code >= KEY_CNT || value == 2)
        return;
    enum Route to = k->dest[code];
    if (!value) {
        if (to)
            output(to, code, 0);
        k->dest[code] = NONE;
        return;
    }
    if (to)
        return;
    // A modifier has a lifetime of its own, including while moving the mouse.
    // Never release and re-press it when the next key selects another rule.
    if (modbit(code))
        to = rust ? REMOTE : LOCAL;
    else {
        int mods = 0;
        for (size_t i = 0; i < COUNT(modifiers); i++)
            if (k->dest[modifiers[i]])
                mods |= modbit(modifiers[i]);
        if (listed(mask, mods, code))
            to = rust ? REMOTE : DROP;
        else
            to = rust && mods ? PASSTHROUGH : LOCAL;
    }
    k->dest[code] = to;
    output(to, code, 1);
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
