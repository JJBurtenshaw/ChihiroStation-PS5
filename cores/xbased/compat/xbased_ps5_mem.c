/*
 * xbased on the PS5: memory for generated code, and the GS base the translated code reaches the guest through.
 *
 * Inside an app, anonymous memory that is writable and executable faults when run (the in-app probe, test 8), so
 * code memory is direct memory, mapped read-write and then made executable with sceKernelMprotect, as
 * LindberghStation does for its guest. The translator's own page protections (its poll pages) go through
 * sceKernelMprotect too.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#if defined(__FreeBSD__) || defined(__PROSPERO__)
#include <machine/sysarch.h>
#endif

int sceKernelAllocateDirectMemory(int64_t search_start, int64_t search_end, size_t length, size_t alignment,
                                  int memory_type, int64_t *physical_address);
int sceKernelMapDirectMemory(void **address, size_t length, int protection, int flags, int64_t physical_address,
                             size_t alignment);
int sceKernelMprotect(void *address, size_t length, int protection);
size_t sceKernelGetDirectMemorySize(void);
void nc_log(const char *tag, const char *fmt, ...);

#define PS5_PAGE 0x4000u

/* size bytes of code memory, read, write and execute, zeroed: NULL if the console has none */
void *xbased_ps5_jit_alloc(size_t size)
{
    size = (size + 0x1FFFFF) & ~(size_t)0x1FFFFF;
    int64_t phys = 0;
    int rc = sceKernelAllocateDirectMemory(0, (int64_t)sceKernelGetDirectMemorySize(), size, 0x200000, 0 /* WB */,
                                           &phys);
    if (rc < 0) {
        nc_log("xbased-ps5", "code memory: %zu MiB of direct memory refused (%#x)", size >> 20, (unsigned)rc);
        return NULL;
    }
    void *at = NULL;
    rc = sceKernelMapDirectMemory(&at, size, 0x3 /* CPU read, write */, 0, phys, 0x200000);
    if (rc < 0 || !at) {
        nc_log("xbased-ps5", "code memory: mapping failed (%#x)", (unsigned)rc);
        return NULL;
    }
    rc = sceKernelMprotect(at, size, 0x7);
    if (rc < 0) {
        nc_log("xbased-ps5", "code memory: not made executable (%#x)", (unsigned)rc);
        munmap(at, size);
        return NULL;
    }
    memset(at, 0, size);
    return at;
}

/* mprotect for any of the app's memory (direct memory too): its address and size to whole pages */
int xbased_ps5_mprotect(void *addr, size_t size, int prot)
{
    uintptr_t a = (uintptr_t)addr & ~(uintptr_t)(PS5_PAGE - 1);
    size_t n = (((uintptr_t)addr + size + PS5_PAGE - 1) & ~(uintptr_t)(PS5_PAGE - 1)) - a;
    return sceKernelMprotect((void *)a, n, prot) < 0 ? -1 : 0;
}

/* This thread's %gs base: the guest's VA 0 for the translated code (x64asm.h, g_guest_gs) */
int xbased_ps5_set_gs(void *base)
{
#if defined(AMD64_SET_GSBASE)
    void *want = base;
    return sysarch(AMD64_SET_GSBASE, &want);
#else
    (void)base;
    errno = ENOSYS;
    return -1;
#endif
}

int sceKernelReserveVirtualRange(void **address, size_t length, int flags, size_t alignment);

/* The guest's address space: len bytes of reserved, inaccessible addresses, 4 GiB aligned (the guest's VA 0 is the
 * first, xbased's translator wants it so: cpu_x86.cpp, generic_string), clear of the GPU's window at 8 GiB.
 * The kernel refused a 4 GiB alignment (beta9: every try failed), so the alignment asked for is 64 KiB, as the probe's
 * test that passed: first at 4 GiB-aligned hints near 64 GiB and up, kept where the kernel honoured the hint; then
 * len + 4 GiB anywhere, with the 4 GiB-aligned len inside it used (the rest stays reserved). NULL if none is free. */
static int usable(uintptr_t a, size_t len)
{
    const uintptr_t gpu_lo = 0x200000000ull, gpu_hi = 0x300000000ull;
    return (a & 0xFFFFFFFFull) == 0 && (a >= gpu_hi || a + len <= gpu_lo);
}

void *xbased_ps5_reserve_guest(size_t len)
{
    int last_rc = 0;
    for (unsigned i = 0; i < 64; i++) {
        void *at = (void *)(uintptr_t)(0x1000000000ull + (uint64_t)i * 0x200000000ull);
        int rc = sceKernelReserveVirtualRange(&at, len, 0 /* a hint: never over what is there */, 0x10000);
        if (rc != 0 || !at) {
            last_rc = rc;
            continue;
        }
        if (usable((uintptr_t)at, len)) {
            nc_log("xbased-ps5", "vm: the guest's %zu GiB at %p", len >> 30, at);
            return at;
        }
        if (i == 0) {
            nc_log("xbased-ps5", "vm: asked for %p, got %p", (void *)(uintptr_t)0x1000000000ull, at);
        }
        munmap(at, len);
    }
    const size_t pad = 0x100000000ull;
    for (unsigned i = 0; i < 4; i++) {
        void *at = NULL;
        int rc = sceKernelReserveVirtualRange(&at, len + pad, 0, 0x10000);
        if (rc != 0 || !at) {
            last_rc = rc;
            break;
        }
        uintptr_t a = ((uintptr_t)at + pad - 1) & ~(uintptr_t)(pad - 1);
        if (usable(a, len)) {
            nc_log("xbased-ps5", "vm: the guest's %zu GiB at %p (inside %p)", len >> 30, (void *)a, at);
            return (void *)a;
        }
        /* (in the GPU's window: kept reserved, so the next try lands elsewhere) */
        nc_log("xbased-ps5", "vm: %p is in the GPU's window, again", at);
    }
    nc_log("xbased-ps5", "vm: no 4 GiB-aligned room for the guest's %zu GiB (last %#x)", len >> 30, (unsigned)last_rc);
    return NULL;
}
