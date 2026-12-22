/* Missions and the optional mechanics that make them harder. */
#ifndef GAME_H
#define GAME_H

#include "sim.h"

enum {
    OPT_DAMAGE,     /* the structure can break */
    OPT_ENGINE,     /* burns come out a little wrong */
    OPT_TRACKING,   /* the ground only estimates where you are */
    OPT_DELAY,      /* commands take time to arrive */
    OPT_BLACKOUT,   /* no contact behind the Moon */
    OPT_FAILURES,   /* something breaks on the way */
    OPT_POWER,      /* folded or lost arrays run down the battery */
    OPT_EVENTS,     /* debris and solar storms */
    OPT_TARGETS,    /* extra things worth chasing */
    OPTIONS
};

typedef struct {
    const char *name, *help;
} Label;

extern const Label option_labels[OPTIONS];
extern const Label mission_labels[MISSIONS];
extern const char *mission_goal[MISSIONS];

#define CORRECTION_LIMIT 100.0      /* m/s after the first burn, free return */
#define BATTERY_SECONDS 7200.0      /* mission time with no sun */

typedef struct {
    int on[OPTIONS];
    int mission;
    int direct;             /* launch straight up, not from a parking orbit */
    int campaign;           /* fly the missions in order with one probe */
} Setup;

typedef struct {
    unsigned long long rng;
    double track[4];        /* this tracking error: x, y (km), vx, vy (km/s) */
    double tracked_at;      /* when it was last reset by a burn */
    double fault_at;        /* mission time of the failure, or 0 */
    int fault;              /* which failure has happened */
    double leak_until;
    double battery;         /* 0..1 */
    double sharpness;       /* tracking error multiplier */
    double first_burn;      /* m/s used by the first burn, or -1 */
} Gremlins;

enum { FAULT_NONE, FAULT_THRUSTER, FAULT_LEAK, FAULT_CRACK };

void mission_setup(Flight *f, int mission);
void gremlins_init(Gremlins *g, unsigned long long seed);
/* 1: won. -1: the mission can no longer be done. 0: carry on. */
int mission_result(const Flight *f, const Gremlins *g);
/* Delta-v spent on burns after the first. */
double correction_dv(const Flight *f, const Gremlins *g);

/* Call when the engine lights and when it cuts off. */
void on_ignition(const Setup *s, Gremlins *g, Flight *f);
void on_cutoff(const Setup *s, Gremlins *g, Flight *f);
/* Run failures and the battery for dt mission seconds; arrays is how many are
 * still attached. Returns a new failure, or FAULT_NONE. */
int gremlins_step(const Setup *s, Gremlins *g, Flight *f, double dt, int arrays);
/* What the ground believes, which is what predictions are made from. */
Flight ground_estimate(const Setup *s, const Gremlins *g, const Flight *f);
/* Tracking uncertainty in velocity, m/s. */
double tracking_sigma(const Gremlins *g, double t);
/* Seconds a command takes to reach the probe. */
double uplink_delay(const Setup *s, const Flight *f);
/* 1 if the Moon is between the probe and the Earth. */
int occulted(const Flight *f);
int mission_score(const Setup *s, const Flight *f, double health);

#endif
