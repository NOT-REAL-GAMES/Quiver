/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Documents and project selection survive changes of workspace and playtests. */
#include "quakedef.h"
#include "editor_ui.h"
#include "editor.h"
#include "editor_scripts.h"
#include "editor_workspace.h"
#include "editor_tools.h"
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

script_workspace_t workspace;
#define ws workspace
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
	for (size_t i = 0; i < ws.script_count; i++)
		free (ws.scripts[i]);
	free (ws.scripts);
	ws.scripts = NULL;
	ws.script_count = 0;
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
	EditorScripts_DropSnapshot ();
	FreeSources ();
	ClearList ();
	for (int i = 0; i < ws.count; i++)
		FreeTab (ws.tabs[i]);
	free (ws.tabs);
	EditorDoc_Free (&ws.field);
	memset (&ws, 0, sizeof (ws));
}
static int CompareFiles (const void *a, const void *b)
{
	return strcmp (*(char *const *)a, *(char *const *)b);
}
void Workspace_Scan (void)
{
	ClearList ();
	ws.tree_scroll = 0;
	char dir[MAX_OSPATH];
	if (!Path (dir, ws.game, "scripts"))
		return;
	for (findfile_t *f = Sys_FindFirst (dir, "qs"); f; f = Sys_FindNext (f))
	{
		if (f->attribs & FA_DIRECTORY)
			continue;
		if (!strncmp (Workspace_World (), "scripts/", 8) && !strcmp (Workspace_World () + 8, f->name))
			continue;
		size_t size = strlen (f->name) + 9;
		char  *item = malloc (size);
		if (!item)
			continue;
		char **items = realloc (ws.scripts, (ws.script_count + 1) * sizeof (*items));
		if (!items)
		{
			free (item);
			continue;
		}
		ws.scripts = items;
		q_snprintf (item, size, "scripts/%s", f->name);
		ws.scripts[ws.script_count++] = item;
	}
	if (ws.script_count > 1)
		qsort (ws.scripts, ws.script_count, sizeof (*ws.scripts), CompareFiles);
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
	ws.tree_scroll = ws.match_count = 0;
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
	if (!LoadSources (ws.custom ? ws.directory : ws.bundled, false))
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
