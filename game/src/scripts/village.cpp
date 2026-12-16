// O Pouso, the village: Thoma's tome (OPousoManager) and the dialog box NPCs speak through (SimpleDialog).
#include "scripts.h"

namespace mq {

static BaseMombo *mombo() { return MomboManager::Instance ? MomboManager::Instance->_baseMombo : nullptr; }

static void freeze_mombo()
{
	if (BaseMombo *m = mombo()) {
		m->canUseController = false;
		m->moveRight = m->moveLeft = false;
		m->_normalizeHorizontalSpeed = 0;
	}
}

static float camera_size()
{
	Camera *c = Camera::main();
	return c ? c->ortho_size : 5;
}

// ------------------------------------------------------------------------------------------------- SimpleDialog

SimpleDialog *SimpleDialog::Instance = nullptr;

void SimpleDialog::awake()
{
	panel = ref_object_field("panel");
	confirmKeyObj = ref_object_field("confirmKeyObj");
	textTitle = ref_field<Text>("textTitle");
	text = ref_field<Text>("text");
	changeCameraPosition = fbool(this, "changeCameraPosition", true);
	changeCameraCinematic = fbool(this, "changeCameraCinematic", true);
	if (Instance && Instance != this) {
		destroy(go);
		return;
	}
	Instance = this;
	if (panel)
		panel->set_active(false);
}

void SimpleDialog::on_destroy()
{
	if (Instance == this)
		Instance = nullptr;
}

void SimpleDialog::Show(const std::string &title, std::vector<std::string> list, Vec2 position, std::function<void()> done,
	float extra, std::function<void(int)> changed)
{
	extraTime = extra;
	phrases = std::move(list);
	callback = std::move(done);
	onChangePhrase = std::move(changed);
	needWaitForNext = needChangePosition = needChangeTitle = false;
	if (panel)
		panel->set_position(position);
	if (GameObject *t = title_box())
		t->set_active(!title.empty());
	if (confirmKeyObj)
		confirmKeyObj->set_active(true);
	if (panel)
		panel->set_active(true);
	go->set_active(true);
	if (textTitle)
		textTitle->text = localization::get(title);
	freeze_mombo();
	stop_all_coroutines(this);
	start_coroutine(this, Showing());
}

void SimpleDialog::SimpleShow(const std::string &title, const std::string &phrase, Vec2 position)
{
	if (panel)
		panel->set_position(position);
	if (textTitle) {
		if (!title.empty())
			textTitle->text = localization::get(title);
		if (GameObject *t = title_box())
			t->set_active(!title.empty());
	}
	if (confirmKeyObj)
		confirmKeyObj->set_active(false);
	if (text)
		text->text = localization::get(phrase);
	if (panel)
		panel->set_active(true);
	go->set_active(true);
}

Co SimpleDialog::Showing()
{
	IsShowing = true;
	currentPhrase = 0;
	if (changeCameraPosition && CameraFolow::_camera && panel)
		CameraFolow::_camera->TargetCamera(camera_size(), panel->position());
	if (GameInputManager::Instance)
		GameInputManager::Instance->UIControl();
	if (changeCameraCinematic && CanvasManager::_canvasManager) {
		CanvasManager::_canvasManager->HideMainCanvas();
		CanvasManager::_canvasManager->EnterCinematic();
	}
	freeze_mombo();
	while (currentPhrase < (int)phrases.size()) {
		if (panel)
			panel->set_active(true);
		if (text)
			text->text = localization::get(phrases[currentPhrase]);
		float delay = God::_god ? (currentPhrase == 0 ? God::_god->delayToFirstClickDialog : God::_god->delayToClickDialog)
								: 0.5f;
		co_await wait_seconds(delay + extraTime);
		clicked = false;
		co_await wait_until([this] { return clicked; });
		if (onChangePhrase)
			onChangePhrase(currentPhrase);
		if (needWaitForNext) {
			co_await wait_seconds(timeToWaitNext);
			needWaitForNext = false;
		}
		if (needChangePosition) {
			if (panel) {
				panel->set_active(false);
				panel->set_position(newPosition);
			}
			needChangePosition = false;
			co_await wait_end_of_frame();
		}
		if (needChangeTitle) {
			if (panel)
				panel->set_active(false);
			if (textTitle)
				textTitle->text = localization::get(newTitle);
			needChangeTitle = false;
		}
		currentPhrase++;
	}
	if (panel)
		panel->set_active(false);
	IsShowing = false;
	clicked = false;
	if (changeCameraCinematic && CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->ShowMainCanvas();
	if (changeCameraPosition && CameraFolow::_camera)
		CameraFolow::_camera->ReturnToFollowMombo();
	if (callback) {
		auto cb = std::move(callback);
		callback = {};
		cb();
	}
}

void SimpleDialog::update(float)
{
	if (IsShowing && input::get_button_up("UIConfirm"))
		clicked = true;
}
MQ_BEHAVIOUR(SimpleDialog, "SimpleDialog");

// ------------------------------------------------------------------------------------------------- MiniDialog

// The small speech bubble over the village animals and signs: hidden until someone shows a line in it.
class MiniDialog : public Component {
public:
	static MiniDialog *Instance;
	GameObject *panel = nullptr;
	Text *text = nullptr;
	MQ_CLONE(MiniDialog)
	void awake() override
	{
		panel = ref_object_field("panel");
		text = ref_field<Text>("text");
		if (Instance && Instance != this) {
			destroy(go);
			return;
		}
		Instance = this;
		if (panel)
			panel->set_active(false);
	}
	void on_destroy() override
	{
		if (Instance == this)
			Instance = nullptr;
	}
	void SimpleShow(const std::string &phrase, Vec2 position)
	{
		if (panel)
			panel->set_position(position);
		if (text)
			text->text = localization::get(phrase);
		if (panel)
			panel->set_active(true);
		go->set_active(true);
	}
	void Close()
	{
		if (panel)
			panel->set_active(false);
	}
};
MiniDialog *MiniDialog::Instance = nullptr;
MQ_BEHAVIOUR(MiniDialog, "MiniDialog");

// ------------------------------------------------------------------------------------------------- OPousoManager

// Thoma's tome in the village: the welcome talk after the tutorial, then a line of advice each visit.
class OPousoManager : public Component {
public:
	GameObject *tomeObject = nullptr, *tomeTextBox = nullptr, *dialogIcon = nullptr, *exclamationButton = nullptr,
			   *interactButton = nullptr, *dialogPoint = nullptr, *PointBeforeHunlockPortal = nullptr;
	std::vector<std::string> keys;
	bool talking = false, isNear = false, dialoging = false;
	int indexKey = 0;
	MQ_CLONE(OPousoManager)
	void awake() override
	{
		tomeObject = ref_object_field("tomeObject");
		tomeTextBox = ref_object_field("tomeTextBox");
		dialogIcon = ref_object_field("dialogIcon");
		exclamationButton = ref_object_field("exclamationButton");
		interactButton = ref_object_field("interactButton");
		dialogPoint = ref_object_field("dialogPoint");
		PointBeforeHunlockPortal = ref_object_field("PointBeforeHunlockPortal");
		const Json &k = field("keys");
		if (k.is_array())
			for (size_t i = 0; i < k.size(); i++)
				keys.push_back(k[i].str());
	}
	static void set(GameObject *g, bool on)
	{
		if (g)
			g->set_active(on);
	}
	static bool on(GameObject *g) { return g && g->active_self; }
	Vec2 dialog_pos() const { return dialogPoint ? dialogPoint->position() : go->position() + Vec2(0, 3); }
	void start() override
	{
		GameSaveData *d = SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr;
		if (!d)
			return;
		if (!d->completedTutorial) {
			d->completedTutorial = true;
			start_coroutine(this, TalkToMombo(localization::numbered_keys("intro_pouso_")));
			SaveLoadManager::Instance->SaveData();
			talking = true;
		}
		if (God::_god)
			God::_god->enterInSceneWay = God::Exit;
		d->lastLoadedScene.clear();
		// Before the four bosses fall the tome waits by the portal.
		if (PointBeforeHunlockPortal)
			go->set_position(PointBeforeHunlockPortal->position());
		set(dialogIcon, !dialoging && !talking && !on(exclamationButton) && !on(interactButton));
	}
	void on_trigger_enter(Collider *c) override
	{
		if (talking || !is_base_mombo(c->go))
			return;
		isNear = true;
		if (!dialoging) {
			if (GameInputManager::Instance)
				GameInputManager::Instance->InteractNPCControl();
			set(interactButton, true);
		}
		set(exclamationButton, false);
		set(dialogIcon, false);
	}
	void on_trigger_exit(Collider *c) override
	{
		if (talking || !is_base_mombo(c->go))
			return;
		isNear = false;
		if (!dialoging) {
			if (GameInputManager::Instance)
				GameInputManager::Instance->DefaultController();
			if (SimpleDialog::Instance)
				SimpleDialog::Instance->Close();
		}
		set(interactButton, false);
		set(dialogIcon, !on(exclamationButton) && !on(interactButton));
	}
	Co TalkToMombo(std::vector<std::string> lines)
	{
		co_await wait_end_of_frame();
		if (!SimpleDialog::Instance) {
			talking = false;
			co_return;
		}
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		if (CanvasManager::_canvasManager) {
			CanvasManager::_canvasManager->HideMainCanvas();
			CanvasManager::_canvasManager->EnterCinematic();
		}
		if (CameraFolow::_camera)
			CameraFolow::_camera->TargetCamera(camera_size(), go->position() + Vec2(0, 2.5f));
		freeze_mombo();
		SimpleDialog::Instance->Show("tome", std::move(lines), dialog_pos());
		co_await wait_until([] { return !SimpleDialog::Instance || !SimpleDialog::Instance->IsShowing; });
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		if (BaseMombo *m = mombo())
			m->canUseController = true;
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->ShowMainCanvas();
		if (CameraFolow::_camera)
			CameraFolow::_camera->ReturnToFollowMombo();
		set(tomeTextBox, false);
		talking = false;
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (!m || !m->grounded || m->isDashing)
			return;
		if (!dialoging && isNear && input::get_button_down("InteractNPC"))
			ShowDialog();
	}
	void ShowDialog()
	{
		if (!SimpleDialog::Instance || keys.empty())
			return;
		dialoging = true;
		set(interactButton, false);
		if (indexKey >= (int)keys.size())
			indexKey = 0;
		std::vector<std::string> lines = localization::numbered_keys(keys[indexKey]);
		indexKey++;
		SimpleDialog::Instance->changeCameraPosition = true;
		SimpleDialog::Instance->Show("tome", std::move(lines), dialog_pos(), [this] {
			if (SimpleDialog::Instance)
				SimpleDialog::Instance->changeCameraPosition = false;
			EndDialog();
		});
	}
	void EndDialog()
	{
		dialoging = false;
		if (BaseMombo *m = mombo()) {
			m->canUseController = true;
			m->canApplyVelocity = true;
		}
		if (CameraFolow::_camera)
			CameraFolow::_camera->ReturnToFollowMombo();
		if (isNear) {
			if (GameInputManager::Instance)
				GameInputManager::Instance->InteractNPCControl();
			set(interactButton, true);
		} else if (GameInputManager::Instance) {
			GameInputManager::Instance->DefaultController();
		}
	}
};
MQ_BEHAVIOUR(OPousoManager, "OPousoManager");

// ================================================================================================= the village's NPCs

static GameSaveData *save_data() { return SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr; }
static void set_go(GameObject *g, bool on)
{
	if (g)
		g->set_active(on);
}
static Vec2 pos_of(GameObject *g, Vec2 fallback) { return g ? g->position() : fallback; }

// NPCStore and the shopkeepers (Alfredo, Ursula, Filomena, Adamastor, Barba Velha). Before being rescued on the
// trail (LostAlfredo, LostFilomena, LostUrsula... in trail.cpp) a shopkeeper is not there: the stall is empty and a
// bubble says so, as in the original.
class ShopNPC : public Component {
public:
	bool storeOpen = false;
	virtual bool has_store() const { return false; }
	void OpenShop();
	// The store or teleport menu this NPC opened (cleared when it closes: it sends CloseStore).
	GameObject *openCanvas = nullptr;
	// NPCStore.AdjustMomboPosition: with the menu open the Mombo walks to 1.2 left of the NPC and stops there. Without
	// it the walk he was in kept going (his controller is off, the last direction held), out of the NPC's reach, which
	// gave the pad back to the game map with the menu still up: nothing could close it.
	Co AdjustMomboPosition()
	{
		float target = go->position().x - 1.2f;
		// ...but never past the edge of the NPC's reach: the totem's is narrow, and stopped there the Mombo slid a
		// few hundredths out of it, the next X a stomp instead of the menu.
		if (BaseMombo *m = mombo()) {
			Collider *reach = go->get<Collider>();
			if (reach && reach->is_trigger && m->bodyBox) {
				float half = m->pos().x - m->bodyBox->aabb().x0;
				target = std::max(target, reach->aabb().x0 + half + 0.15f);
			}
		}
		for (int i = 0; i < 600; i++) { // never more than ten seconds (a wall in the way)
			BaseMombo *m = mombo();
			if (!m)
				co_return;
			float x = m->pos().x;
			if (std::fabs(x - target) <= 0.1f)
				break;
			m->moveRight = x < target;
			m->moveLeft = !m->moveRight;
			co_await next_frame();
		}
		if (BaseMombo *m = mombo()) {
			m->moveRight = true;
			m->moveLeft = false;
		}
		co_await next_frame();
		if (BaseMombo *m = mombo()) {
			m->moveRight = false;
			m->moveLeft = false;
			m->_normalizeHorizontalSpeed = 0;
		}
	}
	void CloseShop()
	{
		storeOpen = false;
		openCanvas = nullptr;
		if (BaseMombo *m = mombo())
			m->canUseController = true;
		if (GameInputManager::Instance) {
			if (isNearMombo)
				GameInputManager::Instance->InteractNPCControl();
			else
				GameInputManager::Instance->DefaultController();
		}
		set_go(interactIcon, isNearMombo);
		if (CameraFolow::_camera)
			CameraFolow::_camera->ReturnToFollowMombo();
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "CloseStore" && has_store()) {
			CloseShop();
			return true;
		}
		return Component::message(name, arg);
	}
	GameObject *interactIcon = nullptr, *exclamation = nullptr, *dialogPosition = nullptr, *lockedDialogPosition = nullptr;
	std::vector<std::string> dialogKeys;
	bool isNearMombo = false, talking = false;
	MQ_CLONE(ShopNPC)
	virtual std::string npc_name() const { return type; }
	virtual std::string empty_key() const { return "empty" + type + "Shop"; }
	virtual bool rescued() const
	{
		GameSaveData *d = save_data();
		return d && d->rescued.count(npc_name()) && d->rescued.at(npc_name());
	}
	void awake() override
	{
		interactIcon = ref_object_field("interactIcon");
		exclamation = ref_object_field("exclamation");
		dialogPosition = ref_object_field("dialogPosition");
		lockedDialogPosition = ref_object_field("lockedDialogPosition");
		const Json &k = field("dialogKeys");
		for (size_t i = 0; i < k.size(); i++)
			if (k[i].is_string())
				dialogKeys.push_back(k[i].str());
	}
	void start() override
	{
		if (!rescued())
			if (SpriteRenderer *r = go->get<SpriteRenderer>())
				set_enabled(r, false);
	}
	void on_trigger_enter(Collider *c) override
	{
		if (!rescued()) {
			if (MiniDialog::Instance)
				MiniDialog::Instance->SimpleShow(empty_key(), pos_of(lockedDialogPosition, go->position() + Vec2(0, 2)));
			return;
		}
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = true;
		if (openCanvas)
			return; // the menu keeps the pad (see on_trigger_exit)
		set_go(interactIcon, true);
		if (GameInputManager::Instance)
			GameInputManager::Instance->InteractNPCControl();
		set_go(exclamation, false);
	}
	void on_trigger_exit(Collider *c) override
	{
		if (!rescued()) {
			if (MiniDialog::Instance)
				MiniDialog::Instance->Close();
			return;
		}
		if (!is_base_mombo(c->go))
			return;
		set_go(interactIcon, false);
		isNearMombo = false;
		// With a menu up the pad stays the menu's: the Mombo stepping out (the totem's reach ends right where
		// AdjustMomboPosition stops him) took it back to the game map, and nothing could close the menu. Closing the
		// menu gives the game map back, isNearMombo now false.
		if (openCanvas)
			return;
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (!isNearMombo || talking || !m || !m->grounded || m->isDashing || dialogKeys.empty() || !SimpleDialog::Instance)
			return;
		if (!input::get_button_down("InteractNPC"))
			return;
		if (has_store()) {
			if (!storeOpen)
				OpenShop();
			return;
		}
		talking = true;
		set_go(interactIcon, false);
		std::string name = npc_name();
		for (char &ch : name)
			ch = (char)std::tolower((unsigned char)ch);
		SimpleDialog::Instance->Show(name, { dialogKeys[0] }, pos_of(dialogPosition, go->position() + Vec2(0, 2.5f)), [this] {
			talking = false;
			if (BaseMombo *mb = mombo())
				mb->canUseController = true;
			if (isNearMombo) {
				set_go(interactIcon, true);
				if (GameInputManager::Instance)
					GameInputManager::Instance->InteractNPCControl();
			} else if (GameInputManager::Instance) {
				GameInputManager::Instance->DefaultController();
			}
		});
	}
};
MQ_BEHAVIOUR(ShopNPC, "NPCStore");

class Alfredo : public ShopNPC {
public:
	MQ_CLONE(Alfredo)
	bool has_store() const override { return true; }
};
MQ_BEHAVIOUR(Alfredo, "Alfredo");
class Ursula : public ShopNPC {
public:
	MQ_CLONE(Ursula)
	bool has_store() const override { return true; }
};
MQ_BEHAVIOUR(Ursula, "Ursula");
class Filomena : public ShopNPC {
public:
	MQ_CLONE(Filomena)
	bool has_store() const override { return true; }
};
MQ_BEHAVIOUR(Filomena, "Filomena");
class Adamastor : public ShopNPC {
public:
	MQ_CLONE(Adamastor)
};
MQ_BEHAVIOUR(Adamastor, "Adamastor");
class BarbaVelhaNPC : public ShopNPC {
public:
	MQ_CLONE(BarbaVelhaNPC)
	std::string npc_name() const override { return "BarbaVelha"; }
};
MQ_BEHAVIOUR(BarbaVelhaNPC, "BarbaVelhaNPC");

// ArenaTeleporte: the transport totems. In an arena it starts corrupted: touching it starts the waves, and once they
// are beaten it's purified. A purified totem takes the Mombo to the village, and the village's takes it back to the
// arena last purified (the game's teleport menu, with every totem, is simplified to that round trip). With none
// purified yet the village's only says so.
// TeleportCanvas: the totems' teleport menu. The regions this port holds are the village and the Monsters' Trail
// (its three arenas); the others stay hidden, as they do until one of their totems is purified.
class TeleportCanvas : public Component {
public:
	GameObject *npc = nullptr; // the totem that opened it: told when the menu closes
	std::vector<Text *> regionNames, arenaNames;
	std::vector<Image *> regionBlocks, arenaBlocks;
	std::vector<int> regionImages, active; // active: region indices shown
	Text *backButtonText = nullptr, *confirmButtonText = nullptr;
	Image *confirmButtonImage = nullptr, *regionIllustration = nullptr;
	GameObject *teleportButton = nullptr, *exclamationPoint = nullptr, *selector = nullptr, *selectorArena = nullptr,
			   *flashFx = nullptr;
	std::vector<std::string> names; // the selected region's arenas
	std::vector<bool> unlocked;
	bool regionUnlocked[9] = {};
	int current = 0, arena = 0;
	bool arenaSelected = false, teleporting = false;
	float canInteractAt = 0;
	MQ_CLONE(TeleportCanvas)
	void awake() override
	{
		regionNames = fref_list<Text>(this, "regionNames");
		arenaNames = fref_list<Text>(this, "arenaNames");
		regionBlocks = fref_list<Image>(this, "regionBlocks");
		arenaBlocks = fref_list<Image>(this, "arenaBlocks");
		for (const Json &r : field("regionImages").elements())
			regionImages.push_back(fsprite(this, r));
		backButtonText = ref_field<Text>("backButtonText");
		confirmButtonText = ref_field<Text>("confirmButtonText");
		confirmButtonImage = ref_field<Image>("confirmButtonImage");
		regionIllustration = ref_field<Image>("regionIllustration");
		teleportButton = ref_object_field("teleportButton");
		exclamationPoint = ref_object_field("exclamationPoint");
		selector = ref_object_field("selector");
		selectorArena = ref_object_field("selectorArena");
		flashFx = ref_object_field("flashFx");
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		canInteractAt = Time::unscaledTime() + 0.3f;
	}
	static std::vector<std::string> region_arenas(int r)
	{
		if (r == 0)
			return { "OPouso" };
		if (r == 1)
			return { "tdm_a_FirstArena", "tdm_a_GuilloSpit", "tdm_a_HornArena" };
		return {};
	}
	static bool is_unlocked(const std::string &scene)
	{
		if (scene == "OPouso")
			return true;
		GameSaveData *d = save_data();
		return d && d->unlockedTeleport.count(scene) && d->unlockedTeleport.at(scene);
	}
	std::string here() const
	{
		return BaseSceneManager::_baseSceneManager ? BaseSceneManager::_baseSceneManager->GetSceneName() : "";
	}
	int region() const { return active.empty() ? 0 : active[current]; }
	void start() override
	{
		if (AudioManager::Instance)
			AudioManager::Instance->PlayPause();
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->HideMainCanvas();
		std::string h = here();
		int loaded = h == "OPouso" ? 0 : (h.rfind("tdm", 0) == 0 ? 1 : -1);
		for (size_t i = 0; i < regionBlocks.size() && i < 9; i++) {
			bool any = false;
			for (const std::string &a : region_arenas((int)i))
				any = any || is_unlocked(a);
			regionUnlocked[i] = any;
			if (regionBlocks[i] && !regionBlocks[i]->go->children.empty())
				regionBlocks[i]->go->children[0]->set_active((int)i == loaded); // the pin: you are here
		}
		set_go(flashFx, false);
		SetScreen();
	}
	static void tint(Graphic *g, Color c)
	{
		if (g)
			g->color = c;
	}
	void TurnOnRegionButtons()
	{
		active.clear();
		for (size_t i = 0; i < regionBlocks.size(); i++) {
			bool on = i < 9 && regionUnlocked[i];
			if (regionBlocks[i])
				regionBlocks[i]->go->set_active(on);
			tint(i < regionNames.size() ? regionNames[i] : nullptr, on ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1));
			tint(regionBlocks[i], on ? Color(1, 1, 1, 1) : Color(0.5f, 0.5f, 0.5f, 1));
			if (on)
				active.push_back((int)i);
		}
		if (current >= (int)active.size())
			current = 0;
		LayoutRegions();
	}
	void UpdateSelectedArenaData()
	{
		names = region_arenas(region());
		unlocked.clear();
		for (const std::string &n : names)
			unlocked.push_back(is_unlocked(n));
	}
	void SetArenaBlocks()
	{
		std::string h = here();
		for (size_t i = 0; i < arenaBlocks.size(); i++) {
			if (!arenaBlocks[i])
				continue;
			bool shown = i < names.size();
			arenaBlocks[i]->go->set_active(shown);
			if (!shown)
				continue;
			Text *t = i < arenaNames.size() ? arenaNames[i] : nullptr;
			if (!arenaBlocks[i]->go->children.empty())
				arenaBlocks[i]->go->children[0]->set_active(names[i] == h);
			if (t)
				t->text = localization::get(names[i] == "OPouso" ? "OPousoArena" : names[i]);
			bool on = unlocked[i];
			tint(t, on ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1));
			tint(arenaBlocks[i], on ? Color(1, 1, 1, 1) : Color(0.5f, 0.5f, 0.5f, 1));
			if (!on && t)
				t->text = "???";
		}
		LayoutArenas();
	}
	// The layout groups (GridLayoutGroup of the regions, HorizontalLayoutGroup of the arenas), done here: cells
	// centred in their group, in order, the inactive ones skipped.
	static void place(GameObject *g, Vec2 center, Vec2 size)
	{
		g->rect.anchor_min = g->rect.anchor_max = Vec2(0.5f, 0.5f);
		g->rect.size = size;
		g->rect.anchored = Vec2(center.x - (0.5f - g->rect.pivot.x) * size.x, center.y - (0.5f - g->rect.pivot.y) * size.y);
		g->invalidate();
	}
	static std::vector<GameObject *> shown_children(GameObject *group)
	{
		std::vector<GameObject *> v;
		if (group)
			for (GameObject *c : group->children)
				if (c->active_self)
					v.push_back(c);
		return v;
	}
	void LayoutRegions()
	{
		if (regionBlocks.empty() || !regionBlocks[0])
			return;
		std::vector<GameObject *> v = shown_children(regionBlocks[0]->go->parent);
		int n = (int)v.size(), cols = n < 2 ? 1 : 2, rows = (n + cols - 1) / cols;
		const Vec2 cell(130, 25), gap(20, 5);
		float w = cols * cell.x + (cols - 1) * gap.x, h = rows * cell.y + (rows - 1) * gap.y;
		for (int i = 0; i < n; i++)
			place(v[i], Vec2(-w / 2 + (i % cols) * (cell.x + gap.x) + cell.x / 2, h / 2 - (i / cols) * (cell.y + gap.y) - cell.y / 2), cell);
	}
	void LayoutArenas()
	{
		if (arenaBlocks.empty() || !arenaBlocks[0])
			return;
		std::vector<GameObject *> v = shown_children(arenaBlocks[0]->go->parent);
		int n = (int)v.size();
		const float cw = 90, gap = 5;
		float w = n * cw + (n - 1) * gap;
		for (int i = 0; i < n; i++)
			place(v[i], Vec2(-w / 2 + i * (cw + gap) + cw / 2, 0), Vec2(cw, 25));
	}
	// Moves a selector frame (a rect elsewhere in the canvas) over a block.
	static void place_over(GameObject *sel, GameObject *target)
	{
		if (!sel || !target || !sel->parent || !sel->parent->is_rect)
			return;
		Rect tr = rect_of(target);
		Vec2 screen = ui_transform(target).apply(Vec2((tr.x0 + tr.x1) / 2, (tr.y0 + tr.y1) / 2));
		Vec2 local = ui_transform(sel->parent).inverse().apply(screen);
		Rect pr = rect_of(sel->parent);
		RectData &r = sel->rect;
		Vec2 ps(pr.x1 - pr.x0, pr.y1 - pr.y0);
		Vec2 amin(pr.x0 + r.anchor_min.x * ps.x, pr.y0 + r.anchor_min.y * ps.y);
		Vec2 amax(pr.x0 + r.anchor_max.x * ps.x, pr.y0 + r.anchor_max.y * ps.y);
		Vec2 ref(lerpf(amin.x, amax.x, r.pivot.x), lerpf(amin.y, amax.y, r.pivot.y));
		Rect sr = rect_of(sel);
		Vec2 center_off((sr.x0 + sr.x1) / 2, (sr.y0 + sr.y1) / 2);
		r.anchored = Vec2(local.x - ref.x - center_off.x, local.y - ref.y - center_off.y);
		sel->invalidate();
	}
	void SetRegionSelector(bool on)
	{
		if (!selector)
			return;
		int r = region();
		if (r < (int)regionBlocks.size() && regionBlocks[r])
			place_over(selector, regionBlocks[r]->go);
		selector->set_active(on);
	}
	void SetScreen()
	{
		TurnOnRegionButtons();
		SetRegionSelector(true);
		UpdateSelectedArenaData();
		SetArenaBlocks();
		set_go(selectorArena, false);
		arenaSelected = false;
		if (backButtonText)
			backButtonText->text = localization::get("exit");
		if (confirmButtonText)
			confirmButtonText->text = localization::get("select");
		int r = region();
		if (regionIllustration && r < (int)regionImages.size() && regionImages[r] >= 0)
			regionIllustration->sprite = regionImages[r];
		set_go(teleportButton, true);
		tint(regionIllustration, Color(1, 1, 1, 1));
		tint(confirmButtonText, Color(1, 1, 1, 1));
		tint(confirmButtonImage, Color(1, 1, 1, 1));
		set_go(exclamationPoint, false);
	}
	void TurnOffRegionButtons()
	{
		for (size_t i = 0; i < regionBlocks.size(); i++) {
			bool sel = (int)i == region();
			tint(i < regionNames.size() ? regionNames[i] : nullptr, sel ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1));
			tint(regionBlocks[i], sel ? Color(1, 1, 1, 1) : Color(0.5f, 0.5f, 0.5f, 1));
		}
	}
	bool can_go(int i) const { return i >= 0 && i < (int)names.size() && unlocked[i] && names[i] != here(); }
	void SetArenaSelector()
	{
		if (!selectorArena || arena < 0 || arena >= (int)arenaBlocks.size() || !arenaBlocks[arena])
			return;
		selectorArena->set_active(true);
		place_over(selectorArena, arenaBlocks[arena]->go);
		bool ok = can_go(arena);
		tint(confirmButtonText, ok ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1));
		tint(confirmButtonImage, ok ? Color(1, 1, 1, 1) : Color(0.5f, 0.5f, 0.5f, 1));
	}
	void ConfirmRegion()
	{
		bool any = false;
		for (bool u : unlocked)
			any = any || u;
		if (!any)
			return;
		if (AudioManager::Instance)
			AudioManager::Instance->PlayConfirm();
		// The village has a single place: straight there.
		if (region() == 0) {
			arena = 0;
			TeleportToLevel();
			return;
		}
		arenaSelected = true;
		SetRegionSelector(false);
		TurnOffRegionButtons();
		arena = -1;
		MoveArena(1);
		if (backButtonText)
			backButtonText->text = localization::get("back");
		if (confirmButtonText)
			confirmButtonText->text = localization::get("teleportTo");
	}
	void MoveRegion(int step)
	{
		if (active.size() <= 1)
			return;
		current = (current + step + (int)active.size()) % (int)active.size();
		SetScreen();
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCursor();
	}
	void MoveArena(int step)
	{
		int n = (int)names.size();
		for (int k = 0; k < n; k++) {
			arena = ((arena + step) % n + n) % n;
			if (unlocked[arena])
				break;
		}
		SetArenaSelector();
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCursor();
	}
	void TeleportToLevel()
	{
		if (!can_go(arena) || teleporting)
			return;
		teleporting = true;
		start_coroutine(this, [](TeleportCanvas *self, std::string scene) -> Co {
			if (AudioManager::Instance) {
				AudioManager::Instance->PlayConfirm();
				AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/ScreenFlash");
			}
			set_go(self->flashFx, true);
			co_await wait_realtime(0.2f);
			if (CanvasManager::_canvasManager)
				CanvasManager::_canvasManager->ShowMainCanvas();
			if (God::_god)
				God::_god->enterInSceneWay = God::Teleport;
			if (GameSaveData *d = save_data())
				d->checkPointScene = scene;
			// The Mombo, the input and the camera leave the menu's state before the load: they outlive the scene, and
			// teleporting to the room the totem is in (the village's own) would wake the Mombo frozen, the camera
			// still framing the totem.
			if (self->npc)
				self->npc->send("CloseStore");
			self->npc = nullptr;
			if (BaseMombo *m = mombo())
				m->canUseController = true;
			if (GameInputManager::Instance)
				GameInputManager::Instance->DefaultController();
			if (BaseSceneManager::_baseSceneManager)
				BaseSceneManager::_baseSceneManager->LoadSceneDirectly(scene);
		}(this, names[arena]));
	}
	void CloseCanvas()
	{
		if (npc)
			npc->send("CloseStore");
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->ShowMainCanvas();
		destroy(go);
	}
	void update(float) override
	{
		if (teleporting || Time::unscaledTime() < canInteractAt)
			return;
		if (input::get_button_up("UIBack")) {
			if (AudioManager::Instance)
				AudioManager::Instance->PlayCancel();
			if (!arenaSelected)
				CloseCanvas();
			else
				SetScreen();
			return;
		}
		if (input::get_button_down("UIConfirm")) {
			if (arenaSelected)
				TeleportToLevel();
			else
				ConfirmRegion();
			return;
		}
		bool left = input::get_button_down("Left") || input::get_button_down("HUDLeft");
		bool right = input::get_button_down("Right") || input::get_button_down("HUDRight");
		bool up = input::get_button_down("Up") || input::get_button_down("HUDUp");
		bool down = input::get_button_down("Down") || input::get_button_down("HUDDown");
		if (arenaSelected) {
			if (left)
				MoveArena(-1);
			else if (right)
				MoveArena(1);
		} else if (left || up) {
			MoveRegion(-1);
		} else if (right || down) {
			MoveRegion(1);
		}
	}
};
MQ_BEHAVIOUR(TeleportCanvas, "TeleportCanvas");

