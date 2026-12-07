/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SRB2_PS5_ZONE_H
#define SRB2_PS5_ZONE_H

#include <stddef.h>

void srb2_init_zone_heap(void);
void *srb2_zone_malloc(size_t size);
void *srb2_zone_calloc(size_t count, size_t size);
void *srb2_zone_realloc(void *address, size_t size);
void srb2_zone_free(void *address);

#endif
