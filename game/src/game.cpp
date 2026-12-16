#include "game.h"

#include <cstring>
#include <map>

#include "platform.h"
#include "unity.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- PlayerPrefs

namespace {

std::map<std::string, std::string> prefs;
bool prefs_dirty = false;
const char *PREFS_FILE = "save/prefs.txt";

void load_prefs()
{
	std::vector<uint8_t> bytes;
	if (g_test.prefs_file)
		PREFS_FILE = g_test.prefs_file;
	if (!platform::read_file(PREFS_FILE, bytes))
		return;
	std::string text(bytes.begin(), bytes.end());
	size_t s = 0;
	while (s < text.size()) {
		size_t e = text.find('\n', s);
		if (e == std::string::npos)
			e = text.size();
		std::string line = text.substr(s, e - s);
		size_t tab = line.find('\t');
		if (tab != std::string::npos)
			prefs[line.substr(0, tab)] = line.substr(tab + 1);
		s = e + 1;
	}
}

} // namespace

namespace PlayerPrefs {
bool HasKey(const std::string &key) { return prefs.count(key) != 0; }
int GetInt(const std::string &key, int fallback)
{
	auto it = prefs.find(key);
	return it == prefs.end() ? fallback : atoi(it->second.c_str());
}
float GetFloat(const std::string &key, float fallback)
{
	auto it = prefs.find(key);
	return it == prefs.end() ? fallback : (float)atof(it->second.c_str());
}
std::string GetString(const std::string &key, const std::string &fallback)
{
	auto it = prefs.find(key);
	return it == prefs.end() ? fallback : it->second;
}
void SetInt(const std::string &key, int v)
{
	prefs[key] = std::to_string(v);
	prefs_dirty = true;
}
void SetFloat(const std::string &key, float v)
{
	char b[32];
	snprintf(b, sizeof b, "%.9g", v);
	prefs[key] = b;
	prefs_dirty = true;
}
void SetString(const std::string &key, const std::string &v)
{
	std::string clean = v;
	for (auto &c : clean)
		if (c == '\n' || c == '\t')
			c = ' ';
	prefs[key] = clean;
	prefs_dirty = true;
}
void DeleteKey(const std::string &key)
{
	prefs.erase(key);
	prefs_dirty = true;
}
void Save()
{
	if (!prefs_dirty)
		return;
	std::string out;
	for (auto &kv : prefs)
		out += kv.first + "\t" + kv.second + "\n";
	platform::write_file(PREFS_FILE, out.data(), out.size());
	prefs_dirty = false;
}
} // namespace PlayerPrefs

int SceneManager::ActiveSceneIndex()
{
	const auto &l = scene_list();
	std::string n = ActiveSceneName();
	for (size_t i = 0; i < l.size(); i++)
		if (l[i] == n)
			return (int)i;
	return -1;
}

// ------------------------------------------------------------------------------------------------- events

void invoke_event(const Component *owner, const Json &event)
{
	for (const Json &call : event["m_PersistentCalls"]["m_Calls"].elements()) {
		if (call["m_CallState"].i(2) == 0)
			continue;
		const std::string method = call["m_MethodName"].is_string() ? call["m_MethodName"].str() : "";
		if (method.empty())
			continue;
		const Json &args = call["m_Arguments"];
		int mode = call["m_Mode"].i(1);
		Component *target_comp = owner->ref_component(call["m_Target"]);
		GameObject *target = target_comp ? target_comp->go : owner->ref_object(call["m_Target"]);
		if (!target)
			continue;
		if (!target_comp && method == "SetActive") {
			target->set_active(args["m_BoolArgument"].b());
			continue;
		}
		if (target_comp) {
			if (auto *anim = dynamic_cast<Animator *>(target_comp)) {
				if (method == "SetTrigger")
					anim->set_trigger(args["m_StringArgument"].str());
				else if (method == "Play")
					anim->play(args["m_StringArgument"].str());
				continue;
			}
			if (method == "set_enabled") {
				set_enabled(target_comp, args["m_BoolArgument"].b());
				continue;
			}
			(void)mode;
			target_comp->message(method, &call);
			continue;
		}
		target->send(method, &call);
	}
}

// ------------------------------------------------------------------------------------------------- the loop's hooks

void game_init() { load_prefs(); }

std::string start_scene(int argc, char **argv)
{
	for (int i = 1; i + 1 < argc; i++)
		if (std::strcmp(argv[i], "--scene") == 0)
			return argv[i + 1];
	return "";
}

void scene_loaded(Scene &) {}

TestHooks g_test;

void game_frame(Scene &sc)
{
	PlayerPrefs::Save();
	if (g_test.frame)
		g_test.frame(sc);
}

void render_overlay(Scene &) {}

} // namespace mq
