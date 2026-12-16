// Rooms: BaseSceneManager (entering, leaving, restarting, pausing), Exit, and the region maps (MapManager) that name
// each exit's room.
#include <set>

#include "scripts.h"

#include "../platform.h"

namespace mq {

BaseSceneManager *BaseSceneManager::_baseSceneManager = nullptr;
bool BaseSceneManager::changeSceneWithExit = false;

static GameSaveData &save() { return SaveLoadManager::Instance->loadedData; }
static bool have_save() { return SaveLoadManager::Instance != nullptr; }

static void apply_time_scale()
{
	if (God::_god)
		Time::setTimeScale(God::_god->timeMultiplyer * God::_god->gameFrameRate);
	else
		Time::setTimeScale(1);
}

// ------------------------------------------------------------------------------------------------- map data

namespace map_data {

static const char *const names[] = { "TDM", "FLIN", "MLAIR", "ATVC", "OPOUSO", "AP", "DSI", "LAB", "TEMP", "NEUTRAL", "CUSTOM", "EVIL", "GSHIP" };

const char *region_name(int region) { return region >= 0 && region < 13 ? names[region] : "NEUTRAL"; }

// Each region's file: one line per room, "Room={json}".
static const std::unordered_map<std::string, std::string> &region_rooms(int region)
{
	static std::unordered_map<int, std::unordered_map<std::string, std::string>> cache;
	auto it = cache.find(region);
	if (it != cache.end())
		return it->second;
	auto &rooms = cache[region];
	std::vector<uint8_t> bytes;
	if (platform::read_file(std::string("mapdata/") + region_name(region) + ".txt", bytes)) {
		std::string text(bytes.begin(), bytes.end());
		size_t at = 0;
		while (at < text.size()) {
			size_t end = text.find('\n', at);
			if (end == std::string::npos)
				end = text.size();
			std::string line = text.substr(at, end - at);
			at = end + 1;
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			size_t eq = line.find('=');
			if (eq != std::string::npos)
				rooms[line.substr(0, eq)] = line.substr(eq + 1);
		}
	}
	return rooms;
}

LevelData level(int region, const std::string &scene)
{
	LevelData d;
	d.levelName = scene;
	const auto &rooms = region_rooms(region);
	auto it = rooms.find(scene);
	if (it == rooms.end())
		return d;
	Json j = Json::parse(it->second.data(), it->second.size());
	d.found = true;
	d.region = j["region"].i();
	d.roomPosition = jvec2(j["roomPosition"]);
	d.roomSize = jvec2(j["roomSize"]);
	d.levelType = j["levelType"].i();
	const char *keys[4] = { "exitLeftTop", "exitRightTop", "exitLeftBottom", "exitRightBottom" };
	for (int i = 0; i < 4; i++) {
		const Json &e = j[keys[i]];
		if (e["roomName"].is_string())
			d.exits[i].roomName = e["roomName"].str();
		d.exits[i].exitId = e["exitId"].i(-1);
		d.exits[i].exitPosition = jvec2(e["exitPosition"]);
	}
	return d;
}

std::vector<std::string> room_names(int region)
{
	std::vector<std::string> out;
	for (const auto &kv : region_rooms(region))
		out.push_back(kv.first);
	std::sort(out.begin(), out.end());
	return out;
}

} // namespace map_data

// ------------------------------------------------------------------------------------------------- Exit

// Whether a room is in the build: the Xbox package carries only the port's scenes, listed in scenes/available.json.
// Without that list (the PC build reads every converted scene) all are.
static bool scene_available(const std::string &name)
{
	static bool loaded = false, all = true;
	static std::set<std::string> names;
	if (!loaded) {
		loaded = true;
		std::vector<uint8_t> bytes;
		if (platform::read_file("scenes/available.json", bytes)) {
			all = false;
			Json j = Json::parse((const char *)bytes.data(), bytes.size());
			for (const Json &s : j.elements())
				if (s.is_string())
					names.insert(s.str());
		}
	}
	return all || names.count(name) != 0;
}

class Exit : public Component {
public:
	std::string sceneToLoad;
	int _exitReference = 0;
	bool isForFinalBoss = false;
	MQ_CLONE(Exit)
	void awake() override
	{
		// The scene manager's Awake runs first (execution order) and may have named the room already.
		if (sceneToLoad.empty())
			sceneToLoad = fstring(this, "sceneToLoad");
		_exitReference = fint(this, "_exitReference");
		isForFinalBoss = fbool(this, "isForFinalBoss");
		if (SpriteRenderer *r = go->get<SpriteRenderer>())
			r->enabled = false;
	}
	void start() override
	{
		if (isForFinalBoss)
			return;
		// A way out of what's ported is a wall.
		if (!sceneToLoad.empty() && sceneToLoad != "none" && !scene_available(sceneToLoad)) {
			for (auto &c : go->components)
				if (Collider *col = dynamic_cast<Collider *>(c.get()))
					col->is_trigger = false;
			sceneToLoad = "none";
			return;
		}
		const char *glow = sceneToLoad.find("_r_") != std::string::npos ? "recoverGlow"
			: sceneToLoad.find("_a_") != std::string::npos                ? "arenaGlow"
																		  : nullptr;
		if (!glow)
			return;
		if (GameObject *g = instantiate(ref_object_field(glow))) {
			int num = _exitReference == BaseSceneManager::RightBottom || _exitReference == BaseSceneManager::RightTop ? 1 : -1;
			g->set_position(go->position() - Vec2(0.5f * num, 0));
			g->set_local_scale({ (float)num, 1, 1 });
		}
	}
	void on_trigger_enter(Collider *other) override
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (!s || !is_base_mombo(other->go) || s->sceneChanging)
			return;
		if (isForFinalBoss) {
			if (God::_god)
				God::_god->enterInSceneWay = God::LoadDirectly;
			s->LoadSceneDirectly("OPouso");
			return;
		}
		if (!sceneToLoad.empty() && sceneToLoad != "none")
			s->CollidedWithExit(sceneToLoad);
	}
};
MQ_BEHAVIOUR(Exit, "Exit");

