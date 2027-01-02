/*
 * ChihiroStation: the media boards' link between machines in one program (xbased_link.h).
 *
 * As Maximum Tune 2 uses it (the network part's commands, as the Triforce's F-Zero AX has them):
 *   0x0415  its own address, from the PCB ID of its settings (10.0.0.<id>), written to the board first
 *   0x0608  is a machine there? 0 when it answers. Asked of each other ID as the game starts
 *   0x0606  the ring: a block's size, how many machines, which one this is, their addresses in their blocks' order
 *   0x0607  each frame: every machine's block (1 KiB) to all the others. The blocks are in the board's memory at
 *           0x1080000, one after the other; a machine writes its own there and finds the others' once it is answered
 * OutRun 2, Special Tours and Ollie King use the same, but ask the board itself rather than its network part, don't ask
 * with 0x0608 who is there, and have 1.5 KiB blocks, OutRun 2's (an older board's) at 0xD00000.
 * The machines go in step by the exchange: each one's is answered when all have asked. So it is waited for on a thread
 * of its own: the guest's CPU goes on, as with a real board, and takes the interrupt when the answer is there.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "xbased_link.h"

#include "native/core/irq.h"
#include "native/kernel/kernel.h"

#include <pthread.h>
#include <string.h>
#include <time.h>

#define MACHINES 4
#define LINKED 2                /* how many run here (src/core/chihiro_linked.c) */
#define BLOCK 4096u             /* a machine's block at most */
#define MEM_AT 0x1080000u       /* the blocks in the board's memory */
#define MEM_AT_3 0xD00000u      /* and in a Type-3 board's */
#define NET_AT 0x1040200u       /* where the game writes its own address as text */
#define WAIT_MS 10000           /* the others' blocks this long in coming: the link has failed (a race loading from a slow
                                 * drive takes one machine seconds longer than the other) */

typedef struct Link {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    struct {
        bool up;                /* its board has its address */
        uint32_t seq;           /* its exchanges since its ring was set up */
        uint8_t block[2][BLOCK];/* what it sent in the last two (seq & 1) */
    } m[MACHINES + 1];
} Link;

static Link *g_link;
static int g_id;
static uint8_t g_mem[MACHINES * BLOCK];
static int g_n, g_index, g_ids[MACHINES]; /* the ring (0x0606) */
static uint32_t g_size = 1024;  /* a block of this game's */
static uint32_t g_seq;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static uint8_t g_asked[32];
static void (*g_done)(const uint8_t *answer); /* set: an exchange is asked for */

size_t nc_link_size(void)
{
    return sizeof(Link);
}

void nc_link_make(void *block)
{
    Link *l = block;
    memset(l, 0, sizeof(*l));
    pthread_mutex_init(&l->mu, NULL);
    pthread_cond_init(&l->cv, NULL);
}

void nc_link_join(void *block, int id)
{
    g_link = block;
    g_id = id >= 1 && id <= MACHINES ? id : 0;
}

