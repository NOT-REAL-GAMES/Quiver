/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../Quake/editor_completion.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static editor_completion_t rows[128];
static size_t			   count, start, end;

/* A duplicate basename in another folder, forward declarations, typed
 * fields and multiple declarators all occur in ordinary QuakeC projects. */
static editor_completion_source_t sources[] = {
	{"defs.qc", "entity self, other; float time; .vector origin, velocity; .entity enemy; .string classname; .float health, nextthink; .void() think; "
				"void(entity e, vector o) setorigin = #2; void(entity e, string m) setmodel = #3; "
				"entity(entity start, .string fld, string match) find = #18; void() button_return;"},
	{"a/code.qc", "void() button_return = { local float foreign; }; void(vector dest, void() fn) move;"},
	{"b/code.qc", NULL},
	{"world.qs", NULL},
};

static void Query (size_t active, const char *code)
{
	const char *cursor = strchr (code, '|');
	assert (cursor);
	char text[2048];
	assert (strlen (code) < sizeof (text));
	size_t offset = (size_t)(cursor - code);
	memcpy (text, code, offset);
	strcpy (text + offset, cursor + 1);
	sources[active].text = text;
	count = EditorCompletion_Query (sources, 4, active, offset, rows, sizeof (rows) / sizeof (*rows), &start, &end);
	assert (start <= offset && offset <= end && end <= strlen (text));
	for (size_t i = 0; i < count; ++i)
		for (size_t j = i + 1; j < count; ++j) assert (strcmp (rows[i].name, rows[j].name));
	sources[active].text = NULL;
}

static const editor_completion_t *Find (const char *name)
{
	for (size_t i = 0; i < count; ++i)
		if (!strcmp (name, rows[i].name)) return &rows[i];
	return NULL;
}

static void Details (const char *name, const char *type, const char *detail)
{
	const editor_completion_t *row = Find (name);
	assert (row && !strcmp (row->type, type) && !strcmp (row->detail, detail));
}

static void QuakeC (void)
{
	sources[3].text = "float from_world;";
	Query (2, "void() func_button = { local float gtemp, ftemp; | };");
	assert (Find ("gtemp") && Find ("ftemp") && !Find ("foreign") && !Find ("from_world"));
	assert (!Find ("origin") && !Find ("NodeJoint") && !Find ("ecs_add") && !Find ("story_get"));
	Details ("setorigin", "void", "void setorigin(entity e, vector o)");
	Details ("find", "entity", "entity find(entity start, .string fld, string match)");
	Details ("move", "void", "void move(vector dest, void() fn)");
	Query (2, "void() move_button = { self.think = button_re|; };");
	assert (count == 1 && Find ("button_return"));
	Query (2, "void(entity target, void(entity arg) fn) check = { local vector temp; |");
	assert (Find ("target") && Find ("fn") && Find ("temp_y"));
	assert (!Find ("arg"));
	Details ("fn", "void", "void fn(entity arg)");
	Query (2, "void() another = { self.enemy.he| };");
	assert (count == 1 && Find ("health"));
	Query (2, "void() another = { self.health.| };");
	assert (!count);
	Query (2, "float() scalar; void() another = { scalar().| };");
	assert (!count);
	Query (2, "self.|");
	assert (Find ("origin") && Find ("velocity_x") && !Find ("self") && !Find ("time"));
	Details ("think", "void", "void think()");
	Query (2, "self = find(other, |");
	assert (count == 1 && Find ("classname"));
	Query (2, "void() run = [ $idle, run ] { local entity me; me.ne|");
	assert (count == 1 && Find ("nextthink"));
	Query (2, "float volume; void() start = { volume.|");
	assert (!count);
	Query (2, "self->|");
	assert (!count);
	sources[3].text = NULL;
}

