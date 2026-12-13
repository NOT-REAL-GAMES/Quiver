/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Documents and project selection survive changes of workspace and playtests. */
#include "quakedef.h"
#include "editor_ui.h"
#include "editor.h"
#include "editor_scripts.h"
#include "editor_workspace.h"
#include "editor_tools.h"
#include "in_sdl.h"
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

script_workspace_t workspace;
#define ws workspace

typedef struct
{
	char *path;
	bool  quakec;
} explorer_folder_t;

static struct
{
	script_explorer_row_t *rows;
	size_t				   count, capacity;
	explorer_folder_t	  *toggled;
	size_t				   toggle_count;
	char				   filter[MAX_OSPATH];
	bool				   dirty;
} explorer = {.dirty = true};

/* Remember the actual source list used by the running build. The user may
 * choose a different project while the playtest window is open. */
static struct
{
	editor_project_t project;
	char			 world[MAX_OSPATH], generated[MAX_OSPATH], sources[MAX_OSPATH];
} snapshot;

static bool Message (const char *format, ...) FUNC_PRINTF (1, 2);
static bool Message (const char *format, ...)
{
	va_list args;
	va_start (args, format);
	q_vsnprintf (ws.message, sizeof (ws.message), format, args);
	va_end (args);
	return false;
}
void EditorScripts_Status (const char *message)
{
	q_strlcpy (ws.message, message, sizeof (ws.message));
}
static bool Path (char *out, const char *root, const char *name)
{
	int n = q_snprintf (out, MAX_OSPATH, "%s/%s", root, name);
	return n > 0 && n < MAX_OSPATH;
}
bool Workspace_CreateDirectory (const char *path)
{
#ifdef _WIN32
	return _mkdir (path) == 0;
#else
	return mkdir (path, 0700) == 0;
#endif
}
static bool Parents (const char *path)
{
	char dir[MAX_OSPATH];
	if (q_strlcpy (dir, path, sizeof (dir)) >= sizeof (dir))
		return false;
	for (char *s = dir + 1; *s; s++)
		if (*s == '/')
		{
			*s = 0;
			if (Sys_FileType (dir) == FS_ENT_NONE && !Workspace_CreateDirectory (dir))
				return false;
			*s = '/';
		}
	return true;
}
static char *ReadText (const char *path)
{
	FILE *f = Sys_fopen (path, "rb");
	if (!f)
		return NULL;
	long length;
	if (fseek (f, 0, SEEK_END) || (length = ftell (f)) < 0 || length > 32 * 1024 * 1024 || fseek (f, 0, SEEK_SET))
	{
		fclose (f);
		return NULL;
	}
	char *data = malloc ((size_t)length + 1);
	if (data && (fread (data, 1, length, f) != (size_t)length || memchr (data, 0, length)))
	{
		free (data);
		data = NULL;
	}
	if (data)
		data[length] = 0;
	fclose (f);
	return data;
}
static bool WriteText (const char *path, const char *text, bool create)
{
	char dest[MAX_OSPATH];
	if (create)
		q_strlcpy (dest, path, sizeof (dest));
	else if (q_snprintf (dest, sizeof (dest), "%s.quiver-tmp", path) >= (int)sizeof (dest))
		return false;
	FILE *f = Sys_fopen (dest, "wbx");
	if (!f)
		return false;
	const size_t n = strlen (text);
	bool		 ok = fwrite (text, 1, n, f) == n;
	if (fclose (f) != 0)
		ok = false;
	if (ok && !create)
		ok = Sys_rename (dest, path) == 0;
	if (!ok)
		Sys_remove (dest);
	return ok;
}
script_tab_t *Workspace_Tab (void)
{
	return ws.count ? ws.tabs[ws.selected] : NULL;
}
const char *Workspace_World (void)
{
	const editor_ui_adapter_t *api = EditorUI_Adapter ();
	return api->world_script ? api->world_script (api->context) : "";
}
static int FindTab (const char *path)
{
	for (int i = 0; i < ws.count; i++)
		if (!strcmp (ws.tabs[i]->path, path))
			return i;
	return -1;
}
const char *EditorScripts_WorldText (const char *path)
{
	char full[MAX_OSPATH];
	int	 i = Path (full, com_gamedir, path) ? FindTab (full) : -1;
	return i >= 0 ? ws.tabs[i]->doc.text : NULL;
}
qboolean EditorScripts_HasProject (void)
{
	return ws.custom;
}
qboolean EditorScripts_Active (void)
{
	return ws.active;
}
static bool Unsaved (const script_tab_t *tab)
{
	return tab->is_new || EditorDoc_Dirty (&tab->doc);
}
qboolean EditorScripts_CanLeave (void)
{
	for (int i = 0; i < ws.count; i++)
		if (Unsaved (ws.tabs[i]))
		{
			if (!EditorUI_IsActive ())
				Editor_ToggleKey (true);
			key_dest = key_game;
			m_is_quitting = false;
			EditorUI_CancelDrag ();
			ws.match_count = 0;
			ws.dragging = false;
			ws.selected = i;
			ws.active = true;
			ws.prompt = SCRIPT_CLOSE;
			Message ("Save or discard changes to %s before leaving", ws.tabs[i]->relative);
			return false;
		}
	return true;
}
static void FreeSources (void)
{
	explorer.dirty = true;
	for (size_t i = 0; i < ws.project.count; i++)
		free (ws.disk[i]);
	free (ws.sources);
	free (ws.disk);
	ws.disk = NULL;
	ws.sources = NULL;
	EditorProject_Free (&ws.project);
}
static void FreeTab (script_tab_t *tab)
{
	free (tab->saved_text);
	EditorDoc_Free (&tab->doc);
	free (tab);
}
static void ClearList (void)
{
	explorer.dirty = true;
	for (size_t i = 0; i < ws.script_count; i++)
		free (ws.scripts[i]);
	free (ws.scripts);
	ws.scripts = NULL;
	ws.script_count = 0;
}
static void ClearExplorerRows (void)
{
	for (size_t i = 0; i < explorer.count; ++i)
		free ((void *)explorer.rows[i].path);
	explorer.count = 0;
}
void EditorScripts_DropSnapshot (void)
{
	if (!snapshot.project.directory && !*snapshot.world)
		return;
	if (snapshot.project.directory)
		EditorProject_DiscardSnapshot (&snapshot.project, snapshot.sources);
	EditorProject_Free (&snapshot.project);
	if (*snapshot.world)
		Sys_remove (snapshot.world);
	if (*snapshot.generated)
		Sys_remove (snapshot.generated);
	memset (&snapshot, 0, sizeof (snapshot));
}
void EditorScripts_Shutdown (void)
{
	EditorScripts_ResetExplorer ();
	EditorScripts_DropSnapshot ();
	FreeSources ();
	ClearList ();
	ClearExplorerRows ();
	for (size_t i = 0; i < explorer.toggle_count; ++i)
		free (explorer.toggled[i].path);
	free (explorer.rows);
	free (explorer.toggled);
	memset (&explorer, 0, sizeof (explorer));
	explorer.dirty = true;
	for (int i = 0; i < ws.count; i++)
		FreeTab (ws.tabs[i]);
	free (ws.tabs);
	EditorDoc_Free (&ws.field);
	memset (&ws, 0, sizeof (ws));
}
static int CompareFiles (const void *a, const void *b)
{
	const char *left = *(char *const *)a, *right = *(char *const *)b;
	while (*left && *left == *right)
	{
		++left;
		++right;
	}
	const bool left_folder = strchr (left, '/') != NULL, right_folder = strchr (right, '/') != NULL;
	return left_folder != right_folder ? (left_folder ? -1 : 1) : strcmp (left, right);
}