GameObject *exit_object(Exit *e) { return e->go; }
int exit_reference(Exit *e) { return e->_exitReference; }

// ------------------------------------------------------------------------------------------------- BaseSceneManager

void BaseSceneManager::awake()
{
	_baseSceneManager = this;
	isPlayableScene = fbool(this, "isPlayableScene");
	bossScene = fbool(this, "bossScene");
	isGhostShip = fbool(this, "isGhostShip");
	bossTotemRoomName = fstring(this, "bossTotemRoomName");
	isArena = fbool(this, "isArena");
	maxSceneCombo = fint(this, "maxSceneCombo");
	totalCrystalsInScene = fint(this, "totalCrystalsInScene");
	_thisRegion = fint(this, "_thisRegion", 9);
	_exits = fref_list<Exit>(this, "_exits");
	_exits.erase(std::remove(_exits.begin(), _exits.end(), nullptr), _exits.end());
	tileMap = ref_field<Tilemap>("tileMap");
	npcPosition = ref_object_field("npcPosition");
	ghostShipNPC = ref_object_field("ghostShipNPC");
	teleportPosition = ref_object_field("teleportPosition");
	healingTransform = ref_object_field("healingTransform");
	forceBossScene = fbool(this, "forceBossScene");
	isEvilMombo = fbool(this, "isEvilMombo");
	isNightmareKingBoss = fbool(this, "isNightmareKingBoss");
	isCreditScene = fbool(this, "isCreditScene");
	questPanelMax = ffloat(this, "questPanelMax", 10);
	questPanelMin = ffloat(this, "questPanelMin", 1.5f);
	if (isCreditScene || !have_save())
		return;
	if (God::_god && God::_god->customBuild)
		_thisRegion = 10;
	else if (_thisRegion == 9) {
		std::string n = GetSceneName();
		if (God::_god && God::_god->enterInSceneWay == God::NPC && n == "dsi_to_OPouso")
			_thisRegion = 4;
		else if (God::_god && God::_god->enterInSceneWay == God::NPC && n == "tdm_to_flin")
			_thisRegion = 0;
		else
			_thisRegion = save().currentRegion;
	}
	if (save().currentRegion != _thisRegion || AudioManager::regionMusicPending) {
		save().currentRegion = _thisRegion;
		if (AudioManager::Instance)
			AudioManager::Instance->PlayerMusic(map_data::region_name(_thisRegion));
	}
	SetExitStrings();
	save().currentScene = GetSceneName();
	save().currentSceneIsBoss = bossScene;
	save().lastTotemRoom = bossTotemRoomName;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->ShowMainCanvas();
}

