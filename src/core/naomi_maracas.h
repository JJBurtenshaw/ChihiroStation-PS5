/*
 * NaomiStation - Samba de Amigo's maracas, a DualSense held in each hand (src/core/naomi_maracas.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NAOMI_MARACAS_H
#define NAOMI_MARACAS_H

#include "../SwanStationPS5.h"

enum
{
    MARACA_LOW = -1,
    MARACA_MIDDLE,
    MARACA_HIGH
};

typedef struct
{
    float tilt;      /* degrees above level, smoothed; the middle is 0 */
    float centre;    /* the tilt taken as the middle: 0, or where L3 was held */
    float held;      /* seconds L3 has been held */
    int height;      /* MARACA_* */
    bool started;
    float peak, low; /* the stroke's fastest and, once it has sounded, slowest since, in thresholds */
    bool falling;    /* the stroke has sounded: waiting for the next */
    float since;     /* seconds since the last shake */
    float strength;  /* the last shake's, 0..1 */
} Maraca;

/* One frame of a controller: its height, and true as a shake lands. */
bool naomi_maraca_update(Maraca *m, const PadState *p, const Settings *s, float dt);
/* L3 held for a second (without R3, the menu's): how the controller is held now is the middle. True as it is set. */
bool naomi_maraca_centre(Maraca *m, bool held, float dt);
/* A player's two maracas as the pad Flycast reads: positions on the sticks, shakes on Cross (right) and Circle (left).
 * deadzone: Flycast's for the sticks, %, which it takes off again. */
void naomi_maracas_pad(PadState *out, const PadState *left, const PadState *right, const Maraca *l, const Maraca *r,
                       bool reverse, int deadzone);

#endif
