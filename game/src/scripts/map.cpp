// The region map shown while the Map button is held: MapCanvas (MinimapCanvas), the map itself (MiniMap) and
// each room's square (MinimapRoom), built from the region's map data.
#include "scripts.h"

#include "../platform.h"

namespace mq {

static GameSaveData *save_ptr() { return SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr; }

// The room's saved stats: the room being played from its live copy, the others from the save.
static SavedLevelData room_data(const std::string &name)
{
	BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
	if (s && s->_thisSceneSavedData.levelName == name)
		return s->_thisSceneSavedData;
	SavedLevelData d;
	if (GameSaveData *g = save_ptr()) {
		auto it = g->levels.find(name);
		if (it != g->levels.end())
			d = it->second;
	}
	d.levelName = name;
	return d;
}

static int this_region() { return BaseSceneManager::_baseSceneManager ? BaseSceneManager::_baseSceneManager->_thisRegion : 9; }

// ------------------------------------------------------------------------------------------------- MinimapRoom

class MinimapRoom : public Component {
public:
	MQ_CLONE(MinimapRoom)
	Image *roomImage = nullptr, *comboImage = nullptr, *crystalImage = nullptr, *arena = nullptr, *topRef = nullptr;
	GameObject *contentPlayerRoomMarker = nullptr;
	bool read = false;
	void read_fields()
	{
		if (read)
			return;
		read = true;
		roomImage = ref_field<Image>("roomImage");
		comboImage = ref_field<Image>("comboImage");
		crystalImage = ref_field<Image>("crystalImage");
		arena = ref_field<Image>("arena");
		topRef = ref_field<Image>("topRef");
		contentPlayerRoomMarker = ref_object_field("contentPlayerRoomMarker");
	}
	void awake() override { read_fields(); }
	int sprite_at(const char *list, int i)
	{
		const Json &l = field(list);
		if (i < 0 || i >= (int)l.size())
			return -1;
		return fsprite(this, l[(size_t)i]);
	}
	static void show(Image *img, bool on)
	{
		if (img)
			img->go->set_active(on);
	}
	void SetRoomState(const SavedLevelData &d, int type, bool mlair)
	{
		read_fields();
		if (comboImage) {
			show(comboImage, d.momboCoinStats != 0);
			int sp = sprite_at("comboSprite", d.momboCoinStats);
			if (sp >= 0)
				comboImage->sprite = sp;
		}
		if (crystalImage) {
			show(crystalImage, d.crystalsStats != 0);
			int sp = sprite_at("crystalSprite", d.crystalsStats);
			if (sp >= 0)
				crystalImage->sprite = sp;
		}
		show(topRef, false);
		show(arena, false);
		if (!roomImage)
			return;
		// Reveal Arenas and Free Areas (Ursula): those rooms show, faded, before they're found.
		bool reveal = SaveLoadManager::Instance && SaveLoadManager::Instance->loadedData.GetUpgrade(17) > 0 && (type == 2 || type == 3);
		if (!(d.wasDiscovered || mlair || reveal)) {
			roomImage->color = Color(1, 1, 1, 0);
			return;
		}
		roomImage->color = Color(1, 1, 1, d.wasDiscovered ? 1.0f : 0.5f);
		bool done = d.wasDiscovered && (d.crystalsStats > 1 || d.crystalsStats == 0) &&
			(d.momboCoinStats > 1 || d.momboCoinStats == 0);
		int platined = fsprite(this, "platinedSprite");
		auto pick = [&](bool plat) {
			int sp = plat ? platined : sprite_at("colorStates", type);
			if (sp >= 0)
				roomImage->sprite = sp;
		};
		switch (type) {
		case 0: pick(done); break;
		case 1: pick(!((d.levelName == "dsi_to_OPouso" || d.levelName == "tdm_to_flin") && d.momboCoinStats <= 1)); break;
		case 2:
			show(arena, true);
			show(topRef, true);
			if (topRef)
				topRef->sprite = fsprite(this, "arenaMarker");
			pick(done);
			if (arena)
				arena->sprite = sprite_at("teleportMark", d.clearedArena ? 1 : 0);
			break;
		case 3:
			show(topRef, true);
			if (topRef)
				topRef->sprite = fsprite(this, "recoverMarker");
			pick(d.crystalsStats > 1);
			break;
		case 4:
			show(topRef, true);
			if (topRef)
				topRef->sprite = fsprite(this, "bossMarker");
			pick(d.momboCoinStats > 1);
			break;
		default: pick(false); break;
		}
	}
};
MQ_BEHAVIOUR(MinimapRoom, "MinimapRoom");

// ------------------------------------------------------------------------------------------------- MiniMap

class MiniMap : public Component {
public:
	static MiniMap *miniMap;
	MQ_CLONE(MiniMap)
	GameObject *roomPrefab = nullptr, *exitPrefab = nullptr, *arrowPrefab = nullptr;
	GameObject *father = nullptr, *extFather = nullptr, *marker = nullptr;
	Text *regionNameText = nullptr;
	int baseWidth = 16, baseHeight = 9;
	bool forceShowExits = false;
	int builtRegion = -1;
	struct Room {
		std::string name;
		GameObject *square = nullptr;
		map_data::LevelData data;
	};
	std::vector<Room> rooms;
	std::map<int, GameObject *> exits;
	std::map<std::string, Image *> regionExits;