static void QuiverScript (void)
{
	Query (3, "persist component Rotor { float rate; vector axis; } system spin(entity e, float now) with Rotor { e->Rotor.|");
	assert (count == 5 && Find ("axis_x") && Find ("axis_y") && Find ("axis_z") && Find ("rate"));
	Details ("axis", "vector", "field vector axis");
	Query (3, "component Gate { bool open; entity owner; } component Bad { float ; } void tick() { self->Gate.|");
	assert (count == 2);
	Details ("open", "bool", "field bool open");
	Details ("owner", "entity", "field entity owner");
	Query (3, "component Gate { float type; } void tick() { self->Gate.|");
	assert (!count); /* Reserved by the node file format. */
	Query (3, "void start(entity door) { door->NodeJoint.|");
	assert (Find ("lower") && Find ("upper") && Find ("axis") && Find ("axis_z") && !Find ("origin") && !Find ("door"));
	Query (3, "void start(entity door) { door->NodeJoint.ax|is_y; }");
	assert (count == 4 && Find ("axis") && end - start == 6);
	Query (3, "component Creak { float swung; } void tick() { self->Cr|");
	assert (count == 1 && Find ("Creak"));
	Query (3, "component Creak { float swung; } system run(entity e) with Creak, No|");
	assert (Find ("NodeJoint") && !Find ("self"));
	Query (3, "component Creak { float swung; } system run(entity e) with Creak, NodeBody without |");
	assert (Find ("NodeJoint") && !Find ("Creak") && !Find ("NodeBody") && !Find ("spawn"));
	Query (3, "system run(entity e) with Rip|");
	assert (count == 1 && Find ("RippleMarker"));
	Query (3, "component Creak { float swung; } void tick() { ecs_add(self, |");
	assert (Find ("Creak") && Find ("NodeJoint") && !Find ("self"));
	Query (3, "void tick() { self->Unknown.|");
	assert (!count);
	Query (3, "void tick() { self.enemy->NodeJoint.|");
	assert (!count);
	Query (3, "void tick() { float value; value->|");
	assert (!count);
	Query (3, "void tick() { self.or|");
	assert (Find ("origin") && !Find ("NodeTransform"));
	Query (3, "void tick() { dialogue_sta|");
	Details ("dialogue_start", "float", "float dialogue_start(entity player, entity with, string file, string node)");
	Query (3, "void tick() { ecs_sys|");
	Details ("ecs_system", "void", "void ecs_system(string name, void(entity e, float t) fn, string with, string without)");
	Query (3, "on enter { $visits += 1; $vi|");
	assert (count == 1 && Find ("$visits") && end - start == 3);
}

static void Scope (void)
{
	/* An unsaved change in an earlier file participates immediately, and
	 * one in a later file becomes visible only in the final map script. */
	sources[2].text = "void() workspace_qc = { local float temporary; };";
	Query (3, "void quiver_map_start() { workspace_q|(); }");
	Details ("workspace_qc", "void", "void workspace_qc()");
	sources[2].text = "float workspace_value; /* still typing";
	Query (3, "void quiver_map_start() { workspace_|");
	assert (count == 1 && Find ("workspace_value") && !Find ("workspace_qc"));
	sources[2].text = NULL;

	Query (
		3, "persist float elapsed; float helper(float amount) { float hidden; } "
		   "system ripple(entity target, float tick_time) with NodeJoint { vector position = target.origin; | float later; }");
	assert (Find ("elapsed") && Find ("position") && Find ("target") && Find ("tick_time"));
	assert (!Find ("later") && !Find ("hidden") && !Find ("amount") && !Find ("foreign"));
	Details ("helper", "float", "float helper(float amount)");
	Details ("ripple", "system", "system ripple(entity target, float tick_time)");
	Query (3, "void tick() { vector pos; if (true) { float private_var; } p|");
	assert (!Find ("private_var") && Find ("pos") && !strcmp (rows[0].name, "pos"));
	Query (3, "void tick() { vector pos; if (true) { float private_var; p|");
	assert (Find ("private_var") && Find ("pos_z"));
	Query (3, "void tick() { string time; ti|");
	Details ("time", "string", "local string time");
	Query (3, "void tick(float time) { if (true) { string time; ti|");
	assert (count == 2 && !strcmp (rows[0].name, "time") && Find ("tick"));
	Details ("time", "string", "local string time");
	Query (3, "void tick() { float setlocal; se|torigin(self, other.origin); }");
	assert (!strcmp (rows[0].name, "setlocal") && Find ("setorigin") && end - start == strlen ("setorigin"));
	Query (3, "void tick() { SeTo|");
	assert (count == 1 && Find ("setorigin"));
	Query (3, "void tick() { vector position; position_|");
	assert (count == 3 && Find ("position_x") && Find ("position_z"));
	Query (3, "void tick() { vector position; position_x|");
	assert (count == 1 && Find ("position_x"));
	Query (3, "void tick() { float local_value; setorigin(self, loc|");
	assert (count == 1 && Find ("local_value"));
	Query (3, "void tick() { float local_value; // local_value|\n}");
	assert (!count);
	Query (3, "/* nested { code */ void tick() { /* set| */ }");
	assert (!count);
	Query (3, "void tick() { string text = \"escaped \\\"set|\"; }");
	assert (!count);
	Query (3, "void tick() { vector v = '0 0 |'; }");
	assert (!count);
	Query (3, "void tick() { string text = \"/* not a comment */\"; /* ok */ seto|");
	assert (Find ("setorigin"));
	Query (3, "void tick() { float number = 0.|");
	assert (!count);
	Query (3, "void tick() { string unfinished = \"\n seto|");
	assert (Find ("setorigin"));
	Query (3, "string text = \"component Impostor { float fake; }\"; /* float invisible; */ system run(entity e) with I|");
	assert (!count);
}

