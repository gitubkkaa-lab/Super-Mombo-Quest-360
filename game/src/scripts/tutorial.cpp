// What the first rooms need around the Mombo: crystals, spikes, the triggers on the Mombo, the tutorial tomes that
// give its abilities, the floating life balloon, and StartGame.
#include "scripts.h"
#include "../platform.h"

namespace mq {

static GameSaveData *save_data() { return SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr; }
static BaseMombo *mombo() { return MomboManager::Instance ? MomboManager::Instance->_baseMombo : nullptr; }

// ------------------------------------------------------------------------------------------------- enemies

// BaseEnemy lives in enemies.cpp.

class EnemySpike : public BaseEnemy {
public:
	MQ_CLONE(EnemySpike)
	void awake() override
	{
		if (read_fields) {
			read_enemy_fields();
			read_fields = false;
		}
	}
	void start() override {}
};
MQ_BEHAVIOUR(EnemySpike, "EnemySpike");

// Spikes: every child becomes a wall spike.
class Spikes : public Component {
public:
	MQ_CLONE(Spikes)
	void awake() override
	{
		int dmg = fint(this, "spikeDamage", 3);
		// In Unity the children are the colliders STETilemap builds for the spike tiles; here the tilemap object
		// holds those colliders itself, so it's a spike too when it has one.
		std::vector<GameObject *> targets = go->children;
		if (go->get<Collider>())
			targets.push_back(go);
		for (GameObject *c : targets) {
			auto *s = scene().add_component<EnemySpike>(c);
			s->read_fields = false;
			s->_damageType = BaseEnemy::Spike;
			s->isWallSpikes = true;
			s->damage = dmg;
		}
	}
};
MQ_BEHAVIOUR(Spikes, "Spikes");

// ------------------------------------------------------------------------------------------------- triggers on the Mombo

static BaseEnemy *enemy_of(Collider *c) { return c ? c->go->get<BaseEnemy>() : nullptr; }

class MomboTrigger : public Component {
public:
	MQ_CLONE(MomboTrigger)
	void on_trigger_enter(Collider *other) override
	{
		if (BaseEnemy *e = enemy_of(other))
			if (BaseMombo *m = mombo())
				m->EnemyColision(e);
	}
	void on_trigger_stay(Collider *other) override
	{
		BaseEnemy *e = enemy_of(other);
		BaseMombo *m = mombo();
		if (!e || !m)
			return;
		if (e->_damageType == BaseEnemy::Spike || (m->vel().y < -1 && m->stomped) || e->constantCollision)
			m->EnemyColision(e);
	}
};
MQ_BEHAVIOUR(MomboTrigger, "MomboTrigger");

class MomboStompTrigger : public Component {
public:
	MQ_CLONE(MomboStompTrigger)
	void on_trigger_enter(Collider *other) override
	{
		BaseMombo *m = mombo();
		if (m && m->stomped && other->go->get("FlipPlatform")) {
			Json arg = Json::of(2.0);
			other->go->send("CollideWithMombo", &arg);
		}
	}
};
MQ_BEHAVIOUR(MomboStompTrigger, "MomboStompTrigger");

// DashTrigger: what the dash runs into is told so (IInteractableObject.CollideWithMombo(3)).
class DashTrigger : public Component {
public:
	MQ_CLONE(DashTrigger)
	void on_trigger_enter(Collider *other) override
	{
		bool ignoreEnemies = fbool(this, "ignoreEnemies");
		BaseEnemy *e = enemy_of(other);
		if (e && (ignoreEnemies || e->invulnerable))
			return;
		Json arg = Json::of(3.0);
		if (other->go->send("CollideWithMombo", &arg) && e)
			if (BaseMombo *m = mombo())
				m->ResetJumpsBehaviours();
	}
};
MQ_BEHAVIOUR(DashTrigger, "DashTrigger");

// KillMombo: a block that lands on the Mombo against the ground crushes it.
class KillMombo : public Component {
public:
	MQ_CLONE(KillMombo)
	void on_trigger_enter(Collider *collision) override
	{
		Vec2 here = go->position();
		Vec2 n = (collision->aabb().center() - here).normalized();
		if (physics::raycast(here, -n, 1, fmask(this, "WhatIsGround")))
			if (BaseMombo *m = mombo())
				m->SetKilledByBlock();
	}
};
MQ_BEHAVIOUR(KillMombo, "KillMombo");

// ------------------------------------------------------------------------------------------------- crystals

// Crystals: a crystal the Mombo receives, flying to it along a curve.
class Crystals : public Component {
public:
	static int moving;
	Vec2 start_at, target;
	float maxArcHeght = 1, arch = 0, t = 0, factor = 1;
	bool counted = false;
	Animator *_anim = nullptr;
	MQ_CLONE(Crystals)
	void awake() override
	{
		maxArcHeght = ffloat(this, "maxArcHeght", 1);
		_anim = ref_field<Animator>("_anim");
	}
	void on_disable() override
	{
		if (counted) {
			moving--;
			counted = false;
		}
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name != "SetPosition" || !arg)
			return false;
		if (!counted) {
			moving++;
			counted = true;
		}
		bool enemy = (*arg)["enemy"].b();
		factor = Mathf::Clamp(1.0f + moving / 5, 1.0f, enemy ? 4.0f : 2.0f);
		arch = Random::Range(-maxArcHeght, maxArcHeght);
		start_at = { (*arg)["x"].f(), (*arg)["y"].f() };
		go->set_position(Vec3(start_at.x, start_at.y, -0.5f));
		if (BaseMombo *m = mombo())
			target = m->pos();
		go->set_active(false);
		go->set_active(true);
		if (!counted) { // set_active(false) ran on_disable
			moving++;
			counted = true;
		}
		stop_all_coroutines(this);
		if (_anim)
			_anim->play("CrystalAnimation_" + std::to_string((*arg)["type"].i(1)), 0, 0);
		start_coroutine(this, UpdatePosition());
		return true;
	}
	Co UpdatePosition()
	{
		t = 0;
		float v = Random::Range(1.1f * factor, 1.5f * factor);
		for (;;) {
			if (BaseMombo *m = mombo())
				target = m->pos();
			t += v * Time::deltaTime();
			Vec2 control((start_at.x + target.x) * 0.5f, (start_at.y + target.y) * 0.5f + arch);
			Vec2 p = start_at * ((1 - t) * (1 - t)) + control * (2 * t * (1 - t)) + target * (t * t);
			go->set_position(Vec3(p.x, p.y, -0.5f));
			if (distance(target, p) < 0.6f)
				break;
			co_await next_frame();
		}
		if (MomboManager::Instance)
			MomboManager::Instance->SetCollectRewardFx();
		go->set_active(false);
	}
};
int Crystals::moving = 0;
MQ_BEHAVIOUR(Crystals, "Crystals");

