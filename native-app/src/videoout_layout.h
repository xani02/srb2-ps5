/* Shared layout for the native 1080p tiled VideoOut buffers. */
#ifndef PS5_VIDEOOUT_LAYOUT_H
#define PS5_VIDEOOUT_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

enum
{
    PS5_VIDEOOUT_WIDTH = 1920,
    PS5_VIDEOOUT_HEIGHT = 1080,
    PS5_VIDEOOUT_BUFFER_SIZE = 0x1000000,
};

static inline size_t ps5_videoout_offset(uint32_t x, uint32_t y)
{
    const uint32_t offset = ((y << 4) & 0x70U) ^ ((y << 5) & 0xf00U) ^ ((y << 9) & 0x1000U) ^
                            ((y << 8) & 0x4000U) ^ ((x << 2) & 0xcU) ^ ((x << 5) & 0x380U) ^
                            ((x << 4) & 0x400U) ^ ((x << 6) & 0x800U) ^ ((x << 9) & 0xa000U);
    const uint32_t blocks_per_row = (PS5_VIDEOOUT_WIDTH + 127U) >> 7;
    const uint32_t block_index = (y >> 7) * blocks_per_row + (x >> 7);
    return ((size_t)block_index << 16) + offset;
}

#endif
