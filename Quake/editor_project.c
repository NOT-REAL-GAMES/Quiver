/* SPDX-License-Identifier: GPL-2.0-or-later */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "editor_project.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define MakeDir(path) _mkdir (path)
#define RemoveDir(path) _rmdir (path)
#define CompareName _stricmp
#else
#include <strings.h>
#include <unistd.h>
#define MakeDir(path) mkdir (path, 0755)
#define RemoveDir(path) rmdir (path)
#define CompareName strcasecmp
#endif

#define PATH_CAP 4096

typedef struct
{
	char  *text;
	size_t size;
} diagnostic_t;

static bool Fail (diagnostic_t error, const char *format, ...)
{
	va_list args;
	va_start (args, format);
	if (error.text && error.size) vsnprintf (error.text, error.size, format, args);
	va_end (args);
	return false;
}

static char *Duplicate (const char *text)
{
	size_t len = strlen (text) + 1;
	char *copy = malloc (len);
	if (copy) memcpy (copy, text, len);
	return copy;
}

static bool Path (char path[PATH_CAP], const char *dir, const char *name, diagnostic_t error)
{
	int n = snprintf (path, PATH_CAP, "%s/%s", dir, name);
	return (n >= 0 && n < PATH_CAP) || Fail (error, "Project path too long: %s/%s", dir, name);
}

/* The chosen directory can be a link. Below it, check every component so a
 * source entry cannot send reads or edits outside the project. */
static bool Regular (char path[PATH_CAP], const char *dir, const char *name, diagnostic_t error)
{
	if (!Path (path, dir, name, error)) return false;
	char *part = path + strlen (dir) + 1;
	for (;;)
	{
		char *slash = strchr (part, '/');
		if (slash) *slash = 0;
#ifdef _WIN32
		DWORD attr = GetFileAttributesA (path);
		if (attr == INVALID_FILE_ATTRIBUTES) return Fail (error, "Cannot open %s (Windows error %lu)", path, GetLastError ());
		if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) || (!!(attr & FILE_ATTRIBUTE_DIRECTORY) != !!slash))
#else
		struct stat st;
		if (lstat (path, &st)) return Fail (error, "Cannot open %s: %s", path, strerror (errno));
		if (!(slash ? S_ISDIR (st.st_mode) : S_ISREG (st.st_mode)))
#endif
			return Fail (error, "Expected a regular project %s at %s (no links)", slash ? "directory" : "file", path);
		if (!slash) return true;
		*slash = '/';
		part = slash + 1;
	}
}

static char *ReadText (const char *dir, const char *name, diagnostic_t error)
{
	char path[PATH_CAP];
	if (!Regular (path, dir, name, error)) return NULL;
	FILE *f = fopen (path, "rb");
	long length;
	char *text = NULL;
	if (f && !fseek (f, 0, SEEK_END) && (length = ftell (f)) >= 0 && length <= 16 * 1024 * 1024 &&
		!fseek (f, 0, SEEK_SET) && (text = malloc ((size_t)length + 1)) &&
		fread (text, 1, (size_t)length, f) == (size_t)length && !memchr (text, 0, (size_t)length))
		text[length] = 0;
	else
	{
		Fail (error, "Cannot read %s as text (maximum 16 MiB)", path);
		free (text);
		text = NULL;
	}
	if (f) fclose (f);
	return text;
}

void EditorProject_Free (editor_project_t *project)
{
	if (!project) return;
	for (size_t i = 0; i < project->count; ++i) free (project->files[i]);
	free (project->files);
	free (project->directory);
	*project = (editor_project_t){0};
}

static bool SourcePath (char *name)
{
	for (char *p = name; *p; ++p)
	{
		if (*p == '\\') *p = '/';
		if (iscntrl ((unsigned char)*p) || strchr (":*?\"<>|#", *p)) return false;
	}
	if (*name == '/' || *name == '-') return false;
	char *part = name;
	for (;;)
	{
		char *slash = strchr (part, '/');
		size_t n = slash ? (size_t)(slash - part) : strlen (part);
		if (slash && n == 1 && part[0] == '.')
		{
			memmove (part, slash + 1, strlen (slash + 1) + 1);
			continue;
		}
		if (!n || part[n - 1] == '.' || part[n - 1] == ' ') return false;
		if (!slash) break;
		part = slash + 1;
	}
	const char *ext = strrchr (part, '.');
	return ext && ext != part && (!CompareName (ext, ".qc") || !CompareName (ext, ".qh"));
}

