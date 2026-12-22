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

/* LEFT and RIGHT are square to the direction of travel: far from the Earth
 * that is nearly radial, so these are the only way to steer sideways. */
enum { PROGRADE, RETROGRADE, RADIAL_OUT, RADIAL_IN, LEFT, RIGHT, MODES };
/* A booster shot straight up from the pad: not one of the engine's modes. */
#define LAUNCH MODES
#define LAUNCH_ALT 300.0        /* km: where the booster lets go */
#define LAUNCH_MIN 10700.0      /* m/s there */
#define LAUNCH_MAX 10900.0      /* just short of escape (10931) */
enum { FLYING, HIT_EARTH, HIT_MOON };
enum { FLYBY, FREE_RETURN, CAPTURE, SLINGSHOT, AEROBRAKE, MISSIONS };

typedef struct {
    double t;           /* mission time of ignition, s */
    int mode;
    double dv;          /* m/s */
    double throttle;    /* 0..1 */
    double done;        /* m/s already delivered */
    double err, skew;   /* engine error: fraction of thrust, radians off line */
    int started;
    double aim;         /* LAUNCH: heading from the Earth, radians; dv is speed */
} Burn;

typedef struct {
    double t, x, y, vx, vy;
    double moon_phase;  /* Moon's angle at t = 0 */
    double dv_left;
    Burn burns[MAX_BURNS];
    int nburn;
    int status;
    double moon_best;   /* lowest altitude over the Moon so far, km */
    int mission;
    double budget;      /* delta-v the mission started with */
    int folded;         /* solar arrays stowed */
    int pad;            /* still on the ground */
    double cap;         /* highest throttle the engine will still give */
} Flight;

extern const char *mode_names[MODES + 1];

void flight_init(Flight *f);
/* Stand on the pad under this heading. */
void flight_pad(Flight *f, double aim);
void moon_pos(const Flight *f, double t, double *x, double *y);
double earth_alt(const Flight *f);
double moon_alt(const Flight *f);
int burning(const Flight *f);
int flight_add_burn(Flight *f, Burn b);     /* keeps time order; 0 if full */
/* Unit vector the engine pushes along in this mode. */
void thrust_dir(const Flight *f, int mode, double *ux, double *uy);
/* Drag deceleration in m/s^2. */
double drag_accel(const Flight *f);
/* Velocity relative to the Moon, and position, for the probe. */
void moon_relative(const Flight *f, double *rx, double *ry, double *vx, double *vy);
/* Periapsis and apoapsis radius of the orbit about a body (apo < 0: unbound). */
void orbit_shape(double mu, double rx, double ry, double vx, double vy,
                 double *peri, double *apo);
/* Advance by one integration step of at most max_h seconds. */
void flight_step(Flight *f, double max_h);

#endif