// CollectableCrystal: the crystals placed in a room.
class CollectableCrystal : public Component {
public:
	MQ_CLONE(CollectableCrystal)
	void start() override
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (s && s->_thisSceneSavedData.crystalsStats > 1)
			if (SpriteRenderer *r = ref_field<SpriteRenderer>("rend"))
				r->color.a = ffloat(this, "alphaCommpletedQuest", 0.5f);
		// Every crystal shines in step: the animation's time follows the level's clock.
		if (Animator *a = ref_field<Animator>("_anim")) {
			a->enabled = true; // OnBecameVisible switches it on in Unity
			float len = a->current_length();
			if (len > 0)
				a->play("CollectableCrystal", 0, std::fmod(Time::timeSinceLevelLoad(), len) / len);
		}
	}
	bool lerping = false;
	static int &in_movement()
	{
		static int n = 0;
		return n;
	}
	void on_destroy() override
	{
		if (lerping)
			in_movement() = std::max(0, in_movement() - 1);
		lerping = false;
	}
	// The Magnet artifact: the crystals its circle touches fly to the Mombo, faster the more there are.
	Co LerpPosition()
	{
		lerping = true;
		in_movement()++;
		float vel = ffloat(this, "vel", 4);
		float factor = std::clamp(1.0f + (float)(in_movement() / 5), 1.0f, 10.0f);
		while (MomboManager::Instance && MomboManager::Instance->_baseMombo) {
			Vec2 p = go->position(), t = MomboManager::Instance->_baseMombo->pos(), d = t - p;
			float step = Time::deltaTime() * vel * factor, len = d.length();
			go->set_position(len <= step || len < 1e-5f ? t : p + d * (step / len));
			vel += 0.1f;
			co_await next_frame();
		}
	}
	void on_trigger_enter(Collider *other) override
	{
		if (!is_base_mombo(other->go)) {
			if (!lerping && other->go->get("Magnet"))
				start_coroutine(this, LerpPosition());
			return;
		}
		if (MomboManager::Instance)
			MomboManager::Instance->CollectCrystals(go->position());
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCollectedCrystal();
		destroy(go);
	}
};
MQ_BEHAVIOUR(CollectableCrystal, "CollectableCrystal");

