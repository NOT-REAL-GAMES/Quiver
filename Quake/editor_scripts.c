/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Scripts owns input while visible. Layout is shared by hit testing and the
 * read-only render pass. Positions are in the map editor's interface units. */
#include "quakedef.h"
#include "editor.h"
#include "editor_ui.h"
#include "editor_scripts.h"
#include "editor_workspace.h"
#include <ctype.h>
#include <math.h>

#define ws workspace
enum
{
	BAR = 40,
	TABS = 33,
	FOOT = 28,
	ROW = 21,
	CELL = 9,
	ITEM = 24,
	TREE = 124,
	CHOICE = 25,
	DETAIL = 28
};
typedef struct
{
	int w, h, side, x, y, rows, cols, visible_tabs, tab_width;
	int popup_x, popup_y, popup_w, popup_rows;
	int dialog_x, dialog_y, dialog_w;
	int line, col, cx, cy;
} layout_t;
static float Scale (void)
{
	return q_max (0.5f, q_min (EditorUI_Scale (), q_min (glwidth / 570.0f, glheight / 340.0f)));
}
static layout_t Layout (void)
{
	layout_t l = {0};
	float	 scale = Scale ();
	l.w = glwidth / scale;
	l.h = glheight / scale;
	l.side = CLAMP (172, l.w / 5, 284);
	l.x = l.side + 60;
	l.y = BAR + TABS + 9;
	l.rows = q_max (1, (l.h - l.y - FOOT - 6) / ROW);
	l.cols = q_max (1, (l.w - l.x - 16) / CELL);
	l.visible_tabs = q_max (1, (l.w - l.side - 56) / 145);
	l.tab_width = q_min (202, (l.w - l.side - 56) / l.visible_tabs);
	l.dialog_w = q_min (540, l.w - 32);
	l.dialog_x = (l.w - l.dialog_w) / 2;
	l.dialog_y = (l.h - 162) / 2;
	script_tab_t *tab = Workspace_Tab ();
	if (!tab)
		return l;
	size_t line, col;
	EditorDoc_Position (&tab->doc, tab->doc.cursor, &line, &col);
	l.line = (int)line;
	l.col = (int)col;
	l.cx = l.x + (l.col - tab->left) * CELL;
	l.cy = l.y + (l.line - tab->top) * ROW;
	int above = l.cy - BAR - TABS - 4, below = l.h - FOOT - l.cy - ROW - 4;
	l.popup_w = q_min (464, l.w - l.side - 14);
	l.popup_x = CLAMP (l.side + 6, l.cx - 10, l.w - l.popup_w - 8);
	l.popup_rows = q_min (ws.match_count, CLAMP (1, (q_max (above, below) - DETAIL) / CHOICE, 8));
	int height = l.popup_rows * CHOICE + DETAIL;
	l.popup_y = below >= height ? l.cy + ROW : l.cy - height;
	return l;
}
static int Follow (int first, int index, int visible)
{
	return q_max (0, CLAMP (index - visible + 1, first, index));
}
static void Reveal (void)
{
	script_tab_t *t = Workspace_Tab ();
	if (!t)
		return;
	layout_t l = Layout ();
	ws.first_tab = Follow (ws.first_tab, ws.selected, l.visible_tabs);
	t->top = Follow (t->top, l.line, l.rows);
	t->left = Follow (t->left, l.col, l.cols);
	if (ws.match_count)
		ws.first_choice = Follow (ws.first_choice, ws.choice, Layout ().popup_rows);
}
static int PopupFirst (const layout_t *l)
{
	return q_min (Follow (ws.first_choice, ws.choice, l->popup_rows), ws.match_count - l->popup_rows);
}
void EditorScripts_ShowMap (void)
{
	ws.match_count = 0;
	ws.dragging = ws.active = false;
	Workspace_RefreshInspector ();
	EditorUI_CancelDrag ();
}
static void SelectTab (int i)
{
	if (i < 0 || i >= ws.count)
		return;
	ws.selected = i;
	ws.match_count = 0;
	ws.dragging = false;
	EditorScripts_Status (Workspace_Tab ()->relative);
	Reveal ();
}
static void CloseTab (void)
{
	script_tab_t *t = Workspace_Tab ();
	if (!t)
		return;
	ws.match_count = 0;
	ws.message[0] = 0;
	if (t->is_new || EditorDoc_Dirty (&t->doc))
		ws.prompt = SCRIPT_CLOSE;
	else
	{
		Workspace_Close ();
		SelectTab (ws.selected);
	}
}
static void Prompt (script_prompt_t mode)
{
	ws.match_count = 0;
	ws.dragging = false;
	EditorDoc_Free (&ws.field);
	const char *start = mode == SCRIPT_PROJECT ? "src/progs.src" : "scripts/";
	if (!EditorDoc_Init (&ws.field, start))
		return;
	ws.field.cursor = ws.field.length;
	ws.field.anchor = 0;
	ws.prompt = mode;
	ws.message[0] = 0;
}
static void Confirm (bool discard)
{
	if (ws.prompt == SCRIPT_CLOSE)
	{
		if (!discard && !Workspace_Save ())
			return;
		Workspace_Close ();
		SelectTab (ws.selected);
	}
	else if (ws.prompt == SCRIPT_PROJECT)
	{
		if (!*ws.field.text || !Workspace_Project (ws.field.text, false))
			return;
	}
	else if (!Workspace_Open (ws.field.text, true))
		return;
	ws.prompt = SCRIPT_NONE;
	Reveal ();
}
static void Changed (bool complete)
{
	ws.match_count = 0;
	if (ws.prompt)
		return;
	Workspace_Edited ();
	if (complete)
		Workspace_Complete (false);
	Reveal ();
}
static editor_text_document_t *FocusedDocument (void)
{
	if (ws.prompt)
		return ws.prompt == SCRIPT_CLOSE ? NULL : &ws.field;
	return Workspace_Tab () ? &Workspace_Tab ()->doc : NULL;
}
static void Insert (const char *text, bool complete)
{
	editor_text_document_t *d = FocusedDocument ();
	if (!d || !text)
		return;
	if (ws.prompt && (strpbrk (text, "\r\n") || d->length + strlen (text) - (q_max (d->cursor, d->anchor) - q_min (d->cursor, d->anchor)) >= MAX_OSPATH))
	{
		EditorScripts_Status ("Enter a single path");
		return;
	}
	if (EditorDoc_Replace (d, q_min (d->anchor, d->cursor), q_max (d->anchor, d->cursor), text))
		Changed (complete);
	else
		EditorScripts_Status ("Could not insert text");
}
void EditorScripts_Text (const char *text)
{
	if (ws.prompt == SCRIPT_CLOSE)
	{
		if (!q_strcasecmp (text, "s"))
			Confirm (false);
		else if (!q_strcasecmp (text, "d"))
			Confirm (true);
		return;
	}
	if (text && *text && !strpbrk (text, "\r\n\t"))
		Insert (text, true);
}
static void Accept (int i)
{
	if (i < 0 || i >= ws.match_count)
		return;
	if (EditorDoc_Replace (&Workspace_Tab ()->doc, ws.start, ws.end, ws.matches[i].name))
		Changed (false);
}
static void Copy (editor_text_document_t *d, bool cut)
{
	if (d->cursor == d->anchor)
		return;
	size_t start = q_min (d->cursor, d->anchor), length = q_max (d->cursor, d->anchor) - start;
	char  *text = malloc (length + 1);
	if (!text)
		return;
	memcpy (text, d->text + start, length);
	text[length] = 0;
#ifdef USE_SDL3
	bool copied = SDL_SetClipboardText (text);
#else
	bool copied = SDL_SetClipboardText (text) == 0;
#endif
	free (text);
	if (copied && cut)
		Insert ("", false);
}
static void EditKey (editor_text_document_t *d, int key, bool ctrl, bool shift)
{
	ws.match_count = 0;
	if (ctrl)
	{
		switch (key)
		{
		case 'a':
			d->anchor = 0;
			d->cursor = d->length;
			Reveal ();
			return;
		case 'c':
		case 'x':
			Copy (d, key == 'x');
			return;
		case 'v':
		{
			char *clip = SDL_GetClipboardText ();
			if (clip && *clip)
				Insert (clip, false);
			SDL_free (clip);
			return;
		}
		case 'z':
		case 'y':
			if ((shift || key == 'y') ? EditorDoc_Redo (d) : EditorDoc_Undo (d))
				Changed (false);
			return;
		}
	}
	int motion = -1;
	switch (key)
	{
	case K_LEFTARROW:
		motion = EDOC_LEFT;
		break;
	case K_RIGHTARROW:
		motion = EDOC_RIGHT;
		break;
	case K_UPARROW:
		motion = EDOC_UP;
		break;
	case K_DOWNARROW:
		motion = EDOC_DOWN;
		break;
	case K_HOME:
		motion = EDOC_HOME;
		break;
	case K_END:
		motion = EDOC_END;
		break;
	case K_PGUP:
	case K_PGDN:
		for (int i = Layout ().rows; i > 0; --i)
			EditorDoc_Move (d, key == K_PGUP ? EDOC_UP : EDOC_DOWN, shift, false);
		break;
	case K_DEL:
	case K_BACKSPACE:
		if (d->cursor == d->anchor)
			EditorDoc_Move (d, key == K_DEL ? EDOC_RIGHT : EDOC_LEFT, true, ctrl);
		if (d->cursor != d->anchor)
			Insert ("", key == K_BACKSPACE);
		return;
	case K_TAB:
		if (!ws.prompt)
			Insert ("\t", false);
		return;
	case K_ENTER:
	case K_KP_ENTER:
		if (ws.prompt)
			Confirm (false);
		else
		{
			size_t line;
			EditorDoc_Position (d, d->cursor, &line, NULL);
			size_t start = EditorDoc_Offset (d, line, 0), n = 0;
			char   indent[260] = "\n";
			while (start + n < d->cursor && n < sizeof (indent) - 3 && (d->text[start + n] == ' ' || d->text[start + n] == '\t'))
			{
				indent[1 + n] = d->text[start + n];
				n++;
			}
			if (d->cursor && d->text[d->cursor - 1] == '{')
				indent[++n] = '\t';
			Insert (indent, false);
		}
		return;
	default:
		return;
	}
	if (motion >= 0)
		EditorDoc_Move (d, motion, shift, ctrl);
	if (!ws.prompt)
		Reveal ();
}
static void Choice (int delta)
{
	ws.choice = CLAMP (0, ws.choice + delta, ws.match_count - 1);
	Reveal ();
}
static void Play (void)
{
	ws.match_count = 0;
	ws.dragging = false;
	Editor_ToggleKey (true);
}
static void Mouse (bool shift);
void		EditorScripts_Key (int key, qboolean down, qboolean ctrl, qboolean shift)
{
	if (!down)
	{
		if (key == K_MOUSE1)
			ws.dragging = false;
		return;
	}
	if (key == K_ESCAPE && shift)
	{
		ws.dragging = false;
		ws.match_count = 0;
		Con_ToggleConsole_f ();
		return;
	}
	if (key == K_F12)
	{
		Cbuf_AddText ("screenshot\n");
		return;
	}
	if (key == K_MOUSE1)
	{
		Mouse (shift);
		return;
	}
	if (ws.prompt)
	{
		if (key == K_ESCAPE)
		{
			ws.prompt = SCRIPT_NONE;
			ws.message[0] = 0;
			return;
		}
		if (ws.prompt == SCRIPT_CLOSE)
		{
			if (key == K_ENTER || key == K_KP_ENTER)
				Confirm (false);
		}
		else
			EditKey (&ws.field, key, ctrl, shift);
		return;
	}
	if (key == K_F9)
	{
		Play ();
		return;
	}
	if (key == K_F4)
	{
		EditorScripts_ShowMap ();
		return;
	}
	if (key == K_ESCAPE)
	{
		if (ws.match_count)
			ws.match_count = 0;
		else
			EditorScripts_ShowMap ();
		return;
	}
	if (key == K_MWHEELUP || key == K_MWHEELDOWN)
	{
		int		 delta = key == K_MWHEELDOWN ? 1 : -1;
		layout_t l = Layout ();
		if (ws.mx < l.side)
		{
			int count = (int)ws.script_count + (ws.custom ? (int)ws.project.count : 0) + 4;
			ws.tree_scroll = CLAMP (0, ws.tree_scroll + delta * 3, q_max (0, count - (l.h - TREE - FOOT) / ITEM));
		}
		else if (ws.match_count)
			Choice (delta);
		else if (Workspace_Tab ())
		{
			script_tab_t *t = Workspace_Tab ();
			t->top = CLAMP (0, t->top + delta * 3, q_max (0, (int)EditorDoc_Lines (&t->doc) - l.rows));
		}
		return;
	}
	if (ctrl)
	{
		switch (key)
		{
		case 'o':
		case 'n':
			Prompt (shift ? SCRIPT_PROJECT : SCRIPT_FILE);
			return;
		case 's':
			Workspace_Save ();
			return;
		case 'w':
			CloseTab ();
			return;
		case K_TAB:
			if (ws.count)
				SelectTab ((ws.selected + (shift ? -1 : 1) + ws.count) % ws.count);
			return;
		case K_SPACE:
			Workspace_Complete (true);
			Reveal ();
			return;
		}
	}
	if (ws.match_count)
	{
		switch (key)
		{
		case K_UPARROW:
			Choice (-1);
			return;
		case K_DOWNARROW:
			Choice (1);
			return;
		case K_TAB:
		case K_ENTER:
		case K_KP_ENTER:
			Accept (ws.choice);
			return;
		case K_CTRL:
		case K_SHIFT:
			return;
		}
	}
	if (Workspace_Tab ())
		EditKey (&Workspace_Tab ()->doc, key, ctrl, shift);
}
static void PositionMouse (const layout_t *l, bool shift)
{
	script_tab_t *tab = Workspace_Tab ();
	if (!tab)
		return;
	int line = tab->top + CLAMP (0, (ws.my - l->y) / ROW, l->rows - 1);
	int col = tab->left + q_max (0, (ws.mx - l->x + CELL / 2) / CELL);
	tab->doc.cursor = EditorDoc_Offset (&tab->doc, line, col);
	tab->doc.vertical = false;
	if (!shift)
		tab->doc.anchor = tab->doc.cursor;
	Reveal ();
}
static void Pointer (void)
{
	int x, y;
	IN_GetMousePos (&x, &y);
	ws.mx = (int)(x / Scale ());
	ws.my = (int)(y / Scale ());
}
void EditorScripts_Frame (void)
{
	if (key_dest != key_game || !SDL_GetKeyboardFocus ())
	{
		ws.dragging = false;
		return;
	}
	int x = ws.mx, y = ws.my;
	Pointer ();
	if (ws.dragging && (ws.mx != x || ws.my != y))
	{
		layout_t l = Layout ();
		PositionMouse (&l, true);
	}
	if (ws.count)
	{
		layout_t l = Layout ();
		ws.first_tab = Follow (ws.first_tab, ws.selected, l.visible_tabs);
		if (ws.match_count)
			Reveal ();
	}
}
static bool Over (int x, int y, int width, int height)
{
	return ws.mx >= x && ws.mx < x + width && ws.my >= y && ws.my < y + height;
}
static const char *TreeItem (int index, bool *heading)
{
	*heading = true;
	if (index == 0)
		return "WORLD SCRIPT";
	if (index == 1)
	{
		*heading = false;
		return *Workspace_World () ? Workspace_World () : "Choose a .qs file";
	}
	if (index == 2)
	{
		*heading = false;
		return "+ Open script...";
	}
	index -= 3;
	if (index < (int)ws.script_count)
	{
		*heading = false;
		return ws.scripts[index];
	}
	index -= (int)ws.script_count;
	if (!index)
		return ws.custom ? "QUAKEC" : "QUAKEC  /  BUNDLED";
	if (!ws.custom || index > (int)ws.project.count)
		return NULL;
	*heading = false;
	return ws.project.files[index - 1];
}
static void HitDiagnostic (void)
{
	char name[MAX_OSPATH];
	q_strlcpy (name, ws.diagnostic, sizeof (name));
	char *p = strchr (name, ':');
	if (!p)
		return;
	*p++ = 0;
	int line = atoi (p);
	if (line > 0 && Workspace_Open (name, false))
	{
		editor_text_document_t *d = &Workspace_Tab ()->doc;
		d->anchor = d->cursor = EditorDoc_Offset (d, line - 1, 0);
		Reveal ();
	}
}
static void Mouse (bool shift)
{
	Pointer ();
	layout_t	  l = Layout ();
	script_tab_t *tab = Workspace_Tab ();
	ws.dragging = false;
	if (ws.prompt)
	{
		int x = l.dialog_x + l.dialog_w - 100, y = l.dialog_y + 116;
		if (Over (x, y, 84, 30))
			Confirm (false);
		else if (Over (x - 94, y, 84, 30))
			ws.prompt = SCRIPT_NONE;
		else if (ws.prompt == SCRIPT_CLOSE && Over (l.dialog_x + 16, y, 84, 30))
			Confirm (true);
		else if (ws.prompt != SCRIPT_CLOSE && Over (l.dialog_x + 16, l.dialog_y + 46, l.dialog_w - 32, 34))
		{
			size_t col;
			EditorDoc_Position (&ws.field, ws.field.cursor, NULL, &col);
			int left = q_max (0, (int)col - (l.dialog_w - 64) / CELL);
			ws.field.cursor = EditorDoc_Offset (&ws.field, 0, left + q_max (0, (ws.mx - l.dialog_x - 24 + CELL / 2) / CELL));
			if (!shift)
				ws.field.anchor = ws.field.cursor;
		}
		return;
	}
	if (ws.match_count && Over (l.popup_x, l.popup_y, l.popup_w, l.popup_rows * CHOICE + DETAIL))
	{
		int row = (ws.my - l.popup_y) / CHOICE;
		if (row < l.popup_rows)
			Accept (PopupFirst (&l) + row);
		return;
	}
	ws.match_count = 0;
	if (ws.my < BAR)
	{
		if (Over (8, 5, 72, 30))
			EditorScripts_ShowMap ();
		else if (Over (l.side + 8, 5, 72, 30))
			Prompt (SCRIPT_FILE);
		else if (Over (l.side + 86, 5, 62, 30))
			Workspace_Save ();
		else if (Over (l.w - 104, 5, 96, 30))
			Play ();
		else if (tab && tab->world_language && Over (l.side + 154, 5, 108, 30))
		{
			const editor_ui_adapter_t *api = EditorUI_Adapter ();
			if (api->set_world_script && api->set_world_script (api->context, tab->relative))
				Workspace_Scan ();
		}
		return;
	}
	if (ws.my >= l.h - FOOT)
	{
		if (*ws.diagnostic)
			HitDiagnostic ();
		return;
	}
	if (ws.mx < l.side)
	{
		int split = (l.side - 22) / 2;
		if (Over (8, 72, split, 26))
			Workspace_Project (NULL, true);
		else if (Over (14 + split, 72, split, 26))
			Prompt (SCRIPT_PROJECT);
		else if (ws.custom && Over (8, 99, l.side - 16, 24))
			Workspace_Project ("", false);
		else if (ws.my >= TREE)
		{
			bool		heading;
			int			i = (ws.my - TREE) / ITEM + ws.tree_scroll;
			const char *item = TreeItem (i, &heading);
			if (i == 2)
				Prompt (SCRIPT_FILE);
			else if (item && !heading)
			{
				if (i == 1 && !*Workspace_World ())
					Prompt (SCRIPT_FILE);
				else if (Workspace_Open (item, i == 1))
					Reveal ();
			}
		}
		return;
	}
	if (ws.my < BAR + TABS)
	{
		if (ws.mx >= l.w - 56)
		{
			SelectTab (ws.selected + (ws.mx >= l.w - 28 ? 1 : -1));
			return;
		}
		int i = ws.first_tab + (ws.mx - l.side) / l.tab_width;
		if (i < ws.count && i < ws.first_tab + l.visible_tabs)
		{
			SelectTab (i);
			if ((ws.mx - l.side) % l.tab_width > l.tab_width - 26)
				CloseTab ();
		}
	}
	else if (tab)
	{
		PositionMouse (&l, shift);
		ws.dragging = true;
	}
	else
		Prompt (SCRIPT_FILE);
}

