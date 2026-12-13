# Writing QuiverScript

QuiverScript runs the gameplay for a map. It can turn a shot into a broken
padlock, make a character react to the player, change the lights after a
conversation, or give a whole group of objects the same behavior. It compiles
alongside the selected QuakeC project and runs on the game server during
playtest. The bundled project supplies the usual Quake entities, weapons and
functions. [Language reference](quiverscript.md)

## Get a script running

1. Open a scratch map and press `F4` or choose **View > Scripts**. Press
   `Ctrl+O` and enter `scripts/test_lights.qs`. A new path opens an empty tab.
2. Paste the following and click **Set as world**. The **World script** row
   shows which script the map will run.

   ```c
   void quiver_map_start() {
       lightstyle(0, "g");
   }
   ```

3. Press `F9`. The playtest should dim lights that use style 0. The editor
   compiles a snapshot that includes your unsaved edits. Press `F9` in the
   playtest to return.
4. Use `Ctrl+S` in the script tab to keep the source. Press `F4` and save the
   map too. The map stores the script path in `_quiver_script`.

Each map has one world script. You can put many functions, systems and
components in that file. **Set as world** replaces the previous assignment.
The ready-to-use HLD example puts both Gus and the padlock code in
`scripts/gus.qs`. [HLD source files](../Misc/hld/README.md) · [Scripts workspace](script-editor.md)

## Build a door that unlocks when you shoot its padlock

Make the door a normal hinge in the editor. The script temporarily welds it
shut and gives the padlock a damageable hitbox. When the padlock runs out of
health, its death callback removes the lock and rebuilds the door's physics
body with the original hinge settings. The player can then swing it open.

### Wire the two nodes

