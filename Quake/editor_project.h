/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ordered QuakeC projects shared by the editor and the command-line compiler. */
#ifndef QUIVER_EDITOR_PROJECT_H
#define QUIVER_EDITOR_PROJECT_H

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
	size_t count;
	char **files;     /* Paths relative to directory, in progs.src order, with / separators. */
	char  *directory;
} editor_project_t;

/* Start with a zeroed project. A failed load leaves the previous one intact. */
bool EditorProject_Load (editor_project_t *project, const char *directory, char *error, size_t error_size);
bool EditorProject_CheckSource (const char *name, const char *text, char *error, size_t error_size);
void EditorProject_Free (editor_project_t *project);

/* Both operations require a new destination directory. Create also copies the
 * bundled source license. A non-null overrides array has one entry per file.
 * A null entry takes the file from disk, an empty string writes an empty file. */
bool EditorProject_Create (const char *bundled, const char *destination, char *error, size_t error_size);
bool EditorProject_Snapshot (const editor_project_t *project, const char *destination, const char *const *overrides, char *error, size_t error_size);

/* Only for a private snapshot created by the caller. */
void EditorProject_DiscardSnapshot (const editor_project_t *project, const char *destination);

#endif
