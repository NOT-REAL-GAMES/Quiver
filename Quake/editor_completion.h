/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef QUIVER_EDITOR_COMPLETION_H
#define QUIVER_EDITOR_COMPLETION_H

#include <stddef.h>

typedef struct
{
	const char *path, *text;
} editor_completion_source_t;

typedef struct
{
	char name[128], type[64], detail[256];
} editor_completion_t;

/* Pass the current buffers in progs.src order, appending the .qs if present.
 * Only declarations visible at the active cursor participate. The caller
 * replaces [start,end) with the chosen name. All offsets are bytes. An empty
 * prefix lists the choices for the current context, e.g. at Ctrl+Space. */
size_t EditorCompletion_Query (
	const editor_completion_source_t *sources, size_t count, size_t active, size_t cursor, editor_completion_t *results, size_t capacity, size_t *start,
	size_t *end);

#endif
