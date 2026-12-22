/* APOGEE: fly a floppy spacecraft past the Moon from a mission control desk. */
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "ui.h"

#define FRAME_MS 33
#define SLOW_WARP 1     /* index of 10x: the most allowed under load */

static const int warps[] = { 1, 10, 60, 600, 3600, 21600 };
#define NWARPS ((int)(sizeof warps / sizeof *warps))

enum { K_UP = 256, K_DOWN, K_LEFT, K_RIGHT };

static App app;
static struct termios saved;
static volatile sig_atomic_t stop;

static void note(const char *fmt, ...)
{
    char met[32], msg[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    format_met(met, sizeof met, app.f.t);
    snprintf(app.log[app.nlog % LOG_LINES], sizeof app.log[0], "%s  %s", met, msg);
    app.nlog++;
}

static void predict(void)
{
    static Flight f;
    Path *p = &app.path;
    f = app.f;
    if (app.plan != PLAN_IDLE)
        flight_add_burn(&f, app.draft);
    f.moon_best = 1e9;
    p->n = 0;
    p->moon_alt = 1e9;
    p->perigee = 1e9;
    p->moon_t = f.t;
    double end = f.t + HORIZON;
    for (int i = 0; p->n < PATH_MAX_POINTS; i++) {
        double ma = moon_alt(&f), ea = earth_alt(&f);
        if (ma < p->moon_alt)
            p->moon_alt = ma, p->moon_t = f.t;
        if (ea < p->perigee)
            p->perigee = ea;
        /* Burns take many tiny steps; keep only some of them. */
        if (!burning(&f) || i % 16 == 0) {
            p->t[p->n] = f.t;
            p->x[p->n] = f.x;
            p->y[p->n] = f.y;
            p->n++;
        }
        if (f.status != FLYING || f.t >= end)
            break;
        flight_step(&f, end - f.t);
    }
    p->status = f.status;
}

static void restart(void)
{
    app = (App){ .zoom = 1, .view = VIEW_EARTH };
    flight_init(&app.f);
    body_init(&app.body);
    note("Parking orbit, 300 km. You have the room.");
    note("Plot a burn to the Moon: press n.");
    predict();
}

static void end_mission(int result, const char *why)
{
    if (app.over)
        return;
    app.over = result;
    app.plan = PLAN_IDLE;
    note("%s", why);
}

/* Move the mission on by one frame of real time. */
static void tick(double real)
{
    static int was_burning, was_soi, was_air, had[3] = { 1, 1, 1 }, warned;
    if (app.paused)
        return;
    Flight *f = &app.f;
    if (f->t == 0)
        was_burning = was_soi = was_air = warned = 0, had[0] = had[1] = had[2] = 1;

    int loaded = burning(f) || drag_accel(f) > 0.05;
    if (loaded && app.warp > SLOW_WARP)
        app.warp = SLOW_WARP;
    double left = real * warps[app.warp];
    while (left > 1e-9 && f->status == FLYING) {
        double before = f->t;
        flight_step(f, left);
        left -= f->t - before;
        if (app.warp > SLOW_WARP && (burning(f) || drag_accel(f) > 0.05))
            break;      /* slow down before anything dramatic happens */
    }

    double thrust = burning(f) ? f->burns[0].throttle * ACCEL_MAX : 0;
    body_run(&app.body, real, thrust, drag_accel(f));

    if (burning(f) != was_burning) {
        was_burning = burning(f);
        note(was_burning ? "Ignition." : "Cutoff. %.0f m/s remaining.", f->dv_left);
    }
    int air = f->status == FLYING && earth_alt(f) < ATMOSPHERE;
    if (air && !was_air)
        note("Atmospheric interface. Hang on.");
    was_air = air;
    double mx, my;
    moon_pos(f, f->t, &mx, &my);
    int soi = hypot(f->x - mx, f->y - my) < MOON_SOI;
    if (soi != was_soi) {
        was_soi = soi;
        if (soi) {
            note("Lunar sphere of influence. The Moon has us.");
            if (app.warp > 3)
                app.warp = 3;       /* 600x: don't blink and miss it */
        } else {
            note("Leaving the Moon. Closest was %.0f km.", f->moon_best);
        }
    }

    static const int parts[3] = { PANEL_L, PANEL_R, DISH };
    static const char *names[3] = { "port array", "starboard array", "high gain antenna" };
    double worst = 0;
    for (int i = 0; i < 3; i++) {
        double s = body_strain(&app.body, parts[i]);
        if (s > worst && s < 1)
            worst = s;
        if (had[i] && !body_has(&app.body, parts[i])) {
            had[i] = 0;
            note("EECOM: we've lost the %s!", names[i]);
        }
    }
    if (worst > 0.75 && !warned)
        note("GUIDO: structure at %.0f%% of limit.", worst * 100);
    warned = worst > 0.75;

    if (f->status == HIT_EARTH)
        end_mission(-1, "Loss of signal. Vehicle down over Earth.");
    else if (f->status == HIT_MOON)
        end_mission(-1, "Loss of signal. New crater on the Moon.");
    else if (!had[2])
        end_mission(-1, "No antenna, no mission. Signal lost.");
    else if (!had[0] && !had[1])
        end_mission(-1, "Both arrays gone. Batteries fading.");
    else if (f->flyby)
        end_mission(1, "Flyby confirmed. The room is on its feet.");
}

static void edit_draft(int key)
{
    Burn *d = &app.draft;
    switch (key) {
    case K_LEFT: d->t -= 10; break;
    case K_RIGHT: d->t += 10; break;
    case 'a': d->t -= 60; break;
    case 'd': d->t += 60; break;
    case 'A': d->t -= 600; break;
    case 'D': d->t += 600; break;
    case K_UP: d->dv += 1; break;
    case K_DOWN: d->dv -= 1; break;
    case 'w': d->dv += 10; break;
    case 's': d->dv -= 10; break;
    case 'W': d->dv += 100; break;
    case 'S': d->dv -= 100; break;
    case 'm': d->mode = (d->mode + 1) % MODES; break;
    case 't': d->throttle = d->throttle >= 1 ? 0.25 : d->throttle + 0.25; break;
    default: return;
    }
    d->t = fmax(d->t, app.f.t + 5);
    d->dv = fmin(fmax(d->dv, 1), DV_BUDGET);
    predict();
}

static void handle(int key)
{
    if (key == 'q') {
        stop = 1;
    } else if (key == 'r' && (app.over || app.plan == PLAN_IDLE)) {
        restart();
    } else if (key == '\t') {
        app.view = (app.view + 1) % VIEWS;
        app.zoom = 1;
    } else if (key == '+' || key == '=') {
        app.zoom = fmin(app.zoom * 1.5, 30);
    } else if (key == '-') {
        app.zoom = fmax(app.zoom / 1.5, 0.03);
    } else if (app.over) {
        return;
    } else if (key == ' ') {
        app.paused = !app.paused;
    } else if (key == '.') {
        if (app.warp < NWARPS - 1)
            app.warp++;
    } else if (key == ',') {
        if (app.warp > 0)
            app.warp--;
    } else if (app.plan == PLAN_IDLE) {
        if (key == 'n') {
            /* The clock holds while you plot, so the burn can't slip past. */
            app.draft = (Burn){ .t = ceil(app.f.t / 10) * 10 + 600, .mode = PROGRADE,
                                .dv = 3000, .throttle = 0.5 };
            app.plan = PLAN_DRAFT;
            app.paused = 1;
            predict();
        } else if (key == 'x' && app.f.nburn && !(app.f.nburn == 1 && burning(&app.f))) {
            app.f.nburn--;
            note("Last burn scrubbed.");
            predict();
        }
    } else if (key == 27) {
        app.plan = app.plan == PLAN_POLL ? PLAN_DRAFT : PLAN_IDLE;
        app.paused = app.plan != PLAN_IDLE;
        predict();
    } else if (key == '\r' || key == '\n') {
        if (app.plan == PLAN_DRAFT) {
            app.plan = PLAN_POLL;
        } else if (flight_add_burn(&app.f, app.draft)) {
            note("%s %.0f m/s is in the plan.", mode_names[app.draft.mode], app.draft.dv);
            app.plan = PLAN_IDLE;
            app.paused = 0;
            predict();
        } else {
            note("The flight plan is full.");
        }
    } else if (app.plan == PLAN_DRAFT) {
        edit_draft(key);
    }
}

static void read_keys(void)
{
    unsigned char buf[256];
    ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
    for (ssize_t i = 0; i < n; i++) {
        if (buf[i] == 27 && i + 2 < n && (buf[i + 1] == '[' || buf[i + 1] == 'O')) {
            int c = buf[i + 2];
            i += 2;
            if (c >= 'A' && c <= 'D')
                handle(c == 'A' ? K_UP : c == 'B' ? K_DOWN : c == 'C' ? K_RIGHT : K_LEFT);
        } else {
            handle(buf[i]);
        }
    }
}

static void restore(void)
{
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved);
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
}

static void on_signal(int sig)
{
    (void)sig;
    stop = 1;
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(void)
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fputs("apogee needs a terminal.\n", stderr);
        return 1;
    }
    tcgetattr(STDIN_FILENO, &saved);
    struct termios raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    atexit(restore);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
    fputs("\033[?1049h\033[?25l\033[2J", stdout);
    fflush(stdout);

    restart();
    double last = now(), predicted = last;
    while (!stop) {
        struct pollfd in = { .fd = STDIN_FILENO, .events = POLLIN };
        if (poll(&in, 1, FRAME_MS) > 0) {
            if (in.revents & (POLLHUP | POLLERR))
                break;
            read_keys();
        }
        double t = now(), dt = t - last;
        if (dt < FRAME_MS / 1000.0)
            continue;
        last = t;
        tick(fmin(dt, 0.1));
        if (!app.paused && t - predicted > 0.5) {
            predict();
            predicted = t;
        }
        struct winsize ws = {0};
        ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);
        ui_draw(&app, ws.ws_col, ws.ws_row);
    }
    return 0;
}