/* Avoid discovering linked trees, and never present devices or pipes as
 * scripts. The selected game directory itself may be a link. */
static bool OrdinaryEntry (const char *path, bool folder)
{
#ifdef _WIN32
	wchar_t wide[MAX_PATH];
	if (!MultiByteToWideChar (CP_UTF8, 0, path, -1, wide, countof (wide)))
		return false;
	DWORD attributes = GetFileAttributesW (wide);
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) &&
		   ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == folder;
#else
	struct stat st;
	return lstat (path, &st) == 0 && (folder ? S_ISDIR (st.st_mode) : S_ISREG (st.st_mode));
#endif
}
static bool ScanScripts (const char *relative, size_t *capacity)
{
	char dir[MAX_OSPATH];
#ifdef _WIN32
	/* Sys_FindFirst adds its wildcard before converting to wide characters. */
	if (strlen (ws.game) + strlen (relative) + 5 >= MAX_PATH)
		return true;
#endif
	if (!Path (dir, ws.game, relative) || !OrdinaryEntry (dir, true))
		return true;
	for (findfile_t *f = Sys_FindFirst (dir, NULL); f; f = Sys_FindNext (f))
	{
		if ((f->attribs & FA_DIRECTORY) && f->name[0] == '.')
			continue;
		char child[sizeof (ws.build_world)];
		const int n = q_snprintf (child, sizeof (child), "%s/%s", relative, f->name);
		if (n < 0 || n >= (int)sizeof (child))
			continue;
		if (f->attribs & FA_DIRECTORY)
		{
			if (ScanScripts (child, capacity))
				continue;
			Sys_FindClose (f);
			return false;
		}
		char full[MAX_OSPATH];
		if (!Workspace_ValidScriptPath (child) || !Path (full, ws.game, child) || !OrdinaryEntry (full, false))
			continue;
		if (ws.script_count == *capacity)
		{
			size_t next = *capacity ? *capacity * 2 : 32;
			char **items = realloc (ws.scripts, next * sizeof (*items));
			if (!items)
			{
				Sys_FindClose (f);
				return false;
			}
			ws.scripts = items;
			*capacity = next;
		}
		char *item = strdup (child);
		if (!item)
		{
			Sys_FindClose (f);
			return false;
		}
		ws.scripts[ws.script_count++] = item;
	}
	return true;
}
void Workspace_Scan (void)
{
	ClearList ();
	size_t capacity = 0;
	ScanScripts ("scripts", &capacity);
	if (ws.script_count > 1)
		qsort (ws.scripts, ws.script_count, sizeof (*ws.scripts), CompareFiles);
}

