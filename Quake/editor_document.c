/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "editor_document.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* An edit keeps just the two fragments it exchanges. The serial identifies
 * a saved revision even after undoing and editing down a different path. */
typedef struct editor_doc_edit_s
{
	struct editor_doc_edit_s *next;
	size_t serial, start, removed, inserted, cursor, anchor;
	char bytes[];
} edit_t;

static void FreeEdits (edit_t *edit)
{
	while (edit)
	{
		edit_t *next = edit->next;
		free (edit);
		edit = next;
	}
}

void EditorDoc_Free (editor_text_document_t *doc)
{
	if (!doc) return;
	FreeEdits (doc->undo);
	FreeEdits (doc->redo);
	free (doc->lines);
	free (doc->text);
	memset (doc, 0, sizeof (*doc));
}

static bool ValidUTF8 (const char *text)
{
	const unsigned char *p = (const unsigned char *)text;
	while (*p)
	{
		const unsigned char lead = *p++;
		if (lead < 0x80) continue;
		if (lead < 0xc2 || lead > 0xf4) return false;
		/* Reject overlong encodings, surrogates and values above U+10FFFF. */
		if ((lead == 0xe0 && *p < 0xa0) || (lead == 0xed && *p >= 0xa0) || (lead == 0xf0 && *p < 0x90) || (lead == 0xf4 && *p >= 0x90)) return false;
		for (int i = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3; i; --i)
			if ((*p++ & 0xc0) != 0x80) return false;
	}
	return true;
}

static bool Boundary (const char *s, size_t at)
{
	return ((unsigned char)s[at] & 0xc0) != 0x80 && !(at && s[at] == '\n' && s[at - 1] == '\r');
}

static size_t Previous (const char *s, size_t at)
{
	if (at) --at;
	while (!Boundary (s, at)) --at;
	return at;
}

static size_t Next (const char *s, size_t at)
{
	if (s[at]) ++at;
	while (!Boundary (s, at)) ++at;
	return at;
}

static void *Reserve (void *items, size_t *capacity, size_t count, size_t width)
{
	if (*capacity >= count) return items;
	if (count > SIZE_MAX / width) return NULL;
	if (*capacity <= SIZE_MAX / width / 2 && count < *capacity * 2) count = *capacity * 2;
	void *grown = realloc (items, count * width);
	if (grown) *capacity = count;
	return grown;
}

/* Index the line starts once per edit. Drawing and hit testing then only
 * need to scan the characters on the requested line. */
static size_t LineBreaks (const char *text, size_t length, size_t *starts)
{
	size_t n = 0;
	for (size_t i = 0; i < length; ++i)
	{
		if (text[i] != '\n' && text[i] != '\r') continue;
		if (text[i] == '\r' && i + 1 < length && text[i + 1] == '\n') ++i;
		if (starts) starts[n] = i + 1;
		++n;
	}
	return n;
}

static bool Splice (editor_text_document_t *doc, size_t start, size_t remove, const char *insert, size_t add)
{
	const size_t kept = doc->length - remove;
	if (add >= SIZE_MAX - kept) return false;
	const size_t length = kept + add;
	/* Allow a line for an empty file, or for undo separating a CR and LF. */
	const size_t breaks = LineBreaks (insert, add, NULL);
	if (breaks >= SIZE_MAX - doc->line_count) return false;
	size_t *lines = Reserve (doc->lines, &doc->line_capacity, doc->line_count + breaks + 1, sizeof (*lines));
	if (!lines) return false;
	doc->lines = lines;
	char *text = Reserve (doc->text, &doc->capacity, length + 1, 1);
	if (!text) return false;
	doc->text = text;
	memmove (text + start + add, text + start + remove, kept - start);
	memcpy (text + start, insert, add);
	text[length] = 0;
	doc->length = length;
	lines[0] = 0;
	doc->line_count = 1 + LineBreaks (text, length, lines + 1);
	size_t at = start + add;
	if (!Boundary (text, at)) ++at;
	doc->cursor = doc->anchor = at;
	doc->vertical = false;
	return true;
}