	void awake() override
	{
		if (!miniMap)
			miniMap = this;
		roomPrefab = ref_object_field("miniMapSquarePrefab");
		exitPrefab = ref_object_field("exitSquare");
		arrowPrefab = ref_object_field("regionExitArrow");
		father = ref_object_field("father");
		extFather = ref_object_field("extFather");
		marker = ref_object_field("currentRoomMarker");
		regionNameText = ref_field<Text>("regionNameText");
		baseWidth = fint(this, "baseWidth", 16);
		baseHeight = fint(this, "baseHeight", 9);
		forceShowExits = fbool(this, "forceShowExits");
	}
	void on_destroy() override
	{
		if (miniMap == this)
			miniMap = nullptr;
	}
	void on_enable() override
	{
		if (builtRegion != this_region())
			BuildMiniMap();
	}
	static void place(GameObject *g, GameObject *parent, Vec2 anchored, Vec2 size, bool set_size)
	{
		g->set_parent(parent, false);
		g->rect.anchor_min = g->rect.anchor_max = { 0, 0 };
		g->rect.anchored = anchored;
		if (set_size)
			g->rect.size = size;
		g->invalidate();
	}
	GameObject *exit_square(const map_data::ExitData &e)
	{
		if (e.exitId == -1 || exits.count(e.exitId) || !exitPrefab || !extFather)
			return nullptr;
		GameObject *g = instantiate(exitPrefab);
		if (!g)
			return nullptr;
		place(g, extFather, { e.exitPosition.x * baseWidth, e.exitPosition.y * baseHeight }, {}, false);
		g->set_active(false);
		exits[e.exitId] = g;
		return g;
	}
	void BuildMiniMap()
	{
		int region = this_region();
		builtRegion = region;
		if (marker)
			marker->set_parent(go, false);
		for (GameObject *f : { father, extFather })
			if (f)
				for (GameObject *c : std::vector<GameObject *>(f->children))
					destroy(c);
		rooms.clear();
		exits.clear();
		regionExits.clear();
		if (regionNameText)
			regionNameText->text = localization::get(map_data::region_name(region));
		float maxX = 0, maxY = 0;
		for (const std::string &name : map_data::room_names(region)) {
			Room r;
			r.name = name;
			r.data = map_data::level(region, name);
			const auto &L = r.data;
			if (roomPrefab && father) {
				r.square = instantiate(roomPrefab);
				if (r.square)
					place(r.square, father, { L.roomPosition.x * baseWidth, L.roomPosition.y * baseHeight },
						{ L.roomSize.x * baseWidth, L.roomSize.y * baseHeight }, true);
			}
			maxX = std::max(maxX, (L.roomPosition.x + L.roomSize.x) * baseWidth);
			maxY = std::max(maxY, (L.roomPosition.y + L.roomSize.y) * baseHeight);
			for (const auto &e : L.exits)
				exit_square(e);
			// A room leading to another region gets an arrow with that region's sign (0 LeftTop, 1 RightTop).
			if ((L.region == 1 || L.region >= 10) && arrowPrefab && extFather) {
				int reg = L.region >= 10 ? L.region - 10 : L.region;
				// The Trilha's two borders carry region 1 in the map data (the AV sign); the original's map shows the
				// sign of the room across the border: the Pouso's going back, the FLIN's going on.
				if (L.region == 1) {
					const std::string &across = L.exits[1].exitId == -1 ? L.exits[1].roomName : L.exits[0].roomName;
					static const std::pair<const char *, int> signs[] = { { "OPouso", 8 }, { "flin_", 3 }, { "tdm_", 6 },
						{ "dsi_", 2 }, { "lab_", 4 }, { "temp_", 7 }, { "ap_", 0 }, { "atvc_", 1 }, { "Lair", 5 } };
					for (const auto &sg : signs)
						if (across.rfind(sg.first, 0) == 0) {
							reg = sg.second;
							break;
						}
				}
				int dir = 0;
				Vec2 pos;
				if (L.exits[1].exitId == -1) {
					dir = 1;
					pos = { L.exits[0].exitPosition.x * baseWidth + (L.roomSize.x * baseWidth + baseWidth), L.exits[0].exitPosition.y * baseHeight };
				} else if (L.exits[0].exitId == -1) {
					dir = -1;
					pos = { L.exits[1].exitPosition.x * baseWidth - (L.roomSize.x * baseWidth + baseWidth), L.exits[1].exitPosition.y * baseHeight };
				}
				if (dir != 0)
					if (GameObject *a = instantiate(arrowPrefab)) {
						place(a, extFather, pos, {}, false);
						a->set_local_scale({ (float)-dir, 1, 1 }); // the sign's arrow points out of the map, as in the original
						if (Image *img = a->get<Image>()) {
							const Json &l = field("regionSprites");
							if (reg >= 0 && reg < (int)l.size())
								img->sprite = fsprite(this, l[(size_t)reg]);
							regionExits[name] = img;
						}
					}
			}
			rooms.push_back(std::move(r));
		}
		// Centred on the 576x324 reference screen; narrower than 2:1 the whole map shrinks to fit.
		float W = (float)platform::screen_width(), H = (float)platform::screen_height();
		float refW = 324 * W / H, refH = 324;
		float k = W / H / 2;
		if (k < 1) {
			go->set_local_scale({ k, k, k });
			maxX *= k;
			maxY *= k;
		} else {
			go->set_local_scale({ 1, 1, 1 });
		}
		Canvas *cv = canvas_of(go);
		float cs = cv ? cv->screen_scale() : H / 324;
		Vec2 offset { (refW - maxX) / 2 * cs, (refH - maxY) / 2 * cs };
		for (GameObject *f : { father, extFather })
			if (f)
				set_ui_position(f, offset);
		UpdateAllRooms();
	}
	void UpdateAllRooms()
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		bool mlair = s && s->_thisRegion == 2;
		std::string here = s ? s->_thisSceneSavedData.levelName : "";
		for (Room &r : rooms) {
			SavedLevelData d = room_data(r.name);
			MinimapRoom *mr = r.square ? r.square->get<MinimapRoom>() : nullptr;
			if (mr)
				mr->SetRoomState(d, r.data.region, mlair);
			if (r.name == here && marker && r.square) {
				GameObject *parent = mr && mr->contentPlayerRoomMarker ? mr->contentPlayerRoomMarker : r.square;
				marker->set_parent(parent, false);
				marker->rect.anchor_min = { 0, 0 };
				marker->rect.anchor_max = { 1, 1 };
				marker->rect.pivot = { 0, 0 };
				marker->rect.anchored = { 0, 0 };
				marker->rect.size = { 0, 0 };
				marker->invalidate();
			}
			if (!d.wasDiscovered)
				continue;
			if (auto it = regionExits.find(r.name); it != regionExits.end() && it->second)
				set_enabled(it->second, true);
			for (const auto &e : r.data.exits) {
				if (e.roomName.empty() || e.roomName == "none")
					continue;
				auto it = exits.find(e.exitId);
				if (it == exits.end())
					continue;
				// Reveal Exits (Ursula): every exit of a found room shows, where it leads found or not.
				if (forceShowExits || (SaveLoadManager::Instance && SaveLoadManager::Instance->loadedData.GetUpgrade(15) > 0) || room_data(e.roomName).wasDiscovered)
					it->second->set_active(true);
			}
		}
	}
};
MiniMap *MiniMap::miniMap = nullptr;
MQ_BEHAVIOUR(MiniMap, "MiniMap");

// ------------------------------------------------------------------------------------------------- MinimapCanvas

class MinimapCanvas : public Component {
public:
	MQ_CLONE(MinimapCanvas)
	MiniMap *miniMap = nullptr;
	void awake() override { miniMap = ref_field<MiniMap>("miniMap"); }
	void on_enable() override
	{
		if (miniMap && miniMap->builtRegion == this_region())
			miniMap->UpdateAllRooms();
	}
};
MQ_BEHAVIOUR(MinimapCanvas, "MinimapCanvas");

} // namespace mq
