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

#define VERSION "0.0.1"
#define FRAME_MS 33
#define SLOW_WARP 1     /* index of 10x: the most allowed under load */

static const int warps[] = { 1, 10, 60, 600, 3600, 21600 };
#define NWARPS ((int)(sizeof warps / sizeof *warps))

enum { K_UP = 256, K_DOWN, K_LEFT, K_RIGHT };

static App app;
static struct termios saved;
static volatile sig_atomic_t stop;

static void end_skip(void)
{
    if (app.skip) {
        app.skip = 0;
        app.warp = SLOW_WARP;
    }
}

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
    end_skip();         /* anything worth saying is worth stopping for */
}

static void predict(void)
{
    static Flight f;
    Path *p = &app.path;
    f = ground_estimate(&app.setup, &app.g, &app.f);
    if (app.plan != PLAN_IDLE)
        flight_add_burn(&f, app.draft);
    if (app.fold_at)
        f.folded = !f.folded;
    *p = (Path){ .moon_alt = 1e9, .perigee = 1e9, .moon_t = f.t, .entry_peri = -1e9,
                 .pass_apo = -1, .pass_peri = -1, .c3 = 0 };
    double end = f.t + HORIZON;
    int in_air = earth_alt(&f) < ATMOSPHERE, passed = 0;
    for (int i = 0; i < 300000; i++) {
        double ma = moon_alt(&f), ea = earth_alt(&f), peri, apo;
        if (ma < p->moon_alt)
            p->moon_alt = ma, p->moon_t = f.t;
        if (!f.pad && ea < p->perigee)
            p->perigee = ea;
        /* Burns take many tiny steps; keep only some of them. */
        if (!f.pad && p->n < PATH_MAX_POINTS && (!burning(&f) || i % 16 == 0)) {
            p->t[p->n] = f.t;
            p->x[p->n] = f.x;
            p->y[p->n] = f.y;
            p->n++;
        }

        if (app.f.mission == FREE_RETURN && ea < ATMOSPHERE && p->moon_alt < 15000
            && f.x * f.vx + f.y * f.vy < 0) {
            orbit_shape(EARTH_MU, f.x, f.y, f.vx, f.vy, &peri, &apo);
            p->entry_peri = peri - EARTH_R;
            break;      /* that's home: nothing more to plot */
        }
        if (app.f.mission == AEROBRAKE && !passed) {
            if (ea < ATMOSPHERE) {
                in_air = 1;
                p->pass_load = fmax(p->pass_load, drag_accel(&f));
            } else if (in_air) {
                passed = 1;
                orbit_shape(EARTH_MU, f.x, f.y, f.vx, f.vy, &peri, &apo);
                p->pass_apo = apo - EARTH_R;
                p->pass_peri = peri - EARTH_R;
            }
        }
        if (app.f.mission == CAPTURE && !f.nburn && !p->lunar && ma < MOON_SOI) {
            double rx, ry, vx, vy;
            moon_relative(&f, &rx, &ry, &vx, &vy);
            orbit_shape(MOON_MU, rx, ry, vx, vy, &peri, &apo);
            p->lunar = apo > 0 ? 1 : 2;
            p->lunar_peri = peri - MOON_R;
            p->lunar_apo = apo - MOON_R;
        }
        if (f.status != FLYING || f.t >= end)
            break;
        flight_step(&f, end - f.t);
    }
    p->c3 = f.vx * f.vx + f.vy * f.vy - 2 * EARTH_MU / hypot(f.x, f.y);
    p->status = f.status;
    for (int i = DEBRIS; i <= TANK; i++) {
        Flight est = ground_estimate(&app.setup, &app.g, &app.f);
        if (app.plan != PLAN_IDLE)
            flight_add_burn(&est, app.draft);
        app.miss[i] = events_miss(&app.ev.m[i], &est);
    }
}

