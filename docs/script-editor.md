# Scripts workspace

In the [map editor](map-editor.md), press `F4` or choose **View > Scripts**.
Press `F4` again to return. Quiver keeps your tabs, cursor positions and
undo history when you switch workspaces.

Each map can have one [QuiverScript](quiverscript.md) world script.
All maps in the current game or mod share one QuakeC project.
For practical scripting recipes, see [Writing QuiverScript](quiverscript-guide.md).

## Project explorer

**Files** shows the map's assigned world script, the folder tree under the
game's `scripts/` directory, and the sources in the active custom QuakeC
project. Select a folder to expand or collapse it. Filtering matches
file paths as you type and shows the folders containing matches.

**Outline** lists declarations in the current tab, including unsaved
edits. Filter by symbol name or kind, and select a match to jump to it.
For HLD, open `scripts/gus.qs`, switch to **Outline**, and filter for
`ShootablePadlock`.

| Controller | Action |
| --- | --- |
| L1 / LB | Focus Files |
| R1 / RB | Focus Outline |
| D-pad | Move between rows or navigate folders |
| A | Open a file or folder, jump to a declaration, or accept the filter |
| X | Edit the filter in the current pane |
| B | Cancel filtering or return to the code |
| Y in Files | Open the QuakeC project prompt |

Click **Files** or **Outline** to switch panes with a mouse. `F6`
moves keyboard focus between the explorer and the code. `Ctrl+F` edits
the filter in the current pane.

## Try a world script

1. Press `Ctrl+O` and enter `scripts/test_lights.qs`. A new path opens
   an empty tab. Quiver creates the file when you save.
2. Add this function to dim the lights when the map starts. With the
   bundled game code, type `lightst` and press `Tab` to complete the name.

   ```c
   void quiver_map_start() {
       lightstyle(0, "g");
   }
   ```

3. Click **Set as world**. The **World script** row on the left shows
   which file the map uses. Opening another tab leaves that choice intact.
4. Press `F9` to playtest. Press `F9` in the playtest window to return.
5. To keep both changes, press `Ctrl+S` in the script tab, then `F4` and
   `Ctrl+S` in the map. The map stores the script path.

Use `Ctrl+O` for other game-relative script paths.
To detach a script, clear **World script (.qs)** in the map's Properties
inspector and press `Enter`.

## QuakeC projects

In **Files**, choose **New** to copy the bundled id1 code
into the current game's `src/` folder. That folder must not already exist.
For an existing project, choose **Open...** (`Ctrl+Shift+O`) and enter
the absolute or game-relative path to `progs.src`.

Click a listed file to edit it, or enter its project-relative path with
`Ctrl+O`. Save or close modified QuakeC tabs before switching projects.
Quiver remembers the selection in `quiver-editor-project.txt` in the
game folder. **Use bundled instead** clears the selection and leaves
your project files in place.

### Project format

Use a classic `progs.src` file list. The first entry names a `.dat` output.
Each following entry names a `.qc` or `.qh` file in compilation order.
Use quotes around paths containing spaces.

```text
../progs.dat
defs.qc
shared/events.qh
"entities/sliding doors.qc"
```

Each source must be a regular file under the project folder. Duplicate
entries, links, absolute source paths and `..` in source paths are rejected.
Add files to the list on disk. The builder supports numeric builtin
declarations such as `#2`. It rejects preprocessor directives such as
`#include`, `#define` and `#if`. The build destination overrides the
manifest's output path.

## Editing and completion

Type a name or press `Ctrl+Space` to see matches at the cursor. The list
shows types and the selected declaration or function signature. Use
the up and down arrows or mouse wheel to choose. Click a row or press
`Tab` or `Enter` to replace the current identifier. Quiver inserts the
name alone so you can also refer to a function without calling it.
`Esc` dismisses the list.

Suggestions use declarations visible at the cursor, including unsaved
edits. Quiver reads the project in file order, followed by the active
`.qs` file. Try `self.or` for `origin` in id1,
`position_` for the parts of a vector named `position`, or
`door->NodeJoint.` for QuiverScript component fields such as `lower`
and `upper`. Completion stays off in comments and literals. The compiler
checks types during the build.

| Keys | Action in Scripts |
| --- | --- |
| `Ctrl+O` or `Ctrl+N` | Open a file or create a `.qs` tab |
| `Ctrl+Tab` or `Ctrl+Shift+Tab` | Switch to the next or previous tab |
| `Ctrl+S` or `Ctrl+W` | Save or close the active tab |
| `Ctrl+Z`, `Ctrl+Y` or `Ctrl+Shift+Z` | Undo or redo in this tab |

A gold mark on a tab means it has unsaved changes. Closing that tab
offers **Save**, **Discard** and **Cancel**. If another program changes
the file, Quiver refuses to overwrite it. Copy your edits somewhere safe
before closing and reopening the file.

## Playtesting

`F9` uses the map's assigned world script and the selected project's
listed files. Quiver takes a snapshot when you press the key, including
unsaved edits to those files. Your source files and the active game's
`progs.dat` stay untouched.

| Selected project | World script | What runs |
| --- | --- | --- |
| None | None | The current game's compiled code in the editor window |
| None | Assigned | Bundled id1 plus the world script |
| Custom | None | The selected QuakeC project |
| Custom | Assigned | The selected project plus the world script |

The last three cases build a separate package and launch a second window.
If a source changes during compilation, Quiver discards the build.
Press `F9` again to retry. For errors, click a file and line number in
the Scripts status bar to jump to the source. Press `Shift+Esc` for
the full compiler output.

For standalone builds, see [Building](quiverscript.md#building).
