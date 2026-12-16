#include "input.h"

#include <cmath>
#include <cstring>

#include "platform.h"
#include "scene.h"

namespace mq::input {

using namespace platform;

namespace {

// Rewired's gamepad template elements.
enum Element {
	LSX = 0, LSY = 1, RSX = 2, RSY = 3, BTN_A = 4, BTN_B = 5, BTN_X = 7, BTN_Y = 8, LB = 10, LT = 11, RB = 12,
	RT = 13, BACK = 14, START = 15, GUIDE = 16, LS = 17, RS = 18, DUP = 19, DRIGHT = 20, DDOWN = 21, DLEFT = 22,
};

struct Binding {
	int category;
	const char *action;
	int element;
	int range;  // 0 full axis, 1 positive half, 2 negative half
	int contribution; // a button adding to an axis: 0 positive, 1 negative
};

// From the Rewired Input Manager prefab's gamepad maps (template 83b427e4), with the d-pad added to the menus'
// directions so they move as a console player expects.
const Binding bindings[] = {
	{ 0, "AxisX", LSX, 0, 0 }, { 0, "AxisY", LSY, 0, 0 }, { 0, "AxisX", RSX, 0, 0 }, { 0, "AxisY", RSY, 0, 0 },
	{ 0, "Jump", BTN_A, 0, 0 }, { 0, "Stomp", BTN_X, 0, 0 }, { 0, "Map", BTN_Y, 0, 0 }, { 0, "SMombo", LT, 0, 0 },
	{ 0, "Dash", RB, 0, 0 }, { 0, "Pause", BACK, 0, 0 }, { 0, "Pause", START, 0, 0 }, { 0, "Pause", GUIDE, 0, 0 },
	{ 0, "AxisY", DUP, 0, 0 }, { 0, "AxisX", DRIGHT, 0, 0 }, { 0, "AxisY", DDOWN, 0, 1 }, { 0, "AxisX", DLEFT, 0, 1 },

	{ 1, "AxisX", LSX, 0, 0 }, { 1, "AxisX", RSX, 0, 0 }, { 1, "Jump", BTN_A, 0, 0 }, { 1, "InteractNPC", BTN_X, 0, 0 },
	{ 1, "Map", BTN_Y, 0, 0 }, { 1, "SMombo", LT, 0, 0 }, { 1, "Dash", RB, 0, 0 }, { 1, "AxisX", DRIGHT, 0, 0 },
	{ 1, "AxisX", DLEFT, 0, 1 }, { 1, "Pause", START, 0, 0 },

	{ 2, "Left", LSX, 2, 0 }, { 2, "Right", LSX, 1, 0 }, { 2, "Down", LSY, 2, 0 }, { 2, "Up", LSY, 1, 0 },
	{ 2, "UIConfirm", BTN_A, 0, 0 }, { 2, "UIBack", BTN_B, 0, 0 }, { 2, "Pause", BACK, 0, 0 },
	{ 2, "Pause", START, 0, 0 }, { 2, "AxisX", DLEFT, 0, 1 }, { 2, "AxisX", DRIGHT, 0, 0 },
	{ 2, "Left", DLEFT, 0, 0 }, { 2, "Right", DRIGHT, 0, 0 }, { 2, "Up", DUP, 0, 0 }, { 2, "Down", DDOWN, 0, 0 },
	{ 2, "HUDLeft", DLEFT, 0, 0 }, { 2, "HUDRight", DRIGHT, 0, 0 }, { 2, "HUDUp", DUP, 0, 0 },
	{ 2, "HUDDown", DDOWN, 0, 0 }, { 2, "HUDLeft", LSX, 2, 0 }, { 2, "HUDRight", LSX, 1, 0 },
	{ 2, "HUDUp", LSY, 1, 0 }, { 2, "HUDDown", LSY, 2, 0 },
};

constexpr int MAX_ACTIONS = 64;
const char *action_names[MAX_ACTIONS];
int action_count = 0;

int action_index(const char *name)
{
	for (int i = 0; i < action_count; i++)
		if (std::strcmp(action_names[i], name) == 0)
			return i;
	if (action_count < MAX_ACTIONS) {
		action_names[action_count] = name;
		return action_count++;
	}
	return -1;
}

struct State {
	float value[MAX_ACTIONS] = {};
	bool held[MAX_ACTIONS] = {};
	bool prev[MAX_ACTIONS] = {};
};
State frame_state, fixed_state;
bool enabled_cat[3] = { true, false, false };
bool all_enabled = true;
Pad pad;
float vibration_left = 0, vibration_amount = 0;

float element_value(const Pad &p, int e)
{
	auto b = [&](uint32_t bit) { return (p.buttons & bit) ? 1.0f : 0.0f; };
	switch (e) {
	case LSX: return p.lx;
	case LSY: return p.ly;
	case RSX: return p.rx;
	case RSY: return p.ry;
	case BTN_A: return b(PAD_A);
	case BTN_B: return b(PAD_B);
	case BTN_X: return b(PAD_X);
	case BTN_Y: return b(PAD_Y);
	case LB: return b(PAD_LB);
	case LT: return p.lt;
	case RB: return b(PAD_RB);
	case RT: return p.rt;
	case BACK: return b(PAD_BACK);
	case START: return b(PAD_START);
	case GUIDE: return 0;
	case LS: return b(PAD_LS);
	case RS: return b(PAD_RS);
	case DUP: return b(PAD_UP);
	case DRIGHT: return b(PAD_RIGHT);
	case DDOWN: return b(PAD_DOWN);
	case DLEFT: return b(PAD_LEFT);
	}
	return 0;
}

void compute(State &s)
{
	for (int i = 0; i < action_count; i++) {
		s.prev[i] = s.held[i];
		s.value[i] = 0;
	}
	float v[MAX_ACTIONS] = {};
	for (const Binding &bd : bindings) {
		if (!all_enabled || !enabled_cat[bd.category])
			continue;
		int a = action_index(bd.action);
		if (a < 0)
			continue;
		float x = element_value(pad, bd.element);
		if (bd.range == 1)
			x = x > 0 ? x : 0;
		else if (bd.range == 2)
			x = x < 0 ? -x : 0;
		if (bd.contribution == 1)
			x = -x;
		// The binding with the largest magnitude wins, as Rewired combines them.
		if (std::fabs(x) > std::fabs(v[a]))
			v[a] = x;
	}
	for (int i = 0; i < action_count; i++) {
		s.value[i] = v[i];
		s.held[i] = std::fabs(v[i]) > 0.5f;
	}
}

State &state() { return g_time.in_fixed ? fixed_state : frame_state; }

} // namespace

void update(bool fixed)
{
	if (!fixed) {
		pad = read_pad(0);
		if (vibration_left > 0) {
			vibration_left -= g_time.unscaled_delta;
			if (vibration_left <= 0)
				rumble(0, 0, 0);
		}
	}
	compute(fixed ? fixed_state : frame_state);
}

bool get_button(const char *a)
{
	int i = action_index(a);
	return i >= 0 && state().held[i];
}

bool get_button_down(const char *a)
{
	int i = action_index(a);
	return i >= 0 && state().held[i] && !state().prev[i];
}

bool get_button_up(const char *a)
{
	int i = action_index(a);
	return i >= 0 && !state().held[i] && state().prev[i];
}

float get_axis(const char *a)
{
	int i = action_index(a);
	return i >= 0 ? state().value[i] : 0;
}

bool any_button_down()
{
	State &s = state();
	for (int i = 0; i < action_count; i++)
		if (s.held[i] && !s.prev[i])
			return true;
	return false;
}

void set_category_enabled(int category, bool enabled)
{
	if (category >= 0 && category < 3)
		enabled_cat[category] = enabled;
}

bool category_enabled(int category) { return category >= 0 && category < 3 && enabled_cat[category]; }

void set_all_enabled(bool enabled) { all_enabled = enabled; }

void set_vibration(float amount, float duration)
{
	vibration_amount = amount;
	vibration_left = duration;
	rumble(0, amount, amount);
}

} // namespace mq::input