static void restart(void)
{
    static unsigned long long flights;
    Setup s = app.menu;
    Campaign camp = app.camp;
    if (s.campaign)
        s.mission = app.menu.mission = campaign_mission(&camp);
    app = (App){ .zoom = 1, .setup = s, .menu = s, .started = 1, .camp = camp };
    mission_setup(&app.f, s.mission);
    gremlins_init(&app.g, (unsigned long long)time(NULL) + ++flights);
    if (s.direct && s.mission != AEROBRAKE)
        flight_pad(&app.f, app.f.moon_phase);
    body_init(&app.body);
    if (s.campaign) {
        campaign_apply(&app.camp, &app.f, &app.body);
        if (app.camp.have[UP_TRACKING])
            app.g.sharpness = 0.5;
    }
    if (!s.on[OPT_DAMAGE])
        body_toughen(&app.body);
    events_init(&app.ev, s.on[OPT_TARGETS], s.mission);
    app.view = s.mission == FLYBY || s.mission == FREE_RETURN ? VIEW_EARTH : VIEW_SYSTEM;
    if (s.mission == AEROBRAKE) {
        app.zoom = 3.5;
        note("High orbit, 300 x 100000 km. 150 m/s aboard.");
        note("Lower the perigee into the air. f folds.");
    } else if (app.f.pad) {
        app.view = VIEW_SYSTEM;
        note("On the pad. The booster climbs straight up.");
        note("Press n to aim. Lead the Moon.");
    } else {
        note("Parking orbit, 300 km. You have the room.");
        note("Plot your burn: press n.");
    }
    if (s.campaign)
        note("Campaign flight %d. %d damaged struts.", app.camp.stage + 1,
             campaign_damage(&app.camp));
    predict();
}

static const char *save_path(void)
{
    static char path[512];
    const char *home = getenv("HOME");
    snprintf(path, sizeof path, "%s/.apogee_campaign", home ? home : ".");
    return path;
}

static void end_mission(int result, const char *why)
{
    if (app.over)
        return;
    app.over = result;
    app.plan = PLAN_IDLE;
    if (result > 0) {
        int whole = 0;
        for (int i = 0; i < app.body.ns; i++)
            whole += !app.body.s[i].broken;
        app.score = mission_score(&app.setup, &app.f, (double)whole / app.body.ns) + app.bonus;
        if (app.setup.campaign) {
            campaign_won(&app.camp, &app.f, &app.body, app.score);
            if (!campaign_save(&app.camp, save_path()))
                note("Couldn't save the campaign!");
        }
    }
    note("%s", why);
}

static int arrays_left(void)
{
    return body_has(&app.body, PANEL_L) + body_has(&app.body, PANEL_R);
}

static void slow_to(int index)
{
    if (app.warp > index)
        app.warp = index;
}

/* Something on the calendar was announced or came to pass. */
static void on_mark(int kind)
{
    const Mark *m = &app.ev.m[kind];
    int live = m->state == MARK_LIVE, hit = m->state == MARK_HIT;
    char met[32];
    format_met(met, sizeof met, m->t);
    switch (kind) {
    case DEBRIS:
        if (live) {
            note("FIDO: debris on our path at %s!", met);
        } else if (!hit) {
            note("Debris went by. Well flown.");
        } else if (app.setup.on[OPT_DAMAGE]) {
            /* shear off the outer end of the starboard array */
            for (int i = 0; i < app.body.ns; i++) {
                const Spring *s = &app.body.s[i];
                const Node *a = &app.body.n[s->a], *b = &app.body.n[s->b];
                if (a->part == PANEL_R && fabs(a->y) < 4 && fabs(b->y) > 4)
                    body_snap(&app.body, i);
            }
            note("Debris strike!");
        } else {
            app.f.dv_left = fmax(0, app.f.dv_left - 100);
            note("Debris strike! A tank is holed.");
        }
        break;
    case TANK:
        if (live) {
            note("A drifting tank! Rendezvous %s.", met);
        } else if (hit) {
            app.f.dv_left += TANK_DV;
            app.bonus += 500;
            note("Tank captured: +%.0f m/s.", TANK_DV);
        } else {
            note("The tank is gone.");
        }
        break;
    case STORM:
        if (live)
            note("Solar storm at %s. Fold (f) by then.", met);
        else
            note("Storm over. Deploy when ready.");
        break;
    case FARSIDE:
        app.bonus += 500;
        note("Far-side photographs in the can. +500");
        break;
    case SKIM:
        app.bonus += 500;
        note("Under %.0f km! What a view. +500", SKIM_ALT);
        break;
    }
    slow_to(SLOW_WARP);
}

