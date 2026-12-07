/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "srb2-ps5-paths.h"
#include "srb2-ps5-quit.h"
#include "srb2-ps5-video.h"
#include "srb2-ps5-zone.h"

#define SRB2_DATA_DIR "/app0/assets"

void __real__init_env(void *process_parameters);
int __real_main(int argc, char **argv);
int __real_SDL_PollEvent(SDL_Event *event);
int __real_SDL_InitSubSystem(Uint32 flags);
void __real_I_StartupGraphics(void);
void __real_I_ShutdownGraphics(void);
void __real_D_SRB2Main(void);
void __real_I_SetTextInputMode(int32_t active);
void __real_W_VerifyFileMD5(uint16_t archive, const char *digest);
_Noreturn void __real_I_Error(const char *format, ...);
_Noreturn void __wrap_I_Error(const char *format, ...);
void I_start_threads(void);
void I_stop_threads(void);
void I_AddExitFunc(void (*callback)(void));
int sceKernelSendNotificationRequest(uint32_t device, void *request, size_t size, int blocking);
int sceSystemServiceLoadExec(const char *path, const char *argv[]);

struct NotificationRequest
{
    uint8_t reserved[45];
    char message[3075];
};

static int video_initialized;
static char quit_log_path[160];

static void startup_notice(const char *message)
{
    static struct NotificationRequest notification;
    size_t index = 0;
    while (index + 1 < sizeof(notification.message) && message[index])
    {
        notification.message[index] = message[index];
        ++index;
    }
    notification.message[index] = '\0';
    (void)sceKernelSendNotificationRequest(0, &notification, sizeof(notification), 0);
}

static void startup_log(const char *message, int flags)
{
    const size_t length = strlen(message);
    (void)write(STDERR_FILENO, message, length);
    const int file = open("/download0/srb2-startup.log", O_WRONLY | O_CREAT | flags, 0600);
    if (file >= 0)
    {
        (void)write(file, message, length);
        (void)close(file);
    }
}


void srb2_quit_checkpoint(const char *stage, int begin)
{
    char message[160];
    (void)snprintf(message, sizeof(message), "SRB2 quit: %s\n", stage);
    const int flags = begin ? O_TRUNC : O_APPEND;
    if (quit_log_path[0])
    {
        const int file = open(quit_log_path, O_WRONLY | O_CREAT | O_NOFOLLOW | flags, 0644);
        if (file >= 0)
        {
            (void)write(file, message, strlen(message));
            (void)close(file);
            return;
        }
    }
    startup_log(message, O_APPEND);
}

_Noreturn void srb2_quit_title(void)
{
    srb2_quit_checkpoint("requesting PS5 title close", 0);
    const int result = sceSystemServiceLoadExec("exit", NULL);
    if (result < 0)
    {
        char message[128];
        (void)snprintf(message, sizeof(message),
            "PS5 title close failed (0x%08x). Close SRB2 from Home.", (unsigned)result);
        srb2_quit_checkpoint(message, 0);
        startup_notice(message);
    }
    // System Service can stop the title asynchronously. Wait for the shell to finish closing it.
    for (;;)
        sleep(1);
}

void __wrap__init_env(void *process_parameters)
{
    startup_notice("SRB2 1/6: executable reached");
    __real__init_env(process_parameters);
    startup_log("SRB2: process runtime initialized\n", O_TRUNC);
}

int __wrap_I_StartupSystem(void)
{
    // The PS5 home-menu title has no PC terminal or fork-based crash handler.
    srb2_init_zone_heap();
    startup_notice("SRB2: 256 MiB game heap ready");
    if (SDL_SetMemoryFunctions(srb2_zone_malloc, srb2_zone_calloc,
                               srb2_zone_realloc, srb2_zone_free) < 0)
        __wrap_I_Error("SRB2: SDL memory setup failed: %s", SDL_GetError());

    startup_notice("SRB2 5a/6: initializing SDL");
    if (SDL_Init(0) < 0)
        __wrap_I_Error("SRB2: SDL initialization failed: %s", SDL_GetError());

    startup_notice("SRB2 5b/6: creating thread mutexes");
    I_start_threads();
    I_AddExitFunc(I_stop_threads);
    startup_notice("SRB2 5c/6: system startup complete");
    return 0;
}

