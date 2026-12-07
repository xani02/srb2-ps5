/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SRB2_PS5_VIDEO_H
#define SRB2_PS5_VIDEO_H

#include <SDL.h>

void srb2_open_display(void);
void srb2_close_display(void);
SDL_bool srb2_present_indexed(const Uint8 *pixels, const SDL_Color *colors,
                              unsigned width, unsigned height, unsigned pitch);

#endif
