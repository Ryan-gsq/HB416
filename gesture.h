#pragma once
#include "options.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    double x, y;
} Point;
typedef struct {
    Point p[3];
    int n;
    bool click;
} Frame;
typedef enum { MOVE, LEFT, RIGHT, WHEEL, PINCH, LIFT, HOME, RECENTS, PREV, NEXT } Action;
void emit(Action, double, double);
typedef enum { IDLE, POINT, PAIR, SCROLL, ZOOM, TRIPLE, DRAG, BLOCK } Mode;
typedef struct {
    Mode mode;
    int fingers;
    double start, last, tap, muted, span, travel;
    Point origin, prev, residual, wheel, speed;
    bool down, physical, second, no_drag;
} Pad;
static double norm(Point a) { return hypot(a.x, a.y); }
static Point diff(Point a, Point b) { return (Point){a.x - b.x, a.y - b.y}; }
static void left(Pad *s, bool down) {
    if (s->down != down)
        emit(LEFT, down, 0);
    s->down = down;
}
static void end_motion(Pad *s) {
    if (s->mode == ZOOM)
        emit(LIFT, 0, 0);
    left(s, false);
    s->mode = BLOCK;
    s->second = false;
    s->tap = 0;
    s->speed = (Point){0};
}
static void typing(Pad *s, double now) {
    if (!opt.reject)
        return;
    s->muted = now + opt.delay;
    end_motion(s);
}
static void integral(Point *r, Action a, double x, double y) {
    r->x += x;
    r->y += y;
    int dx = trunc(r->x), dy = trunc(r->y);
    if (dx || dy)
        emit(a, dx, dy);
    r->x -= dx;
    r->y -= dy;
}
static void coast(Pad *s, double now) {
    if (s->mode != IDLE || !norm(s->speed))
        return;
    double dt = now - s->last;
    if (dt <= 0)
        return;
    if (!opt.inertia) {
        s->speed = (Point){0};
        return;
    }
    double tau = 1.55 * opt.inertia;
    double decay = exp(-dt / tau);
    double t = tau * (1 - decay);
    if (dt < 100)
        integral(&s->wheel, WHEEL, s->speed.x * t, s->speed.y * t);
    s->speed.x *= decay;
    s->speed.y *= decay;
    if (dt >= 100 || norm(s->speed) < .002)
        s->speed = (Point){0};
    s->last = now;
}
static void frame(Pad *s, Frame f, double now) {
    int n = f.n;
    bool pressed = f.click && !s->physical;
    s->physical = f.click;
    if (n > 3 || now < s->muted) {
        end_motion(s);
        s->fingers = n;
        return;
    }
    if (!n) {
        if (s->mode == IDLE) {
            if (s->down != f.click)
                left(s, f.click);
            if (f.click)
                s->tap = 0;
            return;
        }
        if (s->mode == ZOOM)
            emit(LIFT, 0, 0);
        if (s->mode == SCROLL && (now - s->last > 65 || norm(s->speed) < .009))
            s->speed = (Point){0};
        if (opt.tap && s->mode == POINT && !s->down && now - s->start < 210 && s->travel < 1.6) {
            left(s, true);
            s->tap = now;
        } else
            s->tap = 0;
        if (opt.tap && s->mode == PAIR && now - s->start < 245 && s->travel < 2) {
            emit(RIGHT, 1, 0);
            emit(RIGHT, 0, 0);
        }
        left(s, f.click && s->mode != BLOCK);
        s->mode = IDLE;
        s->fingers = 0;
        s->last = now;
        return;
    }
    if (s->mode == BLOCK && s->fingers)
        return;
    Point c = {0};
    for (int i = 0; i < n; i++) {
        c.x += f.p[i].x / n;
        c.y += f.p[i].y / n;
    }
    double span = n == 2 ? norm(diff(f.p[0], f.p[1])) : 0;
    if (n < s->fingers) {
        // A staggered lift must not turn into a click or a cursor jump.
        if (n == 1 && (s->mode == PAIR || s->mode == SCROLL)) {
            if (now - s->last > 80)
                end_motion(s);
            return;
        }
        end_motion(s);
        return;
    }
    if (n > s->fingers) {
        left(s, false);
        s->second = opt.doubleDrag && n == 1 && s->tap > 0 && now - s->tap < 275;
        s->tap = 0;
        s->speed = s->wheel = s->residual = (Point){0};
        s->start = s->last = now;
        s->fingers = n;
        s->origin = s->prev = c;
        s->travel = 0;
        s->span = span;
        s->mode = n == 1 ? POINT : n == 2 ? PAIR : TRIPLE;
        if (s->second)
            left(s, true);
    }
    Point d = diff(c, s->prev), total = diff(c, s->origin);
    double dt = fmax(5, now - s->last);
    s->travel = fmax(s->travel, norm(total));
    if (n == 1 && (pressed || f.click))
        left(s, true);
    if (n == 1 && !f.click && s->down && !s->second) {
        end_motion(s);
        return;
    }
    if (n == 2 && pressed) {
        emit(RIGHT, 1, 0);
        emit(RIGHT, 0, 0);
        end_motion(s);
        return;
    }
    if (s->mode == TRIPLE) {
        if (!s->no_drag && now - s->start >= 270 && norm(diff(s->prev, s->origin)) < 4) {
            s->mode = DRAG;
            left(s, true);
        } else if (s->travel >= 8) {
            emit(fabs(total.x) > fabs(total.y) ? (total.x > 0 ? NEXT : PREV)
                                               : (total.y > 0 ? RECENTS : HOME),
                 0, 0);
            end_motion(s);
            return;
        }
    }
    if (s->mode == POINT || s->mode == DRAG) {
        if (s->travel > .45 || s->down) {
            double v = norm(d) / dt, gain = opt.speed * .01 * (3 + .09 * opt.accel * v / (v + .30));
            integral(&s->residual, MOVE, d.x * gain, d.y * gain);
        }
    }
    if (s->mode == PAIR) {
        double stretch = fabs(span - s->span);
        if (stretch > 2 && stretch > 1.3 * s->travel && s->span > 1) {
            s->mode = ZOOM;
            emit(PINCH, 1, 0);
        } else if (s->travel >= 1.7 && s->travel >= stretch * .65) {
            s->mode = SCROLL;
            d = total;
        }
    }
    if (s->mode == ZOOM)
        emit(PINCH, fmax(.12, fmin(2.8, pow(span / s->span, opt.zoom * .01))), 0);
    if (s->mode == SCROLL) {
        double scale = (opt.natural ? 1 : -1) * opt.scroll / 320.;
        double x = -d.x * scale, y = d.y * scale;
        if (fabs(x) < fabs(y) * .32)
            x = 0;
        if (fabs(y) < fabs(x) * .32)
            y = 0;
        integral(&s->wheel, WHEEL, x, y);
        s->speed.x = .55 * s->speed.x + .45 * x / dt;
        s->speed.y = .55 * s->speed.y + .45 * y / dt;
    }
    s->prev = c;
    s->last = now;
}