static size_t ToggledFolder (const char *path, bool quakec)
{
	for (size_t i = 0; i < explorer.toggle_count; ++i)
		if (explorer.toggled[i].quakec == quakec && !strcmp (explorer.toggled[i].path, path))
			return i;
	return explorer.toggle_count;
}
void Workspace_ToggleFolder (const script_explorer_row_t *row)
{
	if (!row || !row->folder)
		return;
	size_t i = ToggledFolder (row->path, row->quakec);
	if (i < explorer.toggle_count)
	{
		free (explorer.toggled[i].path);
		explorer.toggled[i] = explorer.toggled[--explorer.toggle_count];
	}
	else
	{
		char *path = strdup (row->path);
		if (!path)
			return;
		explorer_folder_t *folders = realloc (explorer.toggled, (i + 1) * sizeof (*folders));
		if (!folders)
		{
			free (path);
			return;
		}
		explorer.toggled = folders;
		explorer.toggled[i] = (explorer_folder_t){path, row->quakec};
		explorer.toggle_count++;
	}
	explorer.dirty = true;
}
static bool AppendExplorerRow (const char *path, size_t length, int depth, bool folder, bool quakec)
{
	if (explorer.count == explorer.capacity)
	{
		size_t next = explorer.capacity ? explorer.capacity * 2 : 32;
		script_explorer_row_t *rows = realloc (explorer.rows, next * sizeof (*rows));
		if (!rows)
			return false;
		explorer.rows = rows;
		explorer.capacity = next;
	}
	char *copy = malloc (length + 1);
	if (!copy)
		return false;
	memcpy (copy, path, length);
	copy[length] = 0;
	const char *slash = strrchr (copy, '/');
	const char *name = slash ? slash + 1 : copy;
	if (!depth)
		name = quakec ? (ws.custom ? "QuakeC" : "QuakeC / Bundled") : "Scripts";
	const bool expanded = folder && (*explorer.filter || ((!depth) != (ToggledFolder (copy, quakec) < explorer.toggle_count)));
	explorer.rows[explorer.count++] = (script_explorer_row_t){copy, name, depth, folder, expanded, quakec};
	return true;
}
static void ExplorerGroup (char *const *files, size_t count, bool quakec)
{
	/* Sorted paths visit the members of a folder consecutively. Keep the
	 * ancestor rows of the last visible path so each folder is drawn once. */
	size_t parents[MAX_OSPATH / 2 + 2];
	size_t levels = 0;
	const char *root = quakec ? "" : "scripts";
	if (!*explorer.filter)
	{
		if (!AppendExplorerRow (root, strlen (root), 0, true, quakec) || !explorer.rows[explorer.count - 1].expanded)
			return;
		levels = 1;
	}
	for (size_t i = 0; i < count; ++i)
	{
		const char *path = files[i];
		if (*explorer.filter && !q_strcasestr (path, explorer.filter))
			continue;
		if (!levels)
		{
			if (!AppendExplorerRow (root, strlen (root), 0, true, quakec))
				return;
			levels = 1;
		}
		const char *slash = strchr (path + (quakec ? 0 : sizeof ("scripts/") - 1), '/');
		size_t depth = 1;
		for (; slash && depth < countof (parents); ++depth, slash = strchr (slash + 1, '/'))
		{
			const size_t length = (size_t)(slash - path);
			if (depth >= levels || strlen (explorer.rows[parents[depth]].path) != length ||
				strncmp (explorer.rows[parents[depth]].path, path, length))
			{
				parents[depth] = explorer.count;
				levels = depth + 1;
				if (!AppendExplorerRow (path, length, (int)depth, true, quakec))
					return;
			}
			if (!explorer.rows[parents[depth]].expanded)
				break;
		}
		if (!slash && !AppendExplorerRow (path, strlen (path), (int)depth, false, quakec))
			return;
	}
}
const script_explorer_row_t *Workspace_ExplorerRows (const char *filter, size_t *count)
{
	if (!filter)
		filter = "";
	if (explorer.dirty || strcmp (explorer.filter, filter))
	{
		q_strlcpy (explorer.filter, filter, sizeof (explorer.filter));
		ClearExplorerRows ();
		ExplorerGroup (ws.scripts, ws.script_count, false);
		/* Display alphabetically without changing compilation order. */
		char **files = ws.custom && ws.project.count ? malloc (ws.project.count * sizeof (*files)) : NULL;
		if (files)
		{
			memcpy (files, ws.project.files, ws.project.count * sizeof (*files));
			qsort (files, ws.project.count, sizeof (*files), CompareFiles);
		}
		ExplorerGroup (files, files ? ws.project.count : 0, true);
		free (files);
		explorer.dirty = false;
	}
	if (count)
		*count = explorer.count;
	return explorer.rows;
}
/* A failed selection never destroys a working index or its open files. */
static bool LoadSources (const char *dir, bool selecting)
{
	editor_project_t next = {0};
	char			 error[sizeof (ws.message)];
	if (!EditorProject_Load (&next, dir, error, sizeof (error)))
		return Message ("%s", error);
	char					  **disk = calloc (next.count + 1, sizeof (*disk));
	editor_completion_source_t *sources = calloc (next.count + 1, sizeof (*sources));
	if (!disk || !sources)
	{
		Message ("Out of memory indexing project");
		goto fail;
	}
	for (size_t i = 0; i < next.count; i++)
	{
		char path[MAX_OSPATH];
		if (!Path (path, next.directory, next.files[i]) || !(disk[i] = ReadText (path)))
		{
			Message ("Cannot read %s", next.files[i]);
			goto fail;
		}
		if (selecting && !EditorProject_CheckSource (next.files[i], disk[i], ws.message, sizeof (ws.message)))
			goto fail;
		sources[i].path = next.files[i];
	}
	FreeSources ();
	ws.project = next;
	ws.sources = sources;
	ws.disk = disk;
	return true;
fail:
	if (disk)
		for (size_t i = 0; i < next.count; i++)
			free (disk[i]);
	free (disk);
	free (sources);
	EditorProject_Free (&next);
	return false;
}
static bool Preference (char *path)
{
	return Path (path, ws.game, "quiver-editor-project.txt");
}
static bool ResolveProject (char *dir, const char *name)
{
	if (name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':'))
	{
		if (q_strlcpy (dir, name, MAX_OSPATH) >= MAX_OSPATH)
			return false;
	}
	else if (!Path (dir, ws.game, name))
		return false;
	for (char *p = dir; *p; p++)
		if (*p == '\\')
			*p = '/';
	char *last = strrchr (dir, '/');
	if (last && !strcmp (last + 1, "progs.src"))
		*last = 0;
	return true;
}
void EditorScripts_EnterGame (void)
{
	if (!strcmp (ws.game, com_gamedir))
		return;
	EditorScripts_Shutdown ();
	q_strlcpy (ws.game, com_gamedir, sizeof (ws.game));
	char path[MAX_OSPATH];
	if (EditorTools_GetSelfPath (host_parms->argv[0], path, sizeof (path)))
	{
		for (char *p = path; *p; p++)
			if (*p == '\\')
				*p = '/';
		char *base = strrchr (path, '/');
		if (base)
		{
			*base = 0;
			Path (ws.bundled, path, "id1-quakec");
		}
	}
	char *dir = Preference (path) ? ReadText (path) : NULL;
	if (dir && *dir)
	{
		dir[strcspn (dir, "\r\n")] = 0;
		ws.custom = *dir != 0;
		if (ws.custom && !ResolveProject (ws.directory, dir))
			ws.directory[0] = 0;
	}
	free (dir);
}
bool Workspace_Project (const char *name, bool create)
{
	char dir[MAX_OSPATH], pref[MAX_OSPATH];
	if (!Preference (pref))
		return Message ("Project path too long");
	if (create)
	{
		if (!Path (dir, ws.game, "src"))
			return Message ("Game path too long");
	}
	else if (!name || !*name)
		q_strlcpy (dir, ws.bundled, sizeof (dir));
	else if (strpbrk (name, "\r\n") || !ResolveProject (dir, name))
		return Message ("Invalid project path");
	for (int i = 0; i < ws.count; i++)
		if (!ws.tabs[i]->world_language && Unsaved (ws.tabs[i]))
			return Message ("Save or close %s before switching projects", ws.tabs[i]->relative);
	if (create && !EditorProject_Create (ws.bundled, dir, ws.message, sizeof (ws.message)))
		return false;
	if (create || (name && *name))
	{
		char manifest[MAX_OSPATH], original[MAX_OSPATH];
		if (!Path (manifest, dir, "progs.src") || !Path (original, ws.bundled, "progs.src"))
			return Message ("Project path too long");
		FILE *a = Sys_fopen (manifest, "rb"), *b = Sys_fopen (original, "rb");
		bool  bundled = a && b && Sys_SameFile (a, b);
		if (a)
			fclose (a);
		if (b)
			fclose (b);
		if (bundled)
			return Message ("Use New to make an editable copy of the bundled game code.");
	}
	if (!LoadSources (dir, true))
		return false;
	for (int i = ws.count - 1; i >= 0; i--)
		if (!ws.tabs[i]->world_language)
		{
			ws.selected = i;
			Workspace_Close ();
		}
	ws.custom = create || (name && *name);
	q_strlcpy (ws.directory, ws.custom ? dir : "", sizeof (ws.directory));
	ws.match_count = 0;
	ws.stale = true;
	ws.diagnostic[0] = 0;
	/* Keep the default src/ and other local projects portable with the mod. */
	const char *location = ws.directory;
	size_t root = strlen (ws.game);
	if (!strncmp (location, ws.game, root) && location[root] == '/')
		location += root + 1;
	else if (!strcmp (location, ws.game))
		location = ".";
	if (!WriteText (pref, location, false))
		Message ("Project opened for this session only. Could not save the preference.");
	else
		Message ("%s · %zu source files", ws.custom ? dir : "Bundled QuakeC", ws.project.count);
	return true;
}
static int SourceIndex (const char *relative)
{
	for (size_t i = 0; i < ws.project.count; i++)
		if (!strcmp (relative, ws.project.files[i]))
			return (int)i;
	return -1;
}
static bool QuakeC (const char *name)
{
	const char *ext = strrchr (name, '.');
	return ext && (!q_strcasecmp (ext, ".qc") || !q_strcasecmp (ext, ".qh"));
}
bool Workspace_Open (const char *name, bool create)
{
	char full[MAX_OSPATH];
	bool qc = QuakeC (name);
	if (!qc && (!*name || !Workspace_ValidScriptPath (name)))
		return Message ("Choose a relative .qs path with letters, digits, dots, hyphens or underscores.");
	if (*name == '/' || strstr (name, "..") || strpbrk (name, "\\:\r\n") || strstr (name, "//") || !strncmp (name, "./", 2) || strstr (name, "/./"))
		return Message ("Enter a relative script path");
	bool member = qc && ws.custom && SourceIndex (name) >= 0;
	if (!Path (full, member ? ws.project.directory : ws.game, name))
		return Message ("File path too long");
	int found = FindTab (full);
	if (found < 0)
	{
		char *text = ReadText (full);
		bool  fresh = !text;
		if (fresh && (!create || qc || Sys_FileType (full) != FS_ENT_NONE))
			return Message ("Cannot read %s", name);
		script_tab_t *tab = calloc (1, sizeof (*tab));
		if (!tab || !EditorDoc_Init (&tab->doc, text ? text : ""))
		{
			free (tab);
			free (text);
			return Message ("Cannot allocate script document");
		}
		tab->saved_text = text;
		script_tab_t **tabs = realloc (ws.tabs, (ws.count + 1) * sizeof (*ws.tabs));
		if (!tabs)
		{
			FreeTab (tab);
			return Message ("Cannot allocate tab");
		}
		ws.tabs = tabs;
		q_strlcpy (tab->relative, name, sizeof (tab->relative));
		q_strlcpy (tab->path, full, sizeof (tab->path));
		tab->world_language = !qc;
		tab->is_new = fresh;
		found = ws.count++;
		ws.tabs[found] = tab;
	}
	ws.selected = found;
	ws.match_count = 0;
	Message (qc && !member ? "%s (outside active project)" : "%s", name);
	return true;
}
void EditorScripts_Show (void)
{
	EditorScripts_EnterGame ();
	EditorUI_CancelDrag ();
	ws.active = true;
	ws.dragging = false;
	ws.match_count = 0;
	Workspace_Scan ();
	if (!ws.count && *Workspace_World ())
		Workspace_Open (Workspace_World (), false);
	const bool loaded = LoadSources (ws.custom ? ws.directory : ws.bundled, false);
	if (IN_GamepadInputActive ())
		EditorScripts_FocusExplorer ();
	if (!loaded)
		return;
	if (!ws.count)
		Message ("Open a script or choose a QuakeC project");
}
static bool Participates (const script_tab_t *tab)
{
	if (tab->world_language)
		return !strcmp (tab->relative, ws.build_world);
	char path[MAX_OSPATH];
	return ws.custom && SourceIndex (tab->relative) >= 0 && Path (path, ws.project.directory, tab->relative) && !strcmp (tab->path, path);
}
void Workspace_Close (void)
{
	script_tab_t *t = Workspace_Tab ();
	if (!t)
		return;
	if (Participates (t) && Unsaved (t))
		ws.stale = true;
	bool refresh = t->world_language && !strcmp (Workspace_World (), t->relative);
	FreeTab (t);
	--ws.count;
	memmove (ws.tabs + ws.selected, ws.tabs + ws.selected + 1, (ws.count - ws.selected) * sizeof (*ws.tabs));
	ws.selected = q_max (0, q_min (ws.selected, ws.count - 1));
	ws.match_count = 0;
	if (refresh)
		Workspace_RefreshInspector ();
}
bool Workspace_Save (void)
{
	script_tab_t *t = Workspace_Tab ();
	if (!t)
		return false;
	if (!Unsaved (t))
	{
		Message ("Already saved %s", t->relative);
		return true;
	}
	if (!t->is_new)
	{
		char *disk = ReadText (t->path);
		bool  conflict = !disk || strcmp (disk, t->saved_text);
		free (disk);
		if (conflict)
			return Message ("File changed on disk. Copy your edits before re-opening %s", t->relative);
	}
	char *copy = malloc (t->doc.length + 1);
	if (!copy)
		return Message ("Out of memory saving script");
	memcpy (copy, t->doc.text, t->doc.length + 1);
	if (!Parents (t->path) || !WriteText (t->path, t->doc.text, t->is_new))
	{
		free (copy);
		return Message ("Save failed. Check permissions or an existing file at %s", t->path);
	}
	free (t->saved_text);
	t->saved_text = copy;
	EditorDoc_Saved (&t->doc);
	t->is_new = false;
	if (t->world_language)
	{
		Workspace_Scan ();
		if (!strcmp (Workspace_World (), t->relative))
			Workspace_RefreshInspector ();
	}
	else
	{
		int	  i = SourceIndex (t->relative);
		char *updated = ReadText (t->path);
		if (updated && ws.custom && i >= 0)
		{
			free (ws.disk[i]);
			ws.disk[i] = updated;
		}
		else
			free (updated);
	}
	Message ("Saved %s", t->relative);
	return true;
}
void Workspace_Edited (void)
{
	if (Workspace_Tab () && Participates (Workspace_Tab ()))
		ws.stale = true;
	ws.diagnostic[0] = 0;
}
void Workspace_Complete (bool manual)
{
	script_tab_t *tab = Workspace_Tab ();
	ws.match_count = 0;
	if (!tab)
		return;
	const editor_text_document_t *d = &tab->doc;
	const size_t				  c = d->cursor;
	if (!manual)
	{
		if (!c || d->anchor != c)
			return;
		char ch = d->text[c - 1];
		if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' ||
			  (ch == '>' && c >= 2 && d->text[c - 2] == '-')))
			return;
	}
	size_t						n = 0;
	editor_completion_source_t	current = {tab->relative, d->text};
	editor_completion_source_t *sources = ws.sources ? ws.sources : &current;
	for (; n < ws.project.count; n++)
	{
		sources[n].path = ws.project.files[n];
		char path[MAX_OSPATH];
		int	 t = Path (path, ws.project.directory, ws.project.files[n]) ? FindTab (path) : -1;
		sources[n].text = t >= 0 ? ws.tabs[t]->doc.text : ws.disk[n];
		if (t == ws.selected)
			break;
	}
	sources[n] = current;
	ws.match_count = (int)EditorCompletion_Query (sources, n + 1, n, c, ws.matches, SCRIPT_MATCHES, &ws.start, &ws.end);
	if (!manual && ws.match_count == 1 && ws.end - ws.start == strlen (ws.matches[0].name) &&
		!strncmp (d->text + ws.start, ws.matches[0].name, ws.end - ws.start))
		ws.match_count = 0;
	ws.choice = ws.first_choice = 0;
}

