/* Checks on the physics, including that the mission can actually be flown. */
#include <math.h>
#include <stdio.h>
#include "body.h"
#include "extras.h"
#include "game.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static void fly(Flight *f, double until)
{
    while (f->status == FLYING && f->t < until && !(f->moon_best < 1e8 && mission_result(f, &(Gremlins){0}) == 1))
        flight_step(f, until - f->t);
}

/* Fly burns with no mechanics on; returns the mission result. */
static int mission(Flight *f, int which, const Burn *burns, int n, double days)
{
    Setup s = {0};
    Gremlins g;
    mission_setup(f, which);
    gremlins_init(&g, 1);
    for (int i = 0; i < n; i++)
        flight_add_burn(f, burns[i]);
    while (f->status == FLYING && f->t < days * 86400) {
        int queued = f->nburn;
        flight_step(f, days * 86400 - f->t);
        if (f->nburn < queued)
            on_cutoff(&s, &g, f);
        int r = mission_result(f, &g);
        if (r)
            return r;
    }
    return 0;
}

static void missions(void)
{
    Flight f;
    CHECK(mission(&f, FREE_RETURN, (Burn[]){ { .t = 3500, .dv = 3118, .throttle = 0.5 } }, 1, 10) == 1);
    CHECK(mission(&f, SLINGSHOT, (Burn[]){ { .t = 3400, .dv = 3115, .throttle = 0.5 } }, 1, 20) == 1);
    /* The same budget can't escape without the Moon's help. */
    CHECK(mission(&f, SLINGSHOT, (Burn[]){ { .t = 100, .dv = 3180, .throttle = 0.5 } }, 1, 20) != 1);
    CHECK(mission(&f, CAPTURE, (Burn[]){ { .t = 3300, .dv = 3150, .throttle = 0.5 },
              { .t = 222937, .mode = RETROGRADE, .dv = 600, .throttle = 0.5 } }, 2, 6) == 1);

    /* Aerobraking: dip with the arrays stowed, then lift the perigee. */
    Gremlins g;
    mission_setup(&f, AEROBRAKE);
    gremlins_init(&g, 1);
    f.folded = 1;
    flight_add_burn(&f, (Burn){ .t = 10, .mode = RETROGRADE, .dv = 10, .throttle = 0.25 });
    double peak = 0, peri, apo, last_r = 0;
    int raised = 0, won = 0;
    while (f.status == FLYING && f.t < 10 * 86400 && !won) {
        flight_step(&f, 60);
        peak = fmax(peak, drag_accel(&f));
        double r = hypot(f.x, f.y);
        orbit_shape(EARTH_MU, f.x, f.y, f.vx, f.vy, &peri, &apo);
        if (!raised && apo < EARTH_R + 9000 && r < last_r && earth_alt(&f) > 400) {
            /* just past apogee: burn here */
            flight_add_burn(&f, (Burn){ .t = f.t, .mode = PROGRADE, .dv = 40, .throttle = 0.25 });
            raised = 1;
        }
        last_r = r;
        won = mission_result(&f, &g) == 1;
    }
    CHECK(won);
    CHECK(peak < 45);
}

static void mechanics(void)
{
    Flight f;
    Gremlins g;
    Setup s = {0};
    mission_setup(&f, FLYBY);
    gremlins_init(&g, 7);
    flight_add_burn(&f, (Burn){ .t = 0, .dv = 100, .throttle = 0.5 });
    on_ignition(&s, &g, &f);
    CHECK(f.burns[0].err == 0 && uplink_delay(&s, &f) == 0);

    s.on[OPT_ENGINE] = s.on[OPT_TRACKING] = s.on[OPT_DELAY] = 1;
    f.burns[0].started = 0;
    on_ignition(&s, &g, &f);
    CHECK(f.burns[0].err != 0 && f.burns[0].skew != 0);
    on_cutoff(&s, &g, &f);
    Flight e = ground_estimate(&s, &g, &f);
    CHECK(e.vx != f.vx && e.burns[0].err == 0);
    CHECK(tracking_sigma(&g, f.t + 86400) < tracking_sigma(&g, f.t) / 3);
    CHECK(uplink_delay(&s, &f) > 20);

    s.on[OPT_POWER] = 1;
    f.folded = 1;
    gremlins_step(&s, &g, &f, BATTERY_SECONDS, 2);
    CHECK(g.battery == 0);
    f.folded = 0;
    gremlins_step(&s, &g, &f, BATTERY_SECONDS / 2, 2);
    CHECK(fabs(g.battery - 0.5) < 1e-9);

    Body b;
    body_init(&b);
    b.folded = 1;
    body_run(&b, 5, 0, 30);
    CHECK(body_has(&b, PANEL_L) && body_strain(&b, PANEL_L) < 0.5);
    body_init(&b);
    body_toughen(&b);
    body_run(&b, 5, ACCEL_MAX, 30);
    CHECK(body_has(&b, PANEL_L) && body_has(&b, PANEL_R));
}

