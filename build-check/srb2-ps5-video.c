/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdint.h>

#include "srb2-ps5-video.h"
#include "videoout_layout.h"
#include "srb2-ps5-zone.h"

struct VideoBuffer
{
    void *data;
    void *metadata;
    void *reserved0;
    void *reserved1;
};

struct VideoAttribute
{
    uint8_t reserved[80];
};

size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateDirectMemory(int64_t start, int64_t end, size_t length, size_t alignment,
                                 int type, int64_t *physical_address);
int sceKernelMapDirectMemory(void **address, size_t length, int protection, int flags,
                            int64_t physical_address, size_t alignment);
int sceKernelReleaseDirectMemory(int64_t physical_address, size_t length);
int sceSystemServiceHideSplashScreen(void);
int sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *parameters);
int sceVideoOutClose(int32_t handle);
int sceVideoOutSetFlipRate(int32_t handle, int32_t rate);
void sceVideoOutSetBufferAttribute2(struct VideoAttribute *attr, uint64_t format, uint32_t tiling,
                                    uint32_t width, uint32_t height, uint64_t option,
                                    uint32_t dcc_control, uint64_t dcc_clear_color);
int sceVideoOutRegisterBuffers2(int32_t handle, int32_t set_index, int32_t start,
                               struct VideoBuffer *buffers, int32_t count,
                               struct VideoAttribute *attr, int32_t category, void *option);
int sceVideoOutSubmitFlip(int32_t handle, int32_t buffer, uint32_t mode, int64_t serial);
int sceVideoOutIsFlipPending(int32_t handle);
int sceVideoOutWaitVblank(int32_t handle);

_Noreturn void __wrap_I_Error(const char *format, ...);

static const size_t direct_size = PS5_VIDEOOUT_BUFFER_SIZE * 2;
static const size_t direct_alignment = 0x200000;
static int display = -1;
static int64_t physical = -1;
static void *video_memory;
static int64_t serial = 1;
static int buffer_index;
static uint32_t *scanout_map;
static unsigned mapped_width;
static unsigned mapped_height;
static unsigned mapped_pitch;
static const uint32_t black = UINT32_C(0xff000000);

enum
{
    tile_edge = 128,
    scanout_pixels = ((PS5_VIDEOOUT_WIDTH + tile_edge - 1) / tile_edge) *
                     ((PS5_VIDEOOUT_HEIGHT + tile_edge - 1) / tile_edge) *
                     tile_edge * tile_edge,
};

typedef uint32_t PixelGroup __attribute__((vector_size(16)));

_Static_assert(scanout_pixels % 4 == 0, "Scanout fills whole streaming store groups");
_Static_assert(scanout_pixels * sizeof(uint32_t) <= PS5_VIDEOOUT_BUFFER_SIZE,
               "The tile map must stay inside a VideoOut buffer");

void srb2_close_display(void)
{
    if (display >= 0)
        (void)sceVideoOutClose(display);
    if (physical >= 0)
        (void)sceKernelReleaseDirectMemory(physical, direct_size);
    display = -1;
    physical = -1;
    video_memory = NULL;
    srb2_zone_free(scanout_map);
    scanout_map = NULL;
    mapped_width = 0;
    mapped_height = 0;
    mapped_pitch = 0;
    buffer_index = 0;
    serial = 1;
}

static void check_video(int result, const char *operation)
{
    if (result < 0)
    {
        srb2_close_display();
        __wrap_I_Error("SRB2: %s failed (0x%08x)", operation, (unsigned)result);
    }
}

void srb2_open_display(void)
{
    if (display >= 0)
        return;

    (void)sceSystemServiceHideSplashScreen();
    display = sceVideoOutOpen(0xff, 0, 0, NULL);
    check_video(display, "VideoOut open");

    const size_t pool = sceKernelGetDirectMemorySize();
    if (pool < direct_size || pool > INT64_MAX)
        __wrap_I_Error("SRB2: insufficient direct memory for the display");
    check_video(sceKernelAllocateDirectMemory(0, (int64_t)pool, direct_size, direct_alignment,
                                             3, &physical),
                "VideoOut memory allocation");
    check_video(sceKernelMapDirectMemory(&video_memory, direct_size, 0x33, 0,
                                        physical, direct_alignment),
                "VideoOut memory mapping");

    struct VideoBuffer buffers[2] = {
        {.data = video_memory},
        {.data = (uint8_t *)video_memory + PS5_VIDEOOUT_BUFFER_SIZE},
    };
    struct VideoAttribute attribute = {0};
    sceVideoOutSetBufferAttribute2(&attribute, UINT64_C(0x8000000022000000), 0,
                                  PS5_VIDEOOUT_WIDTH, PS5_VIDEOOUT_HEIGHT, 0, 0, 0);
    check_video(sceVideoOutSetFlipRate(display, 0), "VideoOut flip rate");
    check_video(sceVideoOutRegisterBuffers2(display, 0, 0, buffers, 2, &attribute, 0, NULL),
                "VideoOut buffer registration");
}