/* Disk changes to an unmodified tab should not produce a playtest that
 * disagrees with the editor. Keep dirty buffers until an explicit save. */
static bool RefreshCleanTab (script_tab_t *tab, const char *data)
{
	if (Unsaved (tab) || !strcmp (tab->saved_text, data))
		return true;
	char				  *copy = malloc (strlen (data) + 1);
	editor_text_document_t next;
	if (!copy || !EditorDoc_Init (&next, data))
	{
		free (copy);
		return false;
	}
	strcpy (copy, data);
	size_t row, col;
	EditorDoc_Position (&tab->doc, tab->doc.cursor, &row, &col);
	next.anchor = next.cursor = EditorDoc_Offset (&next, row, col);
	EditorDoc_Free (&tab->doc);
	free (tab->saved_text);
	tab->saved_text = copy;
	tab->doc = next;
	tab->top = q_min (tab->top, (int)EditorDoc_Lines (&next) - 1);
	tab->left = 0;
	ws.match_count = 0;
	return true;
}
/* Take the snapshot before QBSP starts. The script stage can run many seconds
 * later and must not pick up an unrelated revision from an editor tab. */
qboolean EditorScripts_Snapshot (const char *world, const char *script_path, const char *qc_dir, char *error, size_t size)
{
	EditorScripts_DropSnapshot ();
	ws.stale = false;
	ws.diagnostic[0] = ws.partial[0] = 0;
	q_strlcpy (ws.build_world, world, sizeof (ws.build_world));
	if (!LoadSources (ws.custom ? ws.directory : ws.bundled, false))
	{
		q_strlcpy (error, ws.message, size);
		return false;
	}
	if (*world)
	{
		char file[MAX_OSPATH], *data = NULL;
		if (!Path (file, ws.game, world))
		{
			q_strlcpy (error, "World script path too long", size);
			return false;
		}
		int			  i = FindTab (file);
		script_tab_t *tab = i >= 0 ? ws.tabs[i] : NULL;
		const char	 *text = tab && Unsaved (tab) ? tab->doc.text : (data = ReadText (file));
		bool		  ok = text && (!tab || RefreshCleanTab (tab, text)) && WriteText (script_path, text, true);
		if (ok)
			q_strlcpy (snapshot.world, script_path, sizeof (snapshot.world));
		free (data);
		if (!ok)
		{
			q_snprintf (error, size, "Could not snapshot world script %s", world);
			return false;
		}
	}
	const char **inputs = calloc (ws.project.count + 1, sizeof (*inputs));
	if (!inputs)
	{
		q_strlcpy (error, "Out of memory preparing game code", size);
		return false;
	}
	for (size_t i = 0; i < ws.project.count; i++)
	{
		char path[MAX_OSPATH];
		int	 t = Path (path, ws.project.directory, ws.project.files[i]) ? FindTab (path) : -1;
		if (t >= 0 && !RefreshCleanTab (ws.tabs[t], ws.disk[i]))
		{
			free (inputs);
			q_snprintf (error, size, "Cannot refresh %s", ws.project.files[i]);
			return false;
		}
		inputs[i] = t < 0 ? ws.disk[i] : ws.tabs[t]->doc.text;
	}
	bool ok = EditorProject_Snapshot (&ws.project, qc_dir, inputs, error, size);
	free (inputs);
	if (!ok)
		return false;
	if (!EditorProject_Load (&snapshot.project, qc_dir, error, size))
	{
		EditorProject_DiscardSnapshot (&ws.project, qc_dir);
		return false;
	}
	q_strlcpy (snapshot.sources, qc_dir, sizeof (snapshot.sources));
	if (*world)
	{
		char package[MAX_OSPATH];
		q_strlcpy (package, script_path, sizeof (package));
		char *base = strrchr (package, '/');
		if (base)
		{
			*base = 0;
			if (!Path (snapshot.generated, package, "quiverscript/generated.qc"))
				*snapshot.generated = 0;
		}
	}
	return true;
}
/* Files may also change outside Quiver while the compilers run. Compare the
 * effective inputs once, just before launch. Saving an unchanged dirty buffer
 * during the build is fine. Changing the order in progs.src is significant. */
