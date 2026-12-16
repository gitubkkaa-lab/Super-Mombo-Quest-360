// The tutorial rooms' props and small effects: tutorial signs, the floor button and its door, secret areas, chests,
// decorations that react to the Mombo, and the crystal / death effects the managers pool.
#include "scripts.h"

namespace mq {

static BaseMombo *mombo() { return MomboManager::Instance ? MomboManager::Instance->_baseMombo : nullptr; }

// ------------------------------------------------------------------------------------------------- small helpers

// ButtonTutorial: shows the button hint while the Mombo stands in its area.
class ButtonTutorial : public Component {
public:
	GameObject *tutoCanvas = nullptr;
	MQ_CLONE(ButtonTutorial)
	void awake() override
	{
		tutoCanvas = ref_object_field("tutoCanvas");
		if (tutoCanvas)
			tutoCanvas->set_active(false);
	}
	void on_trigger_enter(Collider *c) override
	{
		if (tutoCanvas && is_base_mombo(c->go))
			tutoCanvas->set_active(true);
	}
	void on_trigger_exit(Collider *c) override
	{
		if (tutoCanvas && is_base_mombo(c->go))
			tutoCanvas->set_active(false);
	}
};
MQ_BEHAVIOUR(ButtonTutorial, "ButtonTutorial");

// AnimatorEventsCallback: animation events Event1..Event5 run the matching UnityEvent.
class AnimatorEventsCallback : public Component {
public:
	MQ_CLONE(AnimatorEventsCallback)
	bool message(const std::string &name, const Json *) override
	{
		if (name.size() == 6 && name.compare(0, 5, "Event") == 0 && name[5] >= '1' && name[5] <= '5') {
			std::string f = "event";
			f += name[5];
			invoke_event(this, field(f.c_str()));
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(AnimatorEventsCallback, "AnimatorEventsCallback");

class EnableChildrens : public Component {
public:
	MQ_CLONE(EnableChildrens)
	void on_enable() override
	{
		for (GameObject *g : fobj_list(this, "childs"))
			if (g)
				g->set_active(true);
	}
};
MQ_BEHAVIOUR(EnableChildrens, "EnableChildrens");

// StompWaveTrigger: the Evil Ring's burst around the Mombo when he is hurt (isEvilRing), or the Fire Mombo's wave
// running along the floor. Each enemy it touches takes a hit, counted in the combo as a stomp would be.
class StompWaveTrigger : public Component {
public:
	std::vector<Collider *> collideds;
	float dir = 1;
	MQ_CLONE(StompWaveTrigger)
	bool evil() const { return fbool(this, "isEvilRing"); }
	void on_enable() override
	{
		if (evil())
			return;
		collideds.clear();
		go->set_local_position({ 0, 0, 0 });
		dir = go->local_scale.x;
	}
	void on_disable() override { collideds.clear(); }
	void fixed_update(float) override
	{
		if (evil())
			return;
		uint32_t ground = fmask(this, "groundMask");
		Vec2 p = go->position();
		if (physics::raycast(p + Vec2(0, 0.25f), Vec2(dir, 0), ffloat(this, "rayDistance", 0.75f), ground)) {
			go->set_active(false);
			return;
		}
		p.x += ffloat(this, "vel", 3) * Time::fixedDeltaTime() * dir;
		go->set_position(p);
		p.x += 0.5f;
		if (!physics::raycast(p, Vec2(0, -1), 0.1f, ground))
			go->set_active(false);
	}
	void on_trigger_enter(Collider *other) override
	{
		for (Collider *c : collideds)
			if (c == other)
				return;
		collideds.push_back(other);
		BaseEnemy *e = other->go->get<BaseEnemy>();
		MomboManager *mm = MomboManager::Instance;
		if (!e || !mm)
			return;
		int t = e->_damageType;
		if (t == BaseEnemy::Spike && !fbool(e, "destroyOnSpike"))
			return;
		if (t != BaseEnemy::Spike && t != BaseEnemy::Simple && t != BaseEnemy::SpikeTemp)
			return;
		if (!e->alive || e->WaitingDelayHit())
			return;
		if (mm->oldClockIsEquiped)
			mm->oldClockTimer = Time::time() + mm->oldClockTimeFactor;
		e->Damage(1);
		if (e->type == "SandstormObject")
			return;
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (evil() && s && s->bossScene) {
			// On a boss: 3 hits in all.
			if (mm->GetNormalizedComboTimer() < 0.25f)
				mm->AddComboTimer(mm->enemyHitTimeAmount);
			mm->AddHit();
			for (int i = 0; i < 2 && e->alive && e->go->active_self; i++) {
				e->Damage(1);
				mm->AddHit();
			}
		} else {
			mm->AddComboTimer(mm->enemyHitTimeAmount);
			mm->AddHit();
		}
	}
};
MQ_BEHAVIOUR(StompWaveTrigger, "StompWaveTrigger");

// CrystalFx: the sparkle where a crystal was taken; restarts its animation each time it is placed.
class CrystalFx : public Component {
public:
	MQ_CLONE(CrystalFx)
	bool message(const std::string &name, const Json *) override
	{
		if (name == "SetCrystalColor") {
			go->set_active(false);
			go->set_active(true);
			return true;
		}
		if (name == "SetThisObjectDisable") {
			go->set_active(false);
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(CrystalFx, "CrystalFx");

// CrystalText: the "+N" floating over a kill, a chest or a broken stone; over a kill of several enemies at once
// with the multi-kill badge (multikillSprites[hits - 2]).
class CrystalText : public Component {
public:
	MQ_CLONE(CrystalText)
	void SetText(const std::string &text, Vec2 pos, int comboHits)
	{
		if (Text *t = ref_field<Text>("_textMesh"))
			t->text = text;
		go->set_active(true);
		if (GameObject *mk = ref_object_field("multiKillImage")) {
			if (comboHits <= 1) {
				mk->set_active(false);
			} else {
				mk->set_active(true);
				const Json &l = field("multikillSprites");
				int n = std::min(comboHits - 2, (int)l.size() - 1);
				if (SpriteRenderer *r = mk->get<SpriteRenderer>(); r && n >= 0)
					r->sprite = fsprite(this, l[(size_t)n]);
			}
		}
		go->set_position(Vec3(pos.x, pos.y + 1, -1));
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "SetActiveFalse") {
			go->set_active(false);
			return true;
		}
		if (name == "SetText" && arg) {
			SetText((*arg)["text"].str(), { (*arg)["x"].f(), (*arg)["y"].f() }, 0);
			return true;
		}
		if (name == "SetDeathText" && arg) {
			// CrystalText.SetDeathText: the red "-N" of the gems lost at a game over, held open until Close.
			if (Text *t = ref_field<Text>("_textMesh"))
				t->text = (*arg)["text"].str();
			go->set_active(true);
			if (GameObject *mk = ref_object_field("multiKillImage"))
				mk->set_active(false);
			Vec2 off = fvec2(this, "offsset");
			go->set_position(Vec3((*arg)["x"].f() + off.x, (*arg)["y"].f() + off.y, -1));
			if (Animator *a = ref_field<Animator>("anim"))
				a->play("StayOpen");
			return true;
		}
		if (name == "Close") {
			if (Animator *a = ref_field<Animator>("anim"))
				a->play("Close");
			return true;
		}
		return false;
	}
};
void crystal_text_set(Component *c, const std::string &text, Vec2 pos, int comboHits)
{
	if (auto *t = dynamic_cast<CrystalText *>(c))
		t->SetText(text, pos, comboHits);
}
MQ_BEHAVIOUR(CrystalText, "CrystalText");

// MantainPosition: keeps the heart balloon on its point, or over the Mombo.
class MantainPosition : public Component {
public:
	Vec2 offset { -0.05f, 1.152f };
	GameObject *point = nullptr;
	MQ_CLONE(MantainPosition)
	void awake() override
	{
		if (field("offset").is_object())
			offset = fvec2(this, "offset");
		point = ref_object_field("point");
	}
	void start() override
	{
		if (SpriteRenderer *r = ref_field<SpriteRenderer>("heartRenderer"))
			set_enabled(r, point == nullptr);
	}
	void update(float) override
	{
		if (point)
			go->set_position(point->position());
		else if (BaseMombo *m = mombo())
			go->set_position(m->pos() + offset);
	}
};
MQ_BEHAVIOUR(MantainPosition, "MantainPosition");

// InteractiveObjectsBG: a bush or sign that plays its animation once when the Mombo runs through it.
class InteractiveObjectsBG : public Component {
public:
	Animator *animator = nullptr;
	Collider *_collider = nullptr;
	std::string animationToPlay;
	MQ_CLONE(InteractiveObjectsBG)
	void awake() override
	{
		animator = ref_field<Animator>("animator");
		_collider = ref_field<Collider>("_collider");
		animationToPlay = fstring(this, "animationToPlay");
	}
	void on_trigger_enter(Collider *) override
	{
		if (_collider)
			set_enabled(_collider, false);
		if (animator)
			animator->play(animationToPlay, 0, 0);
	}
};
MQ_BEHAVIOUR(InteractiveObjectsBG, "InteractiveObjectsBG");

// MomboDeathFx: the Mombo's ghost flying up when it dies.
class MomboDeathFx : public Component {
public:
	MQ_CLONE(MomboDeathFx)
	void on_enable() override
	{
		if (Rigidbody2D *r = ref_field<Rigidbody2D>("_rigid"))
			r->velocity = { 0, 10 };
		static const char *const names[] = { "BaseMombo", "FireMombo", "LeafMombo", "RockMombo", "EletricMombo", "EvilMombo" };
		int m = SaveLoadManager::Instance ? SaveLoadManager::Instance->loadedData.activeMombo : 0;
		if (Animator *a = ref_field<Animator>("_anim"))
			a->play(std::string(names[std::clamp(m, 0, 5)]) + "Death_0");
	}
};
MQ_BEHAVIOUR(MomboDeathFx, "MomboDeathFx");

// Scripts with nothing to do of their own: the Magnet artifact's circle (CollectableCrystal looks for it), the
// time-attack timer (no time attack yet).
class Magnet : public Component {
public:
	MQ_CLONE(Magnet)
};
MQ_BEHAVIOUR(Magnet, "Magnet");

class TimeAttackChecker : public Component {
public:
	MQ_CLONE(TimeAttackChecker)
};
MQ_BEHAVIOUR(TimeAttackChecker, "TimeAttackChecker");

// ------------------------------------------------------------------------------------------------- Door, FloorButton

class FloorButton;

// A door the floor buttons open for a while.
class Door : public Component {
public:
	Collider *_collider = nullptr;
	SpriteRenderer *_spriteRenderer = nullptr;
	GameObject *topBlock = nullptr;
	std::vector<FloorButton *> floorButtons;
	bool doorIsOpened = false;
	float currentHeight = 2, openedTime = 0, openingVel = 3, currentTimer = 0;
	int lastPressedButton = 0;
	MQ_CLONE(Door)
	void awake() override
	{
		_collider = ref_field<Collider>("_collider");
		_spriteRenderer = ref_field<SpriteRenderer>("_spriteRenderer");
		topBlock = ref_object_field("topBlock");
		currentHeight = ffloat(this, "currentHeight", 2);
		openedTime = ffloat(this, "openedTime");
		openingVel = ffloat(this, "openingVel", 3);
	}
	int AddDoorButton(FloorButton *b)
	{
		floorButtons.push_back(b);
		return (int)floorButtons.size() - 1;
	}
	void set_size(float s)
	{
		Vec2 p = go->position();
		if (topBlock)
			topBlock->set_position(Vec2(p.x, p.y + s - 1));
		if (_collider) {
			_collider->size = { 1.5f, s };
			_collider->offset = { 0, s / 2 };
		}
		if (_spriteRenderer)
			_spriteRenderer->size = { 2, s - 0.95f };
	}
	Co DoorOpeningAnimation()
	{
		float s = topBlock ? topBlock->position().y + 1 - go->position().y : currentHeight;
		while (s > 0.05f) {
			s -= Time::deltaTime() * openingVel * currentHeight;
			set_size(std::max(s, 0.05f));
			co_await next_frame();
		}
		set_size(0.05f);
		if (_collider)
			set_enabled(_collider, false);
	}
	Co DoorClosing()
	{
		float s = 0.05f;
		if (_collider)
			set_enabled(_collider, true);
		while (s < currentHeight && !doorIsOpened) {
			s += Time::deltaTime() * openingVel * currentHeight;
			set_size(std::min(s, currentHeight));
			co_await next_frame();
		}
		if (!doorIsOpened)
			set_size(currentHeight);
	}
	void ButtonPressed(int b);
	void CloseDoor();
	Co OpenDoor();
};
MQ_BEHAVIOUR(Door, "Door");

class FloorButton : public Component {
public:
	bool pressed = false;
	Animator *_anim = nullptr;
	Door *levelDoor = nullptr;
	int currentButton = 0;
	MQ_CLONE(FloorButton)
	void awake() override { _anim = ref_field<Animator>("_anim"); }
	void start() override
	{
		std::vector<Door *> doors;
		scene().find_objects(doors);
		levelDoor = doors.empty() ? nullptr : doors[0];
		if (levelDoor)
			currentButton = levelDoor->AddDoorButton(this);
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name != "CollideWithMombo")
			return false;
		if (arg && arg->i() == 2) {
			pressed = true;
			if (levelDoor)
				levelDoor->ButtonPressed(currentButton);
			if (_anim)
				_anim->play("PressingButton", 0, 0);
			if (BaseMombo *m = mombo())
				m->BrakeBoxJump();
		}
		return true;
	}
	void ReleaseButton()
	{
		pressed = false;
		if (_anim)
			_anim->play("UnpressingButton");
	}
	void StartBlinkButton()
	{
		if (_anim)
			_anim->play("Active");
	}
};
MQ_BEHAVIOUR(FloorButton, "FloorButton");

void Door::ButtonPressed(int b)
{
	lastPressedButton = b;
	for (FloorButton *f : floorButtons)
		if (f)
			f->ReleaseButton();
	stop_all_coroutines(this);
	if (!doorIsOpened)
		start_coroutine(this, DoorOpeningAnimation());
	start_coroutine(this, OpenDoor());
}

void Door::CloseDoor()
{
	doorIsOpened = false;
	for (FloorButton *f : floorButtons)
		if (f)
			f->ReleaseButton();
}

Co Door::OpenDoor()
{
	doorIsOpened = true;
	currentTimer = openedTime;
	while (currentTimer > 2) {
		currentTimer -= 0.1f;
		co_await wait_seconds(0.1f);
	}
	if (lastPressedButton < (int)floorButtons.size() && floorButtons[lastPressedButton])
		floorButtons[lastPressedButton]->StartBlinkButton();
	while (currentTimer > 0) {
		currentTimer -= 0.1f;
		co_await wait_seconds(0.1f);
	}
	currentTimer = 0;
	CloseDoor();
	start_coroutine(this, DoorClosing());
}

// ------------------------------------------------------------------------------------------------- Secret

// A wall of tiles that turns see-through while the Mombo is inside the secret area.
class Secret : public Component {
public:
	Tilemap *tilemap = nullptr;
	bool visible = true;
	MQ_CLONE(Secret)
	void awake() override
	{
		tilemap = ref_field<Tilemap>("tilemap");
		visible = fbool(this, "visible", true);
	}
	bool blockForUpgrade = false;
	void start() override
	{
		// Reveal Secrets (Ursula): the secret walls stay see-through.
		if (tilemap && !fbool(this, "neverUnhide") && SaveLoadManager::Instance && SaveLoadManager::Instance->loadedData.GetUpgrade(16) > 0) {
			blockForUpgrade = true;
			tilemap->tint = { 1, 1, 1, 0.25f };
		}
	}
	void on_trigger_enter(Collider *c) override
	{
		if (blockForUpgrade)
			return;
		if (tilemap && is_base_mombo(c->go) && visible) {
			visible = false;
			start_coroutine(this, Fade(0.25f, 3, 0.15f));
		}
	}
	void on_trigger_exit(Collider *c) override
	{
		if (blockForUpgrade)
			return;
		if (tilemap && is_base_mombo(c->go) && !visible) {
			visible = true;
			start_coroutine(this, Fade(1, 10, 0.95f));
		}
	}
	Co Fade(float to, float speed, float stop_at)
	{
		bool showing = to > 0.5f;
		Color target { 1, 1, 1, to };
		while (visible == showing && (showing ? tilemap->tint.a < stop_at : tilemap->tint.a > stop_at)) {
			float k = Time::deltaTime() * speed;
			Color &t = tilemap->tint;
			t = { t.r + (target.r - t.r) * k, t.g + (target.g - t.g) * k, t.b + (target.b - t.b) * k, t.a + (target.a - t.a) * k };
			co_await next_frame();
		}
		if (visible == showing && showing)
			tilemap->tint = target;
	}
};
MQ_BEHAVIOUR(Secret, "Secret");

// ------------------------------------------------------------------------------------------------- Chest

// A chest (pinata) the Mombo hits for crystals, or a bag it opens by touching.
class Chest : public BaseEnemy {
public:
	int amoutCrystals = 0, amountPerHit = 0;
	Animator *_anim = nullptr, *spriteAnim = nullptr;
	SpriteRenderer *chestRend = nullptr;
	int chestOpenedSprite = -1;
	bool isBag = false, openned = false;
	int id = -1;
	MQ_CLONE(Chest)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		amoutCrystals = fint(this, "amoutCrystals");
		amountPerHit = fint(this, "amountPerHit");
		_anim = ref_field<Animator>("_anim");
		spriteAnim = ref_field<Animator>("spriteAnim");
		chestRend = ref_field<SpriteRenderer>("chestRend");
		chestOpenedSprite = fsprite(this, "chestOpenedSprite");
		isBag = fbool(this, "isBag");
	}
	void start() override {}
	void give(int n)
	{
		if (MomboManager *mm = MomboManager::Instance) {
			mm->SpawnCrystals(n, go->position(), false);
			mm->SetCrystalReceivedFx(n, go->position() + Vec2(0.3f, 0), false);
			mm->ReceiveCrystals(n);
		}
	}
	void OpenIt()
	{
		if (openned)
			return;
		openned = true;
		give(amoutCrystals / 2); // God.IsPremium ? all : half: the game as released gives half
		// Remembered for the room: leaving and coming back won't bring it back.
		if (BaseSceneManager *s = BaseSceneManager::_baseSceneManager; s && id >= 0 && id < (int)s->_thisSceneSavedData.openedPinata.size())
			s->_thisSceneSavedData.openedPinata[id] = true;
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/Mombo/MomboEvents/GetTreasure");
		if (Collider *c = go->get<Collider>())
			set_enabled(c, false);
		if (_anim)
			_anim->play("BrakingPinata");
		if (chestRend && chestOpenedSprite >= 0) {
			// The idle shine's sprite keys would put the closed chest straight back.
			if (Animator *a = chestRend->go->get<Animator>(); a && a != spriteAnim)
				set_enabled(a, false);
			chestRend->sprite = chestOpenedSprite;
		}
		if (spriteAnim)
			spriteAnim->play("open");
	}
	void on_trigger_enter(Collider *c) override
	{
		if (isBag && c->go->get("MomboTrigger"))
			OpenIt();
	}
	void MomboHit(int d, bool) override
	{
		if (isBag)
			return;
		if (BaseMombo *m = mombo())
			m->EnemyTutoJump(go->position(), size);
		Damage(d);
	}
	void Damage(int) override
	{
		if (openned)
			return;
		life--;
		if (life <= 0) {
			OpenIt();
			return;
		}
		if (_anim)
			_anim->play("PinataHit", 0, 0);
		give(amountPerHit);
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "SetPinata") {
			id = arg ? arg->i() : -1;
			return true;
		}
		if (name == "DestoyIt") {
			destroy(go);
			return true;
		}
		return BaseEnemy::message(name, arg);
	}
};
MQ_BEHAVIOUR(Chest, "Chest");

} // namespace mq
