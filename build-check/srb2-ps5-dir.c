/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "srb2-ps5-dir.h"
#include "srb2-ps5-zone.h"

#include <dirent.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int sceKernelGetdents(int fd, char *buffer, int size);

struct PS5DirectoryRecord
{
    uint32_t inode;
    uint16_t length;
    uint8_t type;
    uint8_t name_length;
};

_Static_assert(sizeof(struct PS5DirectoryRecord) == 8, "PS5 directory record header");

struct Srb2MenuDirectory
{
    int fd;
    int current_type;
    uint32_t current_inode;
    size_t offset;
    size_t available;
    // The console returns directory data in blocks of up to 64 KiB.
    char buffer[64 * 1024];
    char path[];
};

Srb2MenuDirectory *open_menu_directory(const char *path)
{
    const int fd = open(path, O_RDONLY | O_DIRECTORY);
    if (fd < 0)
        return NULL;

    const size_t length = strlen(path) + 1;
    Srb2MenuDirectory *directory = srb2_zone_malloc(sizeof(*directory) + length);
    if (!directory)
    {
        (void)close(fd);
        return NULL;
    }
    directory->fd = fd;
    directory->offset = 0;
    directory->available = 0;
    memcpy(directory->path, path, length);
    return directory;
}

const char *read_menu_directory(Srb2MenuDirectory *directory)
{
    if (directory->fd < 0)
        return NULL;

    for (;;)
    {
        if (directory->offset == directory->available)
        {
            const int count = sceKernelGetdents(directory->fd, directory->buffer,
                                                (int)sizeof(directory->buffer));
            if (count <= 0 || (size_t)count > sizeof(directory->buffer))
                return NULL;
            directory->available = (size_t)count;
            directory->offset = 0;
        }

        const size_t remaining = directory->available - directory->offset;
        const char *entry = directory->buffer + directory->offset;
        struct PS5DirectoryRecord record;
        if (remaining < sizeof(record))
        {
            directory->offset = directory->available;
            continue;
        }
        memcpy(&record, entry, sizeof(record));
        if (record.length < sizeof(record) + 1 || record.length > remaining)
            return NULL;

        directory->offset += record.length;
        const char *name = entry + sizeof(record);
        const char *end = memchr(name, '\0', record.length - sizeof(record));
        if (end && end != name && end - name <= 255 && !memchr(name, '/', (size_t)(end - name)))
        {
            directory->current_type = record.type;
            directory->current_inode = record.inode;
            return name;
        }
    }
}

int menu_directory_entry_kind(const Srb2MenuDirectory *directory, const char *path)
{
    if (directory->current_inode)
    {
        if (directory->current_type == DT_REG)
            return 0;
        if (directory->current_type == DT_DIR)
            return 1;
    }

    struct stat info;
    if (stat(path, &info) < 0)
        return -1;
    return S_ISDIR(info.st_mode) ? 1 : S_ISREG(info.st_mode) ? 0 : -1;
}

void rewind_menu_directory(Srb2MenuDirectory *directory)
{
    if (directory->fd >= 0)
        (void)close(directory->fd);
    directory->fd = open(directory->path, O_RDONLY | O_DIRECTORY);
    directory->offset = 0;
    directory->available = 0;
}

void close_menu_directory(Srb2MenuDirectory *directory)
{
    if (directory->fd >= 0)
        (void)close(directory->fd);
    srb2_zone_free(directory);
}