static bool MatchesSnapshot (const char *path, const char *frozen)
{
	int			i = FindTab (path);
	char	   *disk = NULL, *copy = ReadText (frozen);
	const char *text = i >= 0 && Unsaved (ws.tabs[i]) ? ws.tabs[i]->doc.text : (disk = ReadText (path));
	bool		equal = copy && text && !strcmp (text, copy);
	free (copy);
	free (disk);
	return equal;
}
qboolean EditorScripts_Outdated (qboolean before_launch)
{
	if (ws.stale || !before_launch)
		return ws.stale;
	char path[MAX_OSPATH], frozen[MAX_OSPATH];
	if (*ws.build_world && (!Path (path, ws.game, ws.build_world) || !MatchesSnapshot (path, snapshot.world)))
		return true;
	editor_project_t current = {0};
	if (!EditorProject_Load (&current, ws.custom ? ws.directory : ws.bundled, NULL, 0))
		return true;
	bool same = current.count == snapshot.project.count;
	for (size_t i = 0; same && i < current.count; i++)
	{
		const char *name = current.files[i];
		same = !strcmp (name, snapshot.project.files[i]) && Path (path, current.directory, name) && Path (frozen, snapshot.sources, name) &&
			   MatchesSnapshot (path, frozen);
	}
	EditorProject_Free (&current);
	return !same;
}