static void blackout_and_failures(void)
{
    Flight f;
    mission_setup(&f, FLYBY);
    double mx, my;
    moon_pos(&f, 0, &mx, &my);
    f.x = mx * 1.01, f.y = my * 1.01;       /* directly behind the Moon */
    CHECK(occulted(&f));
    f.x = mx * 0.99, f.y = my * 0.99;       /* in front of it */
    CHECK(!occulted(&f));

    Setup s = {0};
    s.on[OPT_FAILURES] = 1;
    int seen[4] = {0};
    for (int seed = 1; seed <= 60; seed++) {
        Gremlins g;
        mission_setup(&f, FLYBY);
        gremlins_init(&g, seed);
        on_cutoff(&s, &g, &f);
        CHECK(g.fault_at >= f.t + 600);
        f.t = g.fault_at;
        int fault = gremlins_step(&s, &g, &f, 1, 2);
        seen[fault] = 1;
        if (fault == FAULT_THRUSTER)
            CHECK(f.cap < 1);
        if (fault == FAULT_LEAK) {
            double before = f.dv_left;
            f.t += 3600;
            gremlins_step(&s, &g, &f, 3600, 2);
            CHECK(fabs(before - f.dv_left - 40) < 1);
        }
        CHECK(gremlins_step(&s, &g, &f, 1, 2) == FAULT_NONE);   /* only once */
    }
    CHECK(seen[FAULT_THRUSTER] && seen[FAULT_LEAK] && seen[FAULT_CRACK]);
}

static void straight_up(void)
{
    Flight f;
    mission_setup(&f, FLYBY);
    flight_pad(&f, f.moon_phase);
    fly(&f, 3600);
    CHECK(f.pad && f.status == FLYING && f.t == 3600);     /* waits for orders */
    double aim = 166.0 * 3.14159265358979 / 180;
    flight_add_burn(&f, (Burn){ .t = 3700, .mode = LAUNCH, .dv = 10850, .aim = aim });
    while (f.pad)
        flight_step(&f, 900);
    CHECK(f.dv_left == DV_BUDGET && f.nburn == 0);
    CHECK(fabs(atan2(f.y, f.x) - aim) < 1e-9);
    /* Climbing straight out, only LEFT and RIGHT push sideways. */
    for (int mode = 0; mode < MODES; mode++) {
        double ux, uy;
        thrust_dir(&f, mode, &ux, &uy);
        double across = fabs(ux * sin(aim) - uy * cos(aim));
        CHECK(mode == LEFT || mode == RIGHT ? across > 0.99 : across < 0.01);
    }
    fly(&f, 10 * 86400);
    CHECK(mission_result(&f, &(Gremlins){0}) == 1);
}

