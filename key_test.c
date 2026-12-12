#include "keys.h"
#include <assert.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static int local, remote, balance[KEY_CNT];
static void output(enum Route to, int code, int value) {
    if (to == DROP)
        return;
    if (to == REMOTE)
        remote++;
    else
        local++;
    assert(value != balance[code]);
    balance[code] = value;
}
int main(void) {
    Keyboard k = {0};
    (void)load_settings();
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
            local = remote = 0;
            for (int b = 0; b < 4; b++)
                if (shortcuts[i].mods & (1 << b))
                    route(&k, ~0u, rust, modifiers[2 * b], 1);
            route(&k, ~0u, rust, key, 1);
            route(&k, ~0u, rust, key, 0);
            release_keys(&k);
            assert(!local && (remote > 0) == rust);
        }
    }
    assert(!listed(~1u, 8, KEY_ENTER));
    local = remote = 0;
    route(&k, ~0u, true, KEY_LEFTCTRL, 1);
    route(&k, ~0u, true, KEY_C, 1);
    route(&k, ~0u, true, KEY_C, 0);
    route(&k, ~0u, true, KEY_SPACE, 1);
    release_keys(&k);
    assert(local == 4 && remote == 4);
    for (int i = 0; i < KEY_CNT; i++)
        assert(!balance[i]);
    puts("Shortcut routing tests passed");
}