static void map_scanout(unsigned width, unsigned height, unsigned pitch)
{
    if (mapped_width == width && mapped_height == height && mapped_pitch == pitch)
        return;

    if (!scanout_map)
    {
        scanout_map = srb2_zone_malloc(scanout_pixels * sizeof(*scanout_map));
        if (!scanout_map)
            __wrap_I_Error("SRB2: could not allocate the frame scaling map");
    }

    unsigned scaled_width = PS5_VIDEOOUT_WIDTH;
    unsigned scaled_height = height * scaled_width / width;
    if (scaled_height > PS5_VIDEOOUT_HEIGHT)
    {
        scaled_height = PS5_VIDEOOUT_HEIGHT;
        scaled_width = width * scaled_height / height;
    }
    if (scaled_width == 0)
        scaled_width = 1;
    if (scaled_height == 0)
        scaled_height = 1;

    const unsigned left = (PS5_VIDEOOUT_WIDTH - scaled_width) / 2;
    const unsigned top = (PS5_VIDEOOUT_HEIGHT - scaled_height) / 2;
    for (size_t pixel = 0; pixel < scanout_pixels; ++pixel)
        scanout_map[pixel] = UINT32_MAX;

    unsigned source_columns[PS5_VIDEOOUT_WIDTH];
    for (unsigned x = 0; x < scaled_width; ++x)
        source_columns[x] = x * width / scaled_width;

    for (unsigned y = 0; y < scaled_height; ++y)
    {
        const unsigned row = (y * height / scaled_height) * pitch;
        for (unsigned x = 0; x < scaled_width; ++x)
        {
            const size_t offset = ps5_videoout_offset(left + x, top + y) / sizeof(uint32_t);
            scanout_map[offset] = row + source_columns[x];
        }
    }

    mapped_width = width;
    mapped_height = height;
    mapped_pitch = pitch;
}

static inline uint32_t palette_pixel(const uint8_t *pixels, const uint32_t *palette, uint32_t offset)
{
    return offset == UINT32_MAX ? black : palette[pixels[offset]];
}

static void copy_frame(uint32_t *output, const uint8_t *pixels, const uint32_t *palette)
{
    for (size_t pixel = 0; pixel < scanout_pixels; pixel += 4)
    {
        const PixelGroup group = {
            palette_pixel(pixels, palette, scanout_map[pixel]),
            palette_pixel(pixels, palette, scanout_map[pixel + 1]),
            palette_pixel(pixels, palette, scanout_map[pixel + 2]),
            palette_pixel(pixels, palette, scanout_map[pixel + 3]),
        };
        __builtin_nontemporal_store(group, (PixelGroup *)(output + pixel));
    }
    // Complete the streaming writes to the write-combining buffer before VideoOut reads it.
    __asm__ volatile("sfence" ::: "memory");
}

SDL_bool srb2_present_indexed(const Uint8 *pixels, const SDL_Color *colors,
                              unsigned width, unsigned height, unsigned pitch)
{
    if (display < 0)
        return SDL_FALSE;

    map_scanout(width, height, pitch);
    uint32_t palette[256];
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = black | ((uint32_t)colors[i].b << 16) | ((uint32_t)colors[i].g << 8) | colors[i].r;

    // The next buffer is safe to overwrite once the previous flip takes effect.
    // Let that flip run while the engine renders the next frame.
    int pending = sceVideoOutIsFlipPending(display);
    while (pending > 0)
    {
        check_video(sceVideoOutWaitVblank(display), "VideoOut vblank wait");
        pending = sceVideoOutIsFlipPending(display);
    }
    check_video(pending, "VideoOut flip status");

    uint32_t *output = (uint32_t *)((uint8_t *)video_memory + buffer_index * PS5_VIDEOOUT_BUFFER_SIZE);
    copy_frame(output, pixels, palette);
    check_video(sceVideoOutSubmitFlip(display, buffer_index, 1, serial++), "VideoOut flip");
    buffer_index ^= 1;
    return SDL_TRUE;
}
