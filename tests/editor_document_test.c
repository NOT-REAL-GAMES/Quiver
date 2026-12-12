/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "editor_document.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf (stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); exit (1); } } while (0)

static void TestLines (void)
{
	editor_text_document_t d;
	const char *text = "a\t\xc3\xa1\r\nx\r\n\xf0\x9f\x8c\x94\tz\r\n";
	CHECK (EditorDoc_Init (&d, text));
	CHECK (d.length == 17 && !strcmp (d.text, text) && EditorDoc_Lines (&d) == 4);
	CHECK (EditorDoc_Offset (&d, 0, 4) == 2 && EditorDoc_Offset (&d, 0, SIZE_MAX) == 4);
	CHECK (EditorDoc_Offset (&d, 1, 5) == 7 && EditorDoc_Offset (&d, 2, 1) == 13);
	CHECK (EditorDoc_Offset (&d, 3, 0) == d.length && EditorDoc_Offset (&d, 99, 0) == d.length);
	size_t row, col;
	EditorDoc_Position (&d, 14, &row, &col);
	CHECK (row == 2 && col == 4);
	EditorDoc_Position (&d, SIZE_MAX, &row, &col);
	CHECK (row == 3 && col == 0);

	/* The short middle line must not lose the preferred column. */
	EditorDoc_Move (&d, EDOC_END, false, false);
	CHECK (d.cursor == 4);
	EditorDoc_Move (&d, EDOC_DOWN, true, false);
	CHECK (d.cursor == 7 && d.anchor == 4);
	EditorDoc_Move (&d, EDOC_DOWN, true, false);
	CHECK (d.cursor == 15 && d.anchor == 4);
	EditorDoc_Move (&d, EDOC_LEFT, false, false);
	CHECK (d.cursor == 4 && d.anchor == 4);
	EditorDoc_Move (&d, EDOC_RIGHT, false, false);
	CHECK (d.cursor == 6);
	EditorDoc_Move (&d, EDOC_LEFT, false, false);
	CHECK (d.cursor == 4);
	EditorDoc_Move (&d, EDOC_LEFT, false, false);
	CHECK (d.cursor == 2);
	EditorDoc_Move (&d, EDOC_END, false, true);
	EditorDoc_Move (&d, EDOC_UP, false, false);
	CHECK (d.cursor == 9);
	EditorDoc_Move (&d, EDOC_RIGHT, true, false);
	CHECK (d.anchor == 9 && d.cursor == 13);
	EditorDoc_Move (&d, EDOC_HOME, false, false);
	CHECK (d.cursor == 9 && d.anchor == 9);
	EditorDoc_Move (&d, EDOC_HOME, false, true);
	CHECK (d.cursor == 0 && !EditorDoc_Dirty (&d));
	CHECK (!EditorDoc_Replace (&d, 2, 3, "") && !EditorDoc_Replace (&d, 5, 6, ""));
	CHECK (!EditorDoc_Replace (&d, 1, 0, "") && !EditorDoc_Replace (&d, 0, SIZE_MAX, ""));
	CHECK (!EditorDoc_Replace (&d, 0, 0, "\xf0\x80") && !EditorDoc_Undo (&d));
	CHECK (EditorDoc_Replace (&d, 6, 7, "x\ny\r\nz") && EditorDoc_Lines (&d) == 6);
	CHECK (!strcmp (d.text + 6, "x\r\ny\r\nz\r\n\xf0\x9f\x8c\x94\tz\r\n"));
	CHECK (EditorDoc_Undo (&d) && !strcmp (d.text, text));
	EditorDoc_Free (&d);
	CHECK (!EditorDoc_Init (&d, "\xed\xa0\x80"));
	EditorDoc_Free (&d);
}

static void TestHistory (void)
{
	editor_text_document_t d;
	CHECK (EditorDoc_Init (&d, "") && EditorDoc_Lines (&d) == 1);
	CHECK (!EditorDoc_Dirty (&d) && !EditorDoc_Undo (&d) && !EditorDoc_Redo (&d));
	CHECK (EditorDoc_Replace (&d, 0, 0, "one_1  two!\r\n") && !strcmp (d.text, "one_1  two!\n"));
	CHECK (EditorDoc_Dirty (&d));
	EditorDoc_Saved (&d);
	CHECK (!EditorDoc_Dirty (&d));
	EditorDoc_Move (&d, EDOC_HOME, false, true);
	EditorDoc_Move (&d, EDOC_RIGHT, false, true);
	CHECK (d.cursor == 7 && d.anchor == 7);
	EditorDoc_Move (&d, EDOC_RIGHT, false, true);
	EditorDoc_Move (&d, EDOC_LEFT, true, true);
	CHECK (d.cursor == 7 && d.anchor == 10);
	CHECK (EditorDoc_Replace (&d, d.cursor, d.anchor, "three"));
	CHECK (!strcmp (d.text, "one_1  three!\n") && d.cursor == 12 && d.anchor == d.cursor);
	CHECK (EditorDoc_Undo (&d) && !EditorDoc_Dirty (&d) && d.cursor == 7 && d.anchor == 10);
	CHECK (EditorDoc_Undo (&d) && EditorDoc_Dirty (&d) && !d.length && EditorDoc_Lines (&d) == 1);
	CHECK (EditorDoc_Redo (&d) && !EditorDoc_Dirty (&d));
	CHECK (EditorDoc_Replace (&d, 0, 5, "one_1") && !EditorDoc_Dirty (&d));
	CHECK (EditorDoc_Redo (&d) && EditorDoc_Dirty (&d) && d.cursor == 12);
	EditorDoc_Saved (&d);
	CHECK (EditorDoc_Undo (&d) && EditorDoc_Dirty (&d));
	/* Reusing an undo depth must not reuse the old saved checkpoint. */
	CHECK (EditorDoc_Replace (&d, 7, 10, "") && !EditorDoc_Redo (&d) && EditorDoc_Dirty (&d));
	CHECK (!strcmp (d.text, "one_1  !\n"));
	CHECK (EditorDoc_Replace (&d, 0, 0, d.text) && !strcmp (d.text, "one_1  !\none_1  !\n"));
	CHECK (EditorDoc_Lines (&d) == 3 && EditorDoc_Undo (&d) && EditorDoc_Lines (&d) == 2);
	EditorDoc_Free (&d);
}

int main (void)
{
	TestLines ();
	TestHistory ();
	puts ("editor document tests passed");
	return 0;
}
