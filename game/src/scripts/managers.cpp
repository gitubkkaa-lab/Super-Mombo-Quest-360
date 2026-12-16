// Localization (I2), audio and saves.
#include "scripts.h"

#include <cctype>

#include "../platform.h"
#include "../audio.h"
#include "../render.h"
#include "../game.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- localization

namespace localization {

namespace {
std::vector<std::string> names;
std::unordered_map<std::string, std::vector<std::string>> terms;
std::string current = "English (United States)";
int current_index = 0;
bool loaded = false;
} // namespace

bool load()
{
	if (loaded)
		return true;
	loaded = true;
	std::vector<uint8_t> bytes;
	if (!platform::read_file("i2.json", bytes))
		return false;
	Json j = Json::parse((const char *)bytes.data(), bytes.size());
	for (const Json &l : j["languages"].elements())
		names.push_back(l["name"].str());
	for (const auto &kv : j["terms"].items()) {
		std::vector<std::string> v;
		for (const Json &s : kv.second["v"].elements())
			v.push_back(s.is_string() ? s.str() : "");
		terms[kv.first] = std::move(v);
	}
	return true;
}

bool has_language(const std::string &name)
{
	load();
	return std::find(names.begin(), names.end(), name) != names.end();
}

void set_language(const std::string &name)
{
	load();
	auto it = std::find(names.begin(), names.end(), name);
	if (it == names.end())
		return;
	current = name;
	current_index = (int)(it - names.begin());
	// LocalizationManager.CurrentLanguage changes every Localize at once.
	if (Scene *s = current_scene())
		for (auto &o : s->objects)
			if (!o->destroyed)
				o->send("OnLocalize");
}

const std::string &language() { return current; }

const std::vector<std::string> &languages()
{
	load();
	return names;
}

std::string system_language()
{
	// Application.systemLanguage, as I2 maps it to the languages the game ships.
	static const char *const by_code[][2] = { { "pt", "Portuguese (Brazil)" }, { "it", "Italian (Italy)" },
		{ "de", "German (Germany)" }, { "es", "Spanish (Spain)" }, { "fr", "French (France)" } };
	std::string code = platform::language_code();
	for (auto &l : by_code)
		if (code == l[0])
			return l[1];
	return "English (United States)";
}

std::vector<std::string> numbered_keys(const std::string &prefix)
{
	std::vector<std::string> out;
	for (int i = 1; i < 1000; i++) {
		std::string key = prefix + std::to_string(i);
		std::string t = get(key);
		if (t.empty())
			break;
		if (t[0] != '@')
			out.push_back(key);
	}
	return out;
}

bool has_term(const std::string &term)
{
	load();
	return terms.count(term) != 0;
}

std::string get(const std::string &term)
{
	load();
	auto it = terms.find(term);
	if (it == terms.end())
		return "";
	const auto &v = it->second;
	if (current_index < (int)v.size() && !v[current_index].empty())
		return v[current_index];
	return v.empty() ? "" : v[0];
}

} // namespace localization

