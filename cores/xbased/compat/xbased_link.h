/*
 * ChihiroStation: cabinets linked in one program. Two copies of this core run side by side (tools/build-xbased.sh),
 * each a machine of its own; what their media boards send each other goes through one block of memory (xbased_link.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef XBASED_LINK_H
#define XBASED_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The block both copies share: its size, and made ready (once, before either joins) */
size_t nc_link_size(void);
void nc_link_make(void *block);
/* Before the game boots: this copy is machine id (1 to 4) of those on block */
void nc_link_join(void *block, int id);
/* This machine's number, 0 when it isn't linked */
int nc_link_id(void);

/* A section of the game's program as it is loaded (at va): OutRun 2's and Special Tours' count and number of machines,
 * from their test menu's settings, are this link's. How many places changed */
unsigned nc_link_code(uint8_t *code, uint32_t len);

/* A command to the media board (chihiro.c, command): true when it was the link's, its answer in o */
bool nc_link_command(uint16_t cmd, const uint8_t *in, uint8_t *o);
/* The exchange (0x0607), whose answer waits for the other machines': true when it was taken, done called with the
 * 32-byte answer from a thread of the link's once it is there */
bool nc_link_exchange(const uint8_t *in, void (*done)(const uint8_t *answer));
/* The board's memory the game reads and writes through \??\mbcom: true when it is the link's */
bool nc_link_mem_read(uint32_t off, uint8_t *buf, uint32_t len);
bool nc_link_mem_write(uint32_t off, const uint8_t *buf, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif
