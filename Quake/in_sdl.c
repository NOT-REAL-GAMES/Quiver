/*
Copyright (C) 1996-2001 Id Software, Inc.
Copyright (C) 2002-2005 John Fitzgibbons and others
Copyright (C) 2007-2008 Kristian Duske
Copyright (C) 2010-2014 QuakeSpasm developers

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/

#include "quakedef.h"
#include "sv_dialogue.h"
#include "in_sdl.h"
#include "editor.h"
#include "editor_controls.h"
#include "editor_scripts.h"
#include "editor_ui.h"
#include "model_editor.h"
#include "faceposer.h"

static qboolean textmode;

cvar_t in_debugkeys = {"in_debugkeys", "0", CVAR_NONE};

extern cvar_t ui_mouse;

qboolean joy_altmodifier_pressed = false;

// SDL Game Controller cvars
static cvar_t joy_deadzone_look = {"joy_deadzone_look", "0.175", CVAR_ARCHIVE_GAME};
static cvar_t joy_deadzone_move = {"joy_deadzone_move", "0.175", CVAR_ARCHIVE_GAME};
static cvar_t joy_outer_threshold_look = {"joy_outer_threshold_look", "0.02", CVAR_ARCHIVE_GAME};
static cvar_t joy_outer_threshold_move = {"joy_outer_threshold_move", "0.02", CVAR_ARCHIVE_GAME};
static cvar_t joy_deadzone_trigger = {"joy_deadzone_trigger", "0.2", CVAR_ARCHIVE_GAME};
static cvar_t joy_sensitivity_yaw = {"joy_sensitivity_yaw", "240", CVAR_ARCHIVE_GAME};
static cvar_t joy_sensitivity_pitch = {"joy_sensitivity_pitch", "130", CVAR_ARCHIVE_GAME};
static cvar_t joy_invert = {"joy_invert", "0", CVAR_ARCHIVE_GAME};
static cvar_t joy_exponent = {"joy_exponent", "2", CVAR_ARCHIVE_GAME};
static cvar_t joy_exponent_move = {"joy_exponent_move", "2", CVAR_ARCHIVE_GAME};
static cvar_t joy_swapmovelook = {"joy_swapmovelook", "0", CVAR_ARCHIVE_GAME};
static cvar_t joy_enable = {"joy_enable", "1", CVAR_ARCHIVE_GAME};
static cvar_t joy_always_active = {"joy_always_active", "0", CVAR_ARCHIVE_GAME};
static cvar_t joy_rumble = {"joy_rumble", "0.3", CVAR_ARCHIVE_GAME};
static cvar_t gyro_enable = {"gyro_enable", "1", CVAR_ARCHIVE_GAME};
static cvar_t gyro_mode = {"gyro_mode", "2", CVAR_ARCHIVE_GAME};
static cvar_t gyro_turning_axis = {"gyro_turning_axis", "0", CVAR_ARCHIVE_GAME};
static cvar_t gyro_yawsensitivity = {"gyro_yawsensitivity", "2.5", CVAR_ARCHIVE_GAME};
static cvar_t gyro_pitchsensitivity = {"gyro_pitchsensitivity", "2.5", CVAR_ARCHIVE_GAME};
static cvar_t gyro_calibration_x = {"gyro_calibration_x", "0", CVAR_ARCHIVE_GAME};
static cvar_t gyro_calibration_y = {"gyro_calibration_y", "0", CVAR_ARCHIVE_GAME};
static cvar_t gyro_calibration_z = {"gyro_calibration_z", "0", CVAR_ARCHIVE_GAME};
static cvar_t gyro_noise_thresh = {"gyro_noise_thresh", "1.5", CVAR_ARCHIVE_GAME};
static cvar_t joy_flick = {"joy_flick", "0", CVAR_ARCHIVE_GAME};
static cvar_t joy_flick_time = {"joy_flick_time", "0.125", CVAR_ARCHIVE_GAME};
static cvar_t joy_flick_recenter = {"joy_flick_recenter", "0", CVAR_ARCHIVE_GAME};
static cvar_t joy_flick_deadzone = {"joy_flick_deadzone", "0.9", CVAR_ARCHIVE_GAME};
static cvar_t joy_flick_noise_thresh = {"joy_flick_noise_thresh", "2", CVAR_ARCHIVE_GAME};
static cvar_t joy_flick_adjust_speed = {"joy_flick_adjust_speed", "30", CVAR_ARCHIVE_GAME};

#ifdef USE_SDL3
#define SDL3_GET_WINDOW (SDL_Window *)VID_GetWindow ()
#else
#define SDL3_GET_WINDOW

#define SDL_GamepadButton	 SDL_GameControllerButton
#define SDL_GamepadAxis		 SDL_GameControllerAxis
#define SDL_GetGamepadButton SDL_GameControllerGetButton
#define SDL_GetGamepadAxis	 SDL_GameControllerGetAxis
#define SDL_GetGamepadVendor SDL_GameControllerGetVendor
#define SDL_GetGamepadProduct SDL_GameControllerGetProduct

#define SDL_EVENT_MOUSE_MOTION SDL_MOUSEMOTION

#define SDL_GAMEPAD_BUTTON_COUNT SDL_CONTROLLER_BUTTON_MAX

#define SDL_GAMEPAD_AXIS_COUNT		   SDL_CONTROLLER_AXIS_MAX
#define SDL_GAMEPAD_AXIS_LEFTX		   SDL_CONTROLLER_AXIS_LEFTX
#define SDL_GAMEPAD_AXIS_LEFTY		   SDL_CONTROLLER_AXIS_LEFTY
#define SDL_GAMEPAD_AXIS_RIGHTX		   SDL_CONTROLLER_AXIS_RIGHTX
#define SDL_GAMEPAD_AXIS_RIGHTY		   SDL_CONTROLLER_AXIS_RIGHTY
#define SDL_GAMEPAD_AXIS_LEFT_TRIGGER  SDL_CONTROLLER_AXIS_TRIGGERLEFT
#define SDL_GAMEPAD_AXIS_RIGHT_TRIGGER SDL_CONTROLLER_AXIS_TRIGGERRIGHT

#define SDL_GAMEPAD_BUTTON_COUNT		  SDL_CONTROLLER_BUTTON_MAX
#define SDL_GAMEPAD_BUTTON_SOUTH		  SDL_CONTROLLER_BUTTON_A
#define SDL_GAMEPAD_BUTTON_EAST			  SDL_CONTROLLER_BUTTON_B
#define SDL_GAMEPAD_BUTTON_WEST			  SDL_CONTROLLER_BUTTON_X
#define SDL_GAMEPAD_BUTTON_NORTH		  SDL_CONTROLLER_BUTTON_Y
#define SDL_GAMEPAD_BUTTON_BACK			  SDL_CONTROLLER_BUTTON_BACK
#define SDL_GAMEPAD_BUTTON_START		  SDL_CONTROLLER_BUTTON_START
#define SDL_GAMEPAD_BUTTON_LEFT_STICK	  SDL_CONTROLLER_BUTTON_LEFTSTICK
#define SDL_GAMEPAD_BUTTON_RIGHT_STICK	  SDL_CONTROLLER_BUTTON_RIGHTSTICK
#define SDL_GAMEPAD_BUTTON_LEFT_SHOULDER  SDL_CONTROLLER_BUTTON_LEFTSHOULDER
#define SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
#define SDL_GAMEPAD_BUTTON_DPAD_UP		  SDL_CONTROLLER_BUTTON_DPAD_UP
#define SDL_GAMEPAD_BUTTON_DPAD_DOWN	  SDL_CONTROLLER_BUTTON_DPAD_DOWN
#define SDL_GAMEPAD_BUTTON_DPAD_LEFT	  SDL_CONTROLLER_BUTTON_DPAD_LEFT
#define SDL_GAMEPAD_BUTTON_DPAD_RIGHT	  SDL_CONTROLLER_BUTTON_DPAD_RIGHT
#define SDL_GAMEPAD_BUTTON_MISC1		  SDL_CONTROLLER_BUTTON_MISC1
#define SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1  SDL_CONTROLLER_BUTTON_PADDLE1
#define SDL_GAMEPAD_BUTTON_LEFT_PADDLE1	  SDL_CONTROLLER_BUTTON_PADDLE2
#define SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2  SDL_CONTROLLER_BUTTON_PADDLE3
#define SDL_GAMEPAD_BUTTON_LEFT_PADDLE2	  SDL_CONTROLLER_BUTTON_PADDLE4
#define SDL_GAMEPAD_BUTTON_TOUCHPAD		  SDL_CONTROLLER_BUTTON_TOUCHPAD

#define SDL3_GET_WINDOW
#endif

static qboolean no_mouse = false;
static qboolean gamepad_input_active;
static qboolean playtest_window;
static qboolean gamepad_wait_for_release;
static qboolean gamepad_was_editing;

void IN_SetGamepadInputActive (qboolean active)
{
	gamepad_input_active = active;
}

qboolean IN_GamepadInputActive (void)
{
	return joy_enable.value && joy_active_controller && gamepad_input_active;
}

static qboolean IN_JoyActive (void)
{
	return joy_enable.value && joy_active_controller && (joy_always_active.value || gamepad_input_active);
}

/* total accumulated mouse movement since last frame,
   float because SDL3 reports relative motion in subpixel precision */
static float total_dx, total_dy = 0;

enum
{
	GYRO_BUTTON_IGNORED,
	GYRO_BUTTON_ENABLES,
	GYRO_BUTTON_DISABLES,
	GYRO_BUTTON_INVERTS_DIR
};

#define GYRO_CALIBRATION_SAMPLES 300
static float		gyro_yaw, gyro_pitch;
static float		gyro_accum[3];
static unsigned int gyro_calibration_samples;
static qboolean		gyro_present;
static qboolean		gyro_button_pressed;
static struct
{
	float yaw;
	float pitch;
	float yaw_delta;
	float previous_fraction;
	float previous_angle;
	float previous_scale;
} flick;

static void IN_ResetFlickState (void)
{
	memset (&flick, 0, sizeof (flick));
}

void IN_SetGyroAvailable (qboolean available)
{
	gyro_present = available;
	gyro_yaw = gyro_pitch = 0.f;
	if (!available)
	{
		gyro_calibration_samples = 0;
		gyro_button_pressed = false;
		IN_ResetFlickState ();
	}
}

qboolean IN_HasGyro (void)
{
	return gyro_present;
}

static float IN_FilterGyroSample (float previous, float current)
{
	const float threshold = DEG2RAD (gyro_noise_thresh.value);
	const float difference = fabsf (current - previous);
	if (threshold > 0.f && difference < threshold)
	{
		const float fraction = difference / threshold;
		current = previous + (current - previous) * (0.01f + 0.99f * fraction * fraction);
	}
	return current;
}

void IN_GyroSample (const float sample[3])
{
	if (gyro_calibration_samples)
	{
		for (int i = 0; i < 3; i++)
			gyro_accum[i] += sample[i];
		if (--gyro_calibration_samples == 0)
		{
			const float scale = 1.f / GYRO_CALIBRATION_SAMPLES;
			Cvar_SetValueQuick (&gyro_calibration_x, gyro_accum[0] * scale);
			Cvar_SetValueQuick (&gyro_calibration_y, gyro_accum[1] * scale);
			Cvar_SetValueQuick (&gyro_calibration_z, gyro_accum[2] * scale);
			Con_Printf ("Gyro calibration finished\n");
		}
		return;
	}

	const float previous_yaw = gyro_yaw;
	const float previous_pitch = gyro_pitch;
	gyro_yaw = gyro_turning_axis.value ? -(sample[2] - gyro_calibration_z.value) : sample[1] - gyro_calibration_y.value;
	gyro_pitch = sample[0] - gyro_calibration_x.value;
	gyro_yaw = IN_FilterGyroSample (previous_yaw, gyro_yaw);
	gyro_pitch = IN_FilterGyroSample (previous_pitch, gyro_pitch);
}

static void IN_StartGyroCalibration_f (void)
{
	if (!gyro_present)
	{
		Con_Printf ("No gyro sensor available\n");
		return;
	}
	IN_Rumble (0, 0, 0);
	memset (gyro_accum, 0, sizeof (gyro_accum));
	gyro_calibration_samples = GYRO_CALIBRATION_SAMPLES;
	Con_Printf ("Calibrating gyro; keep the controller still...\n");
}

static void IN_GyroActionDown (void)
{
	gyro_button_pressed = true;
}

static void IN_GyroActionUp (void)
{
	gyro_button_pressed = false;
}

static float IN_ClampedFraction (float value, float min, float max)
{
	return CLAMP (0.f, (value - min) / (max - min), 1.f);
}

static void IN_JoyAltModifierDown (void)
{
	joy_altmodifier_pressed = true;
}

static void IN_JoyAltModifierUp (void)
{
	joy_altmodifier_pressed = false;
}

void IN_Activate (void)
{
	if (no_mouse)
		return;

#ifdef __APPLE__
	{
		// Work around https://github.com/sezero/quakespasm/issues/48
		int width, height;
		SDL_GetWindowSize ((SDL_Window *)VID_GetWindow (), &width, &height);
		SDL_WarpMouseInWindow ((SDL_Window *)VID_GetWindow (), width / 2, height / 2);
	}
#endif

#ifdef USE_SDL3
	if (!SDL_SetWindowRelativeMouseMode ((SDL_Window *)VID_GetWindow (), true))
	{
		Con_Printf ("WARNING: SDL_SetWindowRelativeMouseMode(true) failed.\n");
	}
#else
	if (SDL_SetRelativeMouseMode (SDL_TRUE) != 0)
	{
		Con_Printf ("WARNING: SDL_SetRelativeMouseMode(SDL_TRUE) failed.\n");
	}
#endif

	IN_EndIgnoringMouseEvents ();

	total_dx = 0;
	total_dy = 0;
}

void IN_Deactivate (qboolean free_cursor)
{
	if (no_mouse)
		return;

	if (free_cursor)
	{
#ifdef USE_SDL3
		SDL_SetWindowRelativeMouseMode ((SDL_Window *)VID_GetWindow (), false);
#else
		SDL_SetRelativeMouseMode (SDL_FALSE);
#endif
	}

	/* discard all mouse events when input is deactivated */
	IN_BeginIgnoringMouseEvents ();
}

void IN_DeactivateForConsole (void)
{
	IN_Deactivate (true);
}

void IN_DeactivateForMenu (void)
{
	IN_Deactivate (modestate == MS_WINDOWED || ui_mouse.value);
}

void IN_ScaleMouseCoords (float x, float y, int *outx, int *outy)
{
	SDL_Window *window = (SDL_Window *)VID_GetWindow ();
	int			w = 0, h = 0;

	SDL_GetWindowSize (window, &w, &h);
	if (w > 0 && h > 0)
	{
		x = x * vid.width / w;
		y = y * vid.height / h;
	}
	*outx = (int)x;
	*outy = (int)y;
}

typedef struct
{
	int x, y;
} mouse_position_t;

// Scoped to dispatch so a queued button uses the coordinates of its SDL event.
static const mouse_position_t *mouse_event_position;

void IN_GetMousePos (int *outx, int *outy)
{
	if (mouse_event_position)
	{
		*outx = mouse_event_position->x;
		*outy = mouse_event_position->y;
		return;
	}
#ifdef USE_SDL3
	float x, y;
#else
	int x, y;
#endif
	SDL_GetMouseState (&x, &y);
	IN_ScaleMouseCoords ((float)x, (float)y, outx, outy);
}

qboolean IN_EditorMouseFocused (void)
{
	SDL_Window *window = (SDL_Window *)VID_GetWindow ();
	return window && SDL_GetKeyboardFocus () == window && SDL_GetMouseFocus () == window;
}

void IN_HideCursor ()
{
	if (no_mouse)
		return;

#ifdef USE_SDL3
	if (!SDL_SetWindowRelativeMouseMode ((SDL_Window *)VID_GetWindow (), true))
	{
		Con_Printf ("WARNING: SDL_SetWindowRelativeMouseMode(true) failed.\n");
	}
#else
	if (SDL_SetRelativeMouseMode (SDL_TRUE) != 0)
	{
		Con_Printf ("WARNING: SDL_SetRelativeMouseMode(SDL_TRUE) failed.\n");
	}
#endif
}

static qboolean editor_hid_cursor;
static SDL_Window *editor_mouse_grab;
static struct
{
	float x, y;
	double time;
#ifndef USE_SDL3
	float remainder_x, remainder_y;
#endif
} editor_pointer_warp;

static qboolean IN_SetEditorMouseGrab (SDL_Window *window, qboolean grabbed)
{
#ifdef USE_SDL3
	return SDL_SetWindowMouseGrab (window, grabbed);
#else
#if SDL_VERSION_ATLEAST(2, 0, 16)
	SDL_SetWindowMouseGrab (window, grabbed ? SDL_TRUE : SDL_FALSE);
#else
	SDL_SetWindowGrab (window, grabbed ? SDL_TRUE : SDL_FALSE);
#endif
	return true;
#endif
}

static void IN_SetEditorCursorHidden (qboolean hidden)
{
	if (hidden == editor_hid_cursor) return;
#ifdef USE_SDL3
	if (hidden ? SDL_HideCursor () : SDL_ShowCursor ())
		editor_hid_cursor = hidden;
#else
	if (SDL_ShowCursor (hidden ? SDL_DISABLE : SDL_ENABLE) >= 0)
		editor_hid_cursor = hidden;
#endif
}

static void IN_ReleaseEditorMouseGrab (void)
{
	if (editor_mouse_grab)
	{
		IN_SetEditorMouseGrab (editor_mouse_grab, false);
		editor_mouse_grab = NULL;
	}
}

void IN_RestoreEditorCursor (void)
{
	IN_ReleaseEditorMouseGrab ();
	IN_SetEditorCursorHidden (false);
	memset (&editor_pointer_warp, 0, sizeof (editor_pointer_warp));
}

static SDL_Window *IN_ControllerEditorWindow (void)
{
	SDL_Window *window = (SDL_Window *)VID_GetWindow ();
	if (no_mouse || !joy_enable.value || !joy_active_controller || key_dest != key_game ||
		!EditorUI_IsActive () || EditorScripts_Active () || !IN_EditorMouseFocused ())
		return NULL;
	return window;
}

static SDL_Window *IN_ControllerFlyWindow (void)
{
	return EditorUI_GamepadFlyReticle () ? IN_ControllerEditorWindow () : NULL;
}

static void IN_UpdateEditorCursor (void)
{
	SDL_Window *window = IN_ControllerEditorWindow ();
	const qboolean fly = window && EditorUI_GamepadFlyReticle ();
	if (!fly || (editor_mouse_grab && editor_mouse_grab != window))
		IN_ReleaseEditorMouseGrab ();
	if (fly && !editor_mouse_grab && IN_SetEditorMouseGrab (window, true))
		editor_mouse_grab = window;
	IN_SetEditorCursorHidden (fly);
}

void IN_MoveEditorPointer (float dx, float dy)
{
	SDL_Window *window = IN_ControllerEditorWindow ();
	if (!window || (!dx && !dy) || vid.width <= 0 || vid.height <= 0)
		return;
	int width = 0, height = 0;
	SDL_GetWindowSize (window, &width, &height);
	if (width <= 0 || height <= 0)
		return;

#ifdef USE_SDL3
	float x, y;
#else
	int x, y;
#endif
	SDL_GetMouseState (&x, &y);
	float target_x = x + dx * width / vid.width;
	float target_y = y + dy * height / vid.height;
#ifndef USE_SDL3
	target_x += editor_pointer_warp.remainder_x;
	target_y += editor_pointer_warp.remainder_y;
#endif
	target_x = CLAMP (0.0f, target_x, width - 1.0f);
	target_y = CLAMP (0.0f, target_y, height - 1.0f);
#ifndef USE_SDL3
	const int rounded_x = (int)roundf (target_x);
	const int rounded_y = (int)roundf (target_y);
	editor_pointer_warp.remainder_x = target_x - rounded_x;
	editor_pointer_warp.remainder_y = target_y - rounded_y;
	target_x = rounded_x;
	target_y = rounded_y;
#endif
	if (target_x == x && target_y == y) return;

	editor_pointer_warp.x = target_x;
	editor_pointer_warp.y = target_y;
	editor_pointer_warp.time = Sys_DoubleTime ();
#ifdef USE_SDL3
	SDL_WarpMouseInWindow (window, target_x, target_y);
#else
	SDL_WarpMouseInWindow (window, (int)target_x, (int)target_y);
#endif
}

void IN_Init (void)
{
	textmode = Key_TextEntry ();
	playtest_window = COM_CheckParm ("-quiver-editor-playtest") != 0;
	gamepad_wait_for_release = playtest_window;

	if (textmode)
		SDL_StartTextInput (SDL3_GET_WINDOW);
	else
		SDL_StopTextInput (SDL3_GET_WINDOW);

	if (safemode || COM_CheckParm ("-nomouse"))
	{
		no_mouse = true;
		/* discard all mouse events when input is deactivated */
		IN_BeginIgnoringMouseEvents ();
	}

	Cvar_RegisterVariable (&in_debugkeys);
	Cvar_RegisterVariable (&joy_sensitivity_yaw);
	Cvar_RegisterVariable (&joy_sensitivity_pitch);
	Cvar_RegisterVariable (&joy_deadzone_look);
	Cvar_RegisterVariable (&joy_deadzone_move);
	Cvar_RegisterVariable (&joy_outer_threshold_look);
	Cvar_RegisterVariable (&joy_outer_threshold_move);
	Cvar_RegisterVariable (&joy_deadzone_trigger);
	Cvar_RegisterVariable (&joy_invert);
	Cvar_RegisterVariable (&joy_exponent);
	Cvar_RegisterVariable (&joy_exponent_move);
	Cvar_RegisterVariable (&joy_swapmovelook);
	Cvar_RegisterVariable (&joy_enable);
	Cvar_RegisterVariable (&joy_always_active);
	Cvar_RegisterVariable (&joy_rumble);
	Cvar_RegisterVariable (&gyro_enable);
	Cvar_RegisterVariable (&gyro_mode);
	Cvar_RegisterVariable (&gyro_turning_axis);
	Cvar_RegisterVariable (&gyro_yawsensitivity);
	Cvar_RegisterVariable (&gyro_pitchsensitivity);
	Cvar_RegisterVariable (&gyro_calibration_x);
	Cvar_RegisterVariable (&gyro_calibration_y);
	Cvar_RegisterVariable (&gyro_calibration_z);
	Cvar_RegisterVariable (&gyro_noise_thresh);
	Cvar_RegisterVariable (&joy_flick);
	Cvar_RegisterVariable (&joy_flick_time);
	Cvar_RegisterVariable (&joy_flick_recenter);
	Cvar_RegisterVariable (&joy_flick_deadzone);
	Cvar_RegisterVariable (&joy_flick_noise_thresh);
	Cvar_RegisterVariable (&joy_flick_adjust_speed);
	Cmd_AddCommand ("gyro_calibrate", IN_StartGyroCalibration_f);
	Cmd_AddCommand ("+gyroaction", IN_GyroActionDown);
	Cmd_AddCommand ("-gyroaction", IN_GyroActionUp);

	Cmd_AddCommand ("+altmodifier", IN_JoyAltModifierDown);
	Cmd_AddCommand ("-altmodifier", IN_JoyAltModifierUp);

	IN_Activate ();
	IN_StartupJoystick ();
#if defined(__APPLE__) && defined(USE_SDL3)
	if (!no_mouse)
		IN_InitMacRawMouse ();
#endif
}

void IN_Shutdown (void)
{
	IN_RestoreEditorCursor ();
#if defined(__APPLE__) && defined(USE_SDL3)
	IN_ShutdownMacRawMouse ();
#endif
	IN_Deactivate (true);
	IN_ShutdownJoystick ();
}

extern cvar_t cl_maxpitch; /* johnfitz -- variable pitch clamping */
extern cvar_t cl_minpitch; /* johnfitz -- variable pitch clamping */
extern cvar_t scr_fov;

void IN_MouseMotion (float dx, float dy)
{
	/* The mouse does not turn the view while the editor has it, or while someone is talking to the player. */
	if (EditorUI_IsActive () || ModelEditor_IsActive () || Faceposer_IsActive () || CL_Dialogue_Showing () || cls.state != ca_connected ||
		cls.signon != SIGNONS || key_dest != key_game || CL_AngleLocked ())
	{
		total_dx = 0;
		total_dy = 0;
		return;
	}
	total_dx += dx;
	total_dy += dy;
}

typedef struct joyaxis_s
{
	float x;
	float y;
} joyaxis_t;

// Returns the length of the given joystick axis.
static vec_t IN_AxisMagnitude (joyaxis_t axis)
{
	return sqrtf (axis.x * axis.x + axis.y * axis.y);
}

static qboolean IN_StickPastDeadzone (joyaxis_t axis, qboolean right, qboolean editing)
{
	const qboolean swapped = !editing && joy_swapmovelook.value;
	const qboolean look = right != swapped;
	float deadzone = look ? joy_deadzone_look.value : joy_deadzone_move.value;
	if (look && !editing && joy_flick.value && gyro_present && gyro_enable.value)
		deadzone = q_min (deadzone, joy_flick_deadzone.value);
	return IN_AxisMagnitude (axis) > q_max (0.0f, deadzone);
}

typedef struct
{
	qboolean down;
	double repeat_at;
	int sent_key;
} joykeystate_t;

typedef struct axisstate_s
{
	float axisvalue[SDL_GAMEPAD_AXIS_COUNT]; // normalized to +-1
} joyaxisstate_t;

static joykeystate_t joy_buttons[SDL_GAMEPAD_BUTTON_COUNT];
static joykeystate_t joy_triggers[2];
static joyaxisstate_t joy_axisstate;
static int joy_menu_direction;
static double joy_menu_repeat_at;