bool EditorDoc_Init (editor_text_document_t *doc, const char *utf8)
{
	if (!doc) return false;
	memset (doc, 0, sizeof (*doc));
	if (!utf8) utf8 = "";
	if (!ValidUTF8 (utf8) || !Splice (doc, 0, 0, utf8, strlen (utf8)))
	{
		EditorDoc_Free (doc);
		return false;
	}
	const char *first = strpbrk (utf8, "\r\n");
	doc->crlf = first && first[0] == '\r' && first[1] == '\n';
	doc->cursor = doc->anchor = 0;
	return true;
}

bool EditorDoc_Replace (editor_text_document_t *doc, size_t start, size_t end, const char *utf8)
{
	if (!doc || !doc->text || !utf8 || start > end || end > doc->length || !Boundary (doc->text, start) || !Boundary (doc->text, end) || !ValidUTF8 (utf8))
		return false;
	/* Copy before growing the buffer, since a paste can refer to doc->text. */
	const size_t remove = end - start, length = strlen (utf8);
	const size_t width = doc->crlf ? 2 : 1;
	if (remove > SIZE_MAX - sizeof (edit_t) || length > (SIZE_MAX - sizeof (edit_t) - remove) / width) return false;
	edit_t *edit = malloc (sizeof (*edit) + remove + width * length);
	if (!edit) return false;
	memcpy (edit->bytes, doc->text + start, remove);
	char *insert = edit->bytes + remove;
	size_t add = 0;
	for (const char *s = utf8; *s; ++s)
	{
		if (*s == '\r' || *s == '\n')
		{
			if (*s == '\r' && s[1] == '\n') ++s;
			if (doc->crlf) insert[add++] = '\r';
			insert[add++] = '\n';
		}
		else insert[add++] = *s;
	}
	if (remove == add && !memcmp (edit->bytes, insert, add))
	{
		free (edit);
		doc->cursor = doc->anchor = end;
		doc->vertical = false;
		return true;
	}
	edit->cursor = doc->cursor;
	edit->anchor = doc->anchor;
	if (!Splice (doc, start, remove, insert, add))
	{
		free (edit);
		return false;
	}
	edit->start = start;
	edit->removed = remove;
	edit->inserted = add;
	edit->serial = ++doc->revision;
	edit->next = doc->undo;
	doc->undo = edit;
	FreeEdits (doc->redo);
	doc->redo = NULL;
	return true;
}

bool EditorDoc_Undo (editor_text_document_t *doc)
{
	edit_t *edit = doc ? doc->undo : NULL;
	if (!edit || !Splice (doc, edit->start, edit->inserted, edit->bytes, edit->removed)) return false;
	doc->cursor = edit->cursor;
	doc->anchor = edit->anchor;
	doc->undo = edit->next;
	edit->next = doc->redo;
	doc->redo = edit;
	return true;
}

bool EditorDoc_Redo (editor_text_document_t *doc)
{
	edit_t *edit = doc ? doc->redo : NULL;
	if (!edit || !Splice (doc, edit->start, edit->removed, edit->bytes + edit->removed, edit->inserted)) return false;
	doc->redo = edit->next;
	edit->next = doc->undo;
	doc->undo = edit;
	return true;
}

bool EditorDoc_Dirty (const editor_text_document_t *doc)
{
	return doc && doc->saved != (doc->undo ? doc->undo->serial : 0);
}

void EditorDoc_Saved (editor_text_document_t *doc)
{
	if (doc) doc->saved = doc->undo ? doc->undo->serial : 0;
}

size_t EditorDoc_Lines (const editor_text_document_t *doc)
{
	return doc ? doc->line_count : 0;
}

