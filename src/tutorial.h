/* A lunar flyby flown in front of the player, one step at a time. */
#ifndef TUTORIAL_H
#define TUTORIAL_H

/* The part of the console a lesson is about. */
enum { LOOK_NONE, LOOK_HEADER, LOOK_PLOT, LOOK_VEHICLE, LOOK_TELEMETRY, LOOK_PLAN };
/* What has to happen after the keys are typed before the lesson is over. */
enum { UNTIL_TYPED, UNTIL_FLEXING, UNTIL_CUTOFF, UNTIL_MOON, UNTIL_PASS, UNTIL_WON };

typedef struct {
    int look, until;
    const char *keys;       /* typed into the real controls; "" for none */
    const char *label;      /* how to show them */
    const char *text;       /* up to 5 lines of up to 40 characters */
} Lesson;

extern const Lesson lessons[];
extern const int lesson_count;

#endif
