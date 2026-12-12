#include "gesture.h"
#include <assert.h>
#include <stdio.h>
static int count[16], held;
static double dx, dy, zoom;
void emit(Action a, double x, double y) {
    count[a]++;
    if (a == LEFT) {
        assert(held != (int)x);
        held = x;
    }
    if (a == WHEEL || a == MOVE) {
        dx += x;
        dy += y;
    }
    if (a == PINCH)
        zoom = x;
}
static Pad s;
static void feed(int n, double x, double y, double span, int t) {
    Frame f = {.n = n, .p = {{x - span / 2, y}, {x + span / 2, y}, {x, y}}};
    frame(&s, f, t);
}
#define F(n, x, y, t) feed(n, x, y, 0, t)
#define UP(t) F(0, 0, 0, t)
static void reset(void) {
    assert(!held);
    s = (Pad){0};
    dx = dy = zoom = 0;
    for (int i = 0; i < 16; i++)
        count[i] = 0;
}
int main(void) {
    reset();
    F(1, 0, 0, 10);
    UP(100);
    assert(count[LEFT] == 2);
    F(1, 0, 0, 150);
    UP(200);
    assert(count[LEFT] == 4);
    reset();
    F(1, 0, 0, 10);
    UP(100);
    F(1, 0, 0, 150);
    F(1, 20, 0, 180);
    assert(held && dx > 0);
    UP(200);
    reset();
    F(1, 0, 0, 10);
    F(1, 2, 0, 110);
    double slow = dx;
    F(1, 4, 0, 120);
    assert(dx > 2 * slow);
    UP(130);
    assert(!count[LEFT]);
    reset();
    F(1, 0, 0, 10);
    F(2, 0, 0, 30);
    F(1, 0, 0, 60);
    UP(70);
    assert(count[RIGHT] == 2 && !count[LEFT]);
    reset();
    feed(2, 50, 0, 20, 10);
    feed(2, 50, 0, 30, 35);
    assert(zoom == 1.5);
    feed(2, 50, 0, 10, 55);
    assert(zoom == .5);
    F(1, 0, 0, 60);
    UP(70);
    assert(count[LIFT] == 1 && !count[WHEEL] && !count[LEFT] && !count[RIGHT]);
    reset();
    F(2, 0, 0, 10);
    F(2, 0, 9, 30);
    UP(40);
    double initial = dy;
    coast(&s, 65);
    assert(dy > initial && initial > 0);
    F(1, 0, 0, 70);
    initial = dy;
    coast(&s, 90);
    assert(dy == initial);
    UP(330);
    reset();
    F(2, 0, 0, 10);
    F(2, 12, 0, 30);
    UP(300);
    initial = dx;
    coast(&s, 315);
    assert(dx == initial && dx < 0 && !dy);
    reset();
    F(3, 0, 0, 10);
    F(3, 0, -9, 60);
    F(3, 0, -30, 100);
    UP(150);
    assert(count[HOME] == 1);
    reset();
    F(3, 0, 0, 10);
    F(3, 0, 9, 60);
    UP(100);
    assert(count[RECENTS]);
    reset();
    F(3, 0, 0, 10);
    F(3, -10, 0, 60);
    UP(100);
    F(3, 0, 0, 150);
    F(3, 10, 0, 200);
    UP(240);
    assert(count[PREV] && count[NEXT]);
    reset();
    F(3, 0, 0, 10);
    F(3, 12, 0, 320);
    assert(held && dx > 0 && !count[NEXT]);
    end_motion(&s);
    assert(!held);
    reset();
    typing(&s, 10);
    F(1, 0, 0, 40);
    F(1, 15, 0, 350);
    UP(390);
    assert(!dx && !count[LEFT]);
    F(1, 0, 0, 500);
    UP(600);
    assert(count[LEFT] == 2);
    reset();
    frame(&s, (Frame){.click = true}, 10);
    assert(held);
    UP(50);
    assert(!held);
    reset();
    F(4, 0, 0, 10);
    F(1, 0, 0, 100);
    UP(150);
    assert(!count[LEFT]);
    reset();
    feed(2, 30, 20, 15, 10);
    feed(2, 30, 20, 28, 35);
    typing(&s, 40);
    assert(count[LIFT] == 1);
    reset();
    opt.tap = 0;
    F(1, 0, 0, 10);
    UP(40);
    assert(!count[LEFT]);
    opt = INITIAL_OPTIONS;
    opt.natural = 0;
    F(2, 0, 0, 100);
    F(2, 0, 12, 140);
    assert(dy < 0);
    UP(145);
    opt.inertia = 0;
    double oldY = dy;
    coast(&s, 155);
    assert(dy == oldY);
    reset();
    opt.reject = 0;
    typing(&s, 10);
    F(1, 0, 0, 30);
    UP(60);
    assert(count[LEFT] == 2);
    reset();
    opt.accel = 0;
    opt.speed = 200;
    F(1, 0, 0, 10);
    F(1, 5, 0, 20);
    assert(dx == 30);
    reset();
    opt.zoom = 200;
    feed(2, 30, 20, 20, 10);
    feed(2, 30, 20, 30, 50);
    assert(zoom == 2.25);
    puts("Gesture tests passed");
}
