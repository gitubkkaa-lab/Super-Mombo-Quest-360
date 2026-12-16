// Unity's animation, re-made for what the game's clips hold: sprite swaps, transform curves, colour and
// enable/active curves, and events; animator controllers with parameters, transitions and 1D blend trees.
#pragma once

#include <unordered_map>

#include "scene.h"

namespace mq {

struct Curve {
	struct Key {
		float t, v, in, out;
	};
	std::vector<Key> keys;
	float eval(float t) const;
	bool empty() const { return keys.empty(); }
};

struct AnimClip {
	enum class Kind : uint8_t { Sprite, Position, Scale, Euler, Float };
	struct Binding {
		std::string path;
		Kind kind = Kind::Float;
		std::string attr;
		int cls = 0;
		std::string script;
		std::vector<std::pair<float, int>> sprite_keys;
		Curve x, y, z; // vectors; x alone for floats
	};
	struct Event {
		float time;
		std::string fn;
		Json arg; // {"s": string, "f": float, "i": int}, owned so clips outlive their scene file
	};
	std::string name;
	float rate = 60, start = 0, stop = 0;
	bool loop = false;
	std::vector<Binding> bindings;
	std::vector<Event> events;
	float length() const { return stop - start > 0 ? stop - start : 1.0f / (rate > 0 ? rate : 60); }

	static std::unique_ptr<AnimClip> load(const Json &j);
};

struct AnimController {
	struct Condition {
		int mode; // 1 if, 2 if not, 3 greater, 4 less, 6 equals, 7 not equal
		std::string param;
		float threshold;
	};
	struct Transition {
		int to = -1;
		bool exit = false, has_exit = false, fixed = true, can_self = true;
		float exit_time = 0, duration = 0, offset = 0;
		std::vector<Condition> conds;
	};
	struct State {
		std::string name, tag;
		int clip = -1;
		float speed = 1;
		std::string speed_param;
		std::string blend_param;
		std::vector<std::pair<float, int>> blend; // threshold, clip
		std::vector<Transition> trans;
	};
	struct Layer {
		std::string name;
		int default_state = 0;
		float weight = 1;
		std::vector<State> states;
		std::vector<Transition> any;
	};
	struct Param {
		std::string name;
		int type; // 1 float, 3 int, 4 bool, 9 trigger
		float value;
	};
	std::string name;
	std::vector<Param> params;
	std::vector<Layer> layers;
	int base = -1; // an override controller: the base, and its clip swaps
	std::unordered_map<int, int> overrides;

	static std::unique_ptr<AnimController> load(const Json &j);
};

struct Font {
	struct Glyph {
		float x, y, w, h; // atlas pixels, y from the atlas's bottom
		float bx, by, adv;
	};
	std::string name;
	int texture = -1;
	float size = 1, scale = 1, line = 0, ascent = 0, descent = 0, base = 0, pad = 5;
	bool sdf = true;
	std::unordered_map<uint32_t, Glyph> chars;
	const Glyph *glyph(uint32_t c) const
	{
		auto it = chars.find(c);
		return it == chars.end() ? nullptr : &it->second;
	}
	static std::unique_ptr<Font> load(const Json &j);
};

class Animator : public Component {
public:
	int controller = -1;
	int update_mode = 0; // 0 normal, 1 physics, 2 unscaled
	float speed = 1;

	void set_bool(const std::string &name, bool v) { set_param(name, v ? 1.0f : 0.0f); }
	void set_float(const std::string &name, float v) { set_param(name, v); }
	void set_int(const std::string &name, int v) { set_param(name, (float)v); }
	void set_trigger(const std::string &name) { set_param(name, 1); }
	void reset_trigger(const std::string &name) { set_param(name, 0); }
	bool get_bool(const std::string &name) const { return get_param(name) > 0.5f; }
	float get_float(const std::string &name) const { return get_param(name); }
	int get_int(const std::string &name) const { return (int)get_param(name); }
	bool has_param(const std::string &name) const;

	void play(const std::string &state, int layer = -1, float normalized_time = -1);
	bool is_in_state(const std::string &state, int layer = 0) const;
	bool state_has_tag(const std::string &tag, int layer = 0) const;
	float normalized_time(int layer = 0) const;
	float current_length(int layer = 0) const;
	std::string current_state_name(int layer = 0) const;
	const AnimClip *current_clip(int layer = 0) const;
	bool in_transition(int = 0) const { return false; }

	void awake() override;
	void on_enable() override;
	void evaluate(float dt); // the scene calls it after every behaviour's update
	void rebind() { bound_ = false; }
	std::unique_ptr<Component> clone() const override;

private:
	struct LayerState {
		int state = 0;
		float time = 0; // seconds into the state (scaled by its speed)
		float prev_norm = 0;
		bool entered = false;
	};
	std::vector<LayerState> layers_;
	std::vector<float> values_;
	const AnimController *ctrl_ = nullptr;      // the structure
	const AnimController *override_ = nullptr;  // clip swaps
	struct Target {
		GameObject *go = nullptr;
	};
	std::unordered_map<std::string, GameObject *> paths_;
	bool bound_ = false;
	bool started_once_ = false;
	// play() ran since the last evaluate: SetActive(true) then Play() in one call, whose awake / on_enable the port runs
	// afterwards, must keep the state played rather than reset to the default one.
	bool fresh_play_ = false;
	uint64_t play_frame_ = 0; // the frame of the last play()

	void set_param(const std::string &name, float v);
	float get_param(const std::string &name) const;
	int param_index(const std::string &name) const;
	void resolve();
	void reset_state();
	int clip_of(const AnimController::State &s) const;
	int map_clip(int clip) const;
	void enter(int layer, int state, float offset_norm);
	bool conditions_met(const AnimController::Transition &t, float prev_norm, float norm, bool ignore_exit);
	void consume_triggers(const AnimController::Transition &t);
	void sample(const AnimClip &clip, float t);
	void fire_events(const AnimClip &clip, float from, float to, bool looped);
	GameObject *target(const std::string &path);
};

// Applies one clip at time t to an object tree directly, without an Animator (the legacy Animation component).
void sample_clip(GameObject *root, const AnimClip &clip, float t);

} // namespace mq