static const int deck_desktop_keys[] = {K_UPARROW, K_DOWNARROW, K_LEFTARROW, K_RIGHTARROW, K_ENTER, K_ESCAPE};
_Static_assert (countof (deck_desktop_keys) == K_BBUTTON - K_DPAD_UP + 1, "Deck navigation key mapping");

typedef enum { DECK_NO_PRESS, DECK_KEYBOARD_PRESS, DECK_GAMEPAD_PRESS } deck_press_source_t;

typedef struct
{
	deck_press_source_t unpaired;
	double pressed_at;
	qboolean skip_keyboard;
	qboolean skip_keyboard_repeat;
} deck_navigation_t;

static deck_navigation_t deck_navigation[countof (deck_desktop_keys)];

static const int deck_editor_keys[] = {
	K_UPARROW, K_DOWNARROW, K_LEFTARROW, K_RIGHTARROW, K_ENTER, K_ESCAPE, K_TAB, K_SPACE, K_CTRL, K_ALT,
	K_MOUSE1, K_MOUSE2, K_MOUSE3,
};

typedef struct
{
	double requested_at, native_at, trackpad_at;
	int keycode;
	keydest_t destination;
	qboolean pending, released, suppressed, space_text, modifier_sent;
#ifdef USE_SDL3
	qboolean trackpad_candidate, pointer_mode;
#endif
	mouse_position_t mouse_press, mouse_release;
} deck_editor_alias_t;

static deck_editor_alias_t deck_editor_aliases[countof (deck_editor_keys)];
static double deck_look_at;

static qboolean IN_IsDeckController (void)
{
	return joy_enable.value && joy_active_controller &&
		SDL_GetGamepadVendor (joy_active_controller) == 0x28de && SDL_GetGamepadProduct (joy_active_controller) == 0x1205;
}

static qboolean IN_EditorInputActive (void)
{
	return key_dest == key_game && EditorUI_IsActive ();
}

static qboolean IN_GamepadHandoffPending (void)
{
	/* Desktop aliases arrive through SDL events before IN_Commands polls the pad. */
	const qboolean editing = EditorUI_IsActive ();
	return gamepad_wait_for_release || editing != gamepad_was_editing ||
		(!SDL_GetKeyboardFocus () && (editing || playtest_window || Editor_ToggleKey (false)));
}

static qboolean IN_DeckAliasContext (int key)
{
	if (IN_EditorInputActive ())
		return key != K_MOUSE3;
	if (key_dest == key_menu)
		return (key >= K_UPARROW && key <= K_RIGHTARROW) || key == K_ENTER || key == K_ESCAPE;
	if (key_dest != key_game)
		return false;
	/* Desktop mode sends Escape for Menu and a left mouse click for R3. */
	return key == K_ESCAPE || (key == K_MOUSE1 && !ModelEditor_IsActive () && !Faceposer_IsActive ());
}

#ifdef USE_SDL3
/* The native Steam Deck mapping reports the left click as TOUCHPAD and the
 * right click as MISC2. The stock Steam Desktop layout also sends these
 * mouse buttons, which can arrive before or after the native press. */
static SDL_GamepadButton IN_DeckTrackpadForMouse (int key)
{
	if (key == K_MOUSE1) return SDL_GAMEPAD_BUTTON_MISC2;
	if (key == K_MOUSE3) return SDL_GAMEPAD_BUTTON_TOUCHPAD;
	return SDL_GAMEPAD_BUTTON_INVALID;
}
#endif

static qboolean IN_DeckTrackpadAliasContext (int key, const mouse_position_t *position)
{
#ifdef USE_SDL3
	if (IN_DeckTrackpadForMouse (key) != SDL_GAMEPAD_BUTTON_INVALID && IN_EditorInputActive () &&
		!IN_GamepadHandoffPending () && !EditorScripts_Active ())
	{
		const mouse_position_t *previous = mouse_event_position;
		mouse_event_position = position;
		const qboolean active = EditorUI_TrackpadMaterialsActive ();
		mouse_event_position = previous;
		return active;
	}
#endif
	return false;
}

static float IN_GamepadAxisValue (SDL_GamepadAxis axis)
{
	return SDL_GetGamepadAxis (joy_active_controller, axis) / 32768.0f;
}

static qboolean IN_DeckNativeInputForAlias (int key, qboolean editor_controls)
{
	if (key >= K_UPARROW && key <= K_RIGHTARROW)
	{
		const float x = IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_LEFTX);
		const float y = IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_LEFTY);
		const float axes[] = {-y, y, -x, x};
		const SDL_GamepadButton buttons[] = {
			SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
		};
		return axes[key - K_UPARROW] > 0.35f || SDL_GetGamepadButton (joy_active_controller, buttons[key - K_UPARROW]);
	}

	const float trigger = CLAMP (0.f, joy_deadzone_trigger.value, 1.f);
	switch (key)
	{
	case K_ENTER: return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_SOUTH);
	case K_ESCAPE:
		return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_EAST) ||
			SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_START);
	case K_TAB: return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_BACK);
	case K_SPACE: return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_NORTH);
	case K_CTRL: return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
	case K_ALT: return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
	case K_MOUSE1:
		return SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_RIGHT_STICK) ||
			(editor_controls && IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > trigger);
	case K_MOUSE2: return IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > trigger;
	default: return false;
	}
}

static void IN_DispatchMouseButton (int key, qboolean down, const mouse_position_t *position)
{
	if (IN_ControllerFlyWindow ()) return;
	const mouse_position_t *previous = mouse_event_position;
	mouse_event_position = position;
	IN_SetGamepadInputActive (false);
	Key_Event (key, down);
	mouse_event_position = previous;
	IN_UpdateEditorCursor ();
}

static void IN_SendEditorAlias (int key, deck_editor_alias_t *alias)
{
	const deck_editor_alias_t event = *alias;
	alias->pending = alias->released = alias->space_text = false;
	if (key == K_MOUSE1 || key == K_MOUSE2 || key == K_MOUSE3)
	{
		IN_DispatchMouseButton (key, true, &event.mouse_press);
		if (event.released)
			IN_DispatchMouseButton (key, false, &event.mouse_release);
		return;
	}
	IN_SetGamepadInputActive (false);
	Key_EventWithKeycode (key, true, event.keycode);
	if (event.space_text)
	{
		if (EditorScripts_Active ())
			EditorScripts_Text (" ");
		else
			EditorControls_TextInput (" ");
	}
	if (event.released)
		Key_Event (key, false);
}

/* Steam Desktop also sends keyboard and mouse events for these Deck inputs.
 * Wait briefly for the matching native input when the alias arrives first.
 * A press without a match remains an ordinary keyboard or mouse press. */
#define DECK_ALIAS_WINDOW 0.045
static qboolean IN_DeckEditorEvent (int key, qboolean down, qboolean repeat, qboolean modified, int keycode, const mouse_position_t *position)
{
	for (int i = 0; i < countof (deck_editor_keys); ++i)
	{
		if (key != deck_editor_keys[i])
			continue;
		deck_editor_alias_t *alias = &deck_editor_aliases[i];
		if (!down)
		{
			alias->modifier_sent = false;
			if (alias->suppressed)
			{
				alias->suppressed = false;
				return true;
			}
			if (alias->pending)
			{
				alias->released = true;
				if (position)
					alias->mouse_release = *position;
				return true;
			}
			return false;
		}
		if (IN_IsDeckController () && IN_GamepadHandoffPending () && IN_DeckNativeInputForAlias (key, true))
		{
			alias->pending = alias->released = alias->space_text = false;
			alias->suppressed = true;
			return true;
		}
		if (repeat)
			return alias->pending || alias->suppressed;
		if (alias->pending)
			IN_SendEditorAlias (key, alias);
		if (!IN_IsDeckController ())
			return false;

		const double now = Sys_DoubleTime ();
		const qboolean trackpad = alias->trackpad_at && now - alias->trackpad_at <= DECK_ALIAS_WINDOW;
		const qboolean context = IN_DeckAliasContext (key);
		alias->trackpad_at = 0;
		if (trackpad || (context &&
			(IN_DeckNativeInputForAlias (key, IN_EditorInputActive ()) || (alias->native_at && now - alias->native_at <= DECK_ALIAS_WINDOW))))
		{
			alias->suppressed = true;
			return true;
		}
		const qboolean trackpad_candidate = IN_DeckTrackpadAliasContext (key, position);
		if (!context && !trackpad_candidate)
			return false;
		/* Keep real keyboard modifiers immediate so Ctrl/Alt shortcuts
		 * retain their event order when using keyboard and pad together. */
		if (key == K_CTRL || key == K_ALT)
		{
			alias->modifier_sent = true;
			alias->requested_at = now;
			return false;
		}
		if (modified)
			return false;
		alias->requested_at = now;
		alias->keycode = keycode;
		alias->destination = key_dest;
		alias->pending = true;
#ifdef USE_SDL3
		alias->trackpad_candidate = trackpad_candidate;
		alias->pointer_mode = trackpad_candidate && EditorUI_GamepadPointerMode ();
#endif
		if (position)
			alias->mouse_press = *position;
		return true;
	}
	return false;
}

