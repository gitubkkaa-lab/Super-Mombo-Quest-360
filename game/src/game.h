// What the engine asks of the game around its loop.
#pragma once

#include <string>

#include "scene.h"

namespace mq {

void game_init();
std::string start_scene(int argc, char **argv); // "--scene Name" for testing; empty for the build order
void scene_loaded(Scene &scene);
void game_frame(Scene &scene);
void render_overlay(Scene &scene);

// Hooks for the PC test bots (testbot_pc.cpp, in the PC build only): null on the Xbox.
struct TestHooks {
	int (*save_slot)() = nullptr;      // a save to load as the scene wakes, or -1
	void (*frame)(Scene &) = nullptr;  // after each frame's updates
	bool (*draw)() = nullptr;          // false: this frame is not drawn (bots that only read the state)
	const char *prefs_file = nullptr;  // the player prefs kept elsewhere (bots leave the player's own alone)
};
extern TestHooks g_test;

} // namespace mq
