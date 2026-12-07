/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SRB2_PS5_DIR_H
#define SRB2_PS5_DIR_H

typedef struct Srb2MenuDirectory Srb2MenuDirectory;

Srb2MenuDirectory *open_menu_directory(const char *path);
const char *read_menu_directory(Srb2MenuDirectory *directory);
int menu_directory_entry_kind(const Srb2MenuDirectory *directory, const char *path);
void rewind_menu_directory(Srb2MenuDirectory *directory);
void close_menu_directory(Srb2MenuDirectory *directory);

#endif
