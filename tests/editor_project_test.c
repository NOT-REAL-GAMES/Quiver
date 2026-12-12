/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "editor_project.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define Mkdir(path) _mkdir (path)
#define Rmdir _rmdir
#define Chdir _chdir
#define Pid _getpid
#else
#include <sys/stat.h>
#include <unistd.h>
#define Mkdir(path) mkdir (path, 0755)
#define Rmdir rmdir
#define Chdir chdir
#define Pid getpid
#endif

static char error[1024];

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "%d: %s failed (%s)\n", __LINE__, #expr, error); exit (1); } } while (0)

static void Put (const char *path, const char *text)
{
	FILE *f = fopen (path, "wb");
	CHECK (f && fputs (text, f) >= 0 && !fclose (f));
}

static void Expect (const char *path, const char *text)
{
	char data[256];
	FILE *f = fopen (path, "rb");
	CHECK (f && fread (data, 1, sizeof (data), f) == strlen (text));
	CHECK (!memcmp (text, data, strlen (text)) && !fclose (f));
}

static void Invalid (editor_project_t *project, const char *manifest, const char *diagnostic)
{
	Put ("src/progs.src", manifest);
	CHECK (!EditorProject_Load (project, "src", error, sizeof (error)));
	CHECK (strstr (error, diagnostic));
	CHECK (project->count == 3 && !strcmp (project->files[0], "a/shared.qc"));
}

int main (int argc, char **argv)
{
	char root[128], created[160];
	editor_project_t project = {0};
	CHECK (argc == 2);
	snprintf (root, sizeof (root), "editor-project-%ld", (long)Pid ());
	snprintf (created, sizeof (created), "%s/new", root);
	CHECK (Mkdir (root) == 0);
	CHECK (EditorProject_Create (argv[1], created, error, sizeof (error)));
	CHECK (!EditorProject_Create (argv[1], created, error, sizeof (error)));
	CHECK (!Chdir (root));
	CHECK (EditorProject_Load (&project, "new", error, sizeof (error)));
	CHECK (project.count > 20 && !strcmp (project.files[0], "defs.qc"));
	FILE *license = fopen ("new/LICENSE", "rb");
	CHECK (license && fgetc (license) != EOF && !fclose (license));
	CHECK (!remove ("new/LICENSE"));
	EditorProject_DiscardSnapshot (&project, "new");

	CHECK (!Mkdir ("src") && !Mkdir ("src/a") && !Mkdir ("src/b") && !Mkdir ("src/b/nested"));
	const char *manifest = "// ignored\r\n../progs.dat\r\n./a/shared.qc /* then */ \"b/nested/shared.qc\"\r\n\"b\\a file.qh\" // end";
	Put ("src/progs.src", manifest);
	Put ("src/a/shared.qc", "void() f = #123; // #include\r\n");
	Put ("src/b/nested/shared.qc", "float saved;\n");
	Put ("src/b/a file.qh", "float removed;\n");
	CHECK (EditorProject_Load (&project, "src", error, sizeof (error)));
	CHECK (project.count == 3 && !strcmp (project.directory, "src"));
	CHECK (!strcmp (project.files[0], "a/shared.qc") && !strcmp (project.files[1], "b/nested/shared.qc") &&
		   !strcmp (project.files[2], "b/a file.qh"));
	const char *overrides[] = {NULL, "string s = \"#include\"; /* #pragma */\n", ""};
	CHECK (EditorProject_Snapshot (&project, "snap", overrides, error, sizeof (error)));
	CHECK (!EditorProject_Snapshot (&project, "snap", NULL, error, sizeof (error)));
	Expect ("snap/a/shared.qc", "void() f = #123; // #include\r\n");
	Expect ("snap/b/nested/shared.qc", overrides[1]);
	Expect ("snap/b/a file.qh", "");
	Expect ("src/progs.src", manifest);
	Expect ("src/b/nested/shared.qc", "float saved;\n");
	editor_project_t snapshot = {0};
	CHECK (EditorProject_Load (&snapshot, "snap", error, sizeof (error)));
	CHECK (snapshot.count == project.count);
	for (size_t i = 0; i < project.count; ++i) CHECK (!strcmp (snapshot.files[i], project.files[i]));
	EditorProject_Free (&snapshot);
	EditorProject_DiscardSnapshot (&project, "snap");
	overrides[1] = "// One\n#include \"other.qc\"\n";
	CHECK (!EditorProject_Snapshot (&project, "snap", overrides, error, sizeof (error)));
	CHECK (strstr (error, "b/nested/shared.qc:2:"));
	CHECK (EditorProject_Snapshot (&project, "snap", NULL, error, sizeof (error)));
	Expect ("snap/b/nested/shared.qc", "float saved;\n");
	EditorProject_DiscardSnapshot (&project, "snap");

	Invalid (&project, "progs.dat\n", "No QuakeC");
	Invalid (&project, "a/shared.qc\n", "output");
	Invalid (&project, "progs.dat\na/shared.qc\n#includelist", "progs.src:3:");
	Invalid (&project, "progs.dat\n../other.qc", "relative");
	Invalid (&project, "progs.dat\na\\..\\other.qc", "relative");
	Invalid (&project, "progs.dat\n/other.qc", "relative");
	Invalid (&project, "progs.dat\nC:\\other.qc", "relative");
	Invalid (&project, "progs.dat\nmissing.qc", "missing.qc");
	Invalid (&project, "progs.dat\na/shared.qc ./a/shared.qc", "Duplicate");
	Invalid (&project, "progs.dat\n\"a/shared.qc", "Unterminated");
	Invalid (&project, "progs.dat\n/* unfinished", "Unterminated");

	EditorProject_DiscardSnapshot (&project, "src");
	EditorProject_Free (&project);
	CHECK (!project.count && !project.files && !project.directory);
	CHECK (!Chdir ("..") && !Rmdir (root));
	puts ("QuakeC project creation, manifests and snapshots passed");
	return 0;
}