void BaseSceneManager::on_destroy()
{
	if (_baseSceneManager == this)
		_baseSceneManager = nullptr;
}

void BaseSceneManager::start()
{
	start_coroutine(this, [](BaseSceneManager *) -> Co {
		co_await wait_seconds(2);
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->OpenSaveInfoPanel(false);
	}(this));
	MomboManager *mm = MomboManager::Instance;
	if (!mm)
		return;
	if (isCreditScene) {
		mm->EnterScene(npcPosition ? npcPosition->position() : Vec2());
		return;
	}
	if (have_save() && (isNightmareKingBoss || isEvilMombo || _thisRegion == 11 || isGhostShip))
		save().checkPointScene = "OPouso";
	for (GameObject *b : fobj_list(this, "sceneBorder"))
		instantiate(b);
	if (!isPlayableScene)
		return;
	GetSceneData();
	int way = God::_god ? God::_god->enterInSceneWay : God::Exit;
	auto at = [&](GameObject *g) { return g ? g->position() : mm->mombo_pos(); };
	if (isNightmareKingBoss)
		mm->EnterScene(at(npcPosition));
	else if (way == God::Exit)
		mm->EnterScene(GetExitPosition());
	else if (way == God::Healing)
		mm->EnterScene(at(healingTransform));
	else if (way == God::Teleport)
		mm->EnterScene(teleportPosition ? teleportPosition->position() : GetExitPosition());
	else if (way == God::NPC)
		mm->EnterScene(at(npcPosition));
	else if (way == God::GhostShipArena)
		mm->EnterScene(at(ghostShipNPC));
	else
		mm->EnterScene(Vec2(), true);
	mm->SetCollectedCrystals(totalCrystalsCollected, totalCrystalsInScene);
	// Back at the healing point after losing every life (not the first load of a save): some gems are lost.
	if (way == God::Healing && God::_god && !God::_god->isFirstLoad)
		start_coroutine(mm, [](MomboManager *m) -> Co {
			co_await wait_seconds(ffloat(m, "crystalsLoseOnDeathDelay", 0.75f));
			m->LoseCrystals();
		}(mm));
	// QuestHideDistance: the room's quests show until the Mombo has walked a little (or questPanelMax passes).
	start_coroutine(this, [](BaseSceneManager *s) -> Co {
		float t0 = Time::time();
		MomboManager *mm = MomboManager::Instance;
		float x0 = mm && mm->_baseMombo ? mm->mombo_pos().x : 0;
		co_await wait_seconds(0.1f);
		while (MomboManager::Instance && MomboManager::Instance->_baseMombo &&
			std::fabs(x0 - MomboManager::Instance->mombo_pos().x) < 0.5f && Time::time() - t0 < s->questPanelMax)
			co_await wait_seconds(0.1f);
		if (Time::time() - t0 < s->questPanelMax)
			co_await wait_seconds(s->questPanelMin);
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->HideQuestText();
	}(this));
	if (God::_god)
		God::_god->isFirstLoad = false;
}

void BaseSceneManager::fixed_update(float)
{
	if (MomboManager::Instance && MomboManager::Instance->_baseMombo)
		momboPosition = MomboManager::Instance->mombo_pos();
}

void BaseSceneManager::PauseGame()
{
	CanvasManager *cm = CanvasManager::_canvasManager;
	if (paused) {
		paused = false;
		apply_time_scale();
		if (cm)
			cm->HidePauseCanvas();
	} else {
		paused = true;
		Time::setTimeScale(0);
		if (cm)
			cm->ShowPauseCanvas();
		if (AudioManager::Instance)
			AudioManager::Instance->PlayPause();
	}
}

