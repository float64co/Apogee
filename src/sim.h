/* Orbital mechanics: a probe, the Earth at the origin and the Moon on a
 * circular orbit around it. Units are km, km/s and seconds. */
#ifndef SIM_H
#define SIM_H

#define EARTH_MU 398600.4
#define EARTH_R 6371.0
#define MOON_MU 4902.8
#define MOON_R 1737.4
#define MOON_D 384400.0
#define MOON_SOI 66100.0
#define ATMOSPHERE 120.0        /* km: top of the air that matters */

#define ACCEL_MAX 40.0          /* m/s^2 at 100% throttle */
#define DV_BUDGET 4500.0        /* m/s */
#define MAX_BURNS 8

/* The flyby to aim for: closest approach to the Moon, km above the surface. */
#define FLYBY_LOW 100.0
#define FLYBY_HIGH 5000.0

enum { PROGRADE, RETROGRADE, RADIAL_OUT, RADIAL_IN, MODES };
enum { FLYING, HIT_EARTH, HIT_MOON };

typedef struct {
    double t;           /* mission time of ignition, s */
    int mode;
    double dv;          /* m/s */
    double throttle;    /* 0..1 */
    double done;        /* m/s already delivered */
} Burn;

typedef struct {
    double t, x, y, vx, vy;
    double moon_phase;  /* Moon's angle at t = 0 */
    double dv_left;
    Burn burns[MAX_BURNS];
    int nburn;
    int status;
    double moon_best;   /* lowest altitude over the Moon so far, km */
    int flyby;          /* 1 once a good flyby is behind us */
} Flight;

extern const char *mode_names[MODES];

void flight_init(Flight *f);
void moon_pos(const Flight *f, double t, double *x, double *y);
double earth_alt(const Flight *f);
double moon_alt(const Flight *f);
int burning(const Flight *f);
int flight_add_burn(Flight *f, Burn b);     /* keeps time order; 0 if full */
/* Unit vector the engine pushes along in this mode. */
void thrust_dir(const Flight *f, int mode, double *ux, double *uy);
/* Drag deceleration in m/s^2. */
double drag_accel(const Flight *f);
/* Advance by one integration step of at most max_h seconds. */
void flight_step(Flight *f, double max_h);

#endif