qboolean IN_DeckEditorTextInput (const char *text)
{
	if (strcmp (text, " ") || (!IN_EditorInputActive () && (!IN_IsDeckController () || !IN_GamepadHandoffPending ())))
		return false;
	for (int i = 0; i < countof (deck_editor_keys); ++i)
	{
		if (deck_editor_keys[i] != K_SPACE)
			continue;
		deck_editor_alias_t *alias = &deck_editor_aliases[i];
		if (alias->pending)
			alias->space_text = true;
		return alias->pending || alias->suppressed;
	}
	return false;
}

void IN_DeckEditorUpdateAliases (void)
{
	const qboolean deck_focused = IN_IsDeckController () && SDL_GetKeyboardFocus ();
	const double now = Sys_DoubleTime ();
	for (int i = 0; i < countof (deck_editor_keys); ++i)
	{
		const int key = deck_editor_keys[i];
		deck_editor_alias_t *alias = &deck_editor_aliases[i];
		const qboolean active = deck_focused && (IN_DeckAliasContext (key) ||
			(key == K_MOUSE3 && alias->pending && IN_EditorInputActive ()));
		if (active && IN_DeckNativeInputForAlias (key, IN_EditorInputActive ()))
		{
			alias->native_at = now;
			if (alias->modifier_sent && now - alias->requested_at <= DECK_ALIAS_WINDOW)
			{
				alias->modifier_sent = false;
				alias->suppressed = true;
				Key_Event (key, false);
			}
		}
		if (!alias->pending)
			continue;
		if (!active || key_dest != alias->destination || (alias->native_at && alias->native_at >= alias->requested_at))
		{
			alias->suppressed = !alias->released;
			alias->pending = alias->released = alias->space_text = false;
		}
		else if (now - alias->requested_at >= DECK_ALIAS_WINDOW)
			IN_SendEditorAlias (key, alias);
	}
}

void IN_MouseButtonEvent (int key, qboolean down, float x, float y)
{
	mouse_position_t position;
	IN_ScaleMouseCoords (x, y, &position.x, &position.y);
	if (!IN_DeckEditorEvent (key, down, false, false, 0, &position))
		IN_DispatchMouseButton (key, down, &position);
}

qboolean IN_MarkMouseMotion (float x, float y)
{
	if (IN_ControllerFlyWindow ()) return false;
	if (key_dest == key_game && EditorUI_GamepadPointerMode () && !EditorScripts_Active ())
	{
		/* A warp generates SDL motion too. Any other cursor movement takes priority,
		 * including motion Steam's Desktop layout already sent for the stick. */
		const qboolean from_gamepad = editor_pointer_warp.time && Sys_DoubleTime () - editor_pointer_warp.time <= 0.05 &&
			fabsf (x - editor_pointer_warp.x) < 1.0f && fabsf (y - editor_pointer_warp.y) < 1.0f;
		if (!from_gamepad)
		{
			memset (&editor_pointer_warp, 0, sizeof (editor_pointer_warp));
			IN_SetGamepadInputActive (false);
		}
		EditorUI_MouseMoved (from_gamepad);
		return true;
	}
	const qboolean deck = IN_IsDeckController ();
	const qboolean handoff = deck && IN_GamepadHandoffPending ();
	if (deck && (IN_EditorInputActive () || handoff))
	{
		const joyaxis_t stick = {IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_RIGHTX), IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_RIGHTY)};
		const double now = Sys_DoubleTime ();
		const qboolean editing = EditorUI_IsActive ();
		if (IN_StickPastDeadzone (stick, true, editing) ||
			(!editing && (fabsf (stick.x) > 0.1f || fabsf (stick.y) > 0.1f)))
			deck_look_at = now;
		if (deck_look_at && now - deck_look_at <= DECK_ALIAS_WINDOW)
			return false;
	}
	IN_SetGamepadInputActive (false);
	if (IN_EditorInputActive () && !EditorScripts_Active () && SDL_GetKeyboardFocus ())
	{
		EditorUI_MouseMoved (false);
		IN_UpdateEditorCursor ();
	}
	return true;
}

void IN_MouseWheelEvent (float y)
{
	if (IN_ControllerFlyWindow ()) return;
	IN_SetGamepadInputActive (false);
	if (!y) return;
	const int key = y > 0 ? K_MWHEELUP : K_MWHEELDOWN;
	Key_Event (key, true);
	Key_Event (key, false);
}

static qboolean IN_DeckUiPairedPress (int button, qboolean gamepad)
{
	if (button < K_DPAD_UP || button > K_BBUTTON || !IN_IsDeckController ())
		return false;

	deck_navigation_t *state = &deck_navigation[button - K_DPAD_UP];
	const deck_press_source_t source = gamepad ? DECK_GAMEPAD_PRESS : DECK_KEYBOARD_PRESS;
	const double now = Sys_DoubleTime ();
	/* Steam's Desktop layout can send a keyboard alias alongside the Deck's
	 * SDL button. Match one press from each source, including when the first
	 * press has already changed menus. Wayland can report both keyboards as one seat. */
	if (state->unpaired != DECK_NO_PRESS && state->unpaired != source && now - state->pressed_at <= 0.05)
	{
		state->unpaired = DECK_NO_PRESS;
		if (gamepad && (button == K_ABUTTON || button == K_BBUTTON))
			state->skip_keyboard_repeat = true;
		return true;
	}

	state->unpaired = DECK_NO_PRESS;
	if (key_dest == key_console && Key_GamepadNavigationActive ())
	{
		state->unpaired = source;
		state->pressed_at = now;
	}
	return false;
}

void IN_KeyboardEvent (int key, qboolean down, qboolean repeat, qboolean modified, int keycode)
{
	/* The Deck Desktop layout can send Tab and Escape alongside View and
	 * Menu. Let the native chord reach the editor before a pause menu can open. */
	if (!modified && key_dest == key_game && (key == K_TAB || key == K_ESCAPE) && IN_IsDeckController () &&
		SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_BACK) &&
		((key == K_TAB && EditorUI_IsActive ()) || (key == K_ESCAPE && Editor_ToggleKey (false))))
		return;

	if (IN_DeckEditorEvent (key, down, repeat, modified, keycode, NULL))
		return;

	for (int i = 0; i < countof (deck_desktop_keys); ++i)
	{
		if (key != deck_desktop_keys[i])
			continue;

		deck_navigation_t *state = &deck_navigation[i];
		if (!down)
		{
			const qboolean skip = state->skip_keyboard;
			state->skip_keyboard = state->skip_keyboard_repeat = false;
			if (skip)
				return;
		}
		else if (repeat)
		{
			if (state->skip_keyboard || state->skip_keyboard_repeat)
				return;
		}
		else
		{
			state->skip_keyboard_repeat = false;
			state->skip_keyboard = !modified && IN_DeckUiPairedPress (K_DPAD_UP + i, false);
			if (state->skip_keyboard)
				return;
		}
		break;
	}

	IN_SetGamepadInputActive (false);
	Key_EventWithKeycode (key, down, keycode);
}

/*
================
IN_ApplyEasing

assumes axis values are in [-1, 1] and the vector magnitude has been clamped at 1.
Raises the axis values to the given exponent, keeping signs.
================
*/
static joyaxis_t IN_ApplyEasing (joyaxis_t axis, float exponent)
{
	joyaxis_t result = {0};
	vec_t	  eased_magnitude;
	vec_t	  magnitude = IN_AxisMagnitude (axis);

	if (magnitude == 0)
		return result;

	eased_magnitude = powf (magnitude, exponent);

	result.x = axis.x * (eased_magnitude / magnitude);
	result.y = axis.y * (eased_magnitude / magnitude);
	return result;
}

/*
================

IN_ApplyDeadzone

in: raw joystick axis values converted to floats in +-1
out: applies a circular inner deadzone and a circular outer threshold and clamps the magnitude at 1
	 (my 360 controller is slightly non-circular and the stick travels further on the diagonals)

deadzone is expected to satisfy 0 < deadzone < 1 - outer_threshold
outer_threshold is expected to satisfy 0 < outer_threshold < 1 - deadzone

from https://github.com/jeremiah-sypult/Quakespasm-Rift
and adapted from http://www.third-helix.com/2013/04/12/doing-thumbstick-dead-zones-right.html
================
*/
static joyaxis_t IN_ApplyDeadzone (joyaxis_t axis, float deadzone, float outer_threshold)
{
	joyaxis_t result = {0};
	vec_t	  magnitude = IN_AxisMagnitude (axis);

	if (magnitude > deadzone)
	{
		const vec_t new_magnitude = q_min (1.0, (magnitude - deadzone) / (1.0 - deadzone - outer_threshold));
		const vec_t scale = new_magnitude / magnitude;
		result.x = axis.x * scale;
		result.y = axis.y * scale;
	}

	return result;
}