void __wrap_I_StartupGraphics(void)
{
    startup_notice("SRB2: starting video");
    startup_log("SRB2: initializing video\n", O_APPEND);
    SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0", SDL_HINT_OVERRIDE);
    __real_I_StartupGraphics();
    video_initialized = 1;
    __real_I_SetTextInputMode(0);
    startup_log("SRB2: video initialized\n", O_APPEND);
    startup_notice("SRB2: video initialized");
}

void __wrap_I_ShutdownGraphics(void)
{
    video_initialized = 0;
    srb2_close_display();
    __real_I_ShutdownGraphics();
}

int __wrap_SDL_InitSubSystem(Uint32 flags)
{
    if (!(flags & SDL_INIT_VIDEO))
        return __real_SDL_InitSubSystem(flags);

    startup_notice("SRB2: opening SDL software rendering");
    const int result = __real_SDL_InitSubSystem(flags);
    if (result < 0)
        __wrap_I_Error("SRB2: SDL video startup failed: %s", SDL_GetError());
    startup_notice("SRB2: opening native VideoOut");
    srb2_open_display();
    return result;
}

void __wrap_W_VerifyFileMD5(uint16_t archive, const char *digest)
{
    __real_W_VerifyFileMD5(archive, digest);
    if (archive == 2)
        startup_notice("SRB2: core game archives verified");
}

void __wrap_I_SetTextInputMode(int32_t active)
{
    if (video_initialized)
        __real_I_SetTextInputMode(active);
}

void __wrap_D_SRB2Main(void)
{
    startup_notice("SRB2: loading game data and engine");
    startup_log("SRB2: loading game data and initializing the engine\n", O_APPEND);
    __real_D_SRB2Main();
    startup_log("SRB2: entering the game loop\n", O_APPEND);
    startup_notice("SRB2 6/6: entering game loop");
}

_Noreturn void __wrap_I_Error(const char *format, ...)
{
    char message[1024];
    va_list arguments;
    va_start(arguments, format);
    const int length = vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);

    if (length >= 0)
    {
        startup_notice(message);
        startup_log(message, O_APPEND);
        __real_I_Error("%s", message);
    }
    __real_I_Error("%s", "SRB2 reported an unprintable startup error");
}

int __wrap_SDL_PollEvent(SDL_Event *event)
{
    const int result = __real_SDL_PollEvent(event);
    if (result <= 0 || !event ||
        (event->type != SDL_JOYBUTTONDOWN && event->type != SDL_JOYBUTTONUP))
        return result;

    // PacBrew's PS5 raw button order differs from SRB2's default bindings.
    // The four face buttons, axes, and D-pad keep their original indices.
    static const Uint8 srb2_buttons[] = {
        6,  // Touch pad -> Back / screenshot
        10, // Reserved
        7,  // Options -> Start / system menu
        8,  // L3
        9,  // R3
        4,  // L1
        5,  // R1
    };
    const unsigned button = event->jbutton.button;
    if (button >= 4 && button - 4 < sizeof(srb2_buttons))
        event->jbutton.button = srb2_buttons[button - 4];
    return result;
}

const char *__wrap_I_LocateWad(void)
{
    // IdentifyVersion builds absolute paths for the base PK3s from this directory.
    return SRB2_DATA_DIR;
}

int32_t __wrap_FIL_ReadFileOK(const char *path)
{
    // access(R_OK) can reject a path that the title can open for reading.
    const int file = open(path, O_RDONLY);
    if (file < 0)
        return 0;
    (void)close(file);
    return 1;
}

static int prepare_user_directory(const char *root)
{
    char directory[128];
    char path[160];
    (void)snprintf(directory, sizeof(directory), "%s/" SRB2_PS5_USER_FOLDER, root);
    if (mkdir(directory, 0755) < 0 && errno != EEXIST)
        return errno;

    (void)snprintf(path, sizeof(path), "%s/.write-check-%ld", directory, (long)getpid());
    const int probe = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (probe < 0)
        return errno;

    int error = 0;
    FILE *stream = fdopen(probe, "w+b");
    if (!stream)
    {
        error = errno;
        (void)close(probe);
    }
    else
    {
        errno = 0;
        if (fwrite("S", 1, 1, stream) != 1 || fflush(stream) != 0)
            error = errno ? errno : EIO;
        if (fclose(stream) != 0 && !error)
            error = errno;
    }
    if (unlink(path) < 0 && !error)
        error = errno;
    if (error)
        return error;

    (void)snprintf(path, sizeof(path), "%s/addons", directory);
    if (mkdir(path, 0755) == 0)
        return 0;
    if (errno != EEXIST)
        return errno;
    struct stat info;
    if (stat(path, &info) < 0)
        return errno;
    return S_ISDIR(info.st_mode) ? 0 : ENOTDIR;
}