// ================================================================================================= the shops
// BaseStoreCanvas and its shops: Filomena's and Ursula's upgrades (FilomenaCanvas, UrsulaCanvas) and Alfredo's
// artifacts (AlfredoStore). The canvas is the NPC's storeCanvas prefab; closing it tells the NPC (CloseStore).

struct UpgradeInfo {
	std::string name;
	int price = 0, priceIncrement = 0, maxLevel = 1, mombo = 0;
	bool requireMombo = false;
};
static UpgradeInfo upgrade_info(int t)
{
	UpgradeInfo u;
	if (!MomboManager::Instance)
		return u;
	const Json &list = MomboManager::Instance->field("upgrades");
	if (t < 0 || t >= (int)list.size() || !list[t]["guid"].is_string())
		return u;
	const Json &f = scriptable(list[t]["guid"].str())["f"];
	u.name = f["upgradeName"].is_string() ? f["upgradeName"].str() : "";
	u.price = f["price"].i();
	u.priceIncrement = f["priceIncrement"].i();
	u.maxLevel = f["maxLevel"].i(1);
	u.requireMombo = f["requireMombo"].b();
	u.mombo = f["mombo"].i();
	return u;
}
// GameSaveData.alfredoItemsData: each artifact's price.
static int item_price(int item)
{
	static const int prices[16] = { 1400, 2100, 3000, 1400, 3500, 3500, 3000, 1400, 2100, 3500, 3000, 2100, 5000, 5000, 1750, 2100 };
	return item >= 0 && item < 16 ? prices[item] : 0;
}
static const char *item_key(int item)
{
	static const char *const keys[16] = { "escudoProvidencial", "abundaciaCristalina", "ManiacCrystal", "OldClock", "EvilRing",
		"Magnet", "coracaoVivaz", "amuletoRecomeco", "medalhaoPlatina", "shortDeGatuno", "turtleLife", "ExtraCoin", "MagicFeather",
		"VampiricAmulet", "MagicShield", "moedaMagica" };
	return item >= 0 && item < 16 ? keys[item] : "";
}