/* Move the mission on by one frame of real time. */
static void tick(double real)
{
    static int was_soi, was_air, was_dark, had[3], warned, low_batt;
    if (app.paused || app.over || app.modal)
        return;
    Flight *f = &app.f;
    if (f->t == 0) {
        was_soi = was_air = was_dark = warned = low_batt = 0;
        had[0] = had[1] = had[2] = 1;
    }

    if (burning(f) || drag_accel(f) > 0.05) {
        slow_to(SLOW_WARP);
        end_skip();
    }
    int skipping = app.skip;
    double left = real * warps[skipping ? NWARPS - 1 : app.warp];
    int result = 0;
    while (left > 1e-9 && f->status == FLYING && !result) {
        double before = f->t, h = left;
        if (app.fold_at) {
            if (f->t >= app.fold_at - 1e-6) {
                app.fold_at = 0;
                f->folded = !f->folded;
                note(f->folded ? "Arrays stowed." : "Arrays deployed.");
            } else {
                h = fmin(h, app.fold_at - f->t);
            }
        }
        h = events_clip(&app.ev, f->t, h);
        if (app.skip && f->nburn) {     /* stop a minute short of ignition */
            double short_of = f->burns[0].t - 60 - f->t;
            if (short_of > 1e-6)
                h = fmin(h, short_of);
            else if (short_of > -1)
                note("One minute to ignition.");
        }
        if (f->pad && f->nburn && f->burns[0].mode == LAUNCH && !f->burns[0].started)
            on_ignition(&app.setup, &app.g, f);
        if (burning(f) && !f->burns[0].started) {
            on_ignition(&app.setup, &app.g, f);
            note("Ignition.");
        }
        int burns = f->nburn, lit = burning(f), grounded = f->pad;
        flight_step(f, h);
        left -= f->t - before;
        if (f->nburn < burns || (lit && !burning(f))) {
            on_cutoff(&app.setup, &app.g, f);
            if (grounded)
                note("Liftoff. Booster away at %d km.", (int)LAUNCH_ALT);
            else
                note("Cutoff. %.0f m/s remaining.", f->dv_left);
        }

        int fault = gremlins_step(&app.setup, &app.g, f, f->t - before, arrays_left());
        if (fault == FAULT_THRUSTER) {
            note("GUIDO: thruster valve stuck. 25%% max.");
        } else if (fault == FAULT_LEAK) {
            note("EECOM: propellant leak!");
        } else if (fault == FAULT_CRACK) {
            for (int i = 0; i < app.body.ns; i++)
                if (app.body.n[app.body.s[i].b].part == PANEL_L)
                    app.body.s[i].limit *= 0.55;
            note("EECOM: cracked boom, port side.");
        }
        if (fault)
            slow_to(SLOW_WARP);

        if (app.g.first_burn >= 0)
            events_schedule(&app.ev, &app.g, f->t, app.setup.on[OPT_EVENTS],
                            app.setup.on[OPT_TARGETS]);
        Flight est = ground_estimate(&app.setup, &app.g, f);
        int mark = events_step(&app.ev, f, &est, f->t - before);
        if (mark >= 0)
            on_mark(mark);
        result = mission_result(f, &app.g);
        int stopped = app.skip == 0 && skipping;
        if (stopped || ((skipping || app.warp > SLOW_WARP) && (burning(f) || drag_accel(f) > 0.05))) {
            if (stopped)
                slow_to(SLOW_WARP);
            break;      /* slow down before anything dramatic happens */
        }
    }

    double thrust = burning(f) ? fmin(f->burns[0].throttle, f->cap) * ACCEL_MAX : 0;
    app.body.folded = f->folded;
    body_run(&app.body, real, thrust, drag_accel(f));

    int air = f->status == FLYING && !f->pad && earth_alt(f) < ATMOSPHERE;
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
            slow_to(3);     /* 600x: don't blink and miss it */
        } else if (f->mission == FLYBY && f->moon_best > FLYBY_HIGH) {
            note("Pass missed. Burn to try again, or r.");
        } else {
            note("Leaving the Moon. Closest was %.0f km.", f->moon_best);
        }
    }
    int dark = app.setup.on[OPT_BLACKOUT] && occulted(f);
    if (dark != was_dark) {
        was_dark = dark;
        note(dark ? "Loss of signal. Behind the Moon." : "Signal reacquired.");
        slow_to(2);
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
    if (app.setup.on[OPT_POWER] && app.g.battery < 0.3 && !low_batt)
        note("EECOM: battery under 30%%.");
    low_batt = app.g.battery < 0.3;

    if (f->status == HIT_EARTH)
        end_mission(-1, "Loss of signal. Vehicle down over Earth.");
    else if (f->status == HIT_MOON)
        end_mission(-1, "Loss of signal. New crater on the Moon.");
    else if (app.ev.exposed > STORM_LIMIT)
        end_mission(-1, "The storm cooked the avionics.");
    else if (app.setup.on[OPT_DAMAGE] && drag_accel(f) > 45)
        end_mission(-1, "Vehicle broke up in the atmosphere.");
    else if (!had[2])
        end_mission(-1, "No antenna, no mission. Signal lost.");
    else if (!app.setup.on[OPT_POWER] && !had[0] && !had[1])
        end_mission(-1, "Both arrays gone. Batteries fading.");
    else if (app.setup.on[OPT_POWER] && app.g.battery <= 0)
        end_mission(-1, "Battery flat. The vehicle is silent.");
    else if (result > 0)
        end_mission(1, "Mission complete. The room is on its feet.");
    else if (result < 0)
        end_mission(-1, "Home, but the corrections cost too much.");
    else {
        static double checked;
        if (f->t < checked || f->t - checked > 3600) {
            checked = f->t;
            if (mission_hopeless(f, &app.g))
                end_mission(-1, "No way to finish from here. Mission lost.");
        }
    }
}

