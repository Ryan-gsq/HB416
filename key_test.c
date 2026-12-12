#include "keys.h"
#include <assert.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static void config_test(void) {
    char path[] = "hb416-test.XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *f = fdopen(fd, "w");
    assert(f);
    fputs("1 1 home recent prev next 1 1 0 v2\nscroll=9999\nzoom=-1\ncmd=0\n"
          "a.b\na.bcd\ncom.example.app\n", f);
    assert(!fclose(f));
    config_path = path;
    Settings cfg = load_settings();
    assert(!unlink(path));
    assert(cfg.enabled && cfg.drag && !cfg.automatic);
    assert(opt.scroll == 250 && opt.zoom == 20 && !opt.cmd);
    assert(selected("a.b") && selected("com.example.app") && !selected("a.bc") && !selected("b"));
    config_path = NULL;
    assert(!load_settings().enabled && !selected("a.b") && opt.cmd);
}
int main(int argc, char **argv) {
    if (argc > 1) {
        assert(!chdir(argv[1]));
        config_test();
    }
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
    assert(is_modifier(KEY_LEFTCTRL) && !is_modifier(KEY_SPACE));
    puts("B1 and settings tests passed");
}