static int allow_addon_transfers(const char *path)
{
    const int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0)
        return errno;

    // The file manager can run as a different user. Sticky directories protect saves
    // and other files from being removed or renamed by users who don't own them.
    const mode_t shared_mode = 01777;
    struct stat info;
    int error = 0;
    if (fstat(fd, &info) < 0)
        error = errno;
    else if ((info.st_mode & 07777) != shared_mode && fchmod(fd, shared_mode) < 0)
        error = errno;
    (void)close(fd);
    return error;
}

int __wrap_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    static char program[] = "srb2";
    static char nofork[] = "-nofork";
    static char renderer[] = "-softblit";
    static char windowed[] = "-win";
    static char noendtxt[] = "-noendtxt";
    static char nolog[] = "-nolog";
    static char home[] = "-home";
    static char data_path[] = "/data";
    static char download_path[] = "/download0";

    startup_notice("SRB2 2/6: opening srb2.pk3");
    const int assets = open(SRB2_DATA_DIR "/srb2.pk3", O_RDONLY);
    if (assets < 0)
    {
        const int error = errno;
        char message[160];
        (void)snprintf(message, sizeof(message), "SRB2: could not open srb2.pk3 (errno %d)", error);
        startup_notice(message);
        startup_log(message, O_APPEND);
        return EXIT_FAILURE;
    }
    startup_notice("SRB2 3/6: srb2.pk3 opened");
    unsigned char header[4];
    const ssize_t read_length = read(assets, header, sizeof(header));
    (void)close(assets);
    if (read_length != sizeof(header) || memcmp(header, "PK\x03\x04", sizeof(header)) != 0)
    {
        startup_notice("SRB2: srb2.pk3 could not be read as a ZIP archive");
        startup_log("SRB2: srb2.pk3 could not be read as a ZIP archive\n", O_APPEND);
        return EXIT_FAILURE;
    }
    startup_notice("SRB2 4/6: PK3 header verified");
    startup_log("SRB2: verified access to " SRB2_DATA_DIR "/srb2.pk3\n", O_APPEND);

    char *home_path = data_path;
    const int data_error = prepare_user_directory(data_path);
    int download_error = 0;
    if (data_error)
    {
        home_path = download_path;
        download_error = prepare_user_directory(download_path);
    }
    char message[160];
    if (download_error)
        (void)snprintf(message, sizeof(message),
            "SRB2: saves unavailable (/data errno %d, /download0 errno %d)",
            data_error, download_error);
    else
    {
        (void)snprintf(message, sizeof(message),
            "SRB2: saves and add-ons in %s/" SRB2_PS5_USER_FOLDER, home_path);
        char directory[128];
        char addons[160];
        (void)snprintf(directory, sizeof(directory), "%s/" SRB2_PS5_USER_FOLDER, home_path);
        (void)snprintf(addons, sizeof(addons), "%s/addons", directory);
        (void)snprintf(quit_log_path, sizeof(quit_log_path), "%s/srb2-quit.log", directory);
        int permission_error = allow_addon_transfers(addons);
        if (!permission_error)
            permission_error = allow_addon_transfers(directory);
        if (permission_error)
        {
            char warning[160];
            (void)snprintf(warning, sizeof(warning),
                "SRB2: file manager permissions could not be set (errno %d)", permission_error);
            startup_notice(warning);
            startup_log(warning, O_APPEND);
            startup_log("\n", O_APPEND);
        }
    }
    startup_notice(message);
    startup_log(message, O_APPEND);
    startup_log("\n", O_APPEND);


    // The home-menu title owns these arguments and uses the PS5 startup log.
    char *game_argv[] = {
        program, nofork, renderer, windowed, noendtxt, nolog, home, home_path,
        NULL,
    };
    const int game_argc = (int)(sizeof(game_argv) / sizeof(game_argv[0])) - 1;
    startup_log("SRB2: calling game main\n", O_APPEND);
    return __real_main(game_argc, game_argv);
}
