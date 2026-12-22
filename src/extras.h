/* Things that happen on the way, optional targets, and the campaign. */
#ifndef EXTRAS_H
#define EXTRAS_H

#include "body.h"
#include "game.h"

/* ---- events and targets ---------------------------------------------- */

enum { DEBRIS, TANK, STORM, FARSIDE, SKIM, MARKS };
enum { MARK_OFF, MARK_WAITING, MARK_LIVE, MARK_HIT, MARK_MISSED };

#define DEBRIS_RADIUS 100.0     /* km */
#define TANK_RADIUS 150.0
#define TANK_DV 300.0           /* m/s in the drifting tank */
#define STORM_LENGTH 5400.0
#define STORM_LIMIT 1800.0      /* s of exposure the avionics survive */
#define SKIM_ALT 200.0
#define FARSIDE_ALT 10000.0

typedef struct {
    int state;
    double t_warn, t;           /* when we hear of it, when it happens */
    double x, y;                /* DEBRIS and TANK: where */
    double offset;              /* TANK: distance off the path, km */
} Mark;

typedef struct {
    Mark m[MARKS];
    double exposed;             /* s spent deployed in a storm */
    int scheduled;
} Events;

/* Targets exist from the start (moon missions only). */
void events_init(Events *e, int targets, int mission);
/* Call once, at the first cutoff, to put hazards on the calendar. */
void events_schedule(Events *e, Gremlins *g, double now, int hazards, int targets);
/* Longest step from t that will not jump over anything. */
double events_clip(const Events *e, double t, double h);
/* Advance after a step of dt. est is what the ground believes, used to place
 * things as they are announced. Returns the mark whose state changed, or -1. */
int events_step(Events *e, const Flight *f, const Flight *est, double dt);
/* How far the flight will pass from a mark, or -1 if it can't say. */
double events_miss(const Mark *m, const Flight *est);

/* ---- is there any point going on? ------------------------------------ */

/* 1 if the mission can no longer be won. */
int mission_hopeless(const Flight *f, const Gremlins *g);

/* ---- campaign --------------------------------------------------------- */

enum { UP_BOOMS, UP_TANK, UP_TRACKING, UPGRADES };
#define UPGRADE_COST 2000
#define REPAIR_COST 800

extern const int campaign_order[MISSIONS];
extern const Label upgrade_labels[UPGRADES];

typedef struct {
    int stage;                  /* missions completed */
    int credits;
    int bonus_dv;               /* carried over from the last flight */
    int have[UPGRADES];
    unsigned char broken[MAX_SPRINGS];
} Campaign;

int campaign_damage(const Campaign *c);             /* broken springs */
int campaign_mission(const Campaign *c);
void campaign_apply(const Campaign *c, Flight *f, Body *b);
void campaign_won(Campaign *c, const Flight *f, const Body *b, int score);
int campaign_buy(Campaign *c, int upgrade);         /* 1 if bought */
int campaign_repair(Campaign *c);
int campaign_load(Campaign *c, const char *path);   /* 0 if none */
int campaign_save(const Campaign *c, const char *path);

#endif