// ------------------------------------------------------------------------------------------------- tutorial

class StartGame : public Component {
public:
	MQ_CLONE(StartGame)
	void start() override
	{
		GameSaveData *d = save_data();
		if (!d)
			return;
		if (d->totalCrystals == 0) {
			d->stomp = d->dash = d->wallJump = d->WallDash = d->changeMombo = false;
		}
		if (d->currentLives <= 0 && MomboManager::Instance)
			MomboManager::Instance->RecoverInShrine();
	}
};
MQ_BEHAVIOUR(StartGame, "StartGame");

// TutorialTome: the book that teaches an ability, and gives it.
class TutorialTome : public Component {
public:
	enum Tutotype { Empty, DoubleJump, Stomp, WallJump, Dash, WallStomp, Finished };
	int tutoType = Empty;
	Animator *tomeAnim = nullptr;
	GameObject *canvasGroup = nullptr;
	float distanceToAppear = 0, distanceToDesappear = 6;
	bool visible = false, autocontrool = true, tomeIsActive = false;
	uint32_t rayMask = 512;
	MQ_CLONE(TutorialTome)
	void awake() override
	{
		tutoType = fint(this, "tutoType");
		tomeAnim = ref_field<Animator>("tomeAnim");
		canvasGroup = ref_object_field("canvasGroup");
		distanceToAppear = ffloat(this, "distanceToAppear");
		distanceToDesappear = ffloat(this, "distanceToDesappear", 6);
		autocontrool = fbool(this, "autocontrool", true);
		if (!field("rayMask").is_null())
			rayMask = fmask(this, "rayMask");
		if (CheckAbility())
			destroy(go);
		else
			ActiveAbility();
	}
	void update(float) override
	{
		if (canvasGroup)
			canvasGroup->set_active(tomeIsActive);
		if (!autocontrool || !tomeAnim)
			return;
		if (CheckMomboPosi(false) && !visible) {
			visible = true;
			tomeAnim->play("NpcTomeTeleportInverse", 0, 0);
		} else if (!CheckMomboPosi(true) && tomeIsActive) {
			visible = false;
			tomeAnim->play("NpcTomeTeleport", 0, 0);
		}
	}
	bool CheckMomboPosi(bool hide)
	{
		BaseMombo *m = mombo();
		if (!m)
			return false;
		Vec2 mp = m->pos(), here = go->position();
		float d = distance(mp, here);
		if (hide)
			return d < distanceToDesappear;
		if (d >= distanceToAppear)
			return false;
		// Physics2D.Linecast from the tome to the Mombo, half a unit up.
		Vec2 a = here + Vec2(0, 0.5f), b = mp + Vec2(0, 0.5f);
		Vec2 dir = b - a;
		float len = dir.length();
		return len <= 0 || !physics::raycast(a, dir / len, len, rayMask);
	}
	void ActiveAbility()
	{
		GameSaveData *d = save_data();
		if (!d)
			return;
		switch (tutoType) {
		case Stomp: d->stomp = true; break;
		case WallJump: d->stomp = d->wallJump = true; break;
		case Dash: d->stomp = d->dash = d->wallJump = true; break;
		case WallStomp: d->stomp = d->WallDash = d->wallJump = d->dash = true; break;
		}
	}
	bool CheckAbility()
	{
		GameSaveData *d = save_data();
		if (!d)
			return false;
		switch (tutoType) {
		case Stomp: return d->stomp;
		case WallJump: return d->wallJump;
		case Dash: return d->dash;
		case DoubleJump: return true;
		case WallStomp: return d->WallDash;
		default: return false;
		}
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "TomeIsActiveTrue") { tomeIsActive = true; return true; }
		if (name == "TomeIsNotActive") { tomeIsActive = false; return true; }
		if (name == "Close" && tomeAnim) { tomeAnim->play("NpcTomeTeleport", 0, 0); return true; }
		if (name == "Show" && tomeAnim) { tomeAnim->play("NpcTomeTeleportInverse", 0, 0); return true; }
		return false;
	}
};
MQ_BEHAVIOUR(TutorialTome, "TutorialTome");

// ------------------------------------------------------------------------------------------------- TutorialCombo