void BaseSceneManager::GetSceneData()
{
	if (!have_save())
		return;
	SavedLevelData &d = save().levels[GetSceneName()];
	d.levelName = GetSceneName();
	if (!d.wasDiscovered) {
		if (maxSceneCombo > 0)
			d.momboCoinStats = 1;
		d.wasDiscovered = true;
		isFirstTime = true;
	}
	if (d.comboStats == 0 && maxSceneCombo > 0)
		d.comboStats = 1;
	if (d.crystalsStats == 0 && totalCrystalsInScene > 0)
		d.crystalsStats = 1;
	GameObject *jail = ref_object_field("jail"), *coin = ref_object_field("collectableComboCoin");
	if (!d.wasDiscovered || isFirstTime) {
		if (coin || jail)
			d.momboCoinStats = std::max(d.momboCoinStats, 1);
	}
	// SetObjectsInScene: chests and gem bags already opened in this room are gone; the rest learn their slot.
	std::vector<GameObject *> pinatas = fobj_list(this, "pinatas");
	if (d.openedPinata.size() != pinatas.size())
		d.openedPinata.assign(pinatas.size(), false);
	for (size_t i = 0; i < pinatas.size(); i++) {
		if (!pinatas[i])
			continue;
		if (d.openedPinata[i]) {
			destroy(pinatas[i]);
		} else {
			Json arg = Json::of((double)i);
			pinatas[i]->send("SetPinata", &arg);
		}
	}
	// PersistentObject.SetObjectProps: each learns its slot and whether it was used (a coin door stays open).
	std::vector<GameObject *> persistent = fobj_list(this, "persistentObjects");
	if (d.interactedObject.size() != persistent.size())
		d.interactedObject.assign(persistent.size(), false);
	for (size_t i = 0; i < persistent.size(); i++) {
		if (!persistent[i])
			continue;
		Json arg = Json::of((double)(i * 2 + (d.interactedObject[i] ? 1 : 0))); // slot * 2 + interacted
		persistent[i]->send("SetObjectProps", &arg);
	}
	_thisSceneSavedData = d;
	// SetObjectsInScene: a Mombo Coin already taken is gone; the jail shows open or holds its animal.
	if (coin && d.momboCoinStats == 2)
		destroy(coin);
	if (jail) {
		Json arg = Json::of(d.openedJail ? 1.0 : 0.0);
		jail->send("SetJail", &arg);
	}
	SaveSceneData(); // SaveLoadManager.UpdateLevelStats: every room entered is saved
}

void BaseSceneManager::CollectComboCoin()
{
	_thisSceneSavedData.momboCoinStats = 2;
	if (MomboManager::Instance)
		MomboManager::Instance->collectedMomboComboCoinInThisLevel = true;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetComboCoinQuest(true, true);
}

// SaveLoadManager.UpdateLevelStats: the room's data into the save, written out unless asked not to (or a boss room).
void BaseSceneManager::SaveSceneData(bool saveGame)
{
	if (!have_save())
		return;
	save().levels[GetSceneName()] = _thisSceneSavedData;
	if (God::_god)
		save().enterInSceneWay = God::_god->enterInSceneWay;
	if (!bossScene && saveGame)
		SaveLoadManager::Instance->SaveData();
}

static void save_scene_data(BaseSceneManager *s) { s->SaveSceneData(false); }

void BaseSceneManager::CollidedWithExit(const std::string &level)
{
	// Through a door the next room is entered by its exit, whatever brought the Mombo here (a teleport's way
	// left behind would put it at the next room's teleport point, or where none is, frozen at its origin).
	if (God::_god && God::_god->enterInSceneWay == God::Teleport)
		God::_god->enterInSceneWay = God::Exit;
	if (God::_god)
		Time::setTimeScale(God::_god->timeMultiplyer);
	if (MomboManager::Instance)
		MomboManager::Instance->ExitScene();
	if (have_save())
		save().lastLoadedScene = GetSceneName();
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->OpenSaveInfoPanel(true);
	save_scene_data(this);
	changeSceneWithExit = true;
	sceneChanging = true;
	SceneManager::LoadScene(level);
}