/*
================
IN_KeyForControllerButton
================
*/
static int IN_KeyForControllerButton (SDL_GamepadButton button)
{
	switch (button)
	{
	case SDL_GAMEPAD_BUTTON_SOUTH:
		return K_ABUTTON;
	case SDL_GAMEPAD_BUTTON_EAST:
		return K_BBUTTON;
	case SDL_GAMEPAD_BUTTON_WEST:
		return K_XBUTTON;
	case SDL_GAMEPAD_BUTTON_NORTH:
		return K_YBUTTON;
	case SDL_GAMEPAD_BUTTON_BACK:
		return K_TAB;
	case SDL_GAMEPAD_BUTTON_START:
		return K_ESCAPE;
	case SDL_GAMEPAD_BUTTON_LEFT_STICK:
		return K_LTHUMB;
	case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
		return K_RTHUMB;
	case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
		return K_LSHOULDER;
	case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
		return K_RSHOULDER;
	case SDL_GAMEPAD_BUTTON_DPAD_UP:
		return K_DPAD_UP;
	case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
		return K_DPAD_DOWN;
	case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
		return K_DPAD_LEFT;
	case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
		return K_DPAD_RIGHT;
	case SDL_GAMEPAD_BUTTON_MISC1:
		return K_MISC1;
	case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
		return K_PADDLE1;
	case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
		return K_PADDLE2;
	case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
		return K_PADDLE3;
	case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
		return K_PADDLE4;
	case SDL_GAMEPAD_BUTTON_TOUCHPAD:
		return K_TOUCHPAD;
	default:
		return 0;
	}
}

/*
================
IN_JoyKeyEvent

Sends a Key_Event if a unpressed -> pressed or pressed -> unpressed transition occurred,
and generates key repeats if the button is held down.

Adapted from DarkPlaces by lordhavoc
================
*/
static void IN_JoyKeyEvent (joykeystate_t *state, int key, qboolean down, double now)
{
	const qboolean repeatable = key >= K_DPAD_UP && key <= K_DPAD_RIGHT && Key_GamepadNavigationActive ();
	if (down != state->down)
	{
		state->down = down;
		state->repeat_at = down && repeatable ? now + 0.4 : 0.0;
		if (down)
		{
			IN_SetGamepadInputActive (true);
			if (key == K_TAB && key_dest == key_game && EditorUI_IsActive ())
				return;
			if (IN_DeckUiPairedPress (key, true))
				return;
			if (key == K_ESCAPE && key_dest == key_game && SDL_GetKeyboardFocus () &&
				SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_BACK) && Editor_ToggleKey (false))
				key = K_F9;
			state->sent_key = key;
			if (key_dest == key_console && (key == K_ABUTTON || key == K_BBUTTON) && Key_GamepadNavigationActive ())
				state->sent_key = deck_desktop_keys[key - K_DPAD_UP];
			Key_Event (state->sent_key, true);
		}
		else if (state->sent_key)
		{
			const int sent_key = state->sent_key;
			state->sent_key = 0;
			Key_Event (sent_key, false);
		}
	}
	else if (!repeatable)
		state->repeat_at = 0.0;
	else if (down && state->sent_key && state->repeat_at && now >= state->repeat_at)
	{
		state->repeat_at = now + 0.1;
		IN_SetGamepadInputActive (true);
		Key_Event (state->sent_key, true);
	}
}

#ifdef USE_SDL3
static void IN_DeckTrackpadEvent (SDL_GamepadButton button, qboolean down, double now)
{
	joykeystate_t *state = &joy_buttons[button];
	const qboolean apply = button == SDL_GAMEPAD_BUTTON_MISC2;
	if (down && !state->down && IN_EditorInputActive () && !EditorScripts_Active ())
	{
		for (int i = 0; i < countof (deck_editor_keys); ++i)
		{
			if (IN_DeckTrackpadForMouse (deck_editor_keys[i]) != button)
				continue;
			deck_editor_alias_t *alias = &deck_editor_aliases[i];
			const qboolean paired = alias->pending && alias->trackpad_candidate && alias->destination == key_dest &&
				alias->pointer_mode == EditorUI_GamepadPointerMode () && now - alias->requested_at <= DECK_ALIAS_WINDOW;
			const mouse_position_t *previous = mouse_event_position;
			if (paired)
				mouse_event_position = &alias->mouse_press;
			const qboolean handled = EditorUI_TrackpadMaterial (apply);
			mouse_event_position = previous;
			if (!handled)
				break;
			/* No key was sent, so the generic release only clears the button state. */
			state->down = true;
			IN_SetGamepadInputActive (true);
			if (paired)
			{
				alias->suppressed = !alias->released;
				alias->pending = alias->released = false;
			}
			else
				alias->trackpad_at = now;
			return;
		}
	}

	if (apply)
		state->down = down;
	else
		IN_JoyKeyEvent (state, K_TOUCHPAD, down, now);
}
#endif

void IN_ClearGamepadStates (void)
{
	IN_RestoreEditorCursor ();
	EditorUI_SetGamepadAxes (NULL);
	for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
		if (joy_buttons[i].sent_key)
			Key_Event (joy_buttons[i].sent_key, false);
	if (joy_triggers[0].down)
		Key_Event (K_LTRIGGER, false);
	if (joy_triggers[1].down)
		Key_Event (K_RTRIGGER, false);

	memset (joy_buttons, 0, sizeof (joy_buttons));
	memset (joy_triggers, 0, sizeof (joy_triggers));
	memset (deck_navigation, 0, sizeof (deck_navigation));
	memset (deck_editor_aliases, 0, sizeof (deck_editor_aliases));
	memset (&joy_axisstate, 0, sizeof (joy_axisstate));
	joy_menu_direction = 0;
	joy_menu_repeat_at = 0.0;
	joy_altmodifier_pressed = false;
	gyro_button_pressed = false;
	IN_SetGamepadInputActive (false);
	IN_ResetFlickState ();
}

void IN_WindowFocusLost (void)
{
	IN_RestoreEditorCursor ();
	const qboolean editing = EditorUI_IsActive ();
	if (!editing && !playtest_window && !Editor_ToggleKey (false)) return;
	if (editing) EditorUI_FocusLost ();
	gamepad_wait_for_release = true;
	IN_ClearGamepadStates ();
	Key_ClearStates ();
}

static qboolean IN_GamepadAtRest (qboolean editing)
{
#ifdef USE_SDL3
	if (IN_IsDeckController () && SDL_GetGamepadButton (joy_active_controller, SDL_GAMEPAD_BUTTON_MISC2))
		return false;
#endif
	for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
		if (IN_KeyForControllerButton ((SDL_GamepadButton)i) && SDL_GetGamepadButton (joy_active_controller, (SDL_GamepadButton)i))
			return false;

	const joyaxis_t left = {IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_LEFTX), IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_LEFTY)};
	const joyaxis_t right = {IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_RIGHTX), IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_RIGHTY)};
	const float trigger_threshold = CLAMP (0.f, joy_deadzone_trigger.value, 1.f);
	return !IN_StickPastDeadzone (left, false, editing) && !IN_StickPastDeadzone (right, true, editing) &&
		IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_LEFT_TRIGGER) <= trigger_threshold &&
		IN_GamepadAxisValue (SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) <= trigger_threshold;
}

static void IN_GamepadNavigate (float x, float y, double now)
{
	const float press_threshold = 0.55f;
	const float release_threshold = 0.35f;
	const int old_direction = joy_menu_direction;
	const float deflections[] = {-y, y, -x, x};
	int direction = old_direction;

	// Keep the current direction until the stick moves back toward center on that axis.
	if (!direction || deflections[direction - K_DPAD_UP] < release_threshold)
	{
		direction = 0;
		float strongest = press_threshold;
		for (int i = 0; i < countof (deflections); ++i)
		{
			if (deflections[i] > strongest)
			{
				direction = K_DPAD_UP + i;
				strongest = deflections[i];
			}
		}
	}
	joy_menu_direction = direction;

	if (!direction || !Key_GamepadNavigationActive ())
	{
		joy_menu_repeat_at = 0.0;
		return;
	}

	if (direction != old_direction || (joy_menu_repeat_at && now >= joy_menu_repeat_at))
	{
		const qboolean repeat = direction == old_direction;
		joy_menu_repeat_at = now + (repeat ? 0.1 : 0.4);
		IN_SetGamepadInputActive (true);
		Key_GamepadNavigate (direction, repeat);
	}
}