// Tuto2's combo lesson: the first kill stops time while the tome explains the combo; losing the combo before the
// third kill restarts the room; reaching three opens the wall.
class TutorialCombo : public Component {
public:
	GameObject *blackScreen = nullptr, *comboAnimation = nullptr, *comboFailAnimation = nullptr, *confirmBox = nullptr,
			   *tome = nullptr, *wall = nullptr;
	Text *tutorialText = nullptr;
	TutorialTome *tomeScript = nullptr;
	std::vector<SpriteRenderer *> leaf;
	bool confirmed = false;
	int combo = 0;
	MQ_CLONE(TutorialCombo)
	static void set(GameObject *g, bool on)
	{
		if (g)
			g->set_active(on);
	}
	void awake() override
	{
		blackScreen = ref_object_field("blackScreen");
		comboAnimation = ref_object_field("comboAnimation");
		comboFailAnimation = ref_object_field("comboFailAnimation");
		confirmBox = ref_object_field("confirmBox");
		tome = ref_object_field("tome");
		wall = ref_object_field("wall");
		tutorialText = ref_field<Text>("tutorialText");
		tomeScript = ref_field<TutorialTome>("tomeScript");
		leaf = fref_list<SpriteRenderer>(this, "leaf");
	}
	void start() override
	{
		set(comboFailAnimation, false);
		set(comboAnimation, false);
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (fbool(this, "hideIfComboCompleted") && s && s->_thisSceneSavedData.comboStats > 1) {
			destroy(go);
			return;
		}
		start_coroutine(this, Tutorialupdate());
		if (MomboManager::Instance)
			MomboManager::Instance->comboTimer += 2;
	}
	static bool paused() { return BaseSceneManager::_baseSceneManager && BaseSceneManager::_baseSceneManager->IsPaused(); }
	void show_tome(Vec2 at, const char *term)
	{
		if (tomeScript)
			tomeScript->message("Show", nullptr);
		if (tome)
			tome->set_position(at);
		if (tutorialText)
			tutorialText->text = localization::get(term);
	}
	void set_leaf_order(int order)
	{
		for (SpriteRenderer *r : leaf)
			if (r)
				r->order = order;
	}
	Co Tutorialupdate()
	{
		co_await wait_until([this] { return combo != 0; });
		co_await wait_realtime(0.1f);
		if (tomeScript)
			tomeScript->autocontrool = false;
		show_tome({ 6.7f, 1.99f }, "tutoCombo2");
		co_await SlowTime();
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->ChangeTopLeftVisibility(false);
		set_leaf_order(9);
		set(blackScreen, true);
		co_await wait_realtime(1);
		set(confirmBox, true);
		confirmed = false;
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		co_await wait_until([this] { return confirmed; });
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->ChangeTopLeftVisibility(true);
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		set(confirmBox, false);
		set(blackScreen, false);
		if (tomeScript) {
			tomeScript->autocontrool = false;
			tomeScript->message("Close", nullptr);
		}
		set_leaf_order(60);
		co_await AcellerateTime();
		co_await wait_until([this] { return combo == 3; });
		show_tome({ 21, 0 }, "tutoCombo4");
		set(comboFailAnimation, true);
		set(comboAnimation, true);
		set(wall, false);
	}
	Co ResetLevel()
	{
		co_await wait_realtime(0.5f);
		co_await wait_until([] { return !paused(); });
		BaseMombo *m = mombo();
		Vec2 a = m ? m->pos() : Vec2();
		static const Vec2 spots[] = { { 2.5f, 0 }, { 21, 0 }, { 6.7f, 2 }, { 16.6f, 2 } };
		Vec2 best;
		float bestd = 10000;
		for (Vec2 p : spots)
			if (distance(a, p) < bestd) {
				bestd = distance(a, p);
				best = p;
			}
		show_tome(best, "tutoCombo5");
		co_await SlowTime();
		set(blackScreen, true);
		set_leaf_order(9);
		co_await wait_realtime(3.5f);
		co_await wait_until([] { return !paused(); });
		// Time is stopped: the room restarts at normal speed.
		if (God::_god)
			God::_god->gameFrameRate = 1;
		Time::setTimeScale(1);
		if (BaseSceneManager::_baseSceneManager)
			BaseSceneManager::_baseSceneManager->RestartScene();
	}
	void update(float) override
	{
		if (combo == -1 || !MomboManager::Instance)
			return;
		int current = MomboManager::Instance->currentCombo;
		if (combo <= current)
			combo = current;
		if (combo > current) {
			combo = -1;
			stop_all_coroutines(this);
			start_coroutine(this, ResetLevel());
			return;
		}
		if (input::get_button_down("UIConfirm"))
			confirmed = true;
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "Confirm") {
			confirmed = true;
			return true;
		}
		return false;
	}
	Co SlowTime()
	{
		co_await wait_until([] { return !paused(); });
		while (Time::timeScale() > 0.1f) {
			Time::setTimeScale(Time::timeScale() - 0.1f);
			co_await wait_realtime(0.04f);
			co_await wait_until([] { return !paused(); });
		}
		if (God::_god)
			God::_god->gameFrameRate = 0;
		Time::setTimeScale(0);
	}
	Co AcellerateTime()
	{
		co_await wait_until([] { return !paused(); });
		co_await wait_realtime(0.15f);
		while (Time::timeScale() < 0.9f) {
			Time::setTimeScale(Time::timeScale() + 0.1f);
			co_await wait_realtime(0.04f);
			co_await wait_until([] { return !paused(); });
		}
		float k = 1;
		if (God::_god) {
			God::_god->gameFrameRate = 1;
			k = God::_god->timeMultiplyer;
		}
		Time::setTimeScale(k);
	}
};
MQ_BEHAVIOUR(TutorialCombo, "TutorialCombo");