int nc_link_id(void)
{
    return g_link ? g_id : 0;
}

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static void wr32(uint8_t *p, uint32_t v)
{
    memcpy(p, &v, 4);
}

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* The machine at an address, from its last number: that itself, or its last digit (Ollie King's 192.168.16.<group><id>) */
static int machine_at(uint8_t last)
{
    return last > 10 ? last % 10 : last;
}

bool nc_link_command(uint16_t cmd, const uint8_t *in, uint8_t *o)
{
    if (!nc_link_id()) {
        return false;
    }
    switch (cmd) {
    case 0x0415:
        pthread_mutex_lock(&g_link->mu);
        g_link->m[g_id].up = true;
        pthread_mutex_unlock(&g_link->mu);
        nc_log("xbased-arcade", "link: machine %d has its address", g_id);
        wr32(o + 4, 0);
        return true;
    case 0x0608: {
        const int id = machine_at(in[7]);
        bool up = false;
        if (id >= 1 && id <= MACHINES) {
            pthread_mutex_lock(&g_link->mu);
            up = g_link->m[id].up;
            pthread_mutex_unlock(&g_link->mu);
        }
        wr32(o + 4, up ? 0 : 0xFFFFFFFFu);
        return true;
    }
    case 0x0606: {
        const int n = in[8], index = in[9];
        const uint32_t size = (uint32_t)(in[4] | in[5] << 8);
        bool ok = size && size <= BLOCK && n >= 1 && n <= MACHINES && index < n && 16 + 4 * n <= 32;
        for (int i = 0; ok && i < n; i++) {
            g_ids[i] = machine_at(in[16 + 4 * i + 3]);
            ok = g_ids[i] >= 1 && g_ids[i] <= MACHINES;
        }
        ok = ok && g_ids[index] == g_id;
        g_n = ok ? n : 0;
        g_index = index;
        g_size = ok ? size : 1024;
        g_seq = 0;
        pthread_mutex_lock(&g_link->mu);
        g_link->m[g_id].seq = 0;
        pthread_mutex_unlock(&g_link->mu);
        static unsigned logged;                 /* (a game refused asks again and again) */
        if (ok || logged++ < 10) {
            nc_log("xbased-arcade", "link: a ring of %d machines, this one is number %d, blocks of %u%s", n, index, size,
                   ok ? "" : ": refused");
        }
        wr32(o + 4, ok ? 0 : 0xFFFFFFFFu);
        return true;
    }
    default: return false;
    }
}

/* This machine's block to the others and theirs here, once they are all in; false when one didn't come in time */
static bool exchange(void)
{
    if (!g_n) {
        return false;
    }
    Link *l = g_link;
    pthread_mutex_lock(&l->mu);
    uint32_t q = ++g_seq;
    /* A machine that gave up waiting for this one has gone on without it. Two or more ahead, its block for this exchange
     * is gone and each would wait for the other from then on (Ollie King, a race that took one of them over 6 s to load:
     * 3 s for each picture after it). So this one goes on from where the others are. */
    for (int i = 0; i < g_n; i++) {
        const uint32_t theirs = l->m[g_ids[i]].seq;
        if (i != g_index && theirs > q + 1) {
            nc_log("xbased-arcade", "link: %u exchanges behind machine %d: caught up", theirs - q, g_ids[i]);
            g_seq = q = theirs;
        }
    }
    memcpy(l->m[g_id].block[q & 1], g_mem + (uint32_t)g_index * g_size, g_size);
    l->m[g_id].seq = q;
    pthread_cond_broadcast(&l->cv);
    bool ok = true;
    uint64_t waited = 0, t = now_ns();
    for (int i = 0; ok && i < g_n; i++) {
        if (i == g_index) {
            continue;
        }
        const uint32_t *seq = &l->m[g_ids[i]].seq;
        /* (one ahead at most: it can't go further without this one's next) */
        while (*seq != q && *seq != q + 1) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 20000000;
            if (ts.tv_nsec >= 1000000000) {
                ts.tv_nsec -= 1000000000, ts.tv_sec++;
            }
            pthread_cond_timedwait(&l->cv, &l->mu, &ts);
            const uint64_t now = now_ns();
            waited += nc_paused() ? 0 : now - t;  /* (the game menu open: no time passes) */
            t = now;
            if (waited > WAIT_MS * 1000000ull) {
                ok = false;
                break;
            }
        }
        if (ok) {
            memcpy(g_mem + (uint32_t)i * g_size, l->m[g_ids[i]].block[q & 1], g_size);
        }
    }
    pthread_mutex_unlock(&l->mu);
    return ok;
}

static void *link_thread(void *arg)
{
    (void)arg;
    uint64_t n = 0, failed = 0, total = 0, longest = 0;
    for (;;) {
        pthread_mutex_lock(&g_mu);
        while (!g_done) {
            pthread_cond_wait(&g_cv, &g_mu);
        }
        void (*const done)(const uint8_t *) = g_done;
        uint8_t o[32] = {g_asked[0], g_asked[1], 0x07, 0x86};
        g_done = NULL;
        pthread_mutex_unlock(&g_mu);
        const uint64_t t = now_ns();
        const bool ok = exchange();
        const uint64_t took = now_ns() - t;
        wr32(o + 4, ok ? 0 : 0xFFFFFFFFu);
        while (nc_paused()) {
            const struct timespec ts = {0, 5000000};
            nanosleep(&ts, NULL);
        }
        done(o);
        total += took;
        longest = took > longest ? took : longest;
        failed += !ok;
        if (!ok && failed <= 20) {
            nc_log("xbased-arcade", "link: exchange %llu failed: another machine's block didn't come in %.0f ms",
                   (unsigned long long)n + 1, (double)took / 1e6);
        }
        if (++n % 3600 == 0) {
            nc_log("xbased-arcade", "link: %llu exchanges, %llu failed; the last 3600 waited %.2f ms for the others, "
                   "%.1f at most", (unsigned long long)n, (unsigned long long)failed, (double)total / 3600 / 1e6,
                   (double)longest / 1e6);
            total = longest = 0;
        }
    }
    return NULL;
}