static size_t LineAt (const editor_text_document_t *doc, size_t at)
{
	size_t lo = 0, hi = doc->line_count;
	while (lo + 1 < hi)
	{
		const size_t mid = lo + (hi - lo) / 2;
		if (doc->lines[mid] <= at) lo = mid;
		else hi = mid;
	}
	return lo;
}

static size_t LineEnd (const editor_text_document_t *doc, size_t line)
{
	return line + 1 < doc->line_count ? Previous (doc->text, doc->lines[line + 1]) : doc->length;
}

static size_t Advance (size_t col, char c)
{
	return col + (c == '\t' ? 4 - col % 4 : 1);
}

size_t EditorDoc_Offset (const editor_text_document_t *doc, size_t line, size_t col)
{
	if (!doc || !doc->text) return 0;
	if (line >= doc->line_count) return doc->length;
	const size_t end = LineEnd (doc, line);
	if (col == SIZE_MAX) return end;
	size_t at = doc->lines[line], x = 0;
	while (at < end && x < col)
	{
		const size_t next = Advance (x, doc->text[at]);
		if (col < next && col - x < next - col) break; /* nearest edge of a tab */
		x = next;
		at = Next (doc->text, at);
	}
	return at;
}

void EditorDoc_Position (const editor_text_document_t *doc, size_t offset, size_t *line, size_t *col)
{
	size_t row = 0, x = 0;
	if (doc && doc->text)
	{
		if (offset > doc->length) offset = doc->length;
		while (!Boundary (doc->text, offset)) --offset;
		row = LineAt (doc, offset);
		if (col)
			for (size_t i = doc->lines[row]; i < offset; i = Next (doc->text, i))
				x = Advance (x, doc->text[i]);
	}
	if (line) *line = row;
	if (col) *col = x;
}

static int WordClass (unsigned char c)
{
	if (c >= 0x80) return 1;
	if (isspace (c)) return 0;
	return isalnum (c) || c == '_' ? 1 : 2;
}

static size_t WordMove (const char *s, size_t at, bool left)
{
	if (left)
	{
		int kind = 0;
		while (at)
		{
			const size_t prev = Previous (s, at);
			const int before = WordClass (s[prev]);
			if (kind && kind != before) break;
			kind = before;
			at = prev;
		}
	}
	else
	{
		const int kind = WordClass (s[at]);
		while (s[at] && WordClass (s[at]) == kind) at = Next (s, at);
		while (s[at] && !WordClass (s[at])) at = Next (s, at);
	}
	return at;
}

void EditorDoc_Move (editor_text_document_t *doc, int motion, bool shift, bool ctrl)
{
	if (!doc || !doc->text) return;
	size_t at = doc->cursor;
	const bool vertical = motion == EDOC_UP || motion == EDOC_DOWN;
	if (vertical)
	{
		size_t line;
		const bool keep = doc->vertical && doc->vertical_cursor == at;
		EditorDoc_Position (doc, at, &line, keep ? NULL : &doc->goal_column);
		if (motion == EDOC_UP) at = line ? EditorDoc_Offset (doc, line - 1, doc->goal_column) : 0;
		else at = EditorDoc_Offset (doc, line + 1, doc->goal_column);
		doc->vertical_cursor = at;
	}
	else if (motion == EDOC_HOME) at = ctrl ? 0 : doc->lines[LineAt (doc, at)];
	else if (motion == EDOC_END) at = ctrl ? doc->length : LineEnd (doc, LineAt (doc, at));
	else if (motion == EDOC_LEFT || motion == EDOC_RIGHT)
	{
		const bool left = motion == EDOC_LEFT;
		if (!shift && !ctrl && at != doc->anchor)
		{
			if (left ? doc->anchor < at : doc->anchor > at) at = doc->anchor;
		}
		else if (ctrl) at = WordMove (doc->text, at, left);
		else at = left ? Previous (doc->text, at) : Next (doc->text, at);
	}
	else return;
	doc->vertical = vertical;
	doc->cursor = at;
	if (!shift) doc->anchor = at;
}
