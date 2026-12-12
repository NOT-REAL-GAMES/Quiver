/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The compiler emits these QuakeC declarations before the map script.
 * The script editor reads the same signatures for QuiverScript completion. */
#ifndef QUIVER_QUIVERSCRIPT_BUILTINS_H
#define QUIVER_QUIVERSCRIPT_BUILTINS_H

static const char quiverscript_builtins[] = "float(float x) sin = #60;\n"
											"float(float x) sqrt = #62;\n"
											"void(string name, void(entity e, float t) fn, string with, string without) ecs_system = #0;\n"
											"float(string name, string layout, string fields) ecs_component = #0;\n"
											"void(entity e, float component) ecs_add = #0;\n"
											"void(entity e, float component) ecs_remove = #0;\n"
											"float(entity e, float component) ecs_has = #0;\n"
											"float(entity e, float component, float word) ecs_get_f = #0;\n"
											"entity(entity e, float component, float word) ecs_get_e = #0;\n"
											"vector(entity e, float component, float word) ecs_get_v = #0;\n"
											"void(entity e, float component, float word, float value) ecs_set_f = #0;\n"
											"void(entity e, float component, float word, entity value) ecs_set_e = #0;\n"
											"void(entity e, float component, float word, vector value) ecs_set_v = #0;\n"
											"string(entity e, float component, float word) ecs_get_s = #0;\n"
											"void(entity e, float component, float word, string value) ecs_set_s = #0;\n"
											"float(entity player, entity with, string file, string node) dialogue_start = #0;\n"
											"float(entity player) dialogue_active = #0;\n"
											"void(entity player) dialogue_end = #0;\n"
											"float(string name) story_get = #0;\n"
											"void(string name, float value) story_set = #0;\n"
											"float(string name, float otherwise) persist_get_f = #0;\n"
											"vector(string name, vector otherwise) persist_get_v = #0;\n"
											"string(string name, string otherwise) persist_get_s = #0;\n"
											"void(string name, float value) persist_put_f = #0;\n"
											"void(string name, vector value) persist_put_v = #0;\n"
											"void(string name, string value) persist_put_s = #0;\n"
											"void(float component) persist_component = #0;\n"
											"float(entity e, string names) character_tell = #0;\n"
											"string(entity e) character_name = #0;\n"
											"float(string sample) lipsync_length = #0;\n"
											"float(entity e, string clip, float blend) anim_play = #0;\n"
											"void(entity e, float blend) anim_stop = #0;\n"
											"float(entity e, string clip, string mask, float weight) anim_layer = #0;\n"
											"float(string clip) anim_length = #0;\n"
											"float(entity e, string graph) animgraph_set = #0;\n"
											"float(entity e, string name, float value) animgraph_param = #0;\n"
											"float(entity e, string name, vector value) animgraph_paramv = #0;\n"
											"float(entity e, string name, string id) animgraph_paramid = #0;\n"
											"float(entity e, string name) animgraph_get = #0;\n"
											"string(entity e, string machine) animgraph_state = #0;\n"
											"vector(entity e) animgraph_rootmotion = #0;\n";

#endif
