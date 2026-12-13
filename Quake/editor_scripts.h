/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The map editor owns the session. Switching views does not close its documents. */
#ifndef QUIVER_EDITOR_SCRIPTS_H
#define QUIVER_EDITOR_SCRIPTS_H
void		EditorScripts_EnterGame (void);
void		EditorScripts_Shutdown (void);
void		EditorScripts_ResetExplorer (void);
void		EditorScripts_DropSnapshot (void);
void		EditorScripts_Show (void);
void		EditorScripts_ShowMap (void);
void		EditorScripts_FocusExplorer (void);
qboolean	EditorScripts_Active (void);
qboolean	EditorScripts_WantsText (void);
qboolean	EditorScripts_HasProject (void);
qboolean	EditorScripts_CanLeave (void);
qboolean	EditorScripts_CanSwitchGame (void);
void		EditorScripts_Frame (void);
void		EditorScripts_Draw (cb_context_t *cbx);
void		EditorScripts_Key (int key, qboolean down, qboolean ctrl, qboolean shift);
void		EditorScripts_Text (const char *text);
const char *EditorScripts_WorldText (const char *path);
qboolean	EditorScripts_Snapshot (const char *world, const char *script_path, const char *qc_dir, char *error, size_t size);
qboolean	EditorScripts_Outdated (qboolean before_launch);
void		EditorScripts_Diagnostics (const char *output);
void		EditorScripts_Status (const char *message);
#endif
