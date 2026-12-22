/* Checks on the physics, including that the mission can actually be flown. */
#include <math.h>
#include <stdio.h>
#include "body.h"
#include "sim.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static void fly(Flight *f, double until)
{
    while (f->status == FLYING && f->t < until && !f->flyby)
        flight_step(f, until - f->t);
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
    flight_add_burn(&f, (Burn){ 100, PROGRADE, 200, 0.5, 0 });
    fly(&f, 200);
    CHECK(f.nburn == 0);
    CHECK(fabs(f.dv_left - (DV_BUDGET - 200)) < 0.01);

    flight_init(&f);
    flight_add_burn(&f, (Burn){ 100, RETROGRADE, 300, 0.5, 0 });
    fly(&f, 86400);
    CHECK(f.status == HIT_EARTH);

    flight_init(&f);
    flight_add_burn(&f, (Burn){ 5200, PROGRADE, 3150, 0.5, 0 });
    fly(&f, 7 * 86400);
    CHECK(f.flyby);

    Body b;
    CHECK(burn_peak(0.50, &b) < 0.75);
    CHECK(burn_peak(0.75, &b) < 1);
    CHECK(body_has(&b, PANEL_L) && body_has(&b, PANEL_R));
    burn_peak(1.00, &b);
    CHECK(!body_has(&b, PANEL_L) || body_strain(&b, PANEL_L) >= 1);
    CHECK(body_has(&b, DISH));

    puts(failed ? "tests failed" : "all tests passed");
    return failed;
}
