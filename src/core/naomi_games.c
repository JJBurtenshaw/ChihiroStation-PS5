/*
 * NaomiStation's game list: every Naomi, Naomi 2 and Atomiswave game Flycast runs, by its MAME set name (the zip's
 * name), with its title, maker, year, system and media (naomi_games.inc, made by tools/make-naomi-games.py).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_NAOMI)
#include "../arcade.h"
#include "../net.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const struct
{
    const char *name, *parent, *title, *version, *maker;
    int year;
    const char *system, *media;
    int non_game;
    const char *rom_parent, *bios;
} GAMES[] = {
#include "naomi_games.inc"
};

/* The sets a game on an NFS share is copied with before it starts (src/main.c, nfs_copy_begin): its own, the parent set
 * whose ROMs it shares and its BIOS set, one a line. 0 for a GD-ROM game, which isn't copied: its zip is small and
 * its disc (MAME's chds folder) is read as it plays; -1 for a set not on the list. */
int arcade_sets_of(const char *name, char *out, size_t size)
{
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (!strcasecmp(GAMES[i].name, name))
        {
            if (!strcmp(GAMES[i].media, "GD-ROM"))
                return 0;
            int n = snprintf(out, size, "%s\n", GAMES[i].name);
            if (GAMES[i].rom_parent[0] && n >= 0 && (size_t)n < size)
                n += snprintf(out + n, size - (size_t)n, "%s\n", GAMES[i].rom_parent);
            if (GAMES[i].bios[0] && n >= 0 && (size_t)n < size)
                n += snprintf(out + n, size - (size_t)n, "%s\n", GAMES[i].bios);
            return n;
        }
    return -1;
}

bool arcade_game_info(const char *path, ArcadeGame *out)
{
    if (!path || !out)
        return false;
    /* the set: the file's name without its folder and extension (ikaruga.zip, ikaruga.7z) */
    const char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    const char *dot = strrchr(name, '.');
    const size_t n = dot ? (size_t)(dot - name) : strlen(name);
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (strlen(GAMES[i].name) == n && !strncasecmp(GAMES[i].name, name, n))
        {
            memset(out, 0, sizeof(*out));
            str_copy(out->title, sizeof(out->title), GAMES[i].title);
            str_copy(out->set, sizeof(out->set), GAMES[i].parent[0] ? GAMES[i].parent : GAMES[i].name);
            str_copy(out->version, sizeof(out->version), GAMES[i].version);
            str_copy(out->maker, sizeof(out->maker), GAMES[i].maker);
            out->year = GAMES[i].year;
            out->rank = GAMES[i].parent[0] ? 1 : 0;
            str_copy(out->board, sizeof(out->board), GAMES[i].system);
            str_copy(out->media, sizeof(out->media), GAMES[i].media);
            out->non_game = GAMES[i].non_game != 0;
            return true;
        }
    return false;
}
/* libretro-thumbnails' pictures of each set (tools/make-naomi-art.py) */
/* ArcadeDB's scraper service (adb.arcadeitalia.net/service_scraper.php): a set's details, its pictures' addresses among
 * them; the part after # says which picture (naomi_art_resolve) */
#define NAOMI_ART_ADB "https://adb.arcadeitalia.net/service_scraper.php?ajax=query_mame&game_name="
static const char *const NAOMI_ART_REPOS[] = {"Sega_-_Naomi", "Sega_-_Naomi_2", "Atomiswave"};
static const struct
{
    const char *set;
    int repo;
    const char *title, *snap;
} ART[] = {
#include "naomi_art.inc"
};

bool naomi_art_url(const char *set, bool snap, char *url, size_t size)
{
    if (!set || !url || size < 200)
        return false;
    for (size_t i = 0; i < sizeof(ART) / sizeof(ART[0]); ++i)
    {
        if (strcasecmp(ART[i].set, set))
            continue;
        const char *file = snap ? ART[i].snap : ART[i].title;
        if (!file[0])
            return false;
        size_t w = (size_t)snprintf(url, size, "https://raw.githubusercontent.com/libretro-thumbnails/%s/master/%s/",
                                    NAOMI_ART_REPOS[ART[i].repo], snap ? "Named_Snaps" : "Named_Titles");
        for (const unsigned char *p = (const unsigned char *)file; *p && w + 4 < size; ++p)
        {
            if (isalnum(*p) || strchr("-._~", *p))
                url[w++] = (char)*p;
            else
                w += (size_t)snprintf(url + w, size - w, "%%%02X", *p);
        }
        url[w] = '\0';
        return true;
    }
    /* a set libretro-thumbnails doesn't have (medal, prize and card games, Club Kart for Cycraft, Dragon Treasure...):
     * ArcadeDB's pictures of MAME's sets, by the set's name */
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (!strcasecmp(GAMES[i].name, set))
        {
            snprintf(url, size, NAOMI_ART_ADB "%s#%s", GAMES[i].name, snap ? "ingame" : "title");
            return true;
        }
    return false;
}

bool naomi_art_resolve(char *url, size_t size)
{
    char *hash = strstr(url, "service_scraper.php") ? strchr(url, '#') : NULL;
    if (!hash)
        return true; /* a picture's own address already */
    char key[40];
    snprintf(key, sizeof(key), "\"url_image_%s\"", hash + 1);
    *hash = '\0';
    char *body = NULL;
    size_t length = 0;
    const int status = net_request(url, NULL, NULL, NULL, &body, &length);
    bool ok = false;
    const char *p = status == 200 && body ? strstr(body, key) : NULL;
    if (p)
    {
        p = strchr(p + strlen(key), ':');
        while (p && (*p == ':' || *p == ' '))
            ++p;
        if (p && *p == '"')
        {
            size_t w = 0;
            for (++p; *p && *p != '"' && w + 1 < size; ++p)
            {
                if (*p == '\\' && p[1]) /* JSON's escaped slashes (\/) */
                    ++p;
                url[w++] = *p;
            }
            url[w] = '\0';
            ok = w > 8 && !strncmp(url, "http", 4);
        }
    }
    SwanStationPS5_log("art: ArcadeDB %s (%d): %s", key, status, ok ? url : "none");
    free(body);
    return ok;
}
#endif
