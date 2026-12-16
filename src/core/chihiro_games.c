/*
 * ChihiroStation's game list: every Sega Chihiro set in MAME's driver, by its set name (the zip's name), with its title,
 * maker, year, media and disc, and what xbased knows of it: its cabinet's controls, its media board, a card reader
 * (chihiro_games.inc, made by tools/make-chihiro-games.py).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_CHIHIRO)
#include "../arcade.h"
#include "chihiro_games.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

static const ChihiroGame GAMES[] = {
#include "chihiro_games.inc"
};

/* the set: a path's file name without its folder and extension (hotd3.zip, hotd3.7z, hotd3) */
static const ChihiroGame *find(const char *path)
{
    if (!path)
        return NULL;
    const char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    const char *dot = strrchr(name, '.');
    const size_t n = dot ? (size_t)(dot - name) : strlen(name);
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (strlen(GAMES[i].name) == n && !strncasecmp(GAMES[i].name, name, n))
            return &GAMES[i];
    return NULL;
}

const ChihiroGame *chihiro_game(const char *path)
{
    return find(path);
}

/* Every Chihiro game is a disc read as it plays (its CHD, in MAME's folder of the set's name): nothing is copied from an
 * NFS share before it starts (src/main.c, nfs_copy_begin). 0 for a set on the list, -1 for one that isn't. */
int arcade_sets_of(const char *name, char *out, size_t size)
{
    (void)out, (void)size;
    return find(name) ? 0 : -1;
}

bool arcade_game_info(const char *path, ArcadeGame *out)
{
    const ChihiroGame *g = find(path);
    if (!g || !out)
        return false;
    memset(out, 0, sizeof(*out));
    str_copy(out->title, sizeof(out->title), g->title);
    str_copy(out->set, sizeof(out->set), g->parent[0] ? g->parent : g->name);
    str_copy(out->version, sizeof(out->version), g->version);
    str_copy(out->maker, sizeof(out->maker), g->maker);
    out->year = g->year;
    out->rank = g->parent[0] ? 1 : 0;
    str_copy(out->board, sizeof(out->board), g->media_board == 1   ? "Chihiro, Type 1"
                                             : g->media_board == 3 ? "Chihiro, Type 3"
                                                                   : "Chihiro");
    str_copy(out->media, sizeof(out->media), g->media);
    str_copy(out->controls, sizeof(out->controls), g->controls);
    out->non_game = g->non_game != 0;
    if (!g->xbased)
        str_copy(out->about, sizeof(out->about),
                 "xbased doesn't know this set yet: it may not start. xbased plays the GDX discs, Sega's own GD-ROMs.");
    else if (g->card)
        str_copy(out->about, sizeof(out->about),
                 "Its cabinet also has a card reader.");
    return true;
}
/* ChihiroStation's title screens and gameplay pictures: ArcadeDB's of MAME's sets, by the set's name (libretro-thumbnails
 * has no Chihiro folder, and its MAME one leaves out the Chihiro sets) */
bool arcade_art_url(const char *set, bool snap, char *url, size_t size)
{
    if (!set || !url || size < 200)
        return false;
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (!strcasecmp(GAMES[i].name, set))
        {
            snprintf(url, size, "https://adb.arcadeitalia.net/media/mame.current/%s/%s.png", snap ? "ingames" : "titles",
                     GAMES[i].name);
            return true;
        }
    return false;
}
#endif