static void extras(void)
{
    Flight f;
    Gremlins g;
    Events e;
    mission_setup(&f, FLYBY);
    gremlins_init(&g, 3);
    events_init(&e, 1, FLYBY);
    CHECK(e.m[SKIM].state == MARK_LIVE);
    events_schedule(&e, &g, 0, 1, 1);
    CHECK(e.m[DEBRIS].state == MARK_WAITING && e.m[TANK].state == MARK_WAITING);

    /* Announce the debris, then either sit still or burn out of the way. */
    e.m[TANK].state = e.m[STORM].state = MARK_OFF;
    flight_add_burn(&f, (Burn){ .t = 3300, .dv = 3150, .throttle = 0.5 });
    fly(&f, e.m[DEBRIS].t_warn);
    CHECK(events_step(&e, &f, &f, 0) == DEBRIS);
    CHECK(events_miss(&e.m[DEBRIS], &f) < 1);
    Flight dodge = f;
    flight_add_burn(&dodge, (Burn){ .t = f.t + 60, .mode = RADIAL_OUT, .dv = 30, .throttle = 0.25 });
    CHECK(events_miss(&e.m[DEBRIS], &dodge) > DEBRIS_RADIUS);
    Events again = e;
    while (f.t < e.m[DEBRIS].t - 1e-6) {
        double before = f.t;
        flight_step(&f, events_clip(&e, f.t, 900));
        events_step(&e, &f, &f, f.t - before);
    }
    CHECK(e.m[DEBRIS].state == MARK_HIT);
    while (dodge.t < again.m[DEBRIS].t - 1e-6) {
        flight_step(&dodge, events_clip(&again, dodge.t, 900));
        events_step(&again, &dodge, &dodge, 0);
    }
    CHECK(again.m[DEBRIS].state == MARK_MISSED);

    /* A storm only hurts deployed arrays. */
    mission_setup(&f, FLYBY);
    events_init(&e, 0, FLYBY);
    e.m[STORM] = (Mark){ .state = MARK_LIVE, .t = 0 };
    f.t = 100;
    events_step(&e, &f, &f, 100);
    CHECK(e.exposed == 100);
    f.folded = 1;
    events_step(&e, &f, &f, 100);
    CHECK(e.exposed == 100);

    mission_setup(&f, FLYBY);
    gremlins_init(&g, 1);
    CHECK(!mission_hopeless(&f, &g));
    f.dv_left = 0;              /* dry, in low orbit */
    CHECK(mission_hopeless(&f, &g));
}

static void campaign(void)
{
    Campaign c = {0}, back = {0};
    Flight f;
    Body b;
    mission_setup(&f, campaign_mission(&c));
    body_init(&b);
    CHECK(!campaign_buy(&c, UP_TANK));
    body_snap(&b, b.ns - 1);
    campaign_won(&c, &f, &b, 2500);
    CHECK(c.stage == 1 && c.credits == 2500 && c.bonus_dv == 200);
    CHECK(campaign_damage(&c) == 1 && campaign_mission(&c) == FREE_RETURN);
    CHECK(campaign_buy(&c, UP_TANK) && c.credits == 500);

    const char *path = "test_campaign.tmp";
    CHECK(campaign_save(&c, path) && campaign_load(&back, path));
    CHECK(back.stage == 1 && back.have[UP_TANK] && campaign_damage(&back) == 1);
    remove(path);

    mission_setup(&f, FREE_RETURN);
    body_init(&b);
    campaign_apply(&back, &f, &b);
    CHECK(f.dv_left == DV_BUDGET + 450 && b.s[b.ns - 1].broken);
    CHECK(!campaign_repair(&back));
}

static double burn_peak(double throttle, Body *b)
{
    double peak = 0;
    body_init(b);
    for (int i = 0; i < 300; i++) {
        body_run(b, 1.0 / 30, ACCEL_MAX * throttle, 0);
        double s = body_strain(b, PANEL_L);
        peak = s > peak ? s : peak;
    }
    return peak;
}

int main(void)
{
    Flight f;
    flight_init(&f);
    fly(&f, 5 * 5431);
    CHECK(f.status == FLYING);
    CHECK(fabs(earth_alt(&f) - 300) < 10);      /* the orbit holds */

    flight_init(&f);
    flight_add_burn(&f, (Burn){ .t = 100, .mode = PROGRADE, .dv = 200, .throttle = 0.5 });
    fly(&f, 200);
    CHECK(f.nburn == 0);
    CHECK(fabs(f.dv_left - (DV_BUDGET - 200)) < 0.01);

    flight_init(&f);
    flight_add_burn(&f, (Burn){ .t = 100, .mode = RETROGRADE, .dv = 300, .throttle = 0.5 });
    fly(&f, 86400);
    CHECK(f.status == HIT_EARTH);

    flight_init(&f);
    flight_add_burn(&f, (Burn){ .t = 3300, .mode = PROGRADE, .dv = 3150, .throttle = 0.5 });
    fly(&f, 7 * 86400);
    CHECK(mission_result(&f, &(Gremlins){0}) == 1);

    Body b;
    CHECK(burn_peak(0.50, &b) < 0.75);
    CHECK(burn_peak(0.75, &b) < 1);
    CHECK(body_has(&b, PANEL_L) && body_has(&b, PANEL_R));
    burn_peak(1.00, &b);
    CHECK(!body_has(&b, PANEL_L) || body_strain(&b, PANEL_L) >= 1);
    CHECK(body_has(&b, DISH));

    missions();
    mechanics();
    blackout_and_failures();
    straight_up();
    extras();
    campaign();

    puts(failed ? "tests failed" : "all tests passed");
    return failed;
}