class BaseStoreCanvas : public Component {
public:
	GameObject *npc = nullptr;
	float canInteractAt = 0;
	bool closing = false;
	bool counted = false; // in GameInputManager::storesOpen
	static BaseStoreCanvas *current; // the open store, for store_probe
	MQ_CLONE(BaseStoreCanvas)
	virtual std::string probe() const { return "store"; }
	void awake() override
	{
		current = this;
		counted = true;
		GameInputManager::storesOpen++;
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		canInteractAt = Time::unscaledTime() + std::min(ffloat(this, "delayToInteract", 1), 0.4f);
	}
	bool canInteract() const { return !closing && Time::unscaledTime() >= canInteractAt; }
	void uncount()
	{
		if (counted) {
			counted = false;
			GameInputManager::storesOpen = std::max(0, GameInputManager::storesOpen - 1);
		}
	}
	void on_destroy() override
	{
		uncount();
		if (current == this)
			current = nullptr;
	}
	void CloseCanvas()
	{
		if (closing)
			return;
		closing = true;
		uncount(); // before CloseStore, which gives the pad back to the NPC map
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCancel();
		if (npc)
			npc->send("CloseStore");
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->ShowMainCanvas();
		if (SaveLoadManager::Instance)
			SaveLoadManager::Instance->SaveData();
		destroy(go);
	}
	static void tint(Graphic *g, Color c)
	{
		if (g)
			g->color = c;
	}
	static void say(Text *t, const std::string &s)
	{
		if (t)
			t->text = s;
	}
	static bool pressed(const char *a, const char *b) { return input::get_button_down(a) || input::get_button_down(b); }
};

