/*
 * A USB keyboard read over USB itself, through FreeBSD's ugen devices as ps5_wheel_usb.c drives a G29's motor: for a
 * console that doesn't give the app libSceKeyboard (ps5_keyboard.c). A thread asks the keyboard for its state (HID's
 * GET_REPORT, a control request) every 8 ms. The console's own driver keeps the keyboard, and nothing is detached or
 * taken from it: its reports on the interrupt endpoint aren't read here.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_KEYBOARD) && defined(__PROSPERO__)
#include "ps5_keyboard_usb.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbhid.h>

#define POLL_US 8000
#define SCAN_US 2000000   /* between two looks for a keyboard */
#define ERRORS_MOST 25    /* failed reads in a row before it is looked for again */
#define REPORT_BYTES 8    /* the boot keyboard's report: the modifiers, a spare byte, six keys */

static pthread_t thread;
static bool running;
static volatile bool stop;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool found;                  /* the lock's: a keyboard answers */
static uint8_t down[256], hit[256]; /* the lock's: the keys down, and those pressed since the last read */

/* the first boot keyboard among a configuration's interfaces: its number, or -1 */
static int keyboard_interface(const uint8_t *cfg, int n)
{
    for (int i = 0; i + 2 <= n && cfg[i] >= 2; i += cfg[i])
        if (cfg[i + 1] == UDESC_INTERFACE && cfg[i] >= 9 && i + 9 <= n && cfg[i + 5] == UICLASS_HID &&
            cfg[i + 6] == UISUBCLASS_BOOT && cfg[i + 7] == UIPROTO_BOOT_KEYBOARD)
            return cfg[i + 2];
    return -1;
}

static int configuration(int fd, uint8_t *cfg, int size)
{
    struct usb_gen_descriptor g;
    memset(&g, 0, sizeof(g));
    g.ugd_data = cfg;
    g.ugd_maxlen = (uint16_t)size;
    g.ugd_config_index = USB_UNCONFIG_INDEX; /* the current configuration */
    if (ioctl(fd, USB_GET_FULL_DESC, &g) != 0)
        return 0;
    const int n = cfg[2] | cfg[3] << 8; /* wTotalLength */
    return n > size ? size : n;
}

/* the keyboard's state: its report's bytes, or -errno */
static int get_report(int fd, int interface, uint8_t *report)
{
    struct usb_ctl_request r;
    memset(&r, 0, sizeof(r));
    memset(report, 0, REPORT_BYTES);
    r.ucr_data = report;
    r.ucr_flags = USB_SHORT_XFER_OK;
    r.ucr_request.bmRequestType = UT_READ_CLASS_INTERFACE;
    r.ucr_request.bRequest = UR_GET_REPORT;
    USETW(r.ucr_request.wValue, UHID_INPUT_REPORT << 8);
    USETW(r.ucr_request.wIndex, interface);
    USETW(r.ucr_request.wLength, REPORT_BYTES);
    return ioctl(fd, USB_DO_REQUEST, &r) == 0 ? r.ucr_actlen : -errno;
}

/* a keyboard's node, opened, and its interface; -1 with none. What was seen is logged when it changes. */
static int find(int *interface)
{
    static uint8_t cfg[1024];
    static int last_seen = -1, last_err = -1;
    int seen = 0, err = 0;
    for (int bus = 0; bus <= 5 && !stop; bus++)
        for (int a = 1; a <= 20 && !stop; a++)
        {
            char path[24];
            snprintf(path, sizeof(path), "/dev/ugen%d.%d", bus, a);
            const int fd = open(path, O_RDWR | O_NONBLOCK);
            if (fd < 0)
            {
                if (errno != ENOENT)
                    err = errno;
                continue;
            }
            seen++;
            const int number = keyboard_interface(cfg, configuration(fd, cfg, sizeof(cfg)));
            if (number >= 0)
            {
                uint8_t report[REPORT_BYTES];
                const int got = get_report(fd, number, report);
                SwanStationPS5_log("keyboard: USB: %s, interface %d: its state %s (%d)", path, number,
                                   got >= 3 ? "read" : "not given", got);
                if (got >= 3)
                {
                    *interface = number;
                    last_seen = -1;
                    return fd;
                }
            }
            close(fd);
        }
    if (seen != last_seen || err != last_err)
        SwanStationPS5_log("keyboard: USB: no keyboard to read among %d USB devices opened (last error %d)", seen, err);
    last_seen = seen;
    last_err = err;
    return -1;
}

/* the lock held */
static void take_report(const uint8_t *report, int n)
{
    for (int i = 2; i < n; ++i)
        if (report[i] >= 1 && report[i] <= 3)
            return; /* too many keys held to tell them, or an error: as they were */
    uint8_t now[256] = {0};
    for (int i = 0; i < 8; ++i)
        now[0xE0 + i] = report[0] >> i & 1u;
    for (int i = 2; i < n; ++i)
        if (report[i])
            now[report[i]] = 1;
    for (int i = 0; i < 256; ++i)
        hit[i] |= now[i] && !down[i];
    memcpy(down, now, sizeof(down));
}

static void *keyboard_thread(void *unused)
{
    (void)unused;
    int fd = -1, interface = 0, errors = 0, wait = 0;
    while (!stop)
    {
        if (fd < 0)
        {
            if (wait <= 0)
            {
                fd = find(&interface);
                errors = 0;
                wait = SCAN_US;
            }
            wait -= POLL_US;
        }
        else
        {
            uint8_t report[REPORT_BYTES];
            const int got = get_report(fd, interface, report);
            errors = got >= 3 ? 0 : errors + 1;
            const bool gone = errors >= ERRORS_MOST;
            pthread_mutex_lock(&lock);
            if (gone)
                memset(down, 0, sizeof(down));
            else if (got >= 3)
                take_report(report, got);
            found = !gone;
            pthread_mutex_unlock(&lock);
            if (gone)
            {
                SwanStationPS5_log("keyboard: USB: the keyboard stopped answering (%d)", got);
                close(fd);
                fd = -1;
                wait = SCAN_US;
            }
        }
        usleep(POLL_US);
    }
    if (fd >= 0)
        close(fd);
    return NULL;
}

bool keyboard_usb_start(void)
{
    if (running)
        return true;
    stop = false;
    found = false;
    memset(down, 0, sizeof(down));
    memset(hit, 0, sizeof(hit));
    running = pthread_create(&thread, NULL, keyboard_thread, NULL) == 0;
    if (!running)
        SwanStationPS5_log("keyboard: USB: no thread");
    return running;
}

void keyboard_usb_stop(void)
{
    if (!running)
        return;
    stop = true;
    pthread_join(thread, NULL);
    running = false;
}

bool keyboard_usb_read(uint8_t held[256])
{
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 256; ++i)
        held[i] = down[i] | hit[i];
    memset(hit, 0, sizeof(hit));
    const bool there = found;
    pthread_mutex_unlock(&lock);
    return there;
}
#endif
