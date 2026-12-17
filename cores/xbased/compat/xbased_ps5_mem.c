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
 * first, xbased's translator wants it so: cpu_x86.cpp, generic_string), clear of the GPU's window at 8 GiB. Tried
 * near 64 GiB and up, 8 GiB apart (hints, never over a mapping); then anywhere the kernel puts 4 GiB-aligned. NULL if none is free. */
void *xbased_ps5_reserve_guest(size_t len)
{
    const uintptr_t gpu_lo = 0x200000000ull, gpu_hi = 0x300000000ull;
    for (unsigned i = 0; i <= 64; i++) {
        void *at = i < 64 ? (void *)(uintptr_t)(0x1000000000ull + (uint64_t)i * 0x200000000ull) : NULL;
        int rc = sceKernelReserveVirtualRange(&at, len, 0 /* a hint: never over what is there */, 0x100000000ull);
        if (rc != 0 || !at) {
            continue;
        }
        const uintptr_t a = (uintptr_t)at;
        if ((a & 0xFFFFFFFFull) == 0 && (a >= gpu_hi || a + len <= gpu_lo)) {
            return at;
        }
        munmap(at, len);
    }
    nc_log("xbased-ps5", "vm: no 4 GiB-aligned room for the guest's %zu GiB", len >> 30);
    return NULL;
}