// FilomenaCanvas / UrsulaCanvas: a grid of upgrades named by their GameSaveData.UpgradeTye; confirm twice to buy.
class UpgradeStoreCanvas : public BaseStoreCanvas {
public:
	std::vector<Text *> levelsText;
	std::vector<GameObject *> upgradesTransform;
	std::vector<Image *> frameImage, upgradesImage;
	std::vector<int> frameSprites;
	Text *description = nullptr, *upgradeName = nullptr, *upgradeCost = nullptr, *exitText = nullptr, *confirmText = nullptr;
	Image *confirmButton = nullptr;
	GameObject *selector = nullptr, *confirmPurchase = nullptr;
	// Ursula's tabs
	GameObject *tabUpgrades = nullptr, *tabMap = nullptr;
	Text *upgradesBtn = nullptr, *mapBtn = nullptr;
	bool mapTab = false;
	int colunms = 6, currentSelected = 0;
	bool isBuyingUpgrade = false, canBuy = false;
	std::string probe() const override
	{
		return std::string(tabMap ? "ursula" : "filomena") + ",sel=" + std::to_string(currentSelected) + ",type=" +
			std::to_string(type_of(currentSelected)) + ",buying=" + std::to_string(isBuyingUpgrade) + ",map=" +
			std::to_string(mapTab) + ",canBuy=" + std::to_string(canBuy);
	}
	Color priceAvailable { 1, 1, 1, 1 }, priceUnavailable { 1, 0, 0, 1 }, deactivated { 0.5f, 0.5f, 0.5f, 1 };
	MQ_CLONE(UpgradeStoreCanvas)
	void awake() override
	{
		BaseStoreCanvas::awake();
		levelsText = fref_list<Text>(this, "levelsText");
		upgradesTransform = fobj_list(this, "upgradesTransform");
		frameImage = fref_list<Image>(this, "frameImage");
		upgradesImage = fref_list<Image>(this, "upgradesImage");
		for (const Json &r : field("frameSprites").elements())
			frameSprites.push_back(fsprite(this, r));
		description = ref_field<Text>("description");
		upgradeName = ref_field<Text>("upgradeName");
		upgradeCost = ref_field<Text>("upgradeCost");
		exitText = ref_field<Text>("exitText");
		confirmText = ref_field<Text>("confirmText");
		confirmButton = ref_field<Image>("confirmButton");
		selector = ref_object_field("selector");
		confirmPurchase = ref_object_field("confirmPurchase");
		tabUpgrades = ref_object_field("tabUpgrades");
		tabMap = ref_object_field("tabMap");
		upgradesBtn = ref_field<Text>("upgradesBtn");
		mapBtn = ref_field<Text>("mapBtn");
		colunms = std::max(1, fint(this, "colunms", 6));
	}
	void start() override
	{
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->HideMainCanvas();
		set_go(confirmPurchase, false);
		if (selector)
			if (Animator *an = selector->get<Animator>())
				set_enabled(an, false); // its blink hides it here: it blinks in late_update
		SetTab(false);
		SetStore();
	}
	void late_update(float) override
	{
		if (selector)
			if (Image *im = selector->get<Image>())
				im->color.a = 0.75f + 0.25f * std::sin(Time::unscaledTime() * 6.0f);
	}
	int type_of(int i) const
	{
		return i >= 0 && i < (int)upgradesTransform.size() && upgradesTransform[i] ? std::atoi(upgradesTransform[i]->name.c_str()) : 0;
	}
	static bool blocked(const GameSaveData &d, int t, const UpgradeInfo &u)
	{
		// The item slot needs Alfredo, who is in the village in this port.
		return u.requireMombo && !d.MomboIsUnlocked(u.mombo);
	}
	void SetTab(bool map)
	{
		mapTab = map && tabMap;
		set_go(tabUpgrades, !mapTab);
		set_go(tabMap, mapTab);
		tint(upgradesBtn, mapTab ? Color(0.65f, 0.65f, 0.65f, 1) : Color(1, 1, 1, 1));
		tint(mapBtn, mapTab ? Color(1, 1, 1, 1) : Color(0.65f, 0.65f, 0.65f, 1));
	}
	void SetStore()
	{
		GameSaveData *d = save_data();
		if (!d || upgradesTransform.empty())
			return;
		for (size_t i = 0; i < levelsText.size() && i < upgradesTransform.size(); i++) {
			int t = type_of((int)i);
			UpgradeInfo u = upgrade_info(t);
			int lv = d->GetUpgrade(t);
			if (i < frameImage.size() && frameImage[i] && frameSprites.size() >= 2)
				frameImage[i]->sprite = frameSprites[lv >= u.maxLevel ? 1 : 0];
			say(levelsText[i], lv >= u.maxLevel ? localization::get("max") : std::to_string(lv) + "/" + std::to_string(u.maxLevel));
			tint(levelsText[i], Color(1, 1, 1, 1));
			tint(i < upgradesImage.size() ? upgradesImage[i] : nullptr, Color(1, 1, 1, 1));
			if (blocked(*d, t, u)) {
				tint(i < upgradesImage.size() ? upgradesImage[i] : nullptr, deactivated);
				tint(levelsText[i], deactivated);
				say(levelsText[i], "-");
			}
		}
		int t = type_of(currentSelected);
		UpgradeInfo u = upgrade_info(t);
		bool lock = blocked(*d, t, u);
		int lv = d->GetUpgrade(t);
		isBuyingUpgrade = false;
		say(description, localization::get(u.name + "Desc"));
		say(upgradeName, localization::get(u.name));
		int price = 0;
		if (lv < u.maxLevel && !lock) {
			price = u.price + u.priceIncrement * lv;
			say(upgradeCost, std::to_string(price));
			tint(upgradeCost, d->totalCrystals >= price ? priceAvailable : priceUnavailable);
		} else {
			say(upgradeCost, "-");
			tint(upgradeCost, priceAvailable);
		}
		if (lock)
			say(description, "???");
		if (selector && upgradesTransform[currentSelected])
			TeleportCanvas::place_over(selector, upgradesTransform[currentSelected]);
		say(exitText, localization::get("exit"));
		say(confirmText, localization::get("upgrade"));
		canBuy = lv < u.maxLevel && price <= d->totalCrystals && !lock;
		tint(confirmButton, canBuy ? Color(1, 1, 1, 1) : Color(0.5f, 0.5f, 0.5f, 1));
		tint(confirmText, canBuy ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1));
	}
	void BuyUpgrade()
	{
		GameSaveData *d = save_data();
		if (!d || !canInteract() || !canBuy)
			return;
		if (!isBuyingUpgrade) {
			isBuyingUpgrade = true;
			say(exitText, localization::get("cancel"));
			say(confirmText, localization::get("confirm"));
			set_go(confirmPurchase, true);
		} else {
			int t = type_of(currentSelected);
			UpgradeInfo u = upgrade_info(t);
			isBuyingUpgrade = false;
			set_go(confirmPurchase, false);
			d->totalCrystals -= u.price + u.priceIncrement * d->GetUpgrade(t);
			if (t >= 0 && t < (int)d->upgradeLevels.size())
				d->upgradeLevels[t]++;
			if (AudioManager::Instance)
				AudioManager::Instance->PlayGenericFx("event:/SFX/UI/ItemUpgrade");
			CanvasManager *cm = CanvasManager::_canvasManager;
			if (cm)
				cm->UpdateScrenInfo();
			if (t == 0 && cm) // Extra Life: the lives fill up to the new maximum
				d->currentLives = cm->max_lives();
			if (cm)
				cm->SetLife();
			if (SaveLoadManager::Instance)
				SaveLoadManager::Instance->SaveData();
			SetStore();
		}
		if (AudioManager::Instance)
			AudioManager::Instance->PlayConfirm();
	}
	void CancelUpgrade()
	{
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCancel();
		isBuyingUpgrade = false;
		set_go(confirmPurchase, false);
		SetStore();
	}
	void Move(int to)
	{
		currentSelected = to;
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCursor();
		SetStore();
	}
	void update(float) override
	{
		if (!canInteract())
			return;
		if (input::get_button_up("UIBack")) {
			if (isBuyingUpgrade)
				CancelUpgrade();
			else
				CloseCanvas();
			return;
		}
		if (input::get_button_down("UIConfirm") && !mapTab) {
			BuyUpgrade();
			return;
		}
		if (isBuyingUpgrade)
			return;
		int n = (int)upgradesTransform.size();
		bool up = pressed("Up", "HUDUp"), down = pressed("Down", "HUDDown");
		bool left = pressed("Left", "HUDLeft"), right = pressed("Right", "HUDRight");
		if (tabMap) { // Ursula: left/right change the tab, up/down the upgrade
			if ((left && mapTab) || (right && !mapTab)) {
				SetTab(!mapTab);
				if (AudioManager::Instance)
					AudioManager::Instance->PlayCursor();
			} else if (!mapTab && (up || down) && n > 0) {
				Move(((currentSelected + (down ? 1 : -1)) % n + n) % n);
			}
			return;
		}
		if ((up || down) && n > colunms)
			Move(currentSelected < colunms ? currentSelected + colunms : currentSelected - colunms);
		else if (left) {
			int c = currentSelected - 1;
			if (c == colunms - 1)
				c = colunms * 2 - 1;
			if (c == -1)
				c = colunms - 1;
			Move(std::min(std::max(c, 0), n - 1));
		} else if (right) {
			int c = currentSelected + 1;
			if (c == colunms)
				c = 0;
			if (c == colunms * 2 || c >= n)
				c = c >= colunms ? colunms : 0;
			Move(std::min(c, n - 1));
		}
	}
};
MQ_BEHAVIOUR(UpgradeStoreCanvas, "FilomenaCanvas");
BaseStoreCanvas *BaseStoreCanvas::current = nullptr;
class UrsulaCanvas : public UpgradeStoreCanvas {
public:
	MQ_CLONE(UrsulaCanvas)
};
MQ_BEHAVIOUR(UrsulaCanvas, "UrsulaCanvas");