static double queued_launch(void)
{
    return app.f.nburn && app.f.burns[0].mode == LAUNCH ? app.f.burns[0].t : -1;
}

static void edit_launch(int key)
{
    Burn *d = &app.draft;
    double deg = 3.14159265358979 / 180;
    switch (key) {
    case K_LEFT: d->aim += 0.1 * deg; break;    /* anticlockwise */
    case K_RIGHT: d->aim -= 0.1 * deg; break;
    case 'a': d->aim += deg; break;
    case 'd': d->aim -= deg; break;
    case 'A': d->aim += 10 * deg; break;
    case 'D': d->aim -= 10 * deg; break;
    case K_UP: d->dv += 1; break;
    case K_DOWN: d->dv -= 1; break;
    case 'w': d->dv += 10; break;
    case 's': d->dv -= 10; break;
    case '[': d->t -= 600; break;
    case ']': d->t += 600; break;
    default: return;
    }
    d->aim = remainder(d->aim, 360 * deg);
    d->dv = fmin(fmax(d->dv, LAUNCH_MIN), LAUNCH_MAX);
    d->t = fmax(d->t, app.f.t + 5 + uplink_delay(&app.setup, &app.f));
    predict();
}

static void edit_draft(int key)
{
    Burn *d = &app.draft;
    if (d->mode == LAUNCH) {
        edit_launch(key);
        return;
    }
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
    case ']': d->dv += 0.1; break;
    case '[': d->dv -= 0.1; break;
    case 'm': d->mode = (d->mode + 1) % MODES; break;
    case 't': d->throttle = d->throttle >= 1 ? 0.25 : d->throttle + 0.25; break;
    default: return;
    }
    d->t = fmax(d->t, app.f.t + 5 + uplink_delay(&app.setup, &app.f));
    d->dv = fmin(fmax(d->dv, 0.1), app.f.budget);
    if (app.f.pad)      /* nothing fires before liftoff */
        d->t = fmax(d->t, queued_launch() + 60);
    predict();
}

static int no_signal(void)
{
    return app.setup.on[OPT_BLACKOUT] && occulted(&app.f);
}

static void new_draft(void)
{
    double lead = uplink_delay(&app.setup, &app.f);
    app.draft = (Burn){ .t = ceil((app.f.t + fmax(600, lead + 60)) / 10) * 10,
                        .mode = PROGRADE, .dv = 3000, .throttle = 0.5 };
    if (app.f.mission == AEROBRAKE)
        app.draft = (Burn){ .t = app.draft.t, .mode = RETROGRADE, .dv = 8, .throttle = 0.25 };
    else if (app.g.first_burn >= 0)     /* later burns are usually small */
        app.draft.dv = 20;
    if (app.f.pad && queued_launch() < 0) {
        app.draft = (Burn){ .t = app.draft.t, .mode = LAUNCH, .dv = 10850,
                            .aim = atan2(app.f.y, app.f.x) };
    } else if (app.f.pad) {
        app.draft.t = fmax(app.draft.t, queued_launch() + 3600);
        app.draft.dv = 20;
    }
}

static void handle(int key);
static Setup before_lessons;    /* the player's choices, to hand back */