void BaseSceneManager::LoadSceneDirectly(const std::string &level)
{
	sceneChanging = true;
	if (God::_god)
		Time::setTimeScale(God::_god->timeMultiplyer);
	if (have_save() && save().currentLives > 0 && MomboManager::Instance && MomboManager::Instance->_baseMombo) {
		save_scene_data(this);
		MomboManager::Instance->ExitScene();
		SaveLoadManager::Instance->SaveData();
	} else if (have_save()) {
		save().currentLives = CanvasManager::_canvasManager ? CanvasManager::_canvasManager->max_lives() : 3;
		SaveLoadManager::Instance->SaveData();
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->OpenSaveInfoPanel(true);
	}
	if (MomboManager::Instance)
		destroy(MomboManager::Instance->go);
	if (have_save())
		save().lastLoadedScene = "";
	SceneManager::LoadScene(level);
}

void BaseSceneManager::ExitGame()
{
	sceneChanging = true;
	if (MomboManager::Instance)
		destroy(MomboManager::Instance->go);
	if (God::_god)
		Time::setTimeScale(God::_god->timeMultiplyer);
	SceneManager::LoadScene("NewGame");
}

void BaseSceneManager::RestartScene()
{
	sceneChanging = true;
	paused = false;
	apply_time_scale();
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->HidePauseCanvas();
	if (!MomboManager::Instance || !have_save() || save().currentHP == 0)
		return;
	if (God::_god) {
		God::_god->timeMultiplyer = 1;
		God::_god->gameFrameRate = 1;
	}
	apply_time_scale();
	int way = God::_god ? God::_god->enterInSceneWay : God::Exit;
	if (!bossScene) {
		if (save().currentLives <= 0) {
			if (God::_god)
				God::_god->enterInSceneWay = God::Healing;
			LoadSceneDirectly(save().checkPointScene);
			return;
		}
		destroy(MomboManager::Instance->go);
		if ((isArena && way == God::NPC) || isGhostShip) {
			if (isGhostShip && God::_god)
				God::_god->enterInSceneWay = God::GhostShipArena;
			SceneManager::LoadScene("OPouso");
		} else {
			SceneManager::LoadScene(GetSceneName());
		}
		return;
	}
	destroy(MomboManager::Instance->go);
	if (way != God::NPC) {
		if (save().currentLives <= 0) {
			if (God::_god)
				God::_god->enterInSceneWay = God::Healing;
			LoadSceneDirectly(save().checkPointScene);
		} else {
			SceneManager::LoadScene(bossTotemRoomName);
		}
	} else {
		if (save().currentLives <= 0 && God::_god)
			God::_god->enterInSceneWay = God::Healing;
		SceneManager::LoadScene("OPouso");
	}
}

void BaseSceneManager::SetExitStrings()
{
	map_data::LevelData d = map_data::level(_thisRegion, GetSceneName());
	if (!d.found)
		return;
	for (Exit *e : _exits) {
		int r = fint(e, "_exitReference");
		if (r >= 0 && r < 4 && !d.exits[r].roomName.empty())
			e->sceneToLoad = d.exits[r].roomName;
	}
}

Vec2 BaseSceneManager::GetExitPosition()
{
	MomboManager *mm = MomboManager::Instance;
	Vec2 here = mm && mm->_mombo ? mm->_mombo->pos() : Vec2();
	if (!have_save() || save().lastLoadedScene.empty() || save().lastLoadedScene == save().currentScene)
		return here;
	Vec2 v;
	int ref = RightTop;
	for (Exit *e : _exits)
		if (save().lastLoadedScene == e->sceneToLoad) {
			v = e->go->position();
			ref = e->_exitReference;
			break;
		}
	// Vector2.left * 2 subtracted moves right; Vector2.right * 2 subtracted moves left.
	if (ref == LeftTop || ref == LeftBottom)
		v.x += 2;
	else
		v.x -= 2;
	return v;
}

MQ_BEHAVIOUR(BaseSceneManager, "BaseSceneManager");

} // namespace mq

namespace mq {

// The map, held open with the Map button: time stops while it shows.
void BaseSceneManager::ShowMap(bool b)
{
	CanvasManager *cm = CanvasManager::_canvasManager;
	GameObject *map = cm ? cm->ref_object_field("mapCanvas") : nullptr;
	if (!map)
		return;
	if (b) {
		Time::setTimeScale(0);
		map->set_active(true);
	} else if (map->active_self) {
		if (!paused)
			apply_time_scale();
		map->set_active(false);
	}
}

} // namespace mq