// AlfredoStore: twelve artifacts (StoreItemAlfredo) to buy, then equip in up to three slots.
class AlfredoStore : public BaseStoreCanvas {
public:
	struct Item {
		Component *c = nullptr;
		int id = 0, sprite = -1;
		Image *border = nullptr, *itemImage = nullptr;
		Text *itemPrice = nullptr;
		GameObject *equipedText = nullptr;
	};
	std::vector<Item> items;
	std::vector<Image *> equipedItems, equipedItemsFrame;
	Text *itemDescription = nullptr, *itemName = nullptr, *confirmButtonText = nullptr, *exitText = nullptr,
		 *confirmPurchaseText = nullptr;
	Image *selectorImg = nullptr, *confirmButtonBack = nullptr;
	GameObject *selector = nullptr, *confirmPurchase = nullptr, *selectorForSlot = nullptr;
	int buyableSelector = -1, buyedSelector = -1, buyableFrame = -1, buyedFrame = -1, equipedFrameSprite = -1, unlockedFrame = -1,
		lockedFrame = -1, equipedFrame = -1, lockedSlot = -1;
	int currentSelected = 0, slotToOverride = 0;
	bool isBuying = false, isOverridingSlot = false;
	MQ_CLONE(AlfredoStore)
	std::string probe() const override
	{
		return "alfredo,sel=" + std::to_string(currentSelected) + ",id=" +
			std::to_string(items.empty() ? -1 : items[currentSelected].id) + ",buying=" + std::to_string(isBuying) +
			",override=" + std::to_string(isOverridingSlot) + ",slot=" + std::to_string(slotToOverride);
	}
	void awake() override
	{
		BaseStoreCanvas::awake();
		for (GameObject *g : fobj_list(this, "items")) {
			Component *c = g ? g->get("StoreItemAlfredo") : nullptr;
			if (!c)
				continue;
			Item it;
			it.c = c;
			it.id = fint(c, "id");
			it.sprite = fsprite(c, "itemSprite");
			it.border = c->ref_field<Image>("border");
			it.itemImage = c->ref_field<Image>("itemImage");
			it.itemPrice = c->ref_field<Text>("itemPrice");
			it.equipedText = c->ref_object_field("equipedText");
			items.push_back(it);
		}
		equipedItems = fref_list<Image>(this, "equipedItems");
		equipedItemsFrame = fref_list<Image>(this, "equipedItemsFrame");
		itemDescription = ref_field<Text>("itemDescription");
		itemName = ref_field<Text>("itemName");
		confirmButtonText = ref_field<Text>("confirmButtonText");
		exitText = ref_field<Text>("exitText");
		confirmPurchaseText = ref_field<Text>("confirmPurchaseText");
		selectorImg = ref_field<Image>("selectorImg");
		confirmButtonBack = ref_field<Image>("confirmButtonBack");
		selector = ref_object_field("selector");
		confirmPurchase = ref_object_field("confirmPurchase");
		selectorForSlot = ref_object_field("selectorForSlot");
		buyableSelector = fsprite(this, "buyableSelectorSprite");
		buyedSelector = fsprite(this, "buyedSelectorSprite");
		buyableFrame = fsprite(this, "buyableFrameSprite");
		buyedFrame = fsprite(this, "buyedFrameSprite");
		equipedFrameSprite = fsprite(this, "equipedFrameSprite");
		unlockedFrame = fsprite(this, "unlockedFrame");
		lockedFrame = fsprite(this, "lockedFrame");
		equipedFrame = fsprite(this, "equipedFrame");
		lockedSlot = fsprite(this, "loeckedSprite");
	}
	void start() override
	{
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->HideMainCanvas();
		set_go(confirmPurchase, false);
		// The selectors' blinking animation hides them here: they blink in late_update instead.
		for (GameObject *g : { selector, selectorForSlot })
			if (g)
				if (Animator *an = g->get<Animator>())
					set_enabled(an, false);
		// The tongue's band, as the original shows it: centred on the equip slots, 37.4 units thick (the slots'
		// gaps show its whole sprite, light top edge to dark bottom edge, inside the slots' height).
		GameObject *band = go->find_child("Back/TopGroup/GameObject (1)"), *slot = go->find_child("Back/TopGroup/Slot2");
		if (band && slot) {
			band->rect.anchored.y = slot->rect.anchored.y;
			band->rect.size.y = 37.4f;
			band->invalidate();
		}
		SetStore();
		set_go(selectorForSlot, false);
	}
	void late_update(float) override
	{
		float a = 0.75f + 0.25f * std::sin(Time::unscaledTime() * 6.0f);
		for (GameObject *g : { selector, selectorForSlot })
			if (g)
				if (Image *im = g->get<Image>())
					im->color.a = a;
	}
	int sprite_of(int id) const
	{
		for (const Item &it : items)
			if (it.id == id)
				return it.sprite;
		return -1;
	}
	void SetStore()
	{
		GameSaveData *d = save_data();
		if (!d || items.empty())
			return;
		for (Item &it : items) {
			bool buyed = d->itemBought(it.id), eq = d->itemIsEquiped(it.id);
			if (it.border)
				it.border->sprite = eq ? equipedFrameSprite : (buyed ? buyedFrame : buyableFrame);
			set_go(it.equipedText, eq);
			if (it.equipedText)
				if (Text *t = it.equipedText->get<Text>())
					t->text = localization::get("equiped");
			if (!buyed) {
				tint(it.itemImage, Color(0.5f, 0.5f, 0.5f, 1));
				tint(it.itemPrice, d->totalCrystals >= item_price(it.id) ? Color(1, 1, 1, 1) : Color(1, 0, 0, 1));
				say(it.itemPrice, std::to_string(item_price(it.id)));
			} else {
				tint(it.itemImage, Color(1, 1, 1, 1));
				if (it.itemPrice && it.itemPrice->go->parent)
					it.itemPrice->go->parent->set_active(false);
			}
		}
		SetEquipedItems();
		SelectItem(currentSelected, false);
		isBuying = false;
	}
	void SetEquipedItems()
	{
		GameSaveData *d = save_data();
		if (!d)
			return;
		int slots = d->maxItemSlots();
		for (size_t s = 0; s < equipedItems.size(); s++) {
			Image *img = equipedItems[s];
			Image *frame = s < equipedItemsFrame.size() ? equipedItemsFrame[s] : nullptr;
			if (s > 0 && frame)
				frame->sprite = (int)s < slots ? equipedFrame : lockedSlot;
			if (!img)
				continue;
			bool has = (int)s < slots && s < d->equipedItems.size();
			if (has)
				img->sprite = sprite_of(d->equipedItems[s]);
			set_enabled(img, has);
		}
	}
	void SelectItem(int i, bool sound = true)
	{
		GameSaveData *d = save_data();
		if (!d || items.empty())
			return;
		currentSelected = std::min(std::max(i, 0), (int)items.size() - 1);
		const Item &it = items[currentSelected];
		say(itemName, localization::get(item_key(it.id)));
		say(itemDescription, localization::get(std::string(item_key(it.id)) + "Desc"));
		if (selector && it.c)
			TeleportCanvas::place_over(selector, it.c->go);
		if (selectorImg)
			selectorImg->sprite = d->itemBought(it.id) ? buyedSelector : buyableSelector;
		if (sound && AudioManager::Instance)
			AudioManager::Instance->PlayCursor();
		SetButton();
	}
	void SetButton()
	{
		GameSaveData *d = save_data();
		if (!d || items.empty())
			return;
		int id = items[currentSelected].id;
		say(exitText, localization::get("exit"));
		bool on = true;
		if (!d->itemBought(id)) {
			say(confirmButtonText, localization::get("buy"));
			on = d->totalCrystals >= item_price(id);
		} else {
			say(confirmButtonText, localization::get(d->itemIsEquiped(id) ? "unequip" : "equip"));
		}
		tint(confirmButtonText, on ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1));
		tint(confirmButtonBack, on ? Color(1, 1, 1, 1) : Color(0.5f, 0.5f, 0.5f, 1));
	}
	void Refresh()
	{
		SetEquipedItems();
		SetStore();
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->SetLife();
	}
	void SelectItemToOverride(int slot)
	{
		isOverridingSlot = true;
		slotToOverride = slot;
		if (selectorForSlot && slot < (int)equipedItems.size() && equipedItems[slot])
			TeleportCanvas::place_over(selectorForSlot, equipedItems[slot]->go);
		set_go(selectorForSlot, true);
	}
	void ConfirmButton()
	{
		GameSaveData *d = save_data();
		if (!d || items.empty())
			return;
		int id = items[currentSelected].id;
		if (!d->itemBought(id)) {
			if (d->totalCrystals >= item_price(id))
				BuyItem();
		} else if (d->itemIsEquiped(id)) {
			d->UnequipItem(id);
			if (MomboManager::Instance)
				MomboManager::Instance->UpdateEquipmentStatus(); // the change shows now, not only in the next room
			if (AudioManager::Instance)
				AudioManager::Instance->PlayCancel();
			Refresh();
		} else if (!isOverridingSlot) {
			if (d->hasEmptyItemSlot())
				Equip();
			else
				SelectItemToOverride(0);
		} else {
			if (AudioManager::Instance)
				AudioManager::Instance->PlayConfirm();
			if (slotToOverride < (int)d->equipedItems.size())
				d->equipedItems[slotToOverride] = id;
			if (MomboManager::Instance)
				MomboManager::Instance->UpdateEquipmentStatus(); // the change shows now, not only in the next room
			isOverridingSlot = false;
			set_go(selectorForSlot, false);
			Refresh();
		}
	}
	void Equip()
	{
		GameSaveData *d = save_data();
		if (AudioManager::Instance)
			AudioManager::Instance->PlayConfirm();
		d->EquipItem(items[currentSelected].id);
		if (MomboManager::Instance)
			MomboManager::Instance->UpdateEquipmentStatus(); // the change shows now, not only in the next room
		Refresh();
	}
	void BuyItem()
	{
		GameSaveData *d = save_data();
		if (!isBuying) {
			isBuying = true;
			say(exitText, localization::get("cancel"));
			say(confirmButtonText, localization::get("confirm"));
			set_go(confirmPurchase, true);
			say(confirmPurchaseText, localization::get(d->hasEmptyItemSlot() || d->maxItemSlots() > 1 ? "confirmItem" : "confirmNoSlot"));
			return;
		}
		set_go(confirmPurchase, false);
		int id = items[currentSelected].id;
		d->totalCrystals -= item_price(id);
		if (id >= 0 && id < (int)d->alfredoItemsBool.size())
			d->alfredoItemsBool[id] = true;
		if (AudioManager::Instance) {
			AudioManager::Instance->PlayGenericFx("event:/SFX/UI/ItemUpgrade");
			AudioManager::Instance->PlayConfirm();
		}
		SetStore();
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->UpdateScrenInfo();
		if (d->hasEmptyItemSlot())
			Equip();
		else
			SelectItemToOverride(0);
	}
	void update(float) override
	{
		GameSaveData *d = save_data();
		if (!d || !canInteract())
			return;
		if (input::get_button_up("UIBack")) {
			if (!isBuying && !isOverridingSlot) {
				CloseCanvas();
				return;
			}
			if (isBuying) {
				if (AudioManager::Instance)
					AudioManager::Instance->PlayCancel();
				isBuying = false;
				set_go(confirmPurchase, false);
				SetStore();
			}
			if (isOverridingSlot) {
				isOverridingSlot = false;
				set_go(selectorForSlot, false);
			}
			return;
		}
		if (input::get_button_down("UIConfirm")) {
			ConfirmButton();
			return;
		}
		if (isBuying)
			return;
		bool left = pressed("Left", "HUDLeft"), right = pressed("Right", "HUDRight");
		if (isOverridingSlot) {
			int slots = d->maxItemSlots();
			if ((left || right) && slots > 1) {
				SelectItemToOverride(((slotToOverride + (right ? 1 : -1)) % slots + slots) % slots);
				if (AudioManager::Instance)
					AudioManager::Instance->PlayCursor();
			}
			return;
		}
		int c = currentSelected;
		if (right)
			c = (c % 6 == 5) ? c - 5 : c + 1;
		else if (left)
			c = (c % 6 == 0) ? c + 5 : c - 1;
		else if (pressed("Up", "HUDUp") || pressed("Down", "HUDDown"))
			c = c < 6 ? c + 6 : c - 6;
		else
			return;
		SelectItem(std::min(c, (int)items.size() - 1));
	}
};
MQ_BEHAVIOUR(AlfredoStore, "AlfredoStore");

// NPCStore.OpenStore: the camera closes in, the Mombo stops and the storeCanvas prefab opens.
void ShopNPC::OpenShop()
{
	const Json &ref = field("storeCanvas");
	GameObject *p = ref["prefab"].is_string() ? prefab_object(ref["prefab"].str(), (uint32_t)(int64_t)ref["ref"].num()) : nullptr;
	GameObject *c = p ? instantiate(p) : nullptr;
	BaseStoreCanvas *sc = c ? c->get<BaseStoreCanvas>() : nullptr;
	if (!sc) {
		if (c)
			destroy(c);
		return;
	}
	sc->npc = go;
	storeOpen = true;
	openCanvas = c;
	set_go(interactIcon, false);
	set_go(exclamation, false);
	start_coroutine(this, AdjustMomboPosition());
	if (BaseMombo *m = mombo())
		m->canUseController = false;
	if (CameraFolow::_camera)
		CameraFolow::_camera->InteractWithNPC(3.5f, go->position());
}