1. Give the door node an **Interactable** component and a **Physics Joint**
   set to **Revolute**. Set the axis and anchor where you want it to swing.
   Give it room to open in the allowed direction. Use limits such as `0` to `90`
   or `-90` to `0`, whichever clears the frame. **When At Limits** works
   for **Stop Player**. [Node joints and geometry](node_integration.md#joint-types-and-the-grab)
2. Use a separate padlock node with a **Model** component. Pick your
   padlock asset or a visible stand-in such as `progs/b_g_key.mdl`. Place
   its origin in front of the door. The hitbox below extends four units on either
   side in X/Y and six in Z.
   Keep the box clear of the door surface so a shot reaches it first.
3. Add the script below and save it. Return to the map, select the padlock,
   and choose **Add Component > ShootablePadlock**. In its `door` field
   enter the door node's name, `door_hinged` for HLD, and press `Enter`.
   Quiver resolves that name to an entity when the map loads.
   [Script components on nodes](node_integration.md#fields)

### Paste the script

For a scratch map, use the whole block as the assigned world script. To add
this to a script that already defines `quiver_map_start()`, paste the component
and three helper functions above that hook. Add `setup_shootable_padlocks();`
inside the hook, alongside its current code.

```c
component ShootablePadlock {
    entity door;
}

void break_shootable_padlock() {
    entity door = self->ShootablePadlock.door;
    door->NodeJoint.joint = 0; // Revolute hinge
    ecs_remove(door, NodeBody); // Rebuild the physics body with the hinge
    door->NodeInteractable.prompt = "Open";
    remove(self);
}

void arm_shootable_padlock(entity lock) {
    entity door = lock->ShootablePadlock.door;
    if (door == world || !ecs_has(door, NodeJoint) ||
        !ecs_has(door, NodeInteractable)) {
        dprint("ShootablePadlock needs a door node with a hinge and Interactable.\n");
        return;
    }

    // A brush-backed door already gets its collision from the linked brush.
    // Keep the hinge node itself nonblocking when the body is rebuilt.
    if (door.solid == SOLID_NOT) { door.solid = SOLID_TRIGGER; }
    door->NodeJoint.joint = 2; // Fixed weld
    ecs_remove(door, NodeBody);
    door->NodeInteractable.prompt = "Shoot the padlock";

    lock.movetype = MOVETYPE_NONE;
    lock.solid = SOLID_BBOX;
    lock.takedamage = DAMAGE_YES;
    lock.health = 1;
    lock.th_die = break_shootable_padlock;
    setsize(lock, '-4 -4 -6', '4 4 6');
}

void setup_shootable_padlocks() {
    entity lock = find(world, classname, "node_entity");
    while (lock != world) {
        if (ecs_has(lock, ShootablePadlock)) {
            arm_shootable_padlock(lock);
        }
        lock = find(lock, classname, "node_entity");
    }
}

void quiver_map_start() {
    setup_shootable_padlocks();
}
```

The important connection is `lock.th_die = break_shootable_padlock`. The
bundled QuakeC damage code calls that function with `self` set to the entity
that died. You can increase `lock.health` to require more damage and tune the
two vectors in `setsize` to fit the actual model. The hitbox is
axis-aligned and its dimensions are in game units, so adjust it if you
scale or rotate the model substantially. The script reacts to lethal
damage from any source the game's damage code accepts, including weapons
with splash damage. [Bundled damage code](../ThirdParty/id1-quakec/combat.qc)

### Playtest the sequence

1. Press `F9`. Try to swing the door before shooting. The prompt should say
   **Shoot the padlock**, and the door should stay shut.
2. Shoot the padlock. It should disappear and the prompt should change to
   **Open**. Hold Interact and move your view to swing the door. On
   controller you can hold X and turn the right stick.
3. Start a fresh playtest to check that the padlock starts intact again.

This recipe uses one padlock per door. The padlock's removal and the joint
settings are saved with the game. The current engine creates the
node-to-brush link on fresh map starts, so test this brush-backed door in
a fresh playtest. For a door that uses a Model component directly, the
hinge moves the model without a separate brush link.

If the padlock survives every shot, check the position and size of its
box and whether the door or trim blocks the shot. If it breaks and the
door barely opens, check the authored hinge limits. If the padlock is
visible but the prompt never changes, check the assigned script, the
`ShootablePadlock` component and its `door` field. `ecs_components` in the
playtest console lists the registered components, and `developer 1`
enables the warning from the script. After enabling it, use `restart`
in the playtest to rerun startup. [Node component reference](ecs.md#the-node-components)

For a stock Quake sliding door in a brush map, you can use a
`trigger_once` brush with `health 1` and `target padlocked_door`. Give
the `func_door` the same `targetname` and `wait -1`. Destroying the
invisible trigger opens the door permanently. A visible padlock needs
its own model entity. [Stock trigger code](../ThirdParty/id1-quakec/triggers.qc) · [Stock door code](../ThirdParty/id1-quakec/doors.qc)

## Choose what runs your code

| When | What to write | What your code receives |
| --- | --- | --- |
| A fresh map starts | `void quiver_map_start()` | The placed entities and editor nodes already exist. You can precache sounds and models here. Players join later. |
| The server advances the map | `void quiver_map_tick(float now)` | The server clock in seconds. Find the player or other entities explicitly. Check for `world` when a lookup finds nothing. |
| An entity is touched, used, or thinks | Assign a function to `e.touch`, `e.use` or `e.think` | QuakeC sets `self` to the entity running the callback. During a touch, `other` is what touched it. For a timer, set `e.nextthink = time + seconds`. A target can call `use` if the game code routes the activation to it. |
| A map entity has a custom classname | Define `void my_classname()` | When the BSP spawns that classname, the engine runs the matching function with the entity as `self`. |
| Many entities share a behavior | `system tick_items(entity item, float now) with MyComponent { ... }` | Each matching entity on every physics tick. Add `without OtherComponent` to exclude entities. |
| A conversation reaches an event | `on event_name { ... }` | The `.dlg` line `@ event_name` calls it. `self` is the player and `other` is the conversation partner. `on dialogue_start` and `on dialogue_end` also work. |

Map startup and tick hooks set both `self` and `other` to `world`. Loading
a saved game restores its state and skips the startup hook. Systems receive
their own entity as both the named argument and `self`.
[Systems](ecs.md#systems) · [Dialogue events](dialogue.md#game-code)

## More things you can build

### Give placed objects a reusable behavior

Add this to a world script, then create a node with **Transform** and
**Model**. Give it a visible model, no Physics Joint, and **Add Component >
BobbingProp**. Set `height` to `16` game units and `rate` to `2` radians per
second. It will bob around its placed position. You can give another node
the same component with different settings.

```c
component BobbingProp {
    float height;
    float rate;
}

system bob_prop(entity item, float now) with BobbingProp, NodeTransform, NodeModel without NodeJoint {
    vector position = item->NodeTransform.origin;
    position_z += item->BobbingProp.height * sin(now * item->BobbingProp.rate);
    setorigin(item, position);
}
```

`item.origin` is the entity's current position. `item->NodeTransform.origin`
is its authored position and makes a stable starting point each tick.
`setorigin` updates the engine's collision and visibility links.
[Components and field syntax](quiverscript.md#components)

### Let a conversation change the map

Put this in `dialogue/control_panel.dlg` under the game folder. The choice
runs a named script event and reads the same number the script just changed.

```text
speaker panel "Control panel"

== start
panel: Restore the room lights?
* Restore. -> restore
* Leave. -> END

== restore
@ panel_restore
panel: Lights restored {times_restored} time(s).
-> END
```

Put the matching event in the world script.

```c
on panel_restore {
    $times_restored += 1;
    lightstyle(0, "m");
}
```

In a playtest, run `dialogue control_panel` in the console to try it. To
start it from game code, call
`dialogue_start(player, speaker, "control_panel", "")` with a player and
the entity they are speaking to. Use `world` as the speaker for a panel
with no entity. In bundled id1, a player pressing Interact sets
`player.button1`. If you poll the button in a tick function, remember the
previous state and react on the transition from up to down to avoid
starting the talk again while it is held.
[Dialogue files and controls](dialogue.md)

### Find the right API for the job

| Want to do this | Look for |
| --- | --- |
| Find a player, a named entity, or what the player is pointing at | `find(world, classname, "player")`, `find(world, targetname, "name")`, or `makevectors` and `traceline` with `trace_ent`. `world` is also the sentinel for a failed entity lookup. |
| Spawn an object, set its model, move it, or delete it | `spawn`, `precache_model`, `setmodel`, `setorigin`, `setsize`, `remove`. `spawn()` gives you an empty entity to configure. Assigning its `classname` does not run the map spawn function for you. |
| Play a sound, show a message, or change lighting | `precache_sound` during load, then `sound`. Use `centerprint` for a particular player, and `lightstyle` to change an existing light style. |
| Make a character perform a gesture, play a clip, or drive an animation graph | `character_tell` for a `.chr` character. Use `anim_play` or `anim_layer` with authored MDX clips, or `animgraph_set` and parameter setters with an authored graph. [Characters](characters.md) · [Clips](mdxanim.md#playing-a-clip) · [Animation graphs](animgraph.md#phase-2-the-graph-runtime-as-built) |
| Have agents seek a position or target, or give an actor physics behavior | Declare the required engine-recognized component layout. `NavAgent` drives navigation. The built-in `NodeJoint` and `NodeInteractable` drive grabbable hinges and sliders. [Navigation](navigation.md#in-the-game) · [Physics](physics.md) |

The selected QuakeC project determines which game functions and entity
fields you can use. In the bundled project, core signatures are in
[`defs.qc`](../ThirdParty/id1-quakec/defs.qc). Quiver adds the declarations
in [`quiverscript_builtins.h`](../Quake/quiverscript_builtins.h).
In the Scripts workspace, use `Ctrl+Space` or type a prefix to see the
signatures available to your project. Compiled world geometry, asset
creation and new engine or renderer behavior are handled outside `.qs`
files.

## Keep the right state

- Use a function local for scratch values. Ordinary globals and ECS
  components hold level state and are written into saved games. This is
  enough for the padlock to stay broken when the same level is saved and
  loaded.
- Use `$name` for a story number or flag a dialogue can also read. It
  starts at zero in a new game and carries across `changelevel`.
- Use `persist float`, `persist bool`, `persist vector` or `persist string`
  for script values that should carry between levels. A `persist component`
  can travel on a player. Use an ID or name for a thing you will look up
  again in another map because the old entity does not travel.
  [Between levels](quiverscript.md#between-levels)

Use single quotes for vectors such as `'0 0 64'` and double quotes for
strings. Read regular entity fields with a dot, such as `item.origin_z`.
Use `item->Name.field` for a component field. Guard reads and writes with
`ecs_has` unless your system's `with` clause guarantees the component.
Define helpers above their callers. The
[language reference](quiverscript.md) covers types, loops, field assignment
and syntax limits.

## Debug and share

- Read the clickable file and line in the Scripts status bar if **Play**
  fails. Use `Shift+Esc` for the full compiler output. Read through to the
  first error. The bundled QuakeC project can print warnings on a
  successful build.
- In a running playtest, use `developer 1` for `dprint` messages,
  `edicts` to inspect live entities, `ecs_components` and `ecs_systems`
  to inspect components and systems, or `story name` to check a story flag.
- **Play** builds a private test package. Choose the bundled id1 sources
  or select your project's `progs.src` under **QuakeC project**. Quiver
  links against those sources. To ship a map, build `progs.dat` into a
  separate game folder and include the BSP, the node sidecar if used,
  and any models, sounds or dialogues the script uses. For a campaign,
  the running game's `progs.dat` needs the code for every level it will
  load. `changelevel` switches the map using the installed game code.
  [Standalone build command](quiverscript.md#building)

For longer working examples, see [the Beloved prototype](../Misc/scripts/beloved.qs)
for dialogue, story state, sound and doors, and [the node components
example](../Misc/scripts/node_components.qs) for joints and runtime
components.