static void Bounds (void)
{
	editor_completion_source_t one = {"test.qc", "float z; float a; float b; "};
	assert (EditorCompletion_Query (&one, 1, 0, strlen (one.text), rows, 1, NULL, NULL) == 1);
	assert (!strcmp (rows[0].name, "a"));
	assert (!EditorCompletion_Query (&one, 1, 1, 0, rows, 1, NULL, NULL));
	assert (!EditorCompletion_Query (&one, 1, 0, 200, rows, 1, NULL, NULL));
	assert (!EditorCompletion_Query (&one, 1, 0, 0, rows, 0, NULL, NULL));
	assert (!EditorCompletion_Query (&one, 1, 0, 0, rows, 1, NULL, NULL));
}

static void Outline (void)
{
	static const char qs[] =
		"// Comment with UTF-8: \xc3\xa9\r\n"
		"/* component Hidden { float fake; } */\n"
		"component ShootablePadlock { entity door; }\n"
		"persist component PlayerData { float visits; }\n"
		"persist float secrets = 0;\n"
		"float power = clamp(0, 1, 2), count;\n"
		"string text = \"component Pretend { float fake; }\";\n"
		"system unlock(entity lock) with ShootablePadlock, NodeModel { float local; }\n"
		"on door_opens { float hidden; }\n"
		"void arm_shootable_padlock(entity lock) { float still_editing;";
	static const char qc[] =
		"#define FRAME_IDLE 0 \\\r\n float hidden_by_continuation\r\n"
		".vector origin, velocity; .void() think;\n"
		"void(entity e, vector o) setorigin = #2;\n"
		"void() attack = [ $attack1, attack2 ] { local float ignored; };\n"
		"void() next;\n"
		"float power[MAX_POWER];";
	static const char *const qs_name[] = {"ShootablePadlock", "PlayerData", "secrets", "power", "count", "text", "unlock", "door_opens", "arm_shootable_padlock"};
	static const char *const qs_kind[] = {"Component", "Component", "Persistent", "Global", "Global", "Global", "System", "Event", "Function"};
	static const char *const qc_name[] = {"FRAME_IDLE", "origin", "velocity", "think", "setorigin", "attack", "next", "power"};
	static const char *const qc_kind[] = {"Macro", "Field", "Field", "Field", "Function", "Function", "Function", "Global"};
	editor_outline_symbol_t  symbols[16];

	assert (EditorCompletion_Outline (qs, true, NULL, 0) == sizeof (qs_name) / sizeof (*qs_name));
	assert (EditorCompletion_Outline (qs, true, symbols, 1) == sizeof (qs_name) / sizeof (*qs_name));
	assert (!strcmp (symbols[0].name, "ShootablePadlock"));
	assert (symbols[0].offset == (size_t)(strstr (qs, "ShootablePadlock") - qs));
	for (int script = 0; script < 2; ++script)
	{
		const char		 *text = script ? qs : qc;
		const char *const *names = script ? qs_name : qc_name;
		const char *const *kinds = script ? qs_kind : qc_kind;
		size_t			  length = script ? sizeof (qs_name) / sizeof (*qs_name) : sizeof (qc_name) / sizeof (*qc_name);
		assert (EditorCompletion_Outline (text, script, symbols, sizeof (symbols) / sizeof (*symbols)) == length);
		for (size_t i = 0; i < length; ++i)
		{
			assert (!strcmp (symbols[i].name, names[i]));
			assert (!strcmp (symbols[i].kind, kinds[i]));
			assert (!strncmp (text + symbols[i].offset, names[i], strlen (names[i])));
			if (i) assert (symbols[i - 1].offset < symbols[i].offset);
		}
	}
	assert (!EditorCompletion_Outline ("", true, symbols, 16));
}

int main (void)
{
	QuakeC ();
	QuiverScript ();
	Scope ();
	Bounds ();
	Outline ();
	puts ("Script completion tests passed");
	return 0;
}