class ArenaTeleporte : public ShopNPC {
public:
	bool oPouso = false, isClear = false, audioOn = false, teleporting = false;
	Animator *_anim = nullptr;
	GameObject *arena = nullptr;
	MQ_CLONE(ArenaTeleporte)
	std::string npc_name() const override { return "ArenaTeleporte"; }
	std::string empty_key() const override { return "emptyTotem"; }
	static bool HasOtherTeleport()
	{
		GameSaveData *d = save_data();
		if (d)
			for (auto &kv : d->unlockedTeleport)
				if (kv.first != "OPouso" && kv.second)
					return true;
		return false;
	}
	// The village's totem talks only once there's somewhere to go.
	bool rescued() const override { return !oPouso || HasOtherTeleport(); }
	void awake() override
	{
		ShopNPC::awake();
		oPouso = fbool(this, "oPouso");
		isClear = fbool(this, "isClear");
		_anim = ref_field<Animator>("_anim");
		if (Component *a = ref_field<Component>("_arena"))
			arena = a->go;
		if (isClear && _anim)
			_anim->play("ClearedTeleport");
		CheckExclamation();
	}
	void start() override {}
	void CheckExclamation()
	{
		GameSaveData *d = save_data();
		bool npcs = d && ((d->rescued.count("Filomena") && d->rescued["Filomena"]) ||
							 (d->rescued.count("Adamastor") && d->rescued["Adamastor"]) ||
							 (d->rescued.count("Alfredo") && d->rescued["Alfredo"]));
		if (!oPouso && isClear && npcs && !(God::_god && God::_god->enterInSceneWay == God::NPC))
			set_go(exclamation, true);
	}
	void set_collider(bool on)
	{
		if (Collider *c = go->get<Collider>())
			set_enabled(c, on);
	}
	void ClearedArena()
	{
		if (_anim)
			_anim->play("ClearedTeleport");
		isClear = true;
		set_collider(true);
		CheckExclamation();
	}
	void ClearArena()
	{
		if (_anim)
			_anim->play("ClearTeleport");
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/Arena/TotemClearDrag");
		set_collider(true);
		isClear = true;
		audioOn = true;
		CheckExclamation();
	}
	// The purifying animation's thud: the arena opens.
	void ShakeFx()
	{
		audioOn = false;
		if (arena)
			arena->send("DeleteEvilBlocks");
		shake_screen(1);
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/Arena/TotemClearThud");
	}
	void ActivateArena()
	{
		if (arena)
			arena->send("CollideWithCorrutedTeleport");
		set_collider(false);
		set_go(interactIcon, false);
		isNearMombo = false;
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
	}
	void Teleport()
	{
		GameSaveData *d = save_data();
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (!d || !s || teleporting)
			return;
		std::string to = "OPouso";
		if (oPouso) {
			to.clear();
			if (d->unlockedTeleport.count(d->checkPointScene) && d->unlockedTeleport[d->checkPointScene])
				to = d->checkPointScene;
			else
				for (auto &kv : d->unlockedTeleport)
					if (kv.first != "OPouso" && kv.second)
						to = kv.first;
			if (to.empty())
				return;
		}
		teleporting = true;
		set_go(interactIcon, false);
		if (BaseMombo *m = mombo())
			m->canUseController = false;
		start_coroutine(this, [](ArenaTeleporte *self, std::string scene) -> Co {
			if (CanvasManager::_canvasManager)
				CanvasManager::_canvasManager->Flash();
			if (AudioManager::Instance)
				AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/ScreenFlash");
			co_await wait_seconds(0.3f);
			if (God::_god)
				God::_god->enterInSceneWay = God::Teleport;
			if (BaseSceneManager::_baseSceneManager)
				BaseSceneManager::_baseSceneManager->LoadSceneDirectly(scene);
			(void)self;
		}(this, to));
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (!isNearMombo || !m || !m->grounded || m->isDashing || (God::_god && God::_god->enterInSceneWay == God::NPC))
			return;
		if (!input::get_button_down("InteractNPC"))
			return;
		if (!isClear && !oPouso)
			ActivateArena();
		else if (!canvasActive)
			OpenStore();
	}
	// The teleport menu (TeleportCanvas), from the storeCanvas prefab.
	bool canvasActive = false;
	void OpenStore()
	{
		const Json &ref = field("storeCanvas");
		GameObject *p = ref["prefab"].is_string() ? prefab_object(ref["prefab"].str(), (uint32_t)(int64_t)ref["ref"].num()) : nullptr;
		GameObject *c = p ? instantiate(p) : nullptr;
		TeleportCanvas *tc = c ? c->get<TeleportCanvas>() : nullptr;
		if (!tc) {
			if (c)
				destroy(c);
			Teleport(); // no menu: the old round trip
			return;
		}
		tc->npc = go;
		canvasActive = true;
		openCanvas = c;
		set_go(interactIcon, false);
		start_coroutine(this, AdjustMomboPosition());
		if (BaseMombo *m = mombo())
			m->canUseController = false;
		if (CameraFolow::_camera)
			CameraFolow::_camera->InteractWithNPC(3.5f, go->position() + Vec2(0.75f, 0));
	}
	void CloseStore()
	{
		canvasActive = false;
		openCanvas = nullptr;
		if (BaseMombo *m = mombo())
			m->canUseController = true;
		if (GameInputManager::Instance) {
			if (isNearMombo)
				GameInputManager::Instance->InteractNPCControl();
			else
				GameInputManager::Instance->DefaultController();
		}
		set_go(interactIcon, isNearMombo);
		if (CameraFolow::_camera)
			CameraFolow::_camera->ReturnToFollowMombo();
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "ActivateArena")
			ActivateArena();
		else if (name == "ClearedArena")
			ClearedArena();
		else if (name == "ClearArena")
			ClearArena();
		else if (name == "ShakeFx")
			ShakeFx();
		else if (name == "CloseStore")
			CloseStore();
		else
			return ShopNPC::message(name, arg);
		return true;
	}
};
MQ_BEHAVIOUR(ArenaTeleporte, "ArenaTeleporte");

// ------------------------------------------------------------------------------------------------- animal houses

class HouseQuest;

// QuestBox: the panel over a house with how many of its animals were rescued.
class QuestBox : public Component {
public:
	MQ_CLONE(QuestBox)
	HouseQuest *housequest = nullptr;
	void SetQuestStats(int current, int total, Vec2 pos, HouseQuest *house)
	{
		go->set_position(pos);
		set_go(ref_object_field("canvasGroup"), true);
		if (Text *t = ref_field<Text>("title"))
			t->text = localization::get("genericHouse");
		set_go(ref_object_field("getButton"), current == total);
		if (Text *t = ref_field<Text>("rescuredAmount")) {
			t->text = std::to_string(current) + "/" + std::to_string(total);
			t->color = current == total ? Color { 0, 1, 0, 1 } : Color { 1, 1, 1, 1 };
		}
		if (Text *t = ref_field<Text>("questDesc")) {
			t->text = localization::get("genericHouseDesc");
			t->go->set_active(current != total);
		}
		housequest = house;
	}
	void HideQuest() { set_go(ref_object_field("canvasGroup"), false); }
};
MQ_BEHAVIOUR(QuestBox, "QuestBox");