// ------------------------------------------------------------------------------------------------- FloatingLife

// The balloon following the Mombo while it has its second heart.
class FloatingLife : public Component {
public:
	GameObject *_target = nullptr;
	Animator *_anim = nullptr;
	float vel = 1, waitBaloonRunBar = 0;
	bool alive = true, fliped = false;
	MQ_CLONE(FloatingLife)
	void awake() override
	{
		_target = ref_object_field("_target");
		_anim = ref_field<Animator>("_anim");
		vel = ffloat(this, "vel", 1);
		fliped = fbool(this, "fliped");
	}
	void start() override
	{
		if (save_data() && save_data()->currentHP == 1) {
			alive = false;
			go->set_active(false);
		}
	}
	Vec2 heart_point() const
	{
		Camera *cam = Camera::main();
		GameObject *hp = CanvasManager::_canvasManager ? CanvasManager::_canvasManager->ref_object_field("heartPoint") : nullptr;
		if (!cam || !hp)
			return go->position();
		Vec2 s = ui_position(hp);
		return cam->screen_to_world().apply(Vec2(s.x, 720 - s.y)) + Vec2(0, 1);
	}
	void update(float dt) override
	{
		if (waitBaloonRunBar <= Time::time()) {
			if (_target)
				go->set_position(lerp(go->position(), _target->position(), dt * vel));
		} else {
			go->set_position(heart_point());
		}
		BaseMombo *m = mombo();
		if (m && ((m->pos().x < go->position().x && !fliped) || (m->pos().x > go->position().x && fliped)))
			Flip();
	}
	void Flip()
	{
		fliped = !fliped;
		Vec3 s = go->local_scale;
		s.x *= -1;
		go->set_local_scale(s);
	}
	void SetPosition(bool isCombo)
	{
		if (isCombo) {
			waitBaloonRunBar = Time::time() + 1;
			go->set_position(heart_point());
			if (_anim)
				_anim->play("RestoreLife");
		} else if (_target) {
			go->set_position(_target->position());
		}
	}
	bool message(const std::string &name, const Json *arg) override
	{
		bool isCombo = arg && arg->b();
		if (name == "RestartPosition") {
			if (save_data() && save_data()->currentHP == 1)
				return true;
			go->set_active(true);
			alive = true;
			SetPosition(isCombo);
			if (!isCombo && _anim)
				_anim->play("LifeAnimation", 0, 0);
			return true;
		}
		if (name == "SetPosition") {
			SetPosition(isCombo);
			return true;
		}
		if (name == "LooseLife") {
			alive = false;
			if (_anim)
				_anim->play("LifeAnimExit");
			return true;
		}
		if (name == "RecoverLifeAnimation") {
			if (_anim)
				_anim->play("RestoreLife");
			return true;
		}
		if (name == "DisableIt") {
			go->set_active(false);
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(FloatingLife, "FloatingLife");

// ------------------------------------------------------------------------------------------------- FlipPlatform

// A one-way platform the stomp flips: the Mombo falls through while it turns.
class FlipPlatform : public Component {
public:
	float flipTimer = 0;
	Collider *_collider = nullptr, *_colliderEnemy = nullptr;
	Animator *_anim = nullptr;
	MQ_CLONE(FlipPlatform)
	void awake() override
	{
		flipTimer = ffloat(this, "flipTimer");
		_collider = ref_field<Collider>("_collider");
		_colliderEnemy = ref_field<Collider>("_colliderEnemy");
		_anim = ref_field<Animator>("_anim");
	}
	void start() override
	{
		if (_collider && _colliderEnemy) {
			_colliderEnemy->size = _collider->size;
			_colliderEnemy->offset = _collider->offset;
		}
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name != "CollideWithMombo")
			return false;
		if (arg && arg->i() == 2 && _collider) {
			set_enabled(_collider, false);
			start_coroutine(this, Flip());
		}
		return true;
	}
	Co Flip()
	{
		if (BaseMombo *m = mombo(); m && m->_rigidbody && m->_rigidbody->velocity.y < -0.25f)
			m->_rigidbody->velocity.y = -0.25f;
		if (_anim)
			_anim->play("FlipPlatform", 0, 0);
		co_await wait_seconds(flipTimer);
		if (_collider)
			set_enabled(_collider, true);
	}
};
MQ_BEHAVIOUR(FlipPlatform, "FlipPlatform");

// ------------------------------------------------------------------------------------------------- the last chase

// DarkForce: the shadow behind the Mombo in the tutorial's last room. It waits until the Mombo passes x = 8, then runs
// right, never more than four units behind the camera's left edge. Touching it hurts as any enemy does.
class DarkForce : public BaseEnemy {
public:
	float velocity = 0, velMulplyer = 0, cameraOffset = 0;
	bool running = false;
	MQ_CLONE(DarkForce)
	void awake() override { read_enemy_fields(); } // Awake is empty in the game: it isn't counted as an enemy
	static Camera *cam() { return Camera::main(); }
	void start() override
	{
		velocity = ffloat(this, "velocity");
		if (Camera *c = cam())
			cameraOffset = c->ortho_size * (float)platform::screen_width() / (float)platform::screen_height();
		start_coroutine(this, StartRun());
	}
	void fixed_update(float dt) override
	{
		Vec2 p = go->position() + Vec2(dt * velocity * velMulplyer, 0);
		if (Camera *c = cam())
			if (running && p.x < c->go->position().x - cameraOffset - 4)
				p.x = c->go->position().x - cameraOffset - 4;
		go->set_position(p);
	}
	Co StartRun()
	{
		velMulplyer = 0;
		while (mombo() && mombo()->pos().x < 8)
			co_await next_frame();
		running = true;
		// 1 + Screen.width / Screen.height, an integer division: 2 on any wide screen.
		velMulplyer = 1.0f + (float)(platform::screen_width() / platform::screen_height());
	}
	void FinishedRun()
	{
		running = false;
		velMulplyer = 0;
		if (Camera *c = cam()) {
			Vec2 p = go->position();
			if (p.x < c->go->position().x - cameraOffset - 5)
				go->set_position(Vec2(c->go->position().x - cameraOffset - 5, p.y));
		}
	}
};
MQ_BEHAVIOUR(DarkForce, "DarkForce");

// ChaseTutorial: the end of that room. The Mombo reaches it, Thoma's tome shows up, a flash, and the village.
class ChaseTutorial : public Component {
public:
	bool finishing = false;
	MQ_CLONE(ChaseTutorial)
	void start() override
	{
		if (AudioManager::Instance)
			AudioManager::Instance->PlayerMusic("EVIL");
	}
	void on_trigger_enter(Collider *c) override
	{
		if (!is_base_mombo(c->go) || finishing)
			return;
		finishing = true;
		start_coroutine(this, FinalAnimation());
	}
	Co FinalAnimation()
	{
		if (DarkForce *shadow = ref_field<DarkForce>("shadow"))
			shadow->FinishedRun();
		TutorialTome *tome = ref_field<TutorialTome>("tomeScript");
		if (tome) {
			tome->autocontrool = false;
			tome->message("Show", nullptr);
		}
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		co_await wait_seconds(3.5f);
		if (tome)
			tome->message("Close", nullptr);
		if (GameObject *flash = ref_object_field("flash"))
			flash->set_active(true);
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/ScreenFlash");
		co_await wait_seconds(1.0f);
		if (GameSaveData *d = save_data())
			d->checkPointScene = "OPouso";
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		if (BaseSceneManager::_baseSceneManager)
			BaseSceneManager::_baseSceneManager->LoadSceneDirectly("OPouso");
	}
};
MQ_BEHAVIOUR(ChaseTutorial, "ChaseTutorial");

} // namespace mq