/* Classic progs.src is a whitespace-separated list with an output name
 * first. The compiler's output is always chosen by the build, never by the
 * project. Quoted filenames can contain spaces. */
static bool Parse (editor_project_t *project, const char *text, diagnostic_t error)
{
	const char *p = text;
	int line = 1;
	bool output = false;
	size_t capacity = 0;
	if (!strncmp (p, "\xef\xbb\xbf", 3)) p += 3;
	while (*p)
	{
		if (isspace ((unsigned char)*p))
		{
			if (*p++ == '\n') ++line;
			continue;
		}
		if (p[0] == '/' && p[1] == '/')
		{
			p += strcspn (p, "\r\n");
			continue;
		}
		if (p[0] == '/' && p[1] == '*')
		{
			p += 2;
			while (*p && !(p[0] == '*' && p[1] == '/'))
				if (*p++ == '\n') ++line;
			if (!*p) return Fail (error, "progs.src:%d: Unterminated comment", line);
			p += 2;
			continue;
		}
		if (*p == '#' || *p == '$' || *p == '-')
			return Fail (error, "progs.src:%d: Unsupported directive, expected a file list", line);
		bool quoted = *p == '"';
		if (quoted) ++p;
		const char *start = p;
		if (quoted)
		{
			p += strcspn (p, "\"\r\n");
			if (*p != '"') return Fail (error, "progs.src:%d: Unterminated filename", line);
		}
		else
			while (*p && !isspace ((unsigned char)*p) && !(p[0] == '/' && (p[1] == '/' || p[1] == '*'))) ++p;
		size_t n = (size_t)(p - start);
		char name[1024];
		if (!n || n >= sizeof (name)) return Fail (error, "progs.src:%d: Empty or overlong filename", line);
		memcpy (name, start, n);
		name[n] = 0;
		if (quoted) ++p;
		if (!output)
		{
			if (n <= 4 || CompareName (name + n - 4, ".dat")) return Fail (error, "progs.src:%d: Expected an output .dat name first", line);
			output = true;
			continue;
		}
		if (!SourcePath (name)) return Fail (error, "progs.src:%d: Expected a relative .qc or .qh file within the project: %s", line, name);
		for (size_t i = 0; i < project->count; ++i)
			if (!CompareName (project->files[i], name)) return Fail (error, "progs.src:%d: Duplicate source %s", line, name);
		char path[PATH_CAP];
		if (!Regular (path, project->directory, name, error)) return false;
		if (capacity == project->count)
		{
			capacity = capacity ? capacity * 2 : 32;
			char **files = realloc (project->files, capacity * sizeof (*files));
			if (!files) return Fail (error, "Out of memory reading progs.src");
			project->files = files;
		}
		char *file = Duplicate (name);
		if (!file) return Fail (error, "Out of memory reading progs.src");
		project->files[project->count++] = file;
	}
	return project->count > 0 || Fail (error, "progs.src: No QuakeC sources listed");
}

bool EditorProject_Load (editor_project_t *project, const char *directory, char *error, size_t error_size)
{
	diagnostic_t diag = {error, error_size};
	if (error && error_size) *error = 0;
	if (!project || !directory || !*directory) return Fail (diag, "Choose a directory containing progs.src");
	char *text = ReadText (directory, "progs.src", diag);
	if (!text) return false;
	editor_project_t next = {.directory = Duplicate (directory)};
	bool ok = next.directory ? Parse (&next, text, diag) : Fail (diag, "Out of memory reading progs.src");
	free (text);
	if (!ok)
	{
		EditorProject_Free (&next);
		return false;
	}
	EditorProject_Free (project);
	*project = next;
	return true;
}

/* A snapshot contains precisely the listed files. Do not let the compiler
 * read other inputs or redirect its outputs through preprocessor directives.
 * Numeric #builtin declarations and # in strings and comments are ordinary QC. */
bool EditorProject_CheckSource (const char *name, const char *text, char *error, size_t error_size)
{
	int line = 1;
	for (const char *p = text; *p;)
	{
		if (p[0] == '/' && p[1] == '/') p += strcspn (p, "\r\n");
		else if (p[0] == '/' && p[1] == '*')
		{
			p += 2;
			while (*p && !(p[0] == '*' && p[1] == '/'))
				if (*p++ == '\n') ++line;
			if (*p) p += 2;
		}
		else if (*p == '"' || *p == '\'')
		{
			char quote = *p++;
			while (*p && *p != quote && *p != '\n')
			{
				if (*p == '\\' && p[1] && p[1] != '\n') ++p;
				++p;
			}
			if (*p == quote) ++p;
		}
		else
		{
			if (*p == '#' && !isdigit ((unsigned char)p[1]))
				return Fail ((diagnostic_t){error, error_size}, "%s:%d: Unsupported preprocessor directive. List project sources in progs.src", name, line);
			if (*p++ == '\n') ++line;
		}
	}
	return true;
}