// HouseQuest: a house of animals the Mombo rescues around the world; near it, the quest panel shows the count, and
// the animals already home talk.
class HouseQuest : public Component {
public:
	QuestBox *questBox = nullptr;
	GameObject *interactButton = nullptr, *exclamation = nullptr, *questPanelPosition = nullptr;
	std::string houseName;
	int totalAnimals = 0, currentAnimals = 0;
	Vec2 offsetInteraction { 0, -0.4f }, offsetDialogPanel { 0, 1.75f };
	bool isNearMombo = false, showingDialog = false, initialized = false;
	std::vector<GameObject *> animals_home;
	std::vector<size_t> next_line;
	MQ_CLONE(HouseQuest)
	bool completed() const
	{
		GameSaveData *d = save_data();
		return d && d->animalHouseQuest.count(houseName) && d->animalHouseQuest.at(houseName);
	}
	void awake() override
	{
		questBox = ref_field<QuestBox>("questBox");
		interactButton = ref_object_field("interactButton");
		exclamation = ref_object_field("exclamation");
		questPanelPosition = ref_object_field("questPanelPosition");
		houseName = fstring(this, "houseName");
		totalAnimals = fint(this, "totalAnimals");
		currentAnimals = fint(this, "currentAnimals");
		set_go(questPanelPosition, false);
		refresh();
	}
	void refresh()
	{
		set_go(exclamation, !completed() && currentAnimals == totalAnimals);
		if (completed() || currentAnimals == totalAnimals)
			if (Animator *a = go->get<Animator>())
				a->play("Play");
	}
	void RegisterAnimal()
	{
		currentAnimals++;
		refresh();
	}
	void start() override
	{
		start_coroutine(this, [](HouseQuest *h) -> Co {
			co_await wait_end_of_frame();
			for (GameObject *ch : h->go->children)
				if (ch->active_self && !ch->destroyed && !localization::numbered_keys(ch->name + "_pouso").empty()) {
					h->animals_home.push_back(ch);
					h->next_line.push_back(0);
				}
			h->initialized = true;
		}(this));
	}
	int nearest_animal() const
	{
		BaseMombo *m = mombo();
		if (!m || animals_home.empty())
			return -1;
		int best = 0;
		for (size_t i = 1; i < animals_home.size(); i++)
			if (distance(animals_home[i]->position(), m->pos()) < distance(animals_home[best]->position(), m->pos()))
				best = (int)i;
		return best;
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (!isNearMombo || !m || !m->grounded || showingDialog) {
			set_go(interactButton, false);
			return;
		}
		// All the animals home and the reward not taken: X takes the reward (the panel's Collect), the talk after.
		bool reward_ready = currentAnimals == totalAnimals && !completed();
		int a = nearest_animal();
		if (reward_ready || a < 0) {
			set_go(interactButton, false);
		} else if (interactButton) {
			interactButton->set_position(animals_home[a]->position() + offsetInteraction);
			interactButton->set_active(true);
		}
		if (reward_ready) {
			if (input::get_button_down("InteractNPC"))
				Reward();
			return;
		}
		if (a < 0)
			return;
		if (input::get_button_down("InteractNPC") && SimpleDialog::Instance) {
			std::vector<std::string> lines = localization::numbered_keys(animals_home[a]->name + "_pouso");
			if (lines.empty())
				return;
			std::string line = lines[next_line[a] % lines.size()];
			next_line[a]++;
			showingDialog = true;
			if (questBox)
				questBox->HideQuest();
			SimpleDialog::Instance->Show("", { line }, animals_home[a]->position() + offsetDialogPanel, [this] {
				showingDialog = false;
				if (BaseMombo *mb = mombo())
					mb->canUseController = true;
				if (GameInputManager::Instance)
					GameInputManager::Instance->InteractNPCControl();
				if (!completed() && isNearMombo && questBox)
					questBox->SetQuestStats(currentAnimals, totalAnimals, pos_of(questPanelPosition, go->position()), this);
			});
		}
	}
	void Reward()
	{
		GameSaveData *d = save_data();
		if (!d)
			return;
		d->animalHouseQuest[houseName] = true;
		if (questBox)
			questBox->HideQuest();
		// MomboManager.CompleteHouseQuestV2(1500, the house)
		const int amount = 1500;
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/Mombo/MomboEvents/CrystalCollectionComplete");
		if (MomboManager *mm = MomboManager::Instance) {
			mm->SetCrystalReceivedFx(amount, mm->mombo_pos(), false);
			d->totalCrystals += amount;
			if (CanvasManager::_canvasManager)
				CanvasManager::_canvasManager->UpdateScrenInfo();
			mm->SpawnCrystals(amount, go->position(), false);
		} else {
			d->totalCrystals += amount;
		}
		// UnlockDetectors
		for (Component *det : fref_list<Component>(this, "animals"))
			if (det)
				if (Collider *cl = det->ref_field<Collider>("coll"))
					set_enabled(cl, true);
		set_go(exclamation, false);
		refresh();
	}
	void on_trigger_enter(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		if (completed()) {
			isNearMombo = true;
			if (GameInputManager::Instance)
				GameInputManager::Instance->InteractNPCControl();
			return;
		}
		if (questBox)
			questBox->SetQuestStats(currentAnimals, totalAnimals, pos_of(questPanelPosition, go->position()), this);
		if (currentAnimals > 0) {
			if (GameInputManager::Instance)
				GameInputManager::Instance->InteractNPCControl();
			isNearMombo = true;
		}
		set_go(exclamation, false);
	}
	void on_trigger_exit(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		set_go(interactButton, false);
		if (questBox)
			questBox->HideQuest();
		if (currentAnimals > 0 && GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		isNearMombo = false;
		set_go(exclamation, !completed() && currentAnimals == totalAnimals);
	}
};
MQ_BEHAVIOUR(HouseQuest, "HouseQuest");

// AnimaisPouso: an animal rescued in the world lives at its house; until then it is not there.
class AnimaisPouso : public Component {
public:
	MQ_CLONE(AnimaisPouso)
	void start() override
	{
		GameSaveData *d = save_data();
		bool home = d && d->unlockedAnimals.count(go->name) && d->unlockedAnimals.at(go->name);
		if (!home) {
			destroy(go);
			return;
		}
		if (HouseQuest *h = ref_field<HouseQuest>("houseQuest"))
			h->RegisterAnimal();
	}
};
MQ_BEHAVIOUR(AnimaisPouso, "AnimaisPouso");

// AnimalDetector: runs its events when something of the given layers enters or leaves.
class AnimalDetector : public Component {
public:
	uint32_t layers = 0;
	std::vector<Collider *> pressers;
	MQ_CLONE(AnimalDetector)
	void awake() override { layers = fmask(this, "layersToDetect"); }
	void update(float) override
	{
		if (fbool(this, "sendStayOnTrigger", true))
			for (size_t i = 0; i < pressers.size(); i++)
				invoke_event(this, field("onDetected"));
	}
	void on_trigger_enter(Collider *c) override
	{
		if (!(layers & (1u << c->go->layer)) || std::find(pressers.begin(), pressers.end(), c) != pressers.end())
			return;
		pressers.push_back(c);
		invoke_event(this, field("onDetected"));
	}
	void on_trigger_exit(Collider *c) override
	{
		auto it = std::find(pressers.begin(), pressers.end(), c);
		if (it == pressers.end())
			return;
		pressers.erase(it);
		invoke_event(this, field("onRemoved"));
	}
};
MQ_BEHAVIOUR(AnimalDetector, "AnimalDetector");

// ------------------------------------------------------------------------------------------------- props

// NPCGroup in the village is the ending's gathering (isFinalPouso): before the Evil Mombo falls it is not there.
class NPCGroup : public Component {
public:
	MQ_CLONE(NPCGroup)
	void start() override
	{
		if (GameObject *c = ref_object_field("evilCrystal"))
			c->set_active(false);
		GameSaveData *d = save_data();
		if (!fbool(this, "isFinalPouso") || !d || !d->EvilMomboKilled)
			destroy(go);
	}
};
MQ_BEHAVIOUR(NPCGroup, "NPCGroup");

// StoneCrystals: each boss's crystal on the village monument, there once the boss is beaten.
class StoneCrystals : public Component {
public:
	MQ_CLONE(StoneCrystals)
	void start() override
	{
		static const char *const bosses[] = { "Fire", "Leaf", "Rock", "Eletric" };
		int t = fint(this, "crystalType");
		GameSaveData *d = save_data();
		bool on = false;
		if (d && t >= 0 && t < 4)
			on = d->bossKilled[bosses[t]];
		else if (d && t == 4)
			on = d->finalHistoryShowed;
		if (!on)
			go->set_active(false);
	}
};
MQ_BEHAVIOUR(StoneCrystals, "StoneCrystals");

// EvilGate: the way to the Evil world, open after all the bosses (outside this port's scope: it stays shut).
class EvilGate : public Component {
public:
	MQ_CLONE(EvilGate)
	void start() override
	{
		set_go(ref_object_field("gateSprite"), false);
		set_go(ref_object_field("interactIcon"), false);
	}
};
MQ_BEHAVIOUR(EvilGate, "EvilGate");

static void skin_flash()
{
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->Flash();
	if (AudioManager::Instance)
		AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/ScreenFlash");
}

// MomboSelectorJoy: the skin panel the village totem opens (CanvasManager.momboSkinSelectorPanel). Up and down go
// through the Mombo's skins, the ones not received grey under a lock; B closes it and puts on the one shown, or the
// one worn before if that one is locked. Left and right pick among the Mombos, but past the Porcossauro there's only the
// basic one. The game stands still while it's open.
class MomboSelectorJoy : public Component {
public:
	struct SkinSet {
		std::vector<int> sprites;
		std::vector<bool> unlocked;
		Image *momboImage = nullptr;
		GameObject *blockImage = nullptr;
		int current = 0, previous = 0, mombo = 0;
	};
	std::vector<SkinSet> sets;
	std::vector<GameObject *> mombos;
	GameObject *selector = nullptr;
	Color lockedColor { 0.48f, 0.48f, 0.48f, 1 };
	float selectedSize = 1.25f, alphaUnselected = 0.75f;
	int currentMombo = 0;
	bool stickHeld = false;
	MQ_CLONE(MomboSelectorJoy)
	void awake() override
	{
		for (const char *n : { "normalMombo", "fireMombo", "leafMombo", "rockMombo", "eletricMombo", "evilMombo" })
			mombos.push_back(ref_object_field(n));
		selector = ref_object_field("selector");
		selectedSize = ffloat(this, "selectedSize", 1.25f);
		alphaUnselected = ffloat(this, "alphaUnselected", 0.75f);
		lockedColor = fcolor(this, "lockedColor", lockedColor);
		for (const Json &sd : field("skinsMombos").elements()) {
			SkinSet s;
			for (const Json &k : sd["skins"].elements()) {
				s.sprites.push_back(fsprite(this, k["sprite"]));
				s.unlocked.push_back(k["unlocked"].b());
			}
			s.momboImage = ref<Image>(sd["momboImage"]);
			s.blockImage = ref_object(sd["blockImage"]);
			s.mombo = sd["momboIdentifier"].i();
			sets.push_back(s);
		}
	}
	GameSaveData *data() const { return save_data(); }
	int worn(int mombo) const
	{
		GameSaveData *d = data();
		return d && mombo == 0 ? d->momboBasicSkin : 0;
	}
	void on_enable() override
	{
		GameSaveData *d = data();
		if (!d || sets.empty())
			return;
		// Only the basic Mombo is in the port: the elemental ones come after the Porcossauro.
		for (size_t i = 1; i < mombos.size(); i++)
			set_go(mombos[i], false);
		// with no other Mombo the side arrows are see-through, as the original leaves them
		for (const char *n : { "arrowLeftImage", "arrowRightImage" })
			if (Image *img = ref_field<Image>(n))
				img->color = fcolor(this, "transparentColor", Color(1, 1, 1, 0));
		for (SkinSet &s : sets) {
			s.current = s.previous = std::min(worn(s.mombo), (int)s.sprites.size() - 1);
			if (s.mombo == 0) {
				// 1 gold, 2 King Mombo, 3 pirate, 4 Christmas: the port gives only the King's (totem, Konami code)
				for (size_t k = 1; k < s.unlocked.size(); k++)
					s.unlocked[k] = (k == 1 && d->receivedGoldSkin) || (k == 2 && d->receivedKingSkin);
			}
			show(s);
		}
		currentMombo = d->activeMombo >= 0 && d->activeMombo < (int)mombos.size() ? d->activeMombo : 0;
		if (God::_god)
			God::_god->timeMultiplyer = 0;
		Time::setTimeScale(0);
		start_coroutine(this, [](MomboSelectorJoy *self) -> Co {
			co_await wait_end_of_frame();
			self->SetFramePosition();
		}(this));
	}
	void on_disable() override
	{
		if (God::_god) {
			God::_god->timeMultiplyer = 1;
			if (!BaseSceneManager::_baseSceneManager || !BaseSceneManager::_baseSceneManager->IsPaused())
				Time::setTimeScale(God::_god->gameFrameRate);
		}
		MomboManager *mm = MomboManager::Instance;
		GameSaveData *d = data();
		if (!mm || !d)
			return;
		for (SkinSet &s : sets) {
			if (s.mombo != 0)
				continue;
			if (!s.unlocked[s.current]) {
				s.current = s.previous;
				set_go(s.blockImage, false);
				show(s);
			}
			// MomboSelectorJoy.ChangeSkin: a flash, the Mombo in the skin shown
			skin_flash();
			if (d->activeMombo != s.mombo)
				mm->ChangeMombo(s.mombo);
			mm->ChangeMomboSkin(s.current);
		}
		if (SaveLoadManager::Instance)
			SaveLoadManager::Instance->SaveData();
	}
	void show(SkinSet &s)
	{
		bool open = s.unlocked[s.current];
		set_go(s.blockImage, !open);
		if (s.momboImage) {
			if (s.sprites[s.current] >= 0)
				s.momboImage->sprite = s.sprites[s.current];
			Color c = open ? Color(1, 1, 1, 1) : lockedColor;
			c.a = s.momboImage->color.a;
			s.momboImage->color = c;
		}
	}
	void StepSkin(int dir)
	{
		if (currentMombo < 0 || currentMombo >= (int)sets.size())
			return;
		SkinSet &s = sets[currentMombo];
		int n = (int)s.sprites.size();
		s.current = ((s.current + dir) % n + n) % n;
		show(s);
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCursor();
	}
	void StepMombo(int dir)
	{
		int n = (int)mombos.size(), from = currentMombo;
		do
			currentMombo = ((currentMombo + dir) % n + n) % n;
		while (currentMombo != from && !(mombos[currentMombo] && mombos[currentMombo]->active_self));
		if (currentMombo != from)
			SetFramePosition();
	}
	void SetFramePosition()
	{
		for (size_t i = 0; i < mombos.size(); i++) {
			GameObject *g = mombos[i];
			if (!g)
				continue;
			g->set_local_scale({ 1, 1, 1 });
			if (Image *img = g->get<Image>()) {
				Color c = img->color;
				c.a = (int)i == currentMombo ? 1 : alphaUnselected;
				img->color = c;
			}
		}
		GameObject *m = currentMombo < (int)mombos.size() ? mombos[currentMombo] : nullptr;
		if (!m || !selector)
			return;
		m->set_local_scale({ selectedSize, selectedSize, 1 });
		selector->set_local_scale({ selectedSize, selectedSize, 1 });
		set_ui_position(selector, ui_position(m->children.empty() ? m : m->children[0]));
	}
	void update(float) override
	{
		if (input::get_button_down("Up") || input::get_button_down("HUDUp"))
			StepSkin(1);
		else if (input::get_button_down("Down") || input::get_button_down("HUDDown"))
			StepSkin(-1);
		else if (input::get_button_down("Right") || input::get_button_down("HUDRight"))
			StepMombo(1);
		else if (input::get_button_down("Left") || input::get_button_down("HUDLeft"))
			StepMombo(-1);
		if (input::get_button_up("UIBack")) {
			if (GameInputManager::Instance)
				GameInputManager::Instance->InteractNPCControl();
			go->set_active(false);
		}
	}
};
MQ_BEHAVIOUR(MomboSelectorJoy, "MomboSelectorJoy");

// MomboChangeSkinTotem: the village totem where the Mombo changes skins: X opens the skin panel.
class MomboChangeSkinTotem : public Component {
public:
	bool isNearMombo = false;
	MQ_CLONE(MomboChangeSkinTotem)
	void on_trigger_enter(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = true;
		set_go(ref_object_field("interactKey"), true);
		if (GameInputManager::Instance)
			GameInputManager::Instance->InteractNPCControl();
	}
	void on_trigger_exit(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = false;
		set_go(ref_object_field("interactKey"), false);
		if (GameInputManager::Instance && !panel_open())
			GameInputManager::Instance->DefaultController();
	}
	GameObject *panel() const
	{
		return CanvasManager::_canvasManager ? CanvasManager::_canvasManager->ref_object_field("momboSkinSelectorPanel") : nullptr;
	}
	bool panel_open() const
	{
		GameObject *p = panel();
		return p && p->active_self;
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (!isNearMombo || !m || !m->canUseController || panel_open() || !input::get_button_down("InteractNPC"))
			return;
		GameObject *p = panel();
		if (!p)
			return;
		// the walk he was in stops: the game freezes behind the panel, and would carry on after it
		m->moveRight = m->moveLeft = false;
		m->_normalizeHorizontalSpeed = 0;
		m->vel().x = 0;
		p->set_active(true);
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
	}
};
MQ_BEHAVIOUR(MomboChangeSkinTotem, "MomboChangeSkinTotem");

// MomboTotemSkin: a skin totem. The one hidden in tdm_AirGoombaFlat (giveMomboKing) gives the King Mombo skin once:
// a flash, the Mombo crowned, the totem spent ("Consume").
class MomboTotemSkin : public Component {
public:
	GameObject *interactButton = nullptr;
	Animator *anim = nullptr;
	bool giveMomboKing = false, isNearMombo = false, consumed = false;
	MQ_CLONE(MomboTotemSkin)
	void awake() override
	{
		interactButton = ref_object_field("interactButton");
		anim = ref_field<Animator>("anim");
		giveMomboKing = fbool(this, "giveMomboKing");
	}
	void start() override
	{
		GameSaveData *d = save_data();
		consumed = !giveMomboKing || (d && d->receivedKingSkin);
		if (anim)
			anim->play(consumed ? "Consume" : "Active", 0, consumed ? 1.0f : 0.0f);
		set_go(interactButton, false);
	}
	void on_trigger_enter(Collider *c) override
	{
		if (consumed || !is_base_mombo(c->go))
			return;
		isNearMombo = true;
		set_go(interactButton, true);
		if (GameInputManager::Instance)
			GameInputManager::Instance->InteractNPCControl();
	}
	void on_trigger_exit(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = false;
		set_go(interactButton, false);
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		MomboManager *mm = MomboManager::Instance;
		GameSaveData *d = save_data();
		if (consumed || !isNearMombo || !m || !mm || !d || !input::get_button_down("InteractNPC"))
			return;
		consumed = true;
		skin_flash();
		if (d->activeMombo != 0)
			mm->ChangeMombo(0);
		d->receivedKingSkin = true;
		mm->ChangeMomboSkin(2);
		if (anim)
			anim->play("Consume", 0, 0);
		set_go(interactButton, false);
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		if (SaveLoadManager::Instance)
			SaveLoadManager::Instance->SaveData();
	}
};
MQ_BEHAVIOUR(MomboTotemSkin, "MomboTotemSkin");

// RateApp: the mobile store's rating banner. Removes itself, as it does in every build.
class RateApp : public Component {
public:
	MQ_CLONE(RateApp)
	void start() override { destroy(go); }
};
MQ_BEHAVIOUR(RateApp, "RateApp");

// GShipPouso: the ghost ship sailing back and forth in the village's sky, with parallax.
class GShipPouso : public Component {
public:
	float fx = 0, fy = 0, vel = 0, offSetVel = 0;
	Vec2 startPosition;
	MQ_CLONE(GShipPouso)
	void awake() override
	{
		fx = ffloat(this, "paralaxFactorX");
		fy = ffloat(this, "paralaxFactorY");
		vel = ffloat(this, "vel");
		startPosition = go->position();
	}
	void on_enable() override { startPosition = go->position(); }
	void start() override
	{
		start_coroutine(this, [](GShipPouso *s) -> Co {
			for (;;) {
				co_await wait_seconds(Random::Range(6.0f, 10.0f));
				s->vel = -s->vel;
				Vec3 sc = s->go->local_scale;
				sc.x = -sc.x;
				s->go->set_local_scale(sc);
			}
		}(this));
	}
	void fixed_update(float) override
	{
		offSetVel += vel;
		CameraFolow *cam = CameraFolow::_camera;
		Vec2 d = cam ? cam->go->position() - cam->cameraStartPosition : Vec2();
		go->set_position(startPosition + Vec2(d.x * fx + offSetVel, d.y * fy));
	}
};
MQ_BEHAVIOUR(GShipPouso, "GShipPouso");

// ClowdsPouso: a band of clouds drifting right, the last one moved behind the first as it leaves.
class ClowdsPouso : public Component {
public:
	float vel = 0, offset = 0.1f, distanceToSpawn = 15;
	std::vector<Rigidbody2D *> rigids;
	std::vector<SpriteRenderer *> renderers;
	GameObject *current = nullptr;
	int currentIndex = 0;
	MQ_CLONE(ClowdsPouso)
	void start() override
	{
		vel = ffloat(this, "vel");
		offset = ffloat(this, "offset", 0.1f);
		distanceToSpawn = ffloat(this, "distanceToSpawn", 15);
		rigids = fref_list<Rigidbody2D>(this, "_rigids");
		renderers = fref_list<SpriteRenderer>(this, "_renderers");
		rigids.erase(std::remove(rigids.begin(), rigids.end(), nullptr), rigids.end());
		if (rigids.empty())
			return;
		for (Rigidbody2D *r : rigids)
			r->velocity = { vel, 0 };
		current = rigids[0]->go;
		next();
	}
	void next()
	{
		if (++currentIndex >= (int)rigids.size())
			currentIndex = 0;
	}
	void update(float) override
	{
		if (!current || current->local_pos.x < distanceToSpawn)
			return;
		float w = !renderers.empty() && renderers[0] ? renderers[0]->bounds().size().x : 0;
		Rigidbody2D *r = rigids[currentIndex];
		r->go->set_local_position({ current->local_pos.x - w + offset, current->local_pos.y, 0 });
		r->go->set_active(true);
		r->velocity = { vel, 0 };
		current = r->go;
		next();
	}
};
MQ_BEHAVIOUR(ClowdsPouso, "ClowdsPouso");

// ------------------------------------------------------------------------------------------------- the coin door

// CoinDoor: the gate to the Ancient Lab side of the village, opened with Mombo coins.
class CoinDoor : public Component {
public:
	Collider *_collider = nullptr, *_triggerCollider = nullptr;
	SpriteRenderer *_spriteRenderer = nullptr;
	GameObject *buttonInteract = nullptr, *infoGroup = nullptr, *bottomBlock = nullptr, *lockImage = nullptr;
	int coinsNeeded = 0;
	float currentHeight = 2, openingVel = 3;
	bool isNearMombo = false, doorIsOpened = false;
	int id = -1;
	MQ_CLONE(CoinDoor)
	void awake() override
	{
		_collider = ref_field<Collider>("_collider");
		_triggerCollider = ref_field<Collider>("_triggerCollider");
		_spriteRenderer = ref_field<SpriteRenderer>("_spriteRenderer");
		buttonInteract = ref_object_field("buttonInteract");
		infoGroup = ref_object_field("infoGroup");
		bottomBlock = ref_object_field("bottomBlock");
		lockImage = ref_object_field("lockImage");
		coinsNeeded = fint(this, "coinsNeeded");
		currentHeight = ffloat(this, "currentHeight", 2);
		openingVel = ffloat(this, "openingVel", 3);
	}
	void start() override
	{
		GameSaveData *d = save_data();
		if (fbool(this, "subtractTutorial") && d)
			coinsNeeded += d->coinsCollectedInTutorial;
		if (!doorIsOpened && d && d->openedDoors.count(door_key()))
			doorIsOpened = true;
		if (doorIsOpened)
			OpenedDoor();
	}
	std::string door_key() const
	{
		BaseSceneManager *bs = BaseSceneManager::_baseSceneManager;
		return (bs ? bs->GetSceneName() : std::string()) + "/" + std::to_string((int)(go->position().x * 10)) + "," +
			std::to_string((int)(go->position().y * 10));
	}
	// UpdateDoor with no height: a door opened on an earlier visit stays down.
	void OpenedDoor()
	{
		currentHeight = 0;
		if (_collider) {
			_collider->size = { 1.6f, 0 };
			_collider->offset = { 0, 0 };
			set_enabled(_collider, false);
		}
		if (_triggerCollider)
			set_enabled(_triggerCollider, false);
		if (_spriteRenderer)
			_spriteRenderer->size = { 2, 0 };
		if (bottomBlock)
			bottomBlock->set_position(go->position());
		set_go(infoGroup, false);
		set_go(buttonInteract, false);
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "SetObjectProps") {
			int v = arg ? arg->i() : 0;
			id = v / 2;
			doorIsOpened = (v & 1) != 0;
			if (doorIsOpened)
				OpenedDoor();
			return true;
		}
		return Component::message(name, arg);
	}
	int coins() const
	{
		GameSaveData *d = save_data();
		return d ? d->totalCoins : 0;
	}
	void on_trigger_enter(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		int have = coins();
		if (Text *t = ref_field<Text>("amountCoins")) {
			if (have >= coinsNeeded)
				t->color = { 0, 1, 0, 1 };
			t->text = std::to_string(have) + "/" + std::to_string(coinsNeeded);
		}
		if (Text *t = ref_field<Text>("totalCoinText")) {
			std::string s = localization::get("coinDoor");
			size_t at = s.find("XX");
			if (at != std::string::npos)
				s.replace(at, 2, std::to_string(coinsNeeded));
			t->text = s;
		}
		set_go(infoGroup, true);
		if (have < coinsNeeded) {
			set_go(buttonInteract, false);
		} else {
			if (GameInputManager::Instance)
				GameInputManager::Instance->InteractNPCControl();
			set_go(buttonInteract, true);
			set_go(lockImage, false);
		}
		isNearMombo = true;
	}
	void on_trigger_exit(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = false;
		set_go(infoGroup, false);
		set_go(buttonInteract, false);
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (isNearMombo && m && m->grounded && coins() >= coinsNeeded && input::get_button_down("InteractNPC")) {
			isNearMombo = false;
			start_coroutine(this, DoorOpeningAnimation());
		}
	}
	Co DoorOpeningAnimation()
	{
		if (_triggerCollider)
			set_enabled(_triggerCollider, false);
		set_go(buttonInteract, false);
		set_go(infoGroup, false); // paid: the price hexagon goes with the button
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/MovingPillar");
		shake_screen();
		float s = currentHeight;
		while (s > 0.5f) {
			s -= Time::deltaTime() * openingVel * currentHeight;
			if (bottomBlock)
				bottomBlock->set_position(Vec2(go->position().x, go->position().y - s + 0.5f));
			if (_collider) {
				_collider->size = { 1.6f, s };
				_collider->offset = { 0, -s / 2 };
			}
			if (_spriteRenderer)
				_spriteRenderer->size = { 2, s };
			co_await next_frame();
		}
		shake_screen();
		doorIsOpened = true;
		if (_collider)
			set_enabled(_collider, false);
		// SaveObjectState: remembered for the room, so coming back finds it open.
		if (BaseSceneManager *bs = BaseSceneManager::_baseSceneManager; bs && id >= 0 && id < (int)bs->_thisSceneSavedData.interactedObject.size())
			bs->_thisSceneSavedData.interactedObject[id] = true;
		else if (GameSaveData *d = save_data())
			d->openedDoors[door_key()] = true;
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
	}
};
MQ_BEHAVIOUR(CoinDoor, "CoinDoor");

