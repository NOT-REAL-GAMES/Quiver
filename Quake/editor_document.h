/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Multiline script text, independent of the UI and filesystem. */
#ifndef QUIVER_EDITOR_DOCUMENT_H
#define QUIVER_EDITOR_DOCUMENT_H

#include <stdbool.h>
#include <stddef.h>

enum
{
	EDOC_LEFT, EDOC_RIGHT, EDOC_UP, EDOC_DOWN, EDOC_HOME, EDOC_END
};

typedef struct
{
	/* NUL-terminated UTF-8. Only cursor and anchor may be set directly.
	 * Both are byte offsets between characters. CRLF is one character. */
	char *text;
	size_t length, cursor, anchor;

	/* Private. */
	size_t capacity, *lines, line_count, line_capacity;
	size_t goal_column, vertical_cursor;
	bool vertical, crlf;
	struct editor_doc_edit_s *undo, *redo;
	size_t revision, saved;
} editor_text_document_t;

bool EditorDoc_Init (editor_text_document_t *doc, const char *utf8);
void EditorDoc_Free (editor_text_document_t *doc);
/* Replace [start, end) as one undoable edit, collapsing the selection
 * after the inserted text. New lines follow the file's LF or CRLF style. */
bool EditorDoc_Replace (editor_text_document_t *doc, size_t start, size_t end, const char *utf8);
bool EditorDoc_Undo (editor_text_document_t *doc);
bool EditorDoc_Redo (editor_text_document_t *doc);
bool EditorDoc_Dirty (const editor_text_document_t *doc);
void EditorDoc_Saved (editor_text_document_t *doc);
void EditorDoc_Move (editor_text_document_t *doc, int motion, bool shift, bool ctrl);

/* Zero-based lines and columns. Each code point occupies one column,
 * tabs run to the next multiple of four. An empty file has one line. */
size_t EditorDoc_Lines (const editor_text_document_t *doc);
size_t EditorDoc_Offset (const editor_text_document_t *doc, size_t line, size_t col);
void EditorDoc_Position (const editor_text_document_t *doc, size_t offset, size_t *line, size_t *col);

#endif