/*
================
IN_Commands

Emit key events for game controller buttons, including emulated buttons for analog sticks/triggers
================
*/
void IN_Commands (void)
{
	if (!joy_enable.value)
	{
		IN_ClearGamepadStates ();
		return;
	}

	if (!joy_active_controller)
		return;

	const qboolean editing = EditorUI_IsActive ();
	if (editing != gamepad_was_editing)
	{
		const qboolean pad_active = gamepad_input_active;
		gamepad_was_editing = editing;
		IN_ClearGamepadStates ();
		IN_SetGamepadInputActive (pad_active);
		gamepad_wait_for_release = true;
	}

	if ((editing || playtest_window || Editor_ToggleKey (false)) && !SDL_GetKeyboardFocus ())
	{
		if (!gamepad_wait_for_release)
			IN_ClearGamepadStates ();
		gamepad_wait_for_release = true;
		return;
	}
	if (gamepad_wait_for_release)
	{
		if (!IN_GamepadAtRest (editing))
			return;
		gamepad_wait_for_release = false;
	}

	const double now = Sys_DoubleTime ();
#ifdef USE_SDL3
	const qboolean deck = IN_IsDeckController ();
#endif
	// emit key events for controller buttons
	for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
	{
		const SDL_GamepadButton button = (SDL_GamepadButton)i;
		// Dispatch can poll again while a modal menu dialog is open.
#ifdef USE_SDL3
		if (deck && (button == SDL_GAMEPAD_BUTTON_TOUCHPAD || button == SDL_GAMEPAD_BUTTON_MISC2))
			IN_DeckTrackpadEvent (button, SDL_GetGamepadButton (joy_active_controller, button), now);
		else
#endif
		{
			const int key = IN_KeyForControllerButton (button);
			if (!key)
				continue;
			IN_JoyKeyEvent (&joy_buttons[i], key, SDL_GetGamepadButton (joy_active_controller, button), now);
		}
		if (!joy_active_controller || !joy_enable.value || editing != EditorUI_IsActive ())
			return;
	}

	for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
		joy_axisstate.axisvalue[i] = SDL_GetGamepadAxis (joy_active_controller, (SDL_GamepadAxis)i) / 32768.0f;

	const joyaxis_t left = {joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_LEFTX], joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_LEFTY]};
	const joyaxis_t right = {joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_RIGHTX], joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_RIGHTY]};
	const qboolean swapped = !editing && joy_swapmovelook.value;
	const joyaxis_t move_axis = swapped ? right : left;
	const joyaxis_t look_axis = swapped ? left : right;

	if (key_dest == key_game && !gamepad_input_active)
	{
		if (IN_AxisMagnitude (look_axis) > joy_deadzone_look.value || IN_AxisMagnitude (move_axis) > joy_deadzone_move.value)
			IN_SetGamepadInputActive (true);
	}

	if (EditorUI_IsActive () && key_dest == key_game && !EditorScripts_Active ())
	{
		const joyaxis_t move = IN_ApplyEasing (IN_ApplyDeadzone (left, joy_deadzone_move.value, joy_outer_threshold_move.value), joy_exponent_move.value);
		const joyaxis_t look = IN_ApplyEasing (IN_ApplyDeadzone (right, joy_deadzone_look.value, joy_outer_threshold_look.value), joy_exponent.value);
		const editor_ui_gamepad_axes_t axes = {
			.strafe = move.x, .forward = -move.y, .pointer_x = look.x, .pointer_y = look.y,
			.yaw_rate = look.x * joy_sensitivity_yaw.value,
			.pitch_rate = look.y * joy_sensitivity_pitch.value * (joy_invert.value ? -1.f : 1.f),
			.active = IN_GamepadInputActive (),
		};
		EditorUI_SetGamepadAxes (&axes);
	}
	else
		EditorUI_SetGamepadAxes (NULL);

	IN_GamepadNavigate (left.x, left.y, now);

	const int trigger_keys[] = {K_LTRIGGER, K_RTRIGGER};
	const int trigger_axes[] = {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
	const float trigger_threshold = CLAMP (0.f, joy_deadzone_trigger.value, 1.f);
	for (int i = 0; i < countof (joy_triggers); ++i)
	{
		const float threshold = joy_triggers[i].down ? q_max (0.f, trigger_threshold - 0.05f) : trigger_threshold;
		IN_JoyKeyEvent (&joy_triggers[i], trigger_keys[i], joy_axisstate.axisvalue[trigger_axes[i]] > threshold, now);
	}
	IN_UpdateEditorCursor ();

	if (IN_JoyActive () && IN_HasRumble () && !gyro_calibration_samples && joy_rumble.value > 0.f)
	{
		const float strength = CLAMP (0.f, joy_rumble.value, 1.f) * 65535.f;
		const float low = IN_ClampedFraction (S_GetLoFreqLevel (), 0.067f, 0.45f);
		float		high = IN_ClampedFraction (S_GetHiFreqLevel (), 0.061f, 0.45f);
		high *= high;
		IN_Rumble ((uint16_t)(low * strength), (uint16_t)(high * strength), 100);
	}
}

static qboolean IN_GamepadLeaning (void)
{
	for (int i = 0; i < countof (in_lean.down); ++i)
	{
		const int key = in_lean.down[i];
		if (key >= K_LTHUMB && key <= K_TOUCHPAD_ALT)
			return true;
	}
	return false;
}

/*
================
IN_JoyMove
================
*/
void IN_JoyMove (usercmd_t *cmd)
{
	float		  speed;
	joyaxis_t	  moveRaw, moveDeadzone, moveEased;
	joyaxis_t	  lookRaw, lookDeadzone, lookEased;
	extern cvar_t sv_maxspeed;

	if (!joy_enable.value)
		return;

	if (!joy_active_controller)
		return;

	if (cl.paused || key_dest != key_game || EditorUI_IsActive () || ModelEditor_IsActive () || Faceposer_IsActive () || CL_Dialogue_Showing ())
		return;

	moveRaw.x = joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_LEFTX];
	moveRaw.y = joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_LEFTY];
	lookRaw.x = joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_RIGHTX];
	lookRaw.y = joy_axisstate.axisvalue[SDL_GAMEPAD_AXIS_RIGHTY];

	if (joy_swapmovelook.value)
	{
		joyaxis_t temp = moveRaw;
		moveRaw = lookRaw;
		lookRaw = temp;
	}

	moveDeadzone = IN_ApplyDeadzone (moveRaw, joy_deadzone_move.value, joy_outer_threshold_move.value);
	lookDeadzone = IN_ApplyDeadzone (lookRaw, joy_deadzone_look.value, joy_outer_threshold_look.value);

	moveEased = IN_ApplyEasing (moveDeadzone, joy_exponent_move.value);
	lookEased = IN_ApplyEasing (lookDeadzone, joy_exponent.value);

	if ((in_speed.state & 1) ^ (cl_alwaysrun.value != 0.0 || cl_forwardspeed.value >= sv_maxspeed.value))
		// running
		speed = sv_maxspeed.value;
	else if (cl_forwardspeed.value >= sv_maxspeed.value)
		// not running, with always run = vanilla
		speed = q_min (sv_maxspeed.value, cl_forwardspeed.value / cl_movespeedkey.value);
	else
		// not running, with always run = off or quakespasm
		speed = cl_forwardspeed.value;

	cmd->sidemove += speed * moveEased.x;
	cmd->forwardmove -= speed * moveEased.y;

	if (CL_AngleLocked ())
		return;

	if (IN_GamepadLeaning ())
	{
		cl_lean_want[0] = lookDeadzone.x;
		cl_lean_want[1] = -lookDeadzone.y;
		IN_ResetFlickState ();
		return;
	}

	if (joy_flick.value && gyro_present && gyro_enable.value)
	{
		float		   angle = anglemod (atan2f (lookRaw.y, lookRaw.x) * (180.f / M_PI) + 90.f);
		const float	   magnitude = IN_AxisMagnitude (lookRaw);
		const qboolean active = magnitude > joy_flick_deadzone.value;
		const qboolean was_active = flick.previous_scale > joy_flick_deadzone.value;

		if (active != was_active && !was_active)
		{
			flick.previous_fraction = 0.f;
			flick.yaw = angle > 180.f ? angle - 360.f : angle;
			flick.pitch = cl.viewangles[PITCH];
		}
		else if (active)
		{
			float delta = angle - flick.previous_angle;
			if (delta > 180.f)
				delta -= 360.f;
			else if (delta < -180.f)
				delta += 360.f;
			if (joy_flick_noise_thresh.value > 0.f)
			{
				float filter = fabsf (delta) / joy_flick_noise_thresh.value;
				if (filter < 1.f)
				{
					filter = 0.05f + 0.95f * filter * filter;
					delta *= filter;
					angle = anglemod (flick.previous_angle + delta);
				}
			}
			flick.yaw_delta += delta;
		}

		float delta = joy_flick_adjust_speed.value > 0.f ? flick.yaw_delta * q_min (1.0, host_rawframetime * joy_flick_adjust_speed.value) : flick.yaw_delta;
		if (fabsf (delta) > 0.01f)
		{
			cl.viewangles[YAW] -= delta;
			flick.yaw_delta -= delta;
		}

		float		fraction = joy_flick_time.value > 0.f ? CLAMP (0.f, flick.previous_fraction + host_rawframetime / joy_flick_time.value, 1.f) : 1.f;
		const float eased = 1.f - (1.f - fraction) * (1.f - fraction);
		const float previous_eased = 1.f - (1.f - flick.previous_fraction) * (1.f - flick.previous_fraction);
		delta = eased - previous_eased;
		cl.viewangles[YAW] -= flick.yaw * delta;
		cl.viewangles[PITCH] -= flick.pitch * delta * CLAMP (0.f, joy_flick_recenter.value, 1.f);

		flick.previous_scale = magnitude;
		flick.previous_angle = angle;
		flick.previous_fraction = fraction;
	}
	else
	{
		IN_ResetFlickState ();
		const double frame_time = host_rawframetime;
		cl.viewangles[YAW] -= lookEased.x * joy_sensitivity_yaw.value * frame_time;
		cl.viewangles[PITCH] += lookEased.y * joy_sensitivity_pitch.value * (joy_invert.value ? -1.0 : 1.0) * frame_time;

		if (lookEased.x != 0 || lookEased.y != 0)
			V_StopPitchDrift ();
	}

	/* johnfitz -- variable pitch clamping */
	if (cl.viewangles[PITCH] > cl_maxpitch.value)
		cl.viewangles[PITCH] = cl_maxpitch.value;
	if (cl.viewangles[PITCH] < cl_minpitch.value)
		cl.viewangles[PITCH] = cl_minpitch.value;
}