// TomeOnCoinDoor: Thoma by the coin door, telling the Mombo what it needs to open it.
class TomeOnCoinDoor : public Component {
public:
	Animator *tomeAnim = nullptr;
	GameObject *dialogPosition = nullptr;
	std::string keyPhrase, keyDialog;
	bool blocked = false, dialoging = false, isHided = true;
	MQ_CLONE(TomeOnCoinDoor)
	void awake() override
	{
		tomeAnim = ref_field<Animator>("tomeAnim");
		dialogPosition = ref_object_field("dialogPosition");
		keyPhrase = fstring(this, "keyPhrase");
		keyDialog = fstring(this, "keyDialog");
	}
	void start() override
	{
		GameSaveData *d = save_data();
		if (d && d->tomeOnDsiCoinDoorTalked)
			blocked = true;
		if (blocked) {
			isHided = true;
			if (tomeAnim)
				tomeAnim->play("NpcTomeTeleport1", 0, 1);
		}
	}
	Vec2 dialog_pos() const { return pos_of(dialogPosition, go->position() + Vec2(0, 2.5f)); }
	void on_trigger_enter(Collider *c) override
	{
		if (blocked || dialoging || !is_base_mombo(c->go) || !SimpleDialog::Instance)
			return;
		SimpleDialog::Instance->SimpleShow("tome", keyPhrase, dialog_pos());
	}
	void on_trigger_exit(Collider *c) override
	{
		if (blocked || dialoging || !is_base_mombo(c->go))
			return;
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		if (SimpleDialog::Instance)
			SimpleDialog::Instance->Close();
	}
	void Close()
	{
		isHided = true;
		if (tomeAnim)
			tomeAnim->play("NpcTomeTeleport1", 0, 0);
	}
	void Show()
	{
		isHided = false;
		if (tomeAnim)
			tomeAnim->play("NpcTomeTeleportInverse1", 0, 0);
	}
	// MomboIsNear(bool), from the AnimalDetector beside it.
	bool message(const std::string &name, const Json *arg) override
	{
		if (name != "MomboIsNear")
			return false;
		bool isNear = arg && (*arg)["m_Arguments"]["m_BoolArgument"].b();
		GameSaveData *d = save_data();
		if (d && d->tomeOnDsiCoinDoorTalked && isNear)
			return true;
		stop_all_coroutines(this);
		if (isNear) {
			if (isHided)
				Show();
		} else if (!isHided) {
			start_coroutine(this, PrepareToHide());
		}
		return true;
	}
	Co PrepareToHide()
	{
		for (;;) {
			BaseMombo *m = mombo();
			if (!m || std::fabs(m->pos().x - go->position().x) >= 6)
				break;
			co_await wait_seconds(0.15f);
		}
		Close();
	}
};
MQ_BEHAVIOUR(TomeOnCoinDoor, "TomeOnCoinDoor");

// What the open store shows, for the PC test bots: "none" when no store is open.
// The shopkeepers in the room and whether each shows (Alfredo:1,...), for the PC test bots.
std::string shop_probe()
{
	std::string out;
	if (Scene *sc = current_scene())
		for (auto &obj : sc->objects)
			if (!obj->destroyed && obj->active_in_hierarchy())
				for (auto &c : obj->components)
					if (auto *n = dynamic_cast<ShopNPC *>(c.get())) {
						SpriteRenderer *r = obj->get<SpriteRenderer>();
						out += (out.empty() ? "" : ",") + n->npc_name() + ":" + (r && r->enabled ? "1" : "0");
					}
	return out.empty() ? "none" : out;
}

std::string store_probe()
{
	return BaseStoreCanvas::current ? BaseStoreCanvas::current->probe() : "none";
}

} // namespace mq