static void begin_lesson(int n)
{
    app.lesson = n;
    app.typed = app.ready = 0;
    app.paused = app.plan != PLAN_IDLE || lessons[n - 1].until == UNTIL_TYPED;
}

static void start_tutorial(void)
{
    before_lessons = app.menu;
    app.menu = (Setup){ .mission = FLYBY };
    app.menu.on[OPT_DAMAGE] = 1;
    restart();
    app.paused = 1;
    begin_lesson(1);
}

/* Put the player's own setup back; fly says whether to hand over the desk. */
static void end_tutorial(int fly)
{
    app.menu = before_lessons;
    if (fly) {      /* a fresh flyby, theirs to fly */
        app.menu = (Setup){ .mission = FLYBY };
        app.menu.on[OPT_DAMAGE] = 1;
    }
    restart();
    app.menu = fly ? app.setup : before_lessons;
    app.modal = !fly;
}

static int lesson_done(int until)
{
    const Flight *f = &app.f;
    switch (until) {
    case UNTIL_FLEXING: return burning(f) && f->burns[0].done > 800;
    case UNTIL_CUTOFF: return !f->nburn && app.g.first_burn >= 0;
    case UNTIL_MOON: return moon_alt(f) + MOON_R < MOON_SOI;
    case UNTIL_PASS: return moon_alt(f) < 6000;
    case UNTIL_WON: return app.over != 0;
    }
    return 1;
}

/* Type the lesson's keys, then wait for what it promised. */
static void run_tutorial(double t)
{
    static double next_key;
    if (!app.lesson || app.ready)
        return;
    const Lesson *l = &lessons[app.lesson - 1];
    if (l->keys[app.typed]) {
        if (t < next_key)
            return;
        next_key = t + (app.typed ? 0.35 : 1.5);    /* time to read first */
        int key = (unsigned char)l->keys[app.typed++];
        handle(key);
        if (key == '\r' && app.plan == PLAN_IDLE)
            app.warp = SLOW_WARP;
        return;
    }
    if (lesson_done(l->until)) {
        app.ready = 1;
        app.skip = 0;
        app.warp = SLOW_WARP;
        if (l->until != UNTIL_TYPED)
            app.paused = 1;
        predict();
    } else if (!app.skip && !burning(&app.f) && l->until != UNTIL_CUTOFF) {
        handle('j');        /* something else interrupted: carry on */
    }
}

static void tutorial_key(int key)
{
    if (key == 'q') {
        stop = 1;
    } else if (key == 27) {
        end_tutorial(0);
    } else if ((key == '\r' || key == '\n' || key == ' ') && app.ready) {
        if (app.lesson == lesson_count)
            end_tutorial(1);
        else
            begin_lesson(app.lesson + 1);
    }
}

static void menu_key(int key)
{
    if (key == 't') {
        start_tutorial();
        return;
    }
    Setup *m = &app.menu;
    int step = key == K_LEFT ? -1 : 1;
    int rows = ROW_SHOP + (m->campaign ? SHOP_ROWS : 0);
    int enter = key == '\r' || key == '\n';
    int shop = app.cursor - ROW_SHOP;

    if (key == K_UP || key == 'w' || key == 'k') {
        app.cursor = (app.cursor + rows - 1) % rows;
    } else if (key == K_DOWN || key == 's' || key == 'j') {
        app.cursor = (app.cursor + 1) % rows;
    } else if (shop >= 0 && (key == ' ' || enter)) {
        int done = 0;
        if (shop < UPGRADES) {
            done = campaign_buy(&app.camp, shop);
        } else if (shop == UPGRADES) {
            done = campaign_repair(&app.camp);
        } else {
            app.camp = (Campaign){0};
            m->mission = campaign_mission(&app.camp);
            app.started = 0;        /* a fresh campaign needs a fresh flight */
            done = 1;
        }
        if (done)
            campaign_save(&app.camp, save_path());
    } else if (key == K_LEFT || key == K_RIGHT || key == ' ') {
        if (app.cursor == ROW_CAMPAIGN) {
            m->campaign = !m->campaign;
            if (m->campaign)
                m->mission = campaign_mission(&app.camp);
        } else if (app.cursor == ROW_MISSION && !m->campaign) {
            m->mission = (m->mission + MISSIONS + step) % MISSIONS;
        } else if (app.cursor == ROW_LAUNCH) {
            m->direct = !m->direct;
        } else if (app.cursor >= ROW_OPTIONS && app.cursor < ROW_SHOP) {
            m->on[app.cursor - ROW_OPTIONS] = !m->on[app.cursor - ROW_OPTIONS];
        }
    } else if (enter) {
        if (m->campaign)
            m->mission = campaign_mission(&app.camp);
        /* A won campaign flight is spent: move on to the next. */
        if (!app.started || (app.over > 0 && app.setup.campaign)
            || memcmp(m, &app.setup, sizeof *m))
            restart();
        else
            app.modal = 0;
    } else if ((key == 27 || key == 'o') && app.started) {
        app.menu = app.setup;
        app.modal = 0;
    }
}

