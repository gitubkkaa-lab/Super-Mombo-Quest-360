// Small HUD and room helpers: the button icons in the tutorial hints, the recover shrine and the arrow that points
// at it, and editor leftovers that only need to get out of the way.
#include "scripts.h"

namespace mq {

static BaseMombo *mombo() { return MomboManager::Instance ? MomboManager::Instance->_baseMombo : nullptr; }

// ------------------------------------------------------------------------------------------------- ButtonImage

// The controller key for an action, as the Xbox pad's button names in GameInputManager.keysNames.
static const char *xbox_key_for(const std::string &method)
{
	static const struct {
		const char *method, *key;
	} keys[] = {
		{ "JumpButton", "A" },
		{ "StompButton", "X" },
		{ "MapButton", "Y" },
		{ "CangeMomboButton", "Left Trigger" },
		{ "DashButton", "Right Shoulder" },
		{ "ConfirmButton", "A" },
		{ "CancelButton", "B" },
		{ "LeftButton", "Left Stick Left" },
		{ "RightButton", "Left Stick Right" },
		{ "PauseButton", "Start" },
	};
	for (const auto &k : keys)
		if (method == k.method)
			return k.key;
	return nullptr;
}

// The pad sprite for a key name (-1 when the table has none) and its display name.
static int key_sprite(const std::string &key, std::string &pretty)
{
	pretty = key;
	GameInputManager *gim = GameInputManager::Instance;
	if (!gim)
		return -1;
	int sprite = -1;
	const Json &list = gim->field("keysNames");
	for (size_t i = 0; i < list.size(); i++) {
		const Json &k = list[i];
		if (!k["keyName"].is_string() || k["keyName"].str() != key)
			continue;
		sprite = fsprite(gim, k["xboxSprite"]);
		if (k["prettyKeyName"].is_string())
			pretty = k["prettyKeyName"].str();
	}
	return sprite;
}

class ButtonImage : public Component {
public:
	Image *rend = nullptr;
	Component *contentSize = nullptr;
	Text *text = nullptr;
	bool initialized = false;
	MQ_CLONE(ButtonImage)
	void awake() override
	{
		rend = go->get<Image>();
		contentSize = go->get("ContentSizeFitter");
		text = ref_field<Text>("text");
	}
	void start() override
	{
		invoke_event(this, field("swapButtoSprite"));
		initialized = true;
	}
	void on_enable() override
	{
		if (initialized)
			invoke_event(this, field("swapButtoSprite"));
	}
	bool message(const std::string &name, const Json *) override
	{
		const char *key = xbox_key_for(name);
		if (!key)
			return false;
		std::string pretty;
		int sprite = key_sprite(key, pretty);
		SetSprite(sprite, pretty);
		return true;
	}
	void SetSprite(int sprite, const std::string &keyName)
	{
		if (!rend)
			return;
		GameObject *text_parent = text ? text->go->parent : nullptr;
		if (!contentSize) {
			if (sprite >= 0) {
				set_enabled(rend, true);
				rend->sprite = sprite;
				if (text_parent)
					text_parent->set_active(false);
				return;
			}
			set_enabled(rend, false);
			if (text_parent)
				text_parent->set_active(true);
			if (text)
				text->text = keyName;
			return;
		}
		if (sprite >= 0) {
			const Sprite &s = assets().sprites[sprite];
			if (go->is_rect && s.rect_size.y > 0)
				go->rect.size.x = go->rect.size.y * (s.rect_size.x / s.rect_size.y);
			rend->preserve_aspect = true;
			rend->sprite = sprite;
			if (text)
				text->go->set_active(false);
			return;
		}
		// No pad sprite (Start): the key's name on the blank key cap.
		if (GameInputManager *gim = GameInputManager::Instance) {
			int bg = fsprite(gim, "keyboardBackgroundSprite");
			if (bg >= 0) {
				rend->preserve_aspect = false;
				rend->sprite = bg;
			}
		}
		if (text) {
			text->go->set_active(true);
			text->text = keyName;
		}
	}
};
MQ_BEHAVIOUR(ButtonImage, "ButtonImage");

// ------------------------------------------------------------------------------------------------- RecoveryArrow

void RecoveryArrow::awake()
{
	other = ref_field<RecoveryArrow>("other");
	sprite = ref_object_field("sprite");
	if (field("offset").is_object())
		offset = fvec2(this, "offset");
}

void RecoveryArrow::Show(const std::string &scene, GameObject *t, float distMin, float distMax)
{
	recoverySceneName = scene;
	min = distMin;
	max = distMax;
	target = t;
	targetGeneration = scene_generation();
	SetRotation();
	go->set_active(true);
}

void RecoveryArrow::SetRotation()
{
	if (!target)
		return;
	Vec2 d = target->position() + Vec2(0, 0.5f) - go->position();
	go->set_local_rotation(std::atan2(d.y, d.x) * 57.29578f);
}

void RecoveryArrow::fixed_update(float)
{
	BaseMombo *m = mombo();
	GameSaveData *d = SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr;
	if (targetGeneration != scene_generation())
		target = nullptr; // the shrine went with the room the arrow was shown in
	if (!m || !d || d->checkPointScene == recoverySceneName || !target) {
		go->set_active(false);
		return;
	}
	go->set_position(m->pos() + offset);
	if (!sprite)
		return;
	if (other && other->sprite && other->sprite->active_in_hierarchy()) {
		sprite->set_active(false);
		return;
	}
	float dist = distance(go->position(), target->position() + Vec2(0, 0.5f));
	CanvasManager *cm = CanvasManager::_canvasManager;
	if (dist < min || dist > max || (cm && (cm->ComboBarIsShowing() || cm->CinematicIsShowing()))) {
		sprite->set_active(false);
		return;
	}
	SetRotation();
	sprite->set_active(true);
}
MQ_BEHAVIOUR(RecoveryArrow, "RecoveryArrow");

// ------------------------------------------------------------------------------------------------- ComboBarCanvas

// On the combo bar: once the rainbow of a Mombo Combo has run (the clip's CheckComboStatus event), the bar goes.
class ComboBarCanvas : public Component {
public:
	MQ_CLONE(ComboBarCanvas)
	bool message(const std::string &name, const Json *) override
	{
		if (name != "CheckComboStatus")
			return false;
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (s && MomboManager::Instance && s->maxSceneCombo == MomboManager::Instance->currentCombo)
			if (GameObject *g = ref_object_field("group"))
				g->set_active(false);
		return true;
	}
};
MQ_BEHAVIOUR(ComboBarCanvas, "ComboBarCanvas");

// ------------------------------------------------------------------------------------------------- RecoverShrine

// The fountain that refills the lives and becomes the checkpoint. The ad-rewarded shield panel of the mobile game is
// left out: the console build has no ads.
class RecoverShrine : public Component {
public:
	GameObject *interactButton = nullptr, *recoveringFX = nullptr, *alert = nullptr, *glow = nullptr;
	Animator *anim = nullptr;
	bool needInteract = false, isNearMombo = false;
	MQ_CLONE(RecoverShrine)
	static void set(GameObject *g, bool on)
	{
		if (g)
			g->set_active(on);
	}
	void awake() override
	{
		interactButton = ref_object_field("interactButton");
		recoveringFX = ref_object_field("recoveringFX");
		alert = ref_object_field("alert");
		glow = ref_object_field("glow");
		anim = ref_field<Animator>("anim");
		needInteract = fbool(this, "needInteract");
		set(ref_object_field("recoverButtonPanel"), false);
	}
	bool is_checkpoint() const
	{
		return SaveLoadManager::Instance && BaseSceneManager::_baseSceneManager &&
			   SaveLoadManager::Instance->loadedData.checkPointScene == BaseSceneManager::_baseSceneManager->GetSceneName();
	}
	void start() override
	{
		if (is_checkpoint()) {
			if (anim)
				set_enabled(anim, true);
			set(glow, true);
		}
		set(alert, !is_checkpoint());
	}
	void update(float) override
	{
		if (!needInteract)
			return;
		if (!isNearMombo)
			set(interactButton, false);
		else if (input::get_button_down("InteractNPC"))
			MarkCheckPoint();
	}
	void MarkCheckPoint()
	{
		if (!SaveLoadManager::Instance || !BaseSceneManager::_baseSceneManager)
			return;
		bool was = is_checkpoint();
		SaveLoadManager::Instance->loadedData.checkPointScene = BaseSceneManager::_baseSceneManager->GetSceneName();
		if (anim)
			set_enabled(anim, true);
		set(glow, true);
		set(alert, false);
		if (!was && CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->MarkedCheckpoint();
		if (MomboManager::Instance)
			MomboManager::Instance->RecoverInShrine();
		set(recoveringFX, true);
		isNearMombo = false;
	}
	void on_trigger_enter(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = true;
		if (!needInteract) {
			MarkCheckPoint();
			return;
		}
		if (GameInputManager::Instance)
			GameInputManager::Instance->InteractNPCControl();
		set(interactButton, true);
		set(alert, false);
	}
	void on_trigger_exit(Collider *c) override
	{
		if (!is_base_mombo(c->go))
			return;
		isNearMombo = false;
		if (needInteract) {
			if (GameInputManager::Instance)
				GameInputManager::Instance->DefaultController();
			set(interactButton, false);
			set(alert, !is_checkpoint());
		}
	}
};
MQ_BEHAVIOUR(RecoverShrine, "RecoverShrine");

// ------------------------------------------------------------------------------------------------- Screenborder

// The black strips past the room's left and right ends: as tall as the map, at its edges.
class Screenborder : public Component {
public:
	MQ_CLONE(Screenborder)
	void start() override
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		SpriteRenderer *r = ref_field<SpriteRenderer>("_renderer");
		if (!s || !s->tileMap)
			return;
		Rect b = s->tileMap->local_bounds;
		float h = b.y1 - b.y0;
		if (r)
			r->size = Vec2(ffloat(this, "width"), h);
		float x = fbool(this, "fliped") ? b.x0 + 2 : b.x1 - 2;
		go->set_position(Vec2(x, h / 2 - 3));
	}
};
MQ_BEHAVIOUR(Screenborder, "Screenborder");

// ------------------------------------------------------------------------------------------------- leftovers

// HeartReceived: the heart that flies from the HUD to the Mombo. Nothing in the game starts it any more (the
// canvas's ShowHeartReceived is empty), so it stays hidden.
class HeartReceived : public Component {
public:
	MQ_CLONE(HeartReceived)
	void awake() override { go->set_active(false); }
};
MQ_BEHAVIOUR(HeartReceived, "HeartReceived");

// BrushBehaviour: the tile editor's brush, saved into two tutorial rooms. In the game it removes itself on start.
class BrushBehaviour : public Component {
public:
	MQ_CLONE(BrushBehaviour)
	void awake() override { destroy(go); }
};
MQ_BEHAVIOUR(BrushBehaviour, "BrushBehaviour");

} // namespace mq
