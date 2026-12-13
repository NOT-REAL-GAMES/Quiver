// HLD: Gus is a person who talks. The map places him with a point entity, "hld_gus" (an origin and angles, as the
// static model he replaces had); the model is progs/gus.mdx, which has the face shapes the lip sync moves, beside
// progs/gus.md5mesh, which is not used while this script is on the map. He says a baked line (sound/vo/*.wav
// with a .lipsync beside it: its face, and the words of its caption) when the player comes near.
// Set as the map's World script (_quiver_script), so a playtest (F9) compiles it. See docs/lipsync.md, docs/captions.md.

float next_line;
float which;

// What the map calls Gus. Precaching is allowed only while the map loads, which is when this is called.
void hld_gus() {
    precache_model("progs/gus.mdx");
    precache_sound("vo/lipsync_test_buzzer.wav");
    precache_sound("vo/lipsync_test_universe.wav");
    setmodel(self, "progs/gus.mdx");
    self.movetype = MOVETYPE_NONE;
    self.solid = SOLID_BBOX;
    self.takedamage = DAMAGE_NO;
    // His body is 24 deep and 70 wide, and 38 below his origin to 14 above it, as the model is drawn (scale 8, facing
    // +x at angle 0). The box of that, turned as he is.
    makevectors(self.angles);
    float half_x = 12 * fabs(v_forward_x) + 35 * fabs(v_right_x);
    float half_y = 12 * fabs(v_forward_y) + 35 * fabs(v_right_y);
    vector low = '0 0 -38';
    vector high = '0 0 14';
    low_x = 0 - half_x;
    low_y = 0 - half_y;
    high_x = half_x;
    high_y = half_y;
    setsize(self, low, high);
    setorigin(self, self.origin);
}

component ShootablePadlock {
    entity door;
    vector hit_mins;
    vector hit_maxs;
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
    setsize(lock, lock->ShootablePadlock.hit_mins, lock->ShootablePadlock.hit_maxs);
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
    which = 0;
    next_line = 4;
    setup_shootable_padlocks();
}

void quiver_map_tick(float now) {
    if (time < next_line) { return; }
    entity player = find(world, classname, "player");
    entity gus = find(world, classname, "hld_gus");
    if (player == world || gus == world) { return; }
    // He speaks to whoever has come near, then leaves a while before the next line.
    if (vlen(player.origin - gus.origin) > 320) { return; }
    if (which == 0) {
        sound(gus, CHAN_VOICE, "vo/lipsync_test_buzzer.wav", 1, ATTN_NORM);
    } else {
        sound(gus, CHAN_VOICE, "vo/lipsync_test_universe.wav", 1, ATTN_NORM);
    }
    which = 1 - which;
    next_line = time + 14;
}