static void IN_GyroMove (void)
{
	float scale;
	if (!gyro_enable.value || !gyro_present || !IN_JoyActive () || gyro_calibration_samples || cl.paused || key_dest != key_game || CL_AngleLocked () ||
		EditorUI_IsActive () || ModelEditor_IsActive () || Faceposer_IsActive () || CL_Dialogue_Showing ())
		return;

	scale = (180.f / M_PI) * host_rawframetime;
	scale *= tanf (DEG2RAD (r_refdef.basefov) * 0.5f) / tanf (DEG2RAD (scr_fov.value) * 0.5f);
	switch ((int)gyro_mode.value)
	{
	case GYRO_BUTTON_ENABLES:
		if (!gyro_button_pressed)
			return;
		break;
	case GYRO_BUTTON_DISABLES:
		if (gyro_button_pressed)
			return;
		break;
	case GYRO_BUTTON_INVERTS_DIR:
		if (gyro_button_pressed)
			scale = -scale;
		break;
	default:
		break;
	}

	cl.viewangles[YAW] += scale * gyro_yaw * gyro_yawsensitivity.value;
	cl.viewangles[PITCH] -= scale * gyro_pitch * gyro_pitchsensitivity.value;
	V_StopPitchDrift ();
	cl.viewangles[PITCH] = CLAMP (cl_minpitch.value, cl.viewangles[PITCH], cl_maxpitch.value);
}

void IN_MouseMove (usercmd_t *cmd)
{
	float dmx, dmy;
	float sens;

	sens = tan (DEG2RAD (r_refdef.basefov) * 0.5f) / tan (DEG2RAD (scr_fov.value) * 0.5f);
	sens *= sensitivity.value;

	dmx = total_dx * sens;
	dmy = total_dy * sens;

	total_dx = 0;
	total_dy = 0;

	// do pause check after resetting total_d* so mouse movements during pause don't accumulate
	if (cl.paused || key_dest != key_game)
		return;

	// A desktop gamepad layout may also send mouse motion from the aim stick.
	if (IN_GamepadLeaning ())
		return;

	if (CL_Leaning ())
	{
		/* Leaning, a slow mouse leans the player and the view stays where
		 * it looks; a quick one turns the view as ever. */
		float aim[2];
		CL_LeanMouse (m_yaw.value * dmx, m_pitch.value * dmy, (float)host_frametime, aim);
		cl.viewangles[YAW] -= aim[0];
		cl.viewangles[PITCH] = CLAMP (cl_minpitch.value, cl.viewangles[PITCH] + aim[1], cl_maxpitch.value);
		if (aim[0] || aim[1]) V_StopPitchDrift ();
		return;
	}
	else
	{
		/* What leaning still owed the view when the button was let go. */
		float aim[2];
		CL_LeanSettle ((float)host_frametime, aim);
		cl.viewangles[YAW] -= aim[0];
		cl.viewangles[PITCH] = CLAMP (cl_minpitch.value, cl.viewangles[PITCH] + aim[1], cl_maxpitch.value);
	}

	if ((in_strafe.state & 1) || (lookstrafe.value && (in_mlook.state & 1)))
		cmd->sidemove_accumulator += m_side.value * dmx;
	else
		cl.viewangles[YAW] -= m_yaw.value * dmx;

	if (in_mlook.state & 1)
	{
		if (dmx || dmy)
			V_StopPitchDrift ();
	}

	if ((in_mlook.state & 1) && !(in_strafe.state & 1))
	{
		cl.viewangles[PITCH] += m_pitch.value * dmy;
		/* johnfitz -- variable pitch clamping */
		if (cl.viewangles[PITCH] > cl_maxpitch.value)
			cl.viewangles[PITCH] = cl_maxpitch.value;
		if (cl.viewangles[PITCH] < cl_minpitch.value)
			cl.viewangles[PITCH] = cl_minpitch.value;
	}
	else
	{
		if ((in_strafe.state & 1) && noclip_anglehack)
			cmd->upmove_accumulator -= m_forward.value * dmy;
		else
			cmd->forwardmove_accumulator -= m_forward.value * dmy;
	}
}

void IN_Move (usercmd_t *cmd)
{
	// We only want the latest joystick movements
	cmd->forwardmove = 0;
	cmd->sidemove = 0;
	cmd->upmove = 0;

	IN_JoyMove (cmd);
	IN_GyroMove ();
	IN_MouseMove (cmd);
}

void IN_ClearStates (void) {}

void IN_UpdateInputMode (void)
{
	/* The editor has a free mouse while the game has the keys, and so does a talk: its replies can be pointed at. */
	static qboolean editor_cursor = false;
	const qboolean	talking = !EditorUI_IsActive () && !ModelEditor_IsActive () && !Faceposer_IsActive () && CL_Dialogue_Showing ();
	qboolean		want_editor_cursor = (EditorUI_IsActive () || ModelEditor_IsActive () || Faceposer_IsActive () || talking) && key_dest == key_game;
	if (want_editor_cursor != editor_cursor)
	{
		IN_RestoreEditorCursor ();
		editor_cursor = want_editor_cursor;
		if (editor_cursor)
		{
#ifdef USE_SDL3
			SDL_SetWindowRelativeMouseMode ((SDL_Window *)VID_GetWindow (), false);
#else
			SDL_SetRelativeMouseMode (SDL_FALSE);
#endif
			IN_EndIgnoringMouseEvents ();
			if (talking && !no_mouse)
			{
				/* It starts in the middle of the window, over the game and not over a reply. */
				int width, height;
				SDL_GetWindowSize ((SDL_Window *)VID_GetWindow (), &width, &height);
				SDL_WarpMouseInWindow ((SDL_Window *)VID_GetWindow (), width / 2, height / 2);
			}
		}
		else if (key_dest == key_game && cls.state == ca_connected)
			IN_Activate ();
	}
	IN_UpdateEditorCursor ();
	qboolean want_textmode = Key_TextEntry ();
	if (textmode != want_textmode)
	{
		textmode = want_textmode;
		if (in_debugkeys.value)
			Con_Printf ("SDL_EnableUNICODE %d time: %g\n", textmode, Sys_DoubleTime ());
		if (textmode)
		{
			SDL_StartTextInput (SDL3_GET_WINDOW);
			if (in_debugkeys.value)
				Con_Printf ("SDL_StartTextInput time: %g\n", Sys_DoubleTime ());
		}
		else
		{
			SDL_StopTextInput (SDL3_GET_WINDOW);
			if (in_debugkeys.value)
				Con_Printf ("SDL_StopTextInput time: %g\n", Sys_DoubleTime ());
		}
	}
}
