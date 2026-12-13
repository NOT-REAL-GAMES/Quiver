/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef QUIVER_EDITOR_COMPLETION_H
#define QUIVER_EDITOR_COMPLETION_H

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
	const char *path, *text;
} editor_completion_source_t;

typedef struct
{
	char name[128], type[64], detail[256];
} editor_completion_t;

typedef struct
{
	char		name[128];
	const char *kind;
	size_t		offset;
} editor_outline_symbol_t;

/* Pass the current buffers in progs.src order, appending the .qs if present.
 * Only declarations visible at the active cursor participate. The caller
 * replaces [start,end) with the chosen name. All offsets are bytes. An empty
 * prefix lists the choices for the current context, e.g. at Ctrl+Space. */
size_t EditorCompletion_Query (
	const editor_completion_source_t *sources, size_t count, size_t active, size_t cursor, editor_completion_t *results, size_t capacity, size_t *start,
	size_t *end);

/* File-level declarations in source order. Offset is the byte position of
 * the name and kind points to a static display label. Returns the total
 * count and fills up to capacity entries, or just counts if results is NULL. */
size_t EditorCompletion_Outline (const char *text, bool quiverscript, editor_outline_symbol_t *results, size_t capacity);

#endif
