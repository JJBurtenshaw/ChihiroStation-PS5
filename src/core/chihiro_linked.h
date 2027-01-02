/*
 * ChihiroStation - linked cabinets in splitscreen (chihiro_linked.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef STATION_CHIHIRO_LINKED_H
#define STATION_CHIHIRO_LINKED_H

#include <stdbool.h>

/* The most players a game's linked cabinets run here for, 0 when it doesn't link */
int chihiro_link_players(const char *game_path);
/* Before the core loads a game: two machines, when it is such a game */
void chihiro_link_want(bool on);
/* Two machines are running */
bool chihiro_linked(void);

#endif