static void handle(int key)
{
    if (key == 'q') {
        stop = 1;
    } else if (app.modal) {
        menu_key(key);
    } else if (key == 'o') {
        app.modal = 1;
        app.cursor = 0;
        if (app.menu.campaign)
            app.menu.mission = campaign_mission(&app.camp);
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
    } else if (key == 'j' && app.plan == PLAN_IDLE) {
        app.skip = !app.skip;
        app.paused = 0;
        if (!app.skip)
            slow_to(SLOW_WARP);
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
            new_draft();
            app.plan = PLAN_DRAFT;
            app.paused = 1;
            predict();
        } else if (key == 'f') {
            if (no_signal())
                note("No signal: the command won't get there.");
            else if (!app.fold_at) {
                app.fold_at = app.f.t + uplink_delay(&app.setup, &app.f) + 1e-3;
                note("%s command sent.", app.f.folded ? "Deploy" : "Fold");
                predict();
            }
        } else if (key == 'x' && app.f.nburn && !(app.f.nburn == 1 && burning(&app.f))) {
            double t = app.f.burns[app.f.nburn - 1].t;
            if (no_signal() || t < app.f.t + uplink_delay(&app.setup, &app.f)) {
                note("Too late to reach that burn.");
            } else {
                app.f.nburn--;
                note("Last burn scrubbed.");
                predict();
            }
        }
    } else if (key == 27) {
        app.plan = app.plan == PLAN_POLL ? PLAN_DRAFT : PLAN_IDLE;
        app.paused = app.plan != PLAN_IDLE;
        predict();
    } else if (key == '\r' || key == '\n') {
        if (app.plan == PLAN_DRAFT) {
            app.plan = PLAN_POLL;
        } else if (no_signal()) {
            note("No signal: can't uplink. Esc to wait.");
        } else if (app.draft.t < app.f.t + uplink_delay(&app.setup, &app.f)) {
            note("Too late to uplink. Move it later.");
        } else if (flight_add_burn(&app.f, app.draft)) {
            if (app.draft.mode == LAUNCH) {
                flight_pad(&app.f, app.draft.aim);      /* roll out to the pad */
                note("Launch is in the plan.");
            } else {
                note("%s %.1f m/s is in the plan.", mode_names[app.draft.mode], app.draft.dv);
            }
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

static void press(int key)
{
    if (app.lesson)
        tutorial_key(key);
    else
        handle(key);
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
                press(c == 'A' ? K_UP : c == 'B' ? K_DOWN : c == 'C' ? K_RIGHT : K_LEFT);
        } else {
            press(buf[i]);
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

static void usage(FILE *f)
{
    fputs("usage: apogee [--help | --version]\n"
          "\n"
          "A terminal mission control game. Run it with no arguments, pick a\n"
          "mission in the briefing and press n to plot your first burn.\n"
          "\n"
          "  -h, --help     this help\n"
          "  --version      print the version and exit\n"
          "\n"
          "apogee " VERSION " by Luke Brooks. MIT License.\n", f);
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
            usage(stdout);
            return 0;
        }
        if (argc == 2 && !strcmp(argv[1], "--version")) {
            puts("apogee " VERSION);
            return 0;
        }
        usage(stderr);
        return 2;
    }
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

    /* Start on the briefing, over a mission ready to go. */
    app.menu.on[OPT_DAMAGE] = 1;
    campaign_load(&app.camp, save_path());
    restart();
    app.started = 0;
    app.modal = 1;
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
        run_tutorial(t);
        if (!app.paused && !app.modal && !app.over && t - predicted > 0.5) {
            predict();
            predicted = t;
        }
        struct winsize ws = {0};
        ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);
        ui_draw(&app, ws.ws_col, ws.ws_row);
    }
    return 0;
}
