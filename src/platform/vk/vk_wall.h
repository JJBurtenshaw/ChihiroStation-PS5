/*
 * NaomiStation - a cabinet's three screens (F355 Challenge Deluxe) drawn into one picture, as they stand around the
 * driver: the middle one ahead, the side ones turned towards the seat with a gap between, or in a row; or the screens of
 * two to four players on linked cabinets.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NAOMISTATION_VK_WALL_H
#define NAOMISTATION_VK_WALL_H

#include "libretro.h"
#include "libretro_vulkan.h"
#include <stdbool.h>

enum
{
    WALL_CABINET,  /* the side screens turned, all three whole */
    WALL_CLOSE,    /* the same from closer: the middle one larger, the side ones' outer parts past the TV's edges */
    WALL_ROW_GAPS, /* three in a row, a gap between */
    WALL_ROW,      /* three in a row, edge to edge */
    WALL_VIEWS,
    WALL_TWO = WALL_VIEWS, /* split screen: two players' screens side by side */
    WALL_THREE,            /* player 1 and 2 above, player 3 below on the left */
    WALL_FOUR              /* a player in each corner */
};

/* Where a point of the picture (w x h) is on each screen (aspect: a screen's width over its height): four 3x3 matrices by rows, the middle, left and right
 * screen's, or players 1 to 4's (all 0: not drawn). A point (x, y, 1) in pixels comes out as (u q, v q, q), u and v from 0 to 1 on the screen. */
void wall_layout(int view, float aspect, int w, int h, float to_screen[36]);

/* The pictures (middle, left, right, or the players'; each screen_w x screen_h; those the view doesn't show may be any) drawn into one of w x h on the core's device and queue; NULL when it
 * couldn't be. The result stays as it is for the next few calls. */
const struct retro_vulkan_image *wall_draw(const struct retro_hw_render_interface_vulkan *vulkan,
                                           const struct retro_vulkan_image screens[4], int screen_w, int screen_h,
                                           int view, int w, int h);
void wall_close(void); /* before the device goes */

#endif