bool nc_link_exchange(const uint8_t *in, void (*done)(const uint8_t *answer))
{
    if (!nc_link_id() || (in[2] | in[3] << 8) != 0x0607) {
        return false;
    }
    static bool started;
    if (!started) {
        pthread_t t;
        const int err = pthread_create(&t, NULL, link_thread, NULL);
        if (err != 0) {
            static bool said;
            if (!said) {
                nc_log("xbased-arcade", "link: no thread for the exchange (%s)", strerror(err));
            }
            said = true;
            return false;
        }
        pthread_setname_np(t, "chihiro link");
        pthread_detach(t);
        started = true;
    }
    pthread_mutex_lock(&g_mu);
    memcpy(g_asked, in, sizeof(g_asked));
    g_done = done;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    return true;
}

/* Where in g_mem the board's memory at off is, NULL when it isn't the link's */
static uint8_t *blocks_at(uint32_t off, uint32_t len)
{
    const uint32_t at = off >= MEM_AT ? off - MEM_AT : off >= MEM_AT_3 ? off - MEM_AT_3 : UINT32_MAX;
    return nc_link_id() && at <= sizeof(g_mem) && len <= sizeof(g_mem) - at ? g_mem + at : NULL;
}

bool nc_link_mem_read(uint32_t off, uint8_t *buf, uint32_t len)
{
    const uint8_t *p = blocks_at(off, len);
    if (p) {
        memcpy(buf, p, len);
    }
    return p != NULL;
}

bool nc_link_mem_write(uint32_t off, const uint8_t *buf, uint32_t len)
{
    if (nc_link_id() && off == NET_AT) {
        nc_log("xbased-arcade", "link: the game's address %.*s", (int)(len < 15 ? len : 15), (const char *)buf);
        return true;
    }
    uint8_t *p = blocks_at(off, len);
    if (p) {
        memcpy(p, buf, len);
    }
    return p != NULL;
}

/* Ollie King's count, group and number (from 0) as it reads them from its settings, on the stack: movzx ecx, [esp+15h] ;
 * movzx edx, [esp+14h] ; movzx eax, [esp+16h]. The first and last become mov ecx / eax, <value>. */
static unsigned link_code_ollie(uint8_t *code, uint32_t len)
{
    static const uint8_t READ[] = {0x0F, 0xB6, 0x4C, 0x24, 0x15, 0x0F, 0xB6, 0x54, 0x24, 0x14, 0x0F, 0xB6, 0x44, 0x24, 0x16};
    uint8_t *p = memmem(code, len, READ, sizeof(READ));
    if (!p) {
        return 0;
    }
    p[0] = 0xB9, p[10] = 0xB8;
    wr32(p + 1, LINKED);
    wr32(p + 11, (uint32_t)g_id - 1);
    nc_log("xbased-arcade", "link: the game's settings: machine %d of %d", g_id, LINKED);
    return 2;
}

/* The three settings as OutRun 2 reads them for its link, one after the other:
 *     call group ; dec al ; mov [..], al ; call number ; dec al ; mov [..], al ; call count ; cmp al, 1
 * each function being mov eax, [setting] ; ret. The number's and the count's become mov eax, <value> ; ret, so the
 * settings themselves stay as they are. */
unsigned nc_link_code(uint8_t *code, uint32_t len)
{
    enum { NUMBER = 12, COUNT = 24, ALL = 31 };
    unsigned done = 0;
    if (!nc_link_id()) {
        return 0;
    }
    for (uint32_t i = 0; i + ALL <= len; i++) {
        const uint8_t *p = code + i;
        if (p[0] != 0xE8 || p[5] != 0xFE || p[6] != 0xC8 || p[7] != 0xA2 || p[NUMBER] != 0xE8 || p[NUMBER + 5] != 0xFE ||
            p[NUMBER + 6] != 0xC8 || p[NUMBER + 7] != 0xA2 || p[COUNT] != 0xE8 || p[COUNT + 5] != 0x3C ||
            p[COUNT + 6] != 0x01) {
            continue;
        }
        const uint32_t number = i + NUMBER + 5 + rd32(p + NUMBER + 1), count = i + COUNT + 5 + rd32(p + COUNT + 1);
        if (number > len - 6 || count > len - 6 || code[number] != 0xA1 || code[number + 5] != 0xC3 ||
            code[count] != 0xA1 || code[count + 5] != 0xC3) {
            continue;
        }
        code[number] = code[count] = 0xB8;
        wr32(code + number + 1, (uint32_t)g_id);
        wr32(code + count + 1, LINKED);
        done += 2;
        nc_log("xbased-arcade", "link: the game's settings: machine %d of %d", g_id, LINKED);
    }
    return done + link_code_ollie(code, len);
}
