// The game read its controls through a Rewired Player: named actions in three map categories (0 Default,
// 1 InteractNPC, 2 UI) bound to the gamepad. This is that player, over the Xbox 360 pad, with the bindings the
// game's Rewired Input Manager gave its gamepad template.
#pragma once

#include <string>

namespace mq::input {

void update(bool fixed); // once per frame before Update, and once per fixed step before FixedUpdate

bool get_button(const char *action);
bool get_button_down(const char *action);
bool get_button_up(const char *action);
float get_axis(const char *action);
bool any_button_down();

void set_category_enabled(int category, bool enabled);
bool category_enabled(int category);
void set_all_enabled(bool enabled);

void set_vibration(float amount, float duration);

} // namespace mq::input