static FILE *NewFile (const char *destination, const char *name, diagnostic_t error)
{
	char path[PATH_CAP];
	if (!Path (path, destination, name, error)) return NULL;
	for (char *p = path + strlen (destination) + 1; *p; ++p)
	{
		if (*p != '/') continue;
		*p = 0;
		if (MakeDir (path) && errno != EEXIST)
		{
			Fail (error, "Cannot create %s: %s", path, strerror (errno));
			return NULL;
		}
		*p = '/';
	}
	FILE *file = fopen (path, "wbx");
	if (!file) Fail (error, "Cannot create %s: %s", path, strerror (errno));
	return file;
}

static bool WriteText (const char *destination, const char *name, const char *text, diagnostic_t error)
{
	FILE *file = NewFile (destination, name, error);
	if (!file) return false;
	bool ok = fputs (text, file) >= 0;
	if (fclose (file)) ok = false;
	return ok || Fail (error, "Cannot write %s/%s", destination, name);
}

/* Remove just the files of our new tree and their now-empty directories.
 * The compiler also uses this after building in a private snapshot. */
void EditorProject_DiscardSnapshot (const editor_project_t *project, const char *destination)
{
	char path[PATH_CAP];
	for (size_t i = 0; i < project->count; ++i)
	{
		if (!Path (path, destination, project->files[i], (diagnostic_t){0})) continue;
		remove (path);
		char *slash;
		while ((slash = strrchr (path + strlen (destination) + 1, '/')))
		{
			*slash = 0;
			RemoveDir (path);
		}
	}
	if (Path (path, destination, "progs.src", (diagnostic_t){0})) remove (path);
	RemoveDir (destination);
}

static bool WriteTree (const editor_project_t *project, const char *destination, const char *const *overrides, bool create, diagnostic_t error)
{
	if (!project || !project->directory || !project->count || !destination || !*destination)
		return Fail (error, "Expected a loaded QuakeC project and a new directory");
	if (MakeDir (destination)) return Fail (error, "Cannot create project directory %s: %s", destination, strerror (errno));

	for (size_t i = 0; i < project->count; ++i)
	{
		const char *name = project->files[i];
		const char *text = overrides ? overrides[i] : NULL;
		char *disk = NULL;
		if (!text) text = disk = ReadText (project->directory, name, error);
		bool ok = text && EditorProject_CheckSource (name, text, error.text, error.size) && WriteText (destination, name, text, error);
		free (disk);
		if (!ok) goto failed;
	}
	if (create)
	{
		/* Preserve the bundled manifest's comments and spacing as well. */
		const char *extra[] = {"progs.src", "LICENSE"};
		for (size_t i = 0; i < 2; ++i)
		{
			char *text = ReadText (project->directory, extra[i], error);
			bool ok = text && WriteText (destination, extra[i], text, error);
			free (text);
			if (!ok) goto failed;
		}
	}
	else
	{
		FILE *manifest = NewFile (destination, "progs.src", error);
		if (!manifest) goto failed;
		fputs ("progs.dat\n", manifest);
		for (size_t i = 0; i < project->count; ++i)
			fprintf (manifest, "\"%s\"\n", project->files[i]);
		bool ok = !ferror (manifest);
		if (fclose (manifest)) ok = false;
		if (!ok)
		{
			Fail (error, "Cannot write %s/progs.src", destination);
			goto failed;
		}
	}
	return true;

failed:
	if (create)
	{
		char path[PATH_CAP];
		if (Path (path, destination, "LICENSE", (diagnostic_t){0})) remove (path);
	}
	EditorProject_DiscardSnapshot (project, destination);
	return false;
}

bool EditorProject_Snapshot (const editor_project_t *project, const char *destination, const char *const *overrides, char *error, size_t error_size)
{
	if (error && error_size) *error = 0;
	return WriteTree (project, destination, overrides, false, (diagnostic_t){error, error_size});
}

bool EditorProject_Create (const char *bundled, const char *destination, char *error, size_t error_size)
{
	editor_project_t project = {0};
	if (!EditorProject_Load (&project, bundled, error, error_size)) return false;
	bool ok = WriteTree (&project, destination, NULL, true, (diagnostic_t){error, error_size});
	EditorProject_Free (&project);
	return ok;
}
