/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "srb2-ps5-zone.h"

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateDirectMemory(int64_t start, int64_t end, size_t length, size_t alignment,
                                 int type, int64_t *physical_address);
int sceKernelMapDirectMemory(void **address, size_t length, int protection, int flags,
                            int64_t physical_address, size_t alignment);
int sceKernelReleaseDirectMemory(int64_t physical_address, size_t length);
int sceKernelMunmap(void *address, size_t length);
void *sceLibcMspaceCreate(const char *name, void *base, size_t size, unsigned flags);
void *sceLibcMspaceMalloc(void *space, size_t size);
void *sceLibcMspaceRealloc(void *space, void *address, size_t size);
void sceLibcMspaceFree(void *space, void *address);
_Noreturn void __wrap_I_Error(const char *format, ...);

static void *zone_heap;
static atomic_flag zone_lock = ATOMIC_FLAG_INIT;

void srb2_init_zone_heap(void)
{
    if (zone_heap)
        return;

    const size_t capacity = 256 * 1024 * 1024;
    const size_t alignment = 2 * 1024 * 1024;
    const int cached_direct_memory = 12;
    const int cpu_read_write = 3;
    const size_t pool_size = sceKernelGetDirectMemorySize();
    if (pool_size < capacity || pool_size > INT64_MAX)
        __wrap_I_Error("SRB2: insufficient direct memory for the 256 MiB game heap");

    int64_t physical = 0;
    int status = sceKernelAllocateDirectMemory(0, (int64_t)pool_size, capacity, alignment,
                                               cached_direct_memory, &physical);
    if (status != 0)
        __wrap_I_Error("SRB2: game heap allocation failed (0x%08x)", (unsigned)status);

    void *base = NULL;
    status = sceKernelMapDirectMemory(&base, capacity, cpu_read_write, 0, physical, alignment);
    if (status != 0)
    {
        (void)sceKernelReleaseDirectMemory(physical, capacity);
        __wrap_I_Error("SRB2: game heap mapping failed (0x%08x)", (unsigned)status);
    }

    zone_heap = sceLibcMspaceCreate("SRB2 game heap", base, capacity, 0);
    if (!zone_heap)
    {
        (void)sceKernelMunmap(base, capacity);
        (void)sceKernelReleaseDirectMemory(physical, capacity);
        __wrap_I_Error("SRB2: could not initialize the game heap allocator");
    }
    // The zone and its cached assets live until the title process closes.
}

static void lock_zone(void)
{
    srb2_init_zone_heap();
    while (atomic_flag_test_and_set_explicit(&zone_lock, memory_order_acquire))
        __asm__ volatile("pause");
}

void *srb2_zone_malloc(size_t size)
{
    lock_zone();
    void *address = sceLibcMspaceMalloc(zone_heap, size);
    atomic_flag_clear_explicit(&zone_lock, memory_order_release);
    return address;
}

void *srb2_zone_calloc(size_t count, size_t size)
{
    if (size && count > SIZE_MAX / size)
        return NULL;

    const size_t bytes = count * size;
    void *address = srb2_zone_malloc(bytes);
    if (address)
        memset(address, 0, bytes);
    return address;
}

void *srb2_zone_realloc(void *address, size_t size)
{
    lock_zone();
    void *updated = sceLibcMspaceRealloc(zone_heap, address, size);
    atomic_flag_clear_explicit(&zone_lock, memory_order_release);
    return updated;
}

void srb2_zone_free(void *address)
{
    if (!address)
        return;

    lock_zone();
    sceLibcMspaceFree(zone_heap, address);
    atomic_flag_clear_explicit(&zone_lock, memory_order_release);
}
