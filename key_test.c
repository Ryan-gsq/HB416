#include "keys.h"
#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static enum Route down[KEY_CNT];
static int emitted;

static void output(enum Route to, int code, int value) {
    if (to == DROP)
        return;
    assert(to != NONE);
    if (value)
        assert(!down[code]);
    else
        assert(down[code] == to);
    down[code] = value ? to : NONE;
    emitted++;
}
// Assert after every edge. Counting totals alone misses a press delayed until key-up.
static void key(Keyboard *k, enum Route expected, int code, int value) {
    int before = emitted;
    route(k, ~0u, true, code, value);
    assert(emitted == before + 1);
    assert(down[code] == (value ? expected : NONE));
}
static void modifiers_test(void) {
    Keyboard k = {0};
    for (size_t i = 0; i < COUNT(modifiers); i++) {
        int m = modifiers[i];
        key(&k, REMOTE, m, 1);
        int before = emitted;
        route(&k, ~0u, true, m, 2);
        route(&k, ~0u, true, m, 1);
        assert(emitted == before);
        key(&k, REMOTE, m, 0);
        key(&k, REMOTE, m, 1);
        key(&k, REMOTE, KEY_SPACE, 1);
        assert(down[m] == REMOTE);
        key(&k, REMOTE, KEY_SPACE, 0);
        assert(down[m] == REMOTE);
        key(&k, REMOTE, m, 0);
    }
}
int main(void) {
    Keyboard k = {0};
    (void)load_settings();
    modifiers_test();
    CommandKey c = {0};
    assert(translate(&c, 177, 1) == 177);
    c.scan = 0x700b1;
    assert(translate(&c, KEY_UNKNOWN, 1) == KEY_LEFTMETA);
    assert(translate(&c, KEY_LEFTMETA, 1) == -1);
    c.scan = 0x700b1;
    assert(translate(&c, KEY_UNKNOWN, 0) == -1);
    assert(translate(&c, KEY_LEFTMETA, 0) == KEY_LEFTMETA);
    c.scan = 0x700b1;
    assert(translate(&c, KEY_UNKNOWN, 1) == KEY_LEFTMETA);
    assert(translate(&c, KEY_UNKNOWN, 0) == KEY_LEFTMETA);
    opt.cmd = 0;
    c.scan = 0x700b1;
    assert(translate(&c, KEY_UNKNOWN, 1) == KEY_UNKNOWN);
    opt = INITIAL_OPTIONS;
    for (size_t i = 0; i < COUNT(shortcuts); i++) {
        int key = shortcuts[i].code ?: KEY_P;
        assert(listed(1u << i, shortcuts[i].mods, key));
        for (int rust = 0; rust <= 1; rust++) {
            enum Route dest = rust ? REMOTE : LOCAL;
            for (int b = 0; b < 4; b++) {
                if (!(shortcuts[i].mods & (1 << b)))
                    continue;
                int m = modifiers[2 * b];
                route(&k, ~0u, rust, m, 1);
                assert(down[m] == dest);
            }
            route(&k, ~0u, rust, key, 1);
            assert(down[key] == (rust ? REMOTE : NONE));
            route(&k, ~0u, rust, key, 0);
            release_keys(&k);
        }
    }
    assert(!listed(~1u, 8, KEY_ENTER));
    key(&k, REMOTE, KEY_LEFTCTRL, 1);
    key(&k, PASSTHROUGH, KEY_C, 1);
    key(&k, PASSTHROUGH, KEY_C, 0);
    key(&k, REMOTE, KEY_SPACE, 1);
    key(&k, REMOTE, KEY_LEFTCTRL, 0);
    key(&k, REMOTE, KEY_SPACE, 0);
    key(&k, REMOTE, KEY_RIGHTSHIFT, 1);
    key(&k, REMOTE, KEY_LEFTCTRL, 1);
    key(&k, PASSTHROUGH, KEY_A, 1);
    release_keys(&k);
    route(&k, 0, true, KEY_RIGHTCTRL, 1);
    route(&k, 0, true, KEY_SPACE, 1);
    assert(down[KEY_RIGHTCTRL] == REMOTE && down[KEY_SPACE] == PASSTHROUGH);
    release_keys(&k);
    key(&k, LOCAL, KEY_A, 1);
    key(&k, LOCAL, KEY_A, 0);
    for (int i = 0; i < KEY_CNT; i++)
        assert(!down[i]);
    puts("Shortcut routing tests passed");
}
