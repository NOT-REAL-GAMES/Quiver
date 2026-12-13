/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Shared by the two halves of the Scripts workspace, not the map viewport. */
#ifndef QUIVER_EDITOR_WORKSPACE_H
#define QUIVER_EDITOR_WORKSPACE_H
#include "editor_document.h"
#include "editor_completion.h"
#include "editor_project.h"
#define SCRIPT_MATCHES 128
typedef struct
{
	editor_text_document_t doc;
	char				   path[MAX_OSPATH], relative[MAX_OSPATH];
	bool				   world_language, is_new;
	char				  *saved_text;
	int					   top, left;
} script_tab_t;
typedef enum
{
	SCRIPT_NONE,
	SCRIPT_FILE,
	SCRIPT_PROJECT,
	SCRIPT_CLOSE
} script_prompt_t;
typedef struct
{
	bool						active, custom, dragging, stale;
	char						game[MAX_OSPATH], bundled[MAX_OSPATH], directory[MAX_OSPATH];
	editor_project_t			project;
	editor_completion_source_t *sources;
	char					  **disk;
	char					  **scripts;
	size_t						script_count;
	script_tab_t			  **tabs;
	int							count, selected, first_tab;
	editor_completion_t			matches[SCRIPT_MATCHES];
	int							match_count, choice, first_choice;
	size_t						start, end;
	int							mx, my;
	script_prompt_t				prompt;
	editor_text_document_t		field;
	char						message[512], diagnostic[1024], build_world[256], partial[1024];
} script_workspace_t;
extern script_workspace_t workspace;
bool					  Workspace_ValidScriptPath (const char *path);
bool					  Workspace_CreateDirectory (const char *path);
script_tab_t			 *Workspace_Tab (void);
const char				 *Workspace_World (void);
bool					  Workspace_Project (const char *name, bool create);
bool					  Workspace_Open (const char *path, bool create);
void					  Workspace_Close (void);
bool					  Workspace_Save (void);
void					  Workspace_Edited (void);
void					  Workspace_Complete (bool manual);
void					  Workspace_Scan (void);
void					  Workspace_RefreshInspector (void);

typedef struct
{
	const char *path, *name;
	int			depth;
	bool		folder, expanded, quakec;
} script_explorer_row_t;

/* Rows are cached until the file list, filter, or folder state changes. */
const script_explorer_row_t *Workspace_ExplorerRows (const char *filter, size_t *count);
void						 Workspace_ToggleFolder (const script_explorer_row_t *row);
#endif