/* Draw text in runs, with a fixed cell for each code point. This keeps the
 * cursor, selection, mouse and completion menu on the same column grid. */
typedef struct
{
	cb_context_t *cb;
	float		  s;
} painter_t;
enum
{
	BG = 0x161a21,
	PANEL = 0x20252e,
	SURFACE = 0x2c333f,
	EDGE = 0x384251,
	HOVER = 0x404d60,
	SELECT = 0x355579,
	INK = 0xe0e6ef,
	SOFT = 0xabb9ce,
	DIM = 0x899ab0,
	GOLD = 0xf3bf53,
	GREEN = 0x91d7a5,
	BLUE = 0x91c7fb,
	PINK = 0xe8a6ce,
	NUMBER = 0xe7c98b,
	ERROR_INK = 0xffac93
};
#define RGB(c) (((c) >> 16) & 255) / 255.f, (((c) >> 8) & 255) / 255.f, ((c) & 255) / 255.f
static void Rect (painter_t p, int x, int y, int w, int h, int color)
{
	if (w > 0 && h > 0)
		Draw_FillRGBA (p.cb, x * p.s, y * p.s, w * p.s, h * p.s, RGB (color), 1);
}
static void Label (painter_t p, int x, int y, int width, int color, const char *s)
{
	if (width <= 0)
		return;
	float clip[] = {x * p.s, 0, width * p.s, (float)glheight};
	Draw_UIText (p.cb, x * p.s, y * p.s, 13 * p.s, s, clip, RGB (color), 1);
}
static void Button (painter_t p, int x, int y, int w, int h, const char *s, int color)
{
	Rect (p, x, y, w, h, Over (x, y, w, h) ? HOVER : SURFACE);
	int inset = q_max (4, (int)(w - Draw_UITextWidth (s, strlen (s), 13 * p.s) / p.s) / 2);
	Label (p, x + inset, y + (h - 17) / 2, w - inset - 2, color, s);
}
static void Code (painter_t p, int x, int y, int w, int color, const char *s)
{
	float clip[] = {x * p.s, 0, w * p.s, (float)glheight};
	Draw_UICode (p.cb, x * p.s, y * p.s, 14 * p.s, CELL * p.s, s, clip, RGB (color), 1);
}
static int Token (const char *text, size_t length, size_t *advance)
{
	const unsigned char *s = (const unsigned char *)text;
	*advance = 1;
	if (length > 1 && s[0] == '/' && s[1] == '/')
	{
		*advance = length;
		return DIM;
	}
	if (*s == '"' || *s == '\'')
	{
		while (*advance < length)
		{
			char c = s[(*advance)++];
			if (c == *s)
				break;
			if (c == '\\' && *advance < length)
				(*advance)++;
		}
		return GREEN;
	}
	if (isalnum (*s) || *s == '_')
	{
		while (*advance < length && (isalnum (s[*advance]) || s[*advance] == '_'))
			(*advance)++;
		if (isdigit (*s))
			return NUMBER;
		static const char *const keywords[] = {"void", "float",	  "bool",	 "entity", "string", "vector", "local", "component", "system",
											   "with", "without", "persist", "return", "if",	 "else",   "while", "for"};
		for (size_t k = 0; k < countof (keywords); k++)
			if (strlen (keywords[k]) == *advance && !memcmp (text, keywords[k], *advance))
				return k < 7 ? BLUE : PINK;
		if (*advance < length && text[*advance] == '(')
			return GOLD;
	}
	while (*advance < length && (s[*advance] & 0xc0) == 0x80)
		(*advance)++;
	return INK;
}
static void DrawRun (painter_t p, int x, int y, int cols, const char *s, size_t length, int skip, bool syntax)
{
	int	   col = 0, begin = 0, color = INK;
	char   run[512];
	size_t n = 0;
	for (size_t i = 0; i < length && col < skip + cols;)
	{
		size_t step = length - i;
		int	   next = syntax ? Token (s + i, step, &step) : INK;
		size_t end = i + step;
		while (i < end && col < skip + cols)
		{
			size_t j = i++;
			while (i < end && ((unsigned char)s[i] & 0xc0) == 0x80)
				i++;
			bool tab = s[j] == '\t';
			if (n && (next != color || n + 4 >= sizeof (run) || tab))
			{
				run[n] = 0;
				Code (p, x + begin * CELL, y, (cols - begin) * CELL, color, run);
				n = 0;
			}
			if (!tab && col >= skip)
			{
				if (!n)
				{
					begin = col - skip;
					color = next;
				}
				memcpy (run + n, s + j, i - j);
				n += i - j;
			}
			col += tab ? 4 - col % 4 : 1;
		}
	}
	if (n)
	{
		run[n] = 0;
		Code (p, x + begin * CELL, y, (cols - begin) * CELL, color, run);
	}
}
static void DrawDocument (painter_t p, const layout_t *l, script_tab_t *t)
{
	editor_text_document_t *d = &t->doc;
	size_t					first = q_min (d->anchor, d->cursor), last = q_max (d->anchor, d->cursor);
	for (int i = 0; i < l->rows; i++)
	{
		int line = i + t->top, y = l->y + i * ROW;
		if ((size_t)line >= EditorDoc_Lines (d))
			break;
		char number[32];
		q_snprintf (number, sizeof (number), "%d", line + 1);
		if (line == l->line)
			Rect (p, l->side + 1, y, l->w - l->side - 1, ROW, 0x222c38);
		float width = Draw_UITextWidth (number, strlen (number), 13 * p.s) / p.s;
		Label (p, l->x - 16 - (int)width, y + 2, 49, line == l->line ? GOLD : DIM, number);
		size_t start = EditorDoc_Offset (d, line, 0), end = EditorDoc_Offset (d, line, SIZE_MAX);
		if (first < last && last > start && first <= end)
		{
			size_t a, b;
			EditorDoc_Position (d, q_max (start, first), NULL, &a);
			EditorDoc_Position (d, q_min (end, last), NULL, &b);
			int left = CLAMP (0, (int)a - t->left, l->cols), right = CLAMP (0, (int)b - t->left + (last > end), l->cols);
			Rect (p, l->x + left * CELL, y, (right - left) * CELL, ROW, SELECT);
		}
		DrawRun (p, l->x, y + 1, l->cols, d->text + start, end - start, t->left, true);
		if (line == l->line && !ws.prompt)
			Rect (p, l->cx, y + 1, 2, ROW - 2, GOLD);
	}
	int lines = (int)EditorDoc_Lines (d);
	if (lines > l->rows)
	{
		int height = l->rows * ROW, thumb = q_max (12, height * l->rows / lines);
		Rect (p, l->w - 7, l->y + (int)((double)(height - thumb) * t->top / (lines - l->rows)), 4, thumb, HOVER);
	}
}
static void DrawChoices (painter_t p, const layout_t *l)
{
	int x = l->popup_x, y = l->popup_y, w = l->popup_w, h = l->popup_rows * CHOICE + DETAIL;
	int first = PopupFirst (l);
	Rect (p, x + 3, y + 4, w, h, 0x0c1016);
	Rect (p, x - 1, y - 1, w + 2, h + 2, EDGE);
	Rect (p, x, y, w, h, PANEL);
	for (int i = 0; i < l->popup_rows; i++, y += CHOICE)
	{
		int						   index = first + i;
		const editor_completion_t *item = &ws.matches[index];
		bool					   active = ws.choice == index;
		if (active || Over (x, y, w, CHOICE))
			Rect (p, x, y, w, CHOICE, active ? SELECT : HOVER);
		if (active)
			Rect (p, x, y, 3, CHOICE, GOLD);
		Code (p, x + 12, y + 3, w - 133, INK, item->name);
		Label (p, x + w - 112, y + 4, 104, BLUE, item->type);
	}
	Rect (p, x, y, w, DETAIL, SURFACE);
	char counter[32];
	q_snprintf (counter, sizeof (counter), "%d / %d", ws.choice + 1, ws.match_count);
	Label (p, x + 10, y + 5, w - 88, INK, ws.matches[ws.choice].detail);
	Label (p, x + w - 68, y + 5, 66, SOFT, counter);
}
static void DrawPrompt (painter_t p, const layout_t *l)
{
	int x = l->dialog_x, y = l->dialog_y, w = l->dialog_w;
	Draw_FillRGBA (p.cb, 0, 0, glwidth, glheight, 0, 0, 0, 0.55f);
	Rect (p, x - 1, y - 1, w + 2, 164, HOVER);
	Rect (p, x, y, w, 162, PANEL);
	bool close = ws.prompt == SCRIPT_CLOSE, project = ws.prompt == SCRIPT_PROJECT;
	Label (
		p, x + 16, y + 14, w - 32, INK,
		close	  ? "Save changes before closing?"
		: project ? "Open QuakeC project"
				  : "Open script or create a QuiverScript file");
	if (close)
	{
		Label (p, x + 16, y + 51, w - 32, GOLD, Workspace_Tab ()->relative);
		Button (p, x + 16, y + 116, 84, 30, "Discard", ERROR_INK);
	}
	else
	{
		editor_text_document_t *d = &ws.field;
		int						cols = (w - 64) / CELL;
		size_t					cursor, anchor;
		EditorDoc_Position (d, d->cursor, NULL, &cursor);
		EditorDoc_Position (d, d->anchor, NULL, &anchor);
		int left = q_max (0, (int)cursor - cols);
		int a = CLAMP (0, (int)q_min (anchor, cursor) - left, cols), b = CLAMP (0, (int)q_max (anchor, cursor) - left, cols);
		Rect (p, x + 16, y + 46, w - 32, 34, BG);
		Rect (p, x + 16, y + 79, w - 32, 1, GOLD);
		Rect (p, x + 24 + a * CELL, y + 52, (b - a) * CELL, 22, SELECT);
		DrawRun (p, x + 24, y + 54, cols, d->text, d->length, left, false);
		Rect (p, x + 24 + ((int)cursor - left) * CELL, y + 52, 2, 22, GOLD);
		if (!*ws.message)
			Label (
				p, x + 16, y + 87, w - 32, SOFT,
				project ? "Path to progs.src, absolute or relative to the game folder" : "Use a game-relative .qs path or a project-relative .qc path.");
	}
	if (*ws.message)
		Label (p, x + 16, y + 87, w - 32, ERROR_INK, ws.message);
	Button (p, x + w - 194, y + 116, 84, 30, "Cancel", INK);
	Button (p, x + w - 100, y + 116, 84, 30, close ? "Save" : "Open", GOLD);
}
void EditorScripts_Draw (cb_context_t *cbx)
{
	GL_SetCanvas (cbx, CANVAS_DEFAULT);
	painter_t	  p = {cbx, Scale ()};
	layout_t	  l = Layout ();
	script_tab_t *tab = Workspace_Tab ();
	int			  w = l.w, h = l.h, side = l.side;
	Rect (p, 0, 0, w + 1, h + 1, BG);
	Rect (p, 0, 0, w, BAR, PANEL);
	Rect (p, 0, BAR - 1, w, 1, EDGE);
	Button (p, 8, 5, 72, 30, "Map  F4", INK);
	Label (p, 98, 11, side - 100, GOLD, "Scripts");
	Rect (p, 90, BAR - 3, 65, 3, GOLD);
	Button (p, side + 8, 5, 72, 30, "Open...", INK);
	Button (p, side + 86, 5, 62, 30, "Save", tab ? INK : DIM);
	if (tab && tab->world_language)
	{
		bool attached = !strcmp (tab->relative, Workspace_World ());
		Button (p, side + 154, 5, 108, 30, attached ? "World script" : "Set as world", attached ? GREEN : INK);
	}
	const editor_ui_adapter_t *api = EditorUI_Adapter ();
	const char				  *map = api->document_name ? api->document_name (api->context) : NULL;
	if (w - side >= 487)
	{
		char		title[MAX_OSPATH + 128];
		const char *name = map && *map ? map : "Untitled map";
		if (w - side >= 620)
			q_snprintf (title, sizeof (title), "%s    /    %s", name, ws.custom ? ws.directory : "Bundled QuakeC");
		else
			q_strlcpy (title, name, sizeof (title));
		Label (p, side + 282, 12, w - side - 396, SOFT, title);
	}
	Button (p, w - 104, 5, 96, 30, "Play   F9", GREEN);

	Rect (p, 0, BAR, side, h - BAR, PANEL);
	Rect (p, side - 1, BAR, 1, h - BAR, EDGE);
	Label (p, 12, 47, side - 22, INK, "QuakeC project");
	int split = (side - 22) / 2;
	Button (p, 8, 72, split, 26, "New", INK);
	Button (p, 14 + split, 72, split, 26, "Open...", INK);
	if (ws.custom)
		Label (p, 12, 102, side - 18, Over (8, 99, side - 16, 24) ? GOLD : SOFT, "Use bundled instead");
	for (int i = 0, y = TREE; y + ITEM <= h - FOOT; i++, y += ITEM)
	{
		bool		heading;
		const char *text = TreeItem (ws.tree_scroll + i, &heading);
		if (!text)
			break;
		bool current = tab && !heading && !strcmp (tab->relative, text);
		if (current || (!heading && Over (0, y, side, ITEM)))
			Rect (p, 0, y, side - 1, ITEM, current ? SELECT : SURFACE);
		Label (p, heading ? 12 : 20, y + 4, side - (heading ? 16 : 24), heading ? DIM : current ? INK : SOFT, text);
	}

	Rect (p, side, BAR, w - side, TABS, 0x191e26);
	for (int i = 0; i < l.visible_tabs && ws.first_tab + i < ws.count; i++)
	{
		int			  index = ws.first_tab + i, x = side + i * l.tab_width;
		script_tab_t *t = ws.tabs[index];
		bool		  selected = t == tab;
		Rect (p, x, BAR, l.tab_width - 1, TABS, selected ? BG : Over (x, BAR, l.tab_width, TABS) ? HOVER : PANEL);
		if (selected)
			Rect (p, x, BAR, l.tab_width - 1, 2, GOLD);
		if (t->is_new || EditorDoc_Dirty (&t->doc))
			Rect (p, x + 8, BAR + 14, 6, 6, GOLD);
		const char *name = strrchr (t->relative, '/');
		Label (p, x + 19, BAR + 8, l.tab_width - 47, selected ? INK : SOFT, name ? name + 1 : t->relative);
		Label (p, x + l.tab_width - 19, BAR + 8, 18, Over (x + l.tab_width - 26, BAR, 26, TABS) ? ERROR_INK : SOFT, "x");
	}
	if (ws.count > l.visible_tabs)
	{
		Button (p, w - 55, BAR + 3, 24, 26, "<", INK);
		Button (p, w - 28, BAR + 3, 24, 26, ">", INK);
	}
	if (tab)
		DrawDocument (p, &l, tab);
	else
	{
		int x = side + 38, y = q_max (84, h / 2 - 65);
		Label (p, x, y, w - x, GOLD, "Scripts");
		Label (p, x, y + 30, w - x - 8, INK, "Open a file or create a .qs script with Ctrl+O.");
		Label (p, x, y + 55, w - x - 8, SOFT, "Choose New to copy the bundled QuakeC project.");
		Label (p, x, y + 80, w - x - 8, SOFT, "Use Ctrl+Space for suggestions and F9 to play.");
	}
	Rect (p, 0, h - FOOT, w, FOOT + 1, SURFACE);
	char status[140];
	if (tab)
		q_snprintf (status, sizeof (status), "%s     Ln %d   Col %d", tab->world_language ? "QuiverScript" : "QuakeC", l.line + 1, l.col + 1);
	else
		q_strlcpy (status, "Ctrl+O    Open script", sizeof (status));
	const char *message = *ws.message || !tab ? ws.message : tab->relative;
	if (ws.custom && Over (0, BAR, side, 32))
		message = ws.directory;
	Label (p, 12, h - FOOT + 5, w - 275, *ws.diagnostic ? ERROR_INK : INK, *ws.diagnostic ? ws.diagnostic : message);
	Label (p, w - 246, h - FOOT + 5, 240, SOFT, status);
	if (ws.match_count && tab)
		DrawChoices (p, &l);
	if (ws.prompt)
		DrawPrompt (p, &l);
}