// I2's Localize: sets its object's text to its term's translation, once per language: a script that writes the
// text afterwards keeps it until the language changes.
class Localize : public Component {
public:
	std::string term, localized_language;
	bool localized = false;
	MQ_CLONE(Localize)
	void awake() override
	{
		term = fstring(this, "mTerm");
		if (fbool(this, "LocalizeOnAwake", true))
			OnLocalize();
	}
	void start() override { OnLocalize(); }
	void on_enable() override
	{
		if (started)
			OnLocalize();
	}
	void OnLocalize(bool force = false)
	{
		if (!force && localized && localized_language == localization::language())
			return;
		if (term.empty() || !localization::has_term(term))
			return;
		localized = true;
		localized_language = localization::language();
		std::string text = fstring(this, "TermPrefix") + localization::get(term) + fstring(this, "TermSuffix");
		if (Text *t = go->get<Text>())
			t->text = text;
	}
	void SetTerm(const std::string &t)
	{
		term = t;
		OnLocalize(true);
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "OnLocalize") {
			OnLocalize(true);
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(Localize, "Localize");

// ------------------------------------------------------------------------------------------------- AudioManager

AudioManager *AudioManager::Instance = nullptr;

void AudioManager::awake()
{
	if (Instance && Instance != this) {
		destroy(go);
		return;
	}
	Instance = this;
	defaultVolume = ffloat(this, "defaultVolume", 0.8f);
	dont_destroy_on_load(go);
	audio::init();
	audio::set_volumes(musicVolume, sfxVolume);
}

void AudioManager::SetMusicVolume(float v)
{
	musicVolume = v;
	audio::set_volumes(musicVolume, sfxVolume);
	PlayerPrefs::SetFloat("Music_Volume", v);
}

void AudioManager::SetSFXVolume(float v)
{
	sfxVolume = v;
	audio::set_volumes(musicVolume, sfxVolume);
	PlayerPrefs::SetFloat("Sfx_Volume", v);
}

void AudioManager::PlaySFX(const std::string &event) { audio::play_event(event); }

void AudioManager::PlayMusic(const std::string &event) { audio::play_music(event); }

bool AudioManager::regionMusicPending = true;

void AudioManager::PlayerMusic(const std::string &region)
{
	regionMusicPending = region == "THEME" || region == "INTRONIGHT" || region == "INTROLAIR";
	static const char *const table[][2] = { { "TDM", "MonstersTrail" }, { "MLAIR", "MomboWorld" },
		{ "FLIN", "InfestedForest" }, { "OPOUSO", "LandingArea" }, { "ATVC", "VulcanAltar" }, { "AP", "PrimalTree" },
		{ "DSI", "Desert" }, { "LAB", "ForgottenLabyrinth" }, { "TEMP", "AtomTemple" }, { "BOSS", "BossBattle" },
		{ "MINIBOSS", "MiniBossBattle" }, { "THEME", "MomboThemeTest" }, { "CUSTOM", "ForgottenLabyrinth" },
		{ "INTRONIGHT", "IntroNightmare" }, { "INTROLAIR", "IntroMomboWorld" }, { "EVIL", "NightmareKingTheme" },
		{ "EVILBATTLE", "NightmareKingBattle" }, { "EVILMOMBOBATTLE", "EvilMomboBattle" }, { "GSHIP", "PirateShip" } };
	StopMusic();
	for (auto &r : table)
		if (region == r[0]) {
			audio::play_music(std::string("event:/Music/") + r[1]);
			return;
		}
}

void AudioManager::StopMusic() { audio::stop_music(); }

void AudioManager::on_destroy()
{
	if (Instance == this)
		Instance = nullptr;
}

MQ_BEHAVIOUR(AudioManager, "AudioManager");

// ------------------------------------------------------------------------------------------------- saves

SaveLoadManager *SaveLoadManager::Instance = nullptr;

// A gamertag as a folder name: letters and digits kept, the rest (spaces among them) as '_'.
static std::string profile_folder(const std::string &tag)
{
	std::string f;
	for (char c : tag)
		f += std::isalnum((unsigned char)c) ? c : '_';
	return f.empty() ? "_" : f;
}

static std::string legacy_slot_file(int slot) { return "save/slot" + std::to_string(slot) + ".json"; }

static std::string slot_file(int slot)
{
	if (!platform::accounts() || !SaveLoadManager::Instance)
		return legacy_slot_file(slot);
	const std::string &p = SaveLoadManager::Instance->profile;
	if (p.empty())
		return ""; // nobody signed in: no slots
	return "save/" + profile_folder(p) + "/slot" + std::to_string(slot) + ".json";
}

bool SaveLoadManager::HasProfile() const { return !platform::accounts() || !profile.empty(); }

void SaveLoadManager::SetProfile(const std::string &gamertag)
{
	profile = gamertag;
	if (profile.empty())
		return;
	// The saves from before profiles (save/slotN.json) go, once, to the first profile signed in that has none.
	std::vector<uint8_t> b;
	if (platform::read_file("save/profiles_migrated.txt", b))
		return;
	bool any_old = false;
	for (int i = 1; i <= maxSlot; i++)
		any_old |= platform::read_file(legacy_slot_file(i), b);
	if (!any_old || haveSavedData())
		return;
	for (int i = 1; i <= maxSlot; i++)
		if (platform::read_file(legacy_slot_file(i), b))
			platform::write_file(slot_file(i), b.data(), b.size());
	platform::write_file("save/profiles_migrated.txt", profile.data(), profile.size());
	log("saves: the slots from before profiles went to %s", profile.c_str());
}

void SaveLoadManager::awake()
{
	if (Instance)
		return;
	Instance = this;
	currentSaveSlot = fint(this, "currentSaveSlot");
	maxSlot = fint(this, "maxSlot", 3);
	loadedData = GameSaveData();
	if (God::_god && God::_god->customBuild)
		NewGame();
	if (g_test.save_slot) // PC test bots only
		if (int s = g_test.save_slot(); s >= 0)
			LoadSavedData(s, false);
}

void SaveLoadManager::on_destroy()
{
	if (Instance == this)
		Instance = nullptr;
}

void SaveLoadManager::NewGame(int slot) { LoadSavedData(slot, true); }

bool SaveLoadManager::SaveDataFileExist(int slot) const
{
	std::string f = slot_file(slot);
	std::vector<uint8_t> b;
	return !f.empty() && platform::read_file(f, b);
}

bool SaveLoadManager::haveSavedData() const
{
	for (int i = 1; i <= maxSlot; i++)
		if (SaveDataFileExist(i))
			return true;
	return false;
}

GameSaveData SaveLoadManager::LoadSaveDataFile(int slot)
{
	GameSaveData keep = loadedData;
	int keep_slot = currentSaveSlot;
	LoadSavedData(slot, false);
	GameSaveData d = loadedData;
	loadedData = keep;
	currentSaveSlot = keep_slot;
	return d;
}

std::string SaveLoadManager::KingSkinPref() const
{
	if (!platform::accounts())
		return "KingMomboUnlocked";
	return profile.empty() ? "" : "KingMomboUnlocked_" + profile_folder(profile);
}

// The King Mombo skin from the title menu's Konami code (NewGameScreen::KonamiStep), in every save of the profile.
static void konami_skin(GameSaveData &d)
{
	std::string key = SaveLoadManager::Instance ? SaveLoadManager::Instance->KingSkinPref() : "";
	if (!key.empty() && PlayerPrefs::GetInt(key) == 1)
		d.receivedKingSkin = true;
}

void SaveLoadManager::LoadSavedData(int slot, bool clear)
{
	if (God::_god)
		God::_god->isFirstLoad = true;
	currentSaveSlot = slot;
	if (clear || !SaveDataFileExist(slot)) {
		loadedData = GameSaveData();
		konami_skin(loadedData);
		SaveData();
		return;
	}
	std::vector<uint8_t> b;
	platform::read_file(slot_file(slot), b);
	Json j = Json::parse((const char *)b.data(), b.size());
	GameSaveData &d = loadedData;
	d = GameSaveData();
	auto s = [&](const char *k, std::string &v) { if (j[k].is_string()) v = j[k].str(); };
	auto i = [&](const char *k, int &v) { if (j[k].is_number()) v = j[k].i(); };
	auto f = [&](const char *k, float &v) { if (j[k].is_number()) v = j[k].f(); };
	auto bl = [&](const char *k, bool &v) { if (!j[k].is_null()) v = j[k].b(); };
	s("lastLoadedScene", d.lastLoadedScene);
	s("currentScene", d.currentScene);
	s("checkPointScene", d.checkPointScene);
	i("currentLives", d.currentLives);
	i("currentHP", d.currentHP);
	i("activeMombo", d.activeMombo);
	i("totalCrystals", d.totalCrystals);
	i("totalCoins", d.totalCoins);
	f("timePlayed", d.timePlayed);
	f("timeAttack", d.timeAttack);
	i("enterInSceneWay", d.enterInSceneWay);
	s("lastTotemRoom", d.lastTotemRoom);
	bl("currentSceneIsBoss", d.currentSceneIsBoss);
	bl("completedTutorial", d.completedTutorial);
	bl("changeMombo", d.changeMombo);
	i("currentRegion", d.currentRegion);
	i("coinsCollectedInTutorial", d.coinsCollectedInTutorial);
	bl("tomeOnDsiCoinDoorTalked", d.tomeOnDsiCoinDoorTalked);
	bl("EvilMomboKilled", d.EvilMomboKilled);
	bl("finalHistoryShowed", d.finalHistoryShowed);
	auto ints = [&](const char *k, std::vector<int> &v, bool keep_size) {
		const Json &a = j[k];
		if (!a.is_array())
			return;
		if (!keep_size)
			v.clear();
		for (size_t n = 0; n < a.size(); n++) {
			if (keep_size && n < v.size())
				v[n] = a[n].i();
			else if (!keep_size)
				v.push_back(a[n].i());
		}
	};
	ints("upgradeLevels", d.upgradeLevels, true);
	ints("equipedItems", d.equipedItems, false);
	if (j["alfredoItemsBool"].is_array())
		for (size_t n = 0; n < j["alfredoItemsBool"].size() && n < d.alfredoItemsBool.size(); n++)
			d.alfredoItemsBool[n] = j["alfredoItemsBool"][n].b();
	i("momboBasicSkin", d.momboBasicSkin);
	bl("receivedGoldSkin", d.receivedGoldSkin);
	bl("receivedKingSkin", d.receivedKingSkin);
	for (auto &kv : d.bossKilled)
		if (!j["bossKilled"][kv.first.c_str()].is_null())
			kv.second = j["bossKilled"][kv.first.c_str()].b();
	auto flags = [&](const char *k, std::map<std::string, bool> &m) {
		if (j[k].is_object())
			for (const auto &kv : j[k].items())
				m[kv.first] = kv.second.b();
	};
	flags("rescued", d.rescued);
	flags("unlockedAnimals", d.unlockedAnimals);
	flags("animalHouseQuest", d.animalHouseQuest);
	flags("dialogsUsed", d.dialogsUsed);
	flags("unlockedTeleport", d.unlockedTeleport);
	flags("openedDoors", d.openedDoors);
	if (j["tomeOnFreeAreaDialogs"].is_object())
		for (const auto &kv : j["tomeOnFreeAreaDialogs"].items())
			d.tomeOnFreeAreaDialogs[kv.first] = kv.second.i();
	auto bools = [](const Json &a, std::vector<bool> &v) {
		v.clear();
		for (size_t n = 0; n < a.size(); n++)
			v.push_back(a[n].b());
	};
	if (j["levels"].is_object())
		for (const auto &kv : j["levels"].items()) {
			const Json &l = kv.second;
			SavedLevelData &s = d.levels[kv.first];
			s.levelName = kv.first;
			s.wasDiscovered = l["wasDiscovered"].b();
			s.comboStats = l["comboStats"].i();
			s.crystalsStats = l["crystalsStats"].i();
			s.momboCoinStats = l["momboCoinStats"].i();
			s.clearedArena = l["clearedArena"].b();
			s.openedJail = l["openedJail"].b();
			bools(l["openedPinata"], s.openedPinata);
			bools(l["interactedObject"], s.interactedObject);
		}
	konami_skin(d);
}

void SaveLoadManager::SaveData()
{
	const GameSaveData &d = loadedData;
	auto q = [](const std::string &v) {
		std::string o = "\"";
		for (char c : v) {
			if (c == '"' || c == '\\')
				o += '\\';
			o += c;
		}
		return o + "\"";
	};
	std::string out = "{";
	out += "\"lastLoadedScene\":" + q(d.lastLoadedScene) + ",\"currentScene\":" + q(d.currentScene) +
		",\"checkPointScene\":" + q(d.checkPointScene) + ",\"currentLives\":" + std::to_string(d.currentLives) +
		",\"currentHP\":" + std::to_string(d.currentHP) + ",\"activeMombo\":" + std::to_string(d.activeMombo) +
		",\"totalCrystals\":" + std::to_string(d.totalCrystals) + ",\"totalCoins\":" + std::to_string(d.totalCoins) +
		",\"timePlayed\":" + std::to_string(d.timePlayed) + ",\"timeAttack\":" + std::to_string(d.timeAttack) +
		",\"enterInSceneWay\":" + std::to_string(d.enterInSceneWay) + ",\"lastTotemRoom\":" + q(d.lastTotemRoom) +
		",\"currentSceneIsBoss\":" + (d.currentSceneIsBoss ? "true" : "false") + ",\"completedTutorial\":" +
		(d.completedTutorial ? "true" : "false") + ",\"changeMombo\":" + (d.changeMombo ? "true" : "false") +
		",\"bossKilled\":{";
	bool first = true;
	for (auto &kv : d.bossKilled) {
		out += (first ? "" : ",") + q(kv.first) + ":" + (kv.second ? "true" : "false");
		first = false;
	}
	out += "}";
	auto b = [](bool v) { return std::string(v ? "true" : "false"); };
	auto flags = [&](const char *k, const std::map<std::string, bool> &m) {
		out += std::string(",\"") + k + "\":{";
		bool first = true;
		for (auto &kv : m) {
			out += (first ? "" : ",") + q(kv.first) + ":" + b(kv.second);
			first = false;
		}
		out += "}";
	};
	flags("rescued", d.rescued);
	flags("unlockedAnimals", d.unlockedAnimals);
	flags("animalHouseQuest", d.animalHouseQuest);
	flags("dialogsUsed", d.dialogsUsed);
	flags("unlockedTeleport", d.unlockedTeleport);
	flags("openedDoors", d.openedDoors);
	out += ",\"tomeOnFreeAreaDialogs\":{";
	first = true;
	for (auto &kv : d.tomeOnFreeAreaDialogs) {
		out += (first ? "" : ",") + q(kv.first) + ":" + std::to_string(kv.second);
		first = false;
	}
	out += "}";
	out += ",\"currentRegion\":" + std::to_string(d.currentRegion) +
		",\"coinsCollectedInTutorial\":" + std::to_string(d.coinsCollectedInTutorial) +
		",\"tomeOnDsiCoinDoorTalked\":" + b(d.tomeOnDsiCoinDoorTalked) + ",\"EvilMomboKilled\":" +
		b(d.EvilMomboKilled) + ",\"finalHistoryShowed\":" + b(d.finalHistoryShowed);
	auto ints = [](const std::vector<int> &v) {
		std::string o = "[";
		for (size_t n = 0; n < v.size(); n++)
			o += (n ? "," : "") + std::to_string(v[n]);
		return o + "]";
	};
	out += ",\"upgradeLevels\":" + ints(d.upgradeLevels) + ",\"equipedItems\":" + ints(d.equipedItems);
	out += ",\"alfredoItemsBool\":[";
	for (size_t n = 0; n < d.alfredoItemsBool.size(); n++)
		out += (n ? "," : "") + b(d.alfredoItemsBool[n]);
	out += "],\"momboBasicSkin\":" + std::to_string(d.momboBasicSkin) + ",\"receivedGoldSkin\":" +
		b(d.receivedGoldSkin) + ",\"receivedKingSkin\":" + b(d.receivedKingSkin);
	auto bools = [&](const std::vector<bool> &v) {
		std::string o = "[";
		for (size_t n = 0; n < v.size(); n++)
			o += (n ? "," : "") + b(v[n]);
		return o + "]";
	};
	out += ",\"levels\":{";
	first = true;
	for (auto &kv : d.levels) {
		const SavedLevelData &l = kv.second;
		out += (first ? "" : ",") + q(kv.first) + ":{\"wasDiscovered\":" + b(l.wasDiscovered) +
			",\"comboStats\":" + std::to_string(l.comboStats) + ",\"crystalsStats\":" + std::to_string(l.crystalsStats) +
			",\"momboCoinStats\":" + std::to_string(l.momboCoinStats) + ",\"clearedArena\":" + b(l.clearedArena) +
			",\"openedJail\":" + b(l.openedJail) + ",\"openedPinata\":" + bools(l.openedPinata) +
			",\"interactedObject\":" + bools(l.interactedObject) + "}";
		first = false;
	}
	out += "}}";
	std::string file = slot_file(currentSaveSlot);
	if (!file.empty()) // nobody signed in: nowhere to save (the menu doesn't start a game then)
		platform::write_file(file, out.data(), out.size());
}

MQ_BEHAVIOUR(SaveLoadManager, "SaveLoadManager");

} // namespace mq