/* Process output arrives in arbitrary chunks. Map temporary paths to the
 * source that owns the error, preserving the relative directory. */
static void DiagnosticLine (char *line)
{
	for (char *p = line; *p; p++)
		if (*p == '\\')
			*p = '/';
	const char *found = NULL, *source = NULL;
	if (*ws.build_world && ((found = strstr (line, "project.qs:")) || (found = strstr (line, "quiverscript_generated.qc:"))))
		source = ws.build_world;
	else
		for (size_t i = 0; i < snapshot.project.count; i++)
		{
			const char *name = snapshot.project.files[i];
			const char *at = strstr (line, name);
			if (at && at[strlen (name)] == ':' && (!source || strlen (name) > strlen (source)))
			{
				found = at;
				source = name;
			}
		}
	if (!source)
		return;
	const char *where = strchr (found, ':');
	if (!where || where[1] < '0' || where[1] > '9')
		return;
	if (!*ws.diagnostic || (!strstr (ws.diagnostic, "error") && strstr (where, "error")))
		q_snprintf (ws.diagnostic, sizeof (ws.diagnostic), "%s%s", source, where);
}
void EditorScripts_Diagnostics (const char *output)
{
	size_t n = strlen (ws.partial);
	while (*output)
	{
		char c = *output++;
		if (c == '\n' || c == '\r')
		{
			ws.partial[n] = 0;
			DiagnosticLine (ws.partial);
			n = 0;
		}
		else if (n + 1 < sizeof (ws.partial))
			ws.partial[n++] = c;
	}
	ws.partial[n] = 0;
}
