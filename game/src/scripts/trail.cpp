// The Monsters' Trail (Trilha dos Monstros, the tdm_ rooms) up to its miniboss, the Pigosaur (Porcossauro):
// its enemies (EnemyGround, EnemyFlying, HornBeetle, EnemyGuilhofly, EnemySpitter and its ball, SpikeBall), the
// arenas (Arena, ArenaPortal, FirstArenaTuto, TomeAfterArena), the jails with animals, the lost shopkeepers, Thoma
// in the free rooms (TomeOnFreeArea), the Mombo Coin (SceneComboCoin), RecoverHp, Birds, and the miniboss
// (MiniBossSceneController, MiniBossDinossaur, SpikeMiniBossDinossaur, TomeAfterBoss).
#include "scripts.h"

namespace mq {

static BaseMombo *mombo() { return MomboManager::Instance ? MomboManager::Instance->_baseMombo : nullptr; }
static GameSaveData *save_data() { return SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr; }
static void sfx(const char *event)
{
	if (AudioManager::Instance)
		AudioManager::Instance->PlayGenericFx(event);
}
static float camera_size()
{
	Camera *c = Camera::main();
	return c ? c->ortho_size : 5;
}
static void set_go(GameObject *g, bool on)
{
	if (g)
		g->set_active(on);
}
static Vec2 pos_of(GameObject *g, Vec2 fallback = Vec2()) { return g ? g->position() : fallback; }
static CanvasManager *canvas() { return CanvasManager::_canvasManager; }
static void ui_control()
{
	if (GameInputManager::Instance)
		GameInputManager::Instance->UIControl();
}
static void default_control()
{
	if (GameInputManager::Instance)
		GameInputManager::Instance->DefaultController();
}
static void interact_control()
{
	if (GameInputManager::Instance)
		GameInputManager::Instance->InteractNPCControl();
}
static void enter_cinematic()
{
	if (CanvasManager *c = canvas()) {
		c->HideMainCanvas();
		c->EnterCinematic();
	}
}
static void stop_mombo()
{
	if (BaseMombo *m = mombo()) {
		m->moveRight = m->moveLeft = false;
		m->_normalizeHorizontalSpeed = 0;
	}
}
// The Mombo walks itself one frame towards x.
static void steer_mombo(float x)
{
	if (BaseMombo *m = mombo()) {
		bool right = m->pos().x < x;
		m->moveRight = right;
		m->moveLeft = !right;
	}
}
static float mombo_x() { return mombo() ? mombo()->pos().x : 0; }
static std::string lower(std::string s)
{
	for (char &c : s)
		c = (char)std::tolower((unsigned char)c);
	return s;
}
// Physics2D.Raycast(...).point: Vector2.zero when nothing is hit.
static Vec2 ray_point(Vec2 o, Vec2 d, float dist, uint32_t mask)
{
	RaycastHit h = physics::raycast(o, d, dist, mask);
	return h ? h.point : Vec2();
}
static bool point_hits(Vec2 p, uint32_t mask) { return physics::overlap_point(p, mask) != nullptr; }

// ================================================================================================= enemies

// EnemyGround: the walking monster, all BaseEnemy.
class EnemyGround : public BaseEnemy {
public:
	MQ_CLONE(EnemyGround)
};
MQ_BEHAVIOUR(EnemyGround, "EnemyGround");

// EnemyFlying and SpikeBall: back and forth between the walls on either side of where they start.
class EnemyFlying : public BaseEnemy {
public:
	Vec2 leftTargetPosition, rightTargetPosition;
	MQ_CLONE(EnemyFlying)
	void awake() override
	{
		if (read_fields) {
			read_enemy_fields();
			read_fields = false;
		}
		Vec2 p = go->position() + Vec2(0, 0.25f);
		leftTargetPosition = ray_point(p, Vec2(-1, 0), 100, whatIsWall);
		leftTargetPosition.x += 0.5f;
		rightTargetPosition = ray_point(p, Vec2(1, 0), 100, whatIsWall);
		rightTargetPosition.x -= 0.5f;
		leftTargetPosition.y -= 0.25f;
		rightTargetPosition.y -= 0.25f;
		BaseEnemy::awake();
	}
	void start() override { start_coroutine(this, WallCheck()); }
	virtual void Turn() { Flip(); }
	Co WallCheck() override
	{
		for (;;) {
			Vec2 p = go->position();
			if (dir == -1) {
				if (p.x < leftTargetPosition.x) {
					Turn();
					go->set_position(Vec2(go->position().x + std::fabs(leftTargetPosition.x - p.x), go->position().y));
				}
			} else if (p.x > rightTargetPosition.x) {
				Turn();
				go->set_position(Vec2(go->position().x - std::fabs(rightTargetPosition.x - p.x), go->position().y));
			}
			co_await wait_fixed();
		}
	}
};
MQ_BEHAVIOUR(EnemyFlying, "EnemyFlying");

// SpikeBall turns without flipping.
class SpikeBall : public EnemyFlying {
public:
	MQ_CLONE(SpikeBall)
	void Turn() override
	{
		dir *= -1;
		SetVelocity();
	}
};
MQ_BEHAVIOUR(SpikeBall, "SpikeBall");

// HornBeetle: walks until it sees the Mombo ahead, stops, then charges.
class HornBeetle : public BaseEnemy {
public:
	float maxDistY = 5, minDistance = 0, sprintDelay = 0, sprintDuration = 0, velFactorMultiplyer = 1, currentVelFactor = 1;
	uint32_t rayMask = 0;
	Animator *_anim = nullptr;
	bool showAlert = true;
	Vec2 alertOffset, targetVelocity;
	MQ_CLONE(HornBeetle)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		maxDistY = ffloat(this, "maxDistY", 5);
		minDistance = ffloat(this, "minDistance");
		sprintDelay = ffloat(this, "sprintDelay");
		sprintDuration = ffloat(this, "sprintDuration");
		velFactorMultiplyer = ffloat(this, "velFactorMultiplyer", 1);
		rayMask = fmask(this, "rayMask");
		_anim = ref_field<Animator>("_anim");
		showAlert = fbool(this, "showAlert", true);
		alertOffset = fvec2(this, "alertOffset");
		BaseEnemy::awake();
	}
	void start() override
	{
		BaseEnemy::start();
		start_coroutine(this, Sprint());
	}
	void SetVelocity() override
	{
		if (!_rigid)
			return;
		targetVelocity = Vec2(vel * (float)dir * currentVelFactor, _rigid->velocity.y);
		_rigid->velocity = targetVelocity;
	}
	void Flip() override
	{
		BaseEnemy::Flip();
		currentVelFactor = 1;
		SetVelocity();
	}
	Co Sprint()
	{
		bool run = false;
		Vec2 offset(0, 0.5f);
		while (alive) {
			while (!run) {
				co_await wait_seconds(0.1f);
				BaseMombo *m = mombo();
				if (!m)
					continue;
				Vec2 mp = m->pos(), p = go->position();
				Vec2 v = mp - p;
				float num = distance(mp, p), num2 = std::fabs(mp.y - p.y);
				if (num < minDistance && num2 < maxDistY && ((v.x > 0 && dir > 0) || (v.x < 0 && dir < 0))) {
					Vec2 d = (mp + offset - (p + offset)).normalized();
					if (!physics::raycast(p + offset, d, num, rayMask))
						run = true;
				}
			}
			currentVelFactor = 0;
			SetVelocity();
			if (showAlert && MomboManager::Instance)
				MomboManager::Instance->EnemyAlert(go, size, alertOffset);
			if (_anim)
				_anim->play("HornedBeetleStoped");
			co_await wait_seconds(0.5f);
			currentVelFactor = velFactorMultiplyer;
			SetVelocity();
			if (_anim)
				_anim->play("HornedBeetleSprint");
			sfx("event:/SFX/Enemies/MonstersTrail/HornBeetle");
			float timer = Time::time() + sprintDuration;
			while (timer > Time::time() && currentVelFactor > 1)
				co_await next_frame();
			if (_anim)
				_anim->play("HornedBeetleWalking");
			// The game only sets the walking velocity as a target here: the charge's speed holds until the next turn.
			currentVelFactor = 1;
			run = false;
			co_await wait_seconds(sprintDelay);
		}
	}
};
MQ_BEHAVIOUR(HornBeetle, "HornBeetle");

// EnemyGuilhofly: flies along, and drops on the Mombo when it passes below.
class EnemyGuilhofly : public BaseEnemy {
public:
	Vec2 leftTargetPosition, rightTargetPosition;
	float distanceOfSight = 0, preparingAtack = 0, atackingVel = 0, rearmTime = 0, returningVel = 0, atackDistance = 0;
	uint32_t rayMask = 0, onlyWall = 0;
	float startPositionY = 0, maxX = 0, minX = 0;
	Animator *_anim = nullptr;
	bool sprint = false, showAlert = true;
	Vec2 alertOffset;
	MQ_CLONE(EnemyGuilhofly)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		distanceOfSight = ffloat(this, "distanceOfSight");
		preparingAtack = ffloat(this, "preparingAtack");
		atackingVel = ffloat(this, "atackingVel");
		rearmTime = ffloat(this, "rearmTime");
		returningVel = ffloat(this, "returningVel");
		atackDistance = ffloat(this, "atackDistance");
		rayMask = fmask(this, "rayMask");
		onlyWall = fmask(this, "onlyWall");
		_anim = ref_field<Animator>("_anim");
		showAlert = fbool(this, "showAlert", true);
		alertOffset = fvec2(this, "alertOffset");
		BaseEnemy::awake();
		leftTargetPosition = pos_of(ref_object_field("leftTarget"), go->position());
		rightTargetPosition = pos_of(ref_object_field("rightTarget"), go->position());
		startPositionY = go->position().y;
	}
	void start() override
	{
		maxX = ray_point(go->position(), Vec2(1, 0), 10, onlyWall).x;
		minX = ray_point(go->position(), Vec2(-1, 0), 10, onlyWall).x;
		if (leftTargetPosition.x != rightTargetPosition.x || leftTargetPosition.y != rightTargetPosition.y)
			start_coroutine(this, CheckPositionBoth());
		else
			start_coroutine(this, CheckPositionNoTarget());
		start_coroutine(this, Sprint());
		start_coroutine(this, WallCheck());
	}
	Co Sprint()
	{
		co_await wait_seconds(0.1f);
		Vec2 offsetDash(0.25f, 0), offset(0, 0.5f);
		while (alive) {
			while (!sprint) {
				if (BaseMombo *m = mombo()) {
					Vec2 mp = m->pos(), p = go->position();
					Vec2 v = mp - p;
					float num = distance(mp, p);
					Vec2 gc = pos_of(groundChecker, p);
					if (num < distanceOfSight && ((v.x > 0 && dir > 0) || (v.x < 0 && dir < 0)) && p.y > mp.y + 0.5f &&
						std::fabs(mp.x - p.x) < distanceOfSight * 0.3f &&
						!physics::raycast(gc - offsetDash * (float)dir, Vec2(0, -1), 0.5f, whatIsWall)) {
						Vec2 d = (mp + offset - gc).normalized();
						sprint = !physics::raycast(p + offset, d, num, rayMask);
					}
				}
				co_await wait_seconds(0.1f);
			}
			if (showAlert && MomboManager::Instance)
				MomboManager::Instance->EnemyAlert(go, size, alertOffset);
			if (_rigid)
				_rigid->velocity = Vec2();
			if (_anim)
				_anim->play("GuilhoflyPreparing", 0, 0);
			co_await wait_seconds(preparingAtack);
			if (_rigid)
				_rigid->velocity = Vec2(0, -atackingVel);
			sfx("event:/SFX/Enemies/MonstersTrail/GuilhoFly");
			if (_anim)
				_anim->play("GuilhoflyAtacking", 0, 0);
			while (std::fabs(startPositionY - go->position().y) < atackDistance &&
				!physics::raycast(pos_of(groundChecker, go->position()), Vec2(0, -1), 0.1f, whatIsGround))
				co_await next_frame();
			if (_rigid)
				_rigid->velocity = Vec2();
			if (_anim)
				_anim->play("GuilhoflyRunning", 0, 0);
			co_await wait_seconds(rearmTime);
			sprint = false;
			if (_rigid)
				_rigid->velocity = Vec2(vel * (float)dir, returningVel);
			while (std::fabs(go->position().y - startPositionY) > 0.1f)
				co_await next_frame();
			if (_rigid)
				_rigid->velocity = Vec2(vel * (float)dir, 0);
		}
	}
	Co CheckPositionNoTarget()
	{
		for (;;) {
			float x = go->position().x;
			if (dir == -1) {
				if (std::fabs(minX - x) < 0.5f)
					Flip();
			} else if (std::fabs(maxX - x) < 0.5f)
				Flip();
			co_await wait_seconds(0.1f);
		}
	}
	Co CheckPositionBoth()
	{
		for (;;) {
			float x = go->position().x;
			if (dir == -1) {
				if (std::fabs(x - leftTargetPosition.x) < 0.2f || std::fabs(minX - x) < 0.5f)
					Flip();
			} else if (std::fabs(x - rightTargetPosition.x) < 0.2f || std::fabs(maxX - x) < 0.5f)
				Flip();
			co_await wait_seconds(0.1f);
		}
	}
	Co WallCheck() override
	{
		while (alive) {
			if (wallChecker && physics::raycast(wallChecker->position(), Vec2((float)dir, 0), 0.1f, whatIsWall) && !sprint)
				Flip();
			co_await wait_seconds(0.1f);
		}
	}
};
MQ_BEHAVIOUR(EnemyGuilhofly, "EnemyGuilhofly");

// EnemySpitter: walks, and now and then stops to spit a ball straight up (the ball is its own enemy).
class EnemySpitter : public BaseEnemy {
public:
	float shotDelay = 0, spiterBallForce = 0;
	GameObject *spitterBall = nullptr, *ballSpawnPoint = nullptr;
	Animator *_anim = nullptr;
	bool atacking = false;
	MQ_CLONE(EnemySpitter)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		shotDelay = ffloat(this, "shotDelay");
		spiterBallForce = ffloat(this, "spiterBallForce");
		spitterBall = ref_object_field("spitterBall");
		ballSpawnPoint = ref_object_field("ballSpawnPoint");
		_anim = ref_field<Animator>("_anim");
		BaseEnemy::awake();
	}
	void start() override
	{
		start_coroutine(this, WallCheck());
		if (spitterBall)
			spitterBall->set_parent(nullptr);
		start_coroutine(this, SpawnFireBallCicle());
	}
	void on_destroy() override
	{
		// The ball was let go of at Start: it goes with its spitter.
		if (spitterBall && !spitterBall->destroyed)
			destroy(spitterBall);
	}
	Co SpawnFireBallCicle()
	{
		co_await wait_seconds(Random::Range(0.05f, 0.3f));
		while (alive) {
			while (mombo() && distance(go->position(), mombo()->pos()) > 7 && std::fabs(go->position().y - mombo()->pos().y) > 3.5f)
				co_await wait_seconds(0.1f);
			co_await wait_seconds(Random::Range(0.0f, 0.1f));
			atacking = true;
			if (_rigid)
				_rigid->velocity = Vec2();
			if (_anim)
				_anim->play("SpitterAttacking", 0, 0);
			sfx("event:/SFX/Enemies/MonstersTrail/Spitter");
			while (atacking)
				co_await next_frame();
			SetVelocity();
			if (wallChecker && physics::raycast(wallChecker->position(), Vec2((float)dir, 0), 0.1f, whatIsWall) && !atacking)
				Flip();
			else if (groundChecker && !physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround) && !atacking && wasGrounded)
				Flip();
			co_await wait_seconds(shotDelay);
		}
	}
	void ShotFireBall()
	{
		if (!spitterBall || spitterBall->destroyed)
			return;
		spitterBall->set_position(pos_of(ballSpawnPoint, go->position()));
		spitterBall->set_active(true);
		if (Rigidbody2D *r = spitterBall->get<Rigidbody2D>())
			r->velocity = Vec2(0, spiterBallForce);
	}
	Co WallCheck() override
	{
		if (!groundChecker || !wallChecker)
			co_return;
		wasGrounded = physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround) != nullptr;
		if (!wasGrounded)
			Flip();
		while (alive) {
			if (physics::raycast(wallChecker->position(), Vec2((float)dir, 0), 0.1f, whatIsWall) && !atacking)
				Flip();
			else if (!physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround) && !atacking) {
				if (wasGrounded)
					Flip();
			} else
				wasGrounded = true;
			co_await wait_seconds(verifyPositionRate);
		}
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "ShotFireBall") {
			ShotFireBall();
			return true;
		}
		if (name == "AtackingSetToFalse") {
			atacking = false;
			return true;
		}
		return BaseEnemy::message(name, arg);
	}
};
MQ_BEHAVIOUR(EnemySpitter, "EnemySpitter");

// SpitterBall: goes up, turns over at the top, falls, and splashes on what it lands on.
class SpitterBall : public BaseEnemy {
public:
	Collider *ballcollider = nullptr;
	bool fliped = false, colided = false;
	float FallSpeed = 3;
	Vec2 fallVelocityLimiter;
	Animator *animator = nullptr;
	MQ_CLONE(SpitterBall)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		ballcollider = ref_field<Collider>("ballcollider");
		FallSpeed = ffloat(this, "FallSpeed", 3);
		fallVelocityLimiter = fvec2(this, "fallVelocityLimiter");
		animator = ref_field<Animator>("animator");
	}
	void start() override {}
	void flip_y()
	{
		Vec3 s = go->local_scale;
		s.y *= -1;
		go->set_local_scale(s);
	}
	void on_enable() override
	{
		if (fliped) {
			flip_y();
			fliped = false;
		}
		start_coroutine(this, EnableCollider());
		if (_rigid)
			_rigid->gravity_scale = FallSpeed;
		colided = false;
	}
	void on_trigger_enter(Collider *) override
	{
		if (!fliped)
			return;
		colided = true;
		if (animator)
			animator->play("SpitterBallSplash");
		flip_y();
		fliped = false;
		if (_rigid) {
			_rigid->gravity_scale = 0;
			_rigid->velocity = Vec2();
		}
	}
	Co EnableCollider()
	{
		set_enabled(ballcollider, false);
		co_await wait_seconds(0.2f);
		set_enabled(ballcollider, true);
	}
	void update(float) override
	{
		if (colided || !_rigid)
			return;
		if (!fliped) {
			if (_rigid->velocity.y < 0) {
				flip_y();
				fliped = true;
			}
		} else if (_rigid->velocity.y < fallVelocityLimiter.y)
			_rigid->velocity = fallVelocityLimiter;
	}
};
MQ_BEHAVIOUR(SpitterBall, "SpitterBall");

// ================================================================================================= room props

// SceneComboCoin: the room's Mombo Coin.
class SceneComboCoin : public Component {
public:
	bool collected = false;
	MQ_CLONE(SceneComboCoin)
	void Collect()
	{
		if (collected)
			return;
		collected = true;
		if (BaseSceneManager::_baseSceneManager)
			BaseSceneManager::_baseSceneManager->CollectComboCoin();
		sfx("event:/SFX/Mombo/MomboEvents/CrystalCollectionComplete");
		if (MomboManager::Instance && canvas())
			MomboManager::Instance->SpawnMomboCoin("comboCoinQuestReward");
		if (Animator *a = ref_field<Animator>("anim"))
			a->play("CollectedComboCoin");
		else
			destroy(go);
	}
	void on_trigger_enter(Collider *c) override
	{
		if (is_base_mombo(c->go))
			Collect();
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "Collect") {
			Collect();
			return true;
		}
		if (name == "DestroyIt") {
			destroy(go);
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(SceneComboCoin, "SceneComboCoin");

// RecoverHp: a heart that gives a life back.
class RecoverHp : public Component {
public:
	MQ_CLONE(RecoverHp)
	void on_trigger_enter(Collider *) override
	{
		if (MomboManager::Instance) {
			MomboManager::Instance->RecoverLife(false, false);
			MomboManager::Instance->CollectCrystalFx(go->position());
		}
		destroy(go);
	}
};
MQ_BEHAVIOUR(RecoverHp, "RecoverHp");

// Birds: a flock crossing the sky, back to the other side of the room when it leaves it.
class Birds : public Component {
public:
	float vel = 0, maxX = 0;
	Rigidbody2D *_rigid = nullptr;
	MQ_CLONE(Birds)
	void start() override
	{
		vel = ffloat(this, "vel");
		_rigid = ref_field<Rigidbody2D>("_rigid");
		if (_rigid)
			_rigid->velocity = Vec2(vel, 0);
		maxX = ffloat(this, "maxX");
		if (BaseSceneManager *s = BaseSceneManager::_baseSceneManager)
			if (s->tileMap)
				maxX = s->tileMap->go->position().x + s->tileMap->local_bounds.x1;
		start_coroutine(this, CheckPosition());
	}
	Vec2 respawn(float x) { return Vec2(x, Random::Range(0.0f, camera_size() * 2)); }
	Co CheckPosition()
	{
		go->set_position(respawn(vel < 0 ? maxX : 0));
		for (;;) {
			co_await wait_seconds(1);
			float x = go->position().x;
			if (vel < 0) {
				if (x < 0)
					go->set_position(respawn(maxX));
			} else if (x > maxX)
				go->set_position(respawn(0));
		}
	}
};
MQ_BEHAVIOUR(Birds, "Birds");

// ================================================================================================= jails

// Jail: an animal from the village locked up. Stomped three times (or dashed into) it opens; the animal thanks the
// Mombo and goes home, and the Mombo is back at the room's entrance.
class Jail : public Component {
public:
	int life = 0;
	std::string rescuredAnimalName;
	GameObject *animaPrefab = nullptr, *breakParticles = nullptr, *spechBox = nullptr, *animal = nullptr;
	SpriteRenderer *_renderer = nullptr;
	Text *textBox = nullptr;
	bool _canBlink = false, clicked = false, saved = false, opened = false;
	int _amount = 0;
	float _duration = 0, _interval = 0;
	MQ_CLONE(Jail)
	void awake() override
	{
		life = fint(this, "life");
		animaPrefab = ref_object_field("animaPrefab");
		breakParticles = ref_object_field("breakParticles");
		spechBox = ref_object_field("spechBox");
		_renderer = ref_field<SpriteRenderer>("_renderer");
		textBox = ref_field<Text>("textBox");
		_canBlink = fbool(this, "_canBlink");
		_amount = fint(this, "_amount");
		_duration = ffloat(this, "_duration");
		_interval = ffloat(this, "_interval");
	}
	void start() override { rescuredAnimalName = animaPrefab ? animaPrefab->name : std::string(); }
	void Damage(int d)
	{
		if (opened)
			return;
		Blink();
		life -= d;
		const Json &sprites = field("sprites");
		if (_renderer && life >= 0 && life < (int)sprites.size())
			_renderer->sprite = fsprite(this, sprites[(size_t)life]);
		if (life <= 0)
			OpenIt();
	}
	void CollideWithMombo(int stomp)
	{
		if (stomp < 2)
			return;
		if (stomp == 2) {
			if (BaseMombo *m = mombo())
				m->BrakeBoxJump();
			Damage(1);
		} else if (!save_data() || save_data()->activeMombo != God::LeafMombo) {
			Damage(life);
		}
	}
	void show_open()
	{
		if (SpriteRenderer *r = go->get<SpriteRenderer>())
			r->sprite = fsprite(this, "openedJailSprite");
		if (Collider *c = go->get<Collider>())
			set_enabled(c, false);
	}
	void OpenIt()
	{
		opened = true;
		if (rescuredAnimalName.empty() && animaPrefab)
			rescuredAnimalName = animaPrefab->name;
		set_go(breakParticles, true);
		show_open();
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (s) {
			s->_thisSceneSavedData.openedJail = true;
			s->_thisSceneSavedData.momboCoinStats = 2;
		}
		if (GameSaveData *d = save_data()) {
			d->unlockedAnimals[rescuredAnimalName] = true;
			d->totalCoins++;
		}
		if (s)
			s->SaveSceneData();
		if (canvas())
			canvas()->SetJailQuest(true, true);
		sfx("event:/SFX/SurfacesProps/CageDestroy");
		start_coroutine(this, Speach());
	}
	Co Speach()
	{
		ui_control();
		BaseMombo *m = mombo();
		if (m) {
			m->invulnerable = true;
			m->canUseController = false;
		}
		enter_cinematic();
		// Out from under the jail first.
		while (mombo() && std::fabs(mombo()->pos().x - go->position().x) < 0.6f) {
			bool right = mombo()->pos().x > go->position().x;
			mombo()->moveLeft = !right;
			mombo()->moveRight = right;
			mombo()->invulnerable = true;
			co_await next_frame();
		}
		stop_mombo();
		if ((m = mombo())) {
			m->invulnerable = true;
			m->Flip();
		}
		co_await wait_seconds(0.5f);
		sfx("event:/SFX/Mombo/MomboEvents/CreatureRescueCue");
		set_go(spechBox, true);
		if (textBox)
			textBox->text = localization::get(rescuredAnimalName);
		co_await wait_seconds(0.5f);
		clicked = false;
		co_await wait_until([this] { return clicked; });
		set_go(spechBox, false);
		if (BaseSceneManager::_baseSceneManager)
			BaseSceneManager::_baseSceneManager->sceneChanging = true;
		co_await wait_seconds(0.5f);
		if (canvas())
			canvas()->Flash();
		sfx("event:/SFX/SurfacesProps/ScreenFlash");
		saved = true;
		co_await wait_seconds(0.1f);
		// Back at the room's first exit, two units in.
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (s && !s->_exits.empty() && s->_exits[0] && (m = mombo())) {
			Exit *e = s->_exits[0];
			Vec2 v = exit_object(e)->position();
			int ref = exit_reference(e);
			v.x += ref == BaseSceneManager::LeftTop || ref == BaseSceneManager::LeftBottom ? 2.0f : -2.0f;
			m->go->set_position(v);
		}
		co_await wait_seconds(0.1f);
		if (canvas())
			canvas()->ShowMainCanvas();
		co_await wait_seconds(0.1f);
		default_control();
		if ((m = mombo())) {
			m->canUseController = true;
			m->invulnerable = false;
		}
		if (s)
			s->sceneChanging = false;
		if (canvas())
			canvas()->set_object_active("completeJailText", true);
		destroy(animal);
		animal = nullptr;
	}
	void update(float) override
	{
		if (input::get_button_down("UIConfirm"))
			clicked = true;
	}
	void SetJail(bool isOpened)
	{
		if (isOpened) {
			opened = saved = true;
			show_open();
		} else if (animaPrefab && !animal) {
			animal = instantiate(animaPrefab, go);
		}
	}
	void Blink()
	{
		if (_canBlink && _renderer)
			start_coroutine(this, [](Jail *self) -> Co {
				for (int i = 0; i < self->_amount; i++) {
					self->_renderer->flash = 1;
					co_await wait_seconds(self->_duration);
					self->_renderer->flash = 0;
					co_await wait_seconds(self->_interval);
				}
			}(this));
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "CollideWithMombo") {
			CollideWithMombo(arg ? arg->i() : 0);
			return true;
		}
		if (name == "SetJail") {
			SetJail(arg && arg->i() != 0);
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(Jail, "Jail");

// ================================================================================================= Thoma and the NPCs

static void tome_show(Animator *a)
{
	if (a)
		a->play("NpcTomeTeleportInverse1", 0, 0);
}
static void tome_hide(Animator *a)
{
	if (a)
		a->play("NpcTomeTeleport1", 0, 0);
}
// The scene's dialog box, or else a new one from the game's Resources/SimpleDialog prefab.
static void ensure_dialog(GameObject *dialogObject)
{
	if (SimpleDialog::Instance)
		return;
	if (dialogObject) {
		dialogObject->set_active(true);
		return;
	}
	if (GameObject *p = prefab_object("7048b3ec7dfb98b46bf3ef9c997cfcf2", 201326599))
		instantiate(p);
}

// LostAlfredo, LostFilomena, LostUrsula, LostAdamastor, LostBarbaVelha: a shopkeeper lost on the trail. When the
// Mombo comes close they talk (Thoma joins in), and the shopkeeper goes to the village.
class LostNPC : public Component {
public:
	static const char *npc_names(int n)
	{
		static const char *const names[] = { "Tome", "Adamastor", "Filomena", "Alfredo", "Ursula", "Barbavelha" };
		return n >= 0 && n < 6 ? names[n] : "Tome";
	}
	struct Phrase {
		int npc = 0;
		std::string text;
	};
	std::vector<Phrase> keys;
	Animator *tomeAnim = nullptr;
	GameObject *tomePoint = nullptr, *defaultNpcPoint = nullptr;
	bool tomeShowed = false;
	MQ_CLONE(LostNPC)
	// The save's name for the shopkeeper (the village's ShopNPC reads it).
	std::string npc_name() const
	{
		std::string t = type.substr(4); // "Lost..."
		return t;
	}
	bool rescued() const
	{
		GameSaveData *d = save_data();
		return d && d->rescued.count(npc_name()) && d->rescued.at(npc_name());
	}
	void awake() override
	{
		if (rescued()) {
			destroy(go);
			return;
		}
		for (const auto &kv : field_object().items())
			if ((kv.first.size() >= 4 && kv.first.compare(kv.first.size() - 4, 4, "Keys") == 0) || kv.first == "keys")
				for (const Json &p : kv.second.elements())
					if (p["text"].is_string())
						keys.push_back({ p["npc"].i(), p["text"].str() });
		tomeAnim = ref_field<Animator>("tomeAnim");
		tomePoint = ref_object_field("tomePoint");
		defaultNpcPoint = ref_object_field("defaultNpcPoint");
	}
	const Json &field_object() const { return data ? (*data)["f"] : Json::null_value(); }
	void start() override
	{
		if (keys.empty())
			return;
		start_coroutine(this, LerpMombo());
		start_coroutine(this, [](LostNPC *) -> Co {
			co_await wait_end_of_frame();
			ensure_dialog(nullptr);
		}(this));
	}
	Vec2 camera_offset() const { return type == "LostAdamastor" ? Vec2(2, 2.5f) : Vec2(0, 2.5f); }
	Co LerpMombo()
	{
		while (!mombo() || distance(mombo()->pos(), go->position()) > 3.5f)
			co_await next_frame();
		ui_control();
		enter_cinematic();
		if (CameraFolow::_camera)
			CameraFolow::_camera->TargetCamera(camera_size(), go->position() + camera_offset());
		if (BaseMombo *m = mombo())
			m->canUseController = false;
		while (mombo() && std::fabs(mombo()->pos().x - go->position().x) > 2) {
			steer_mombo(go->position().x);
			co_await next_frame();
		}
		start_coroutine(this, Dialog());
		stop_mombo();
	}
	Co Dialog()
	{
		while (!SimpleDialog::Instance)
			co_await next_frame();
		std::vector<std::string> list;
		for (const Phrase &p : keys)
			list.push_back(p.text);
		SimpleDialog *sd = SimpleDialog::Instance;
		bool cached = sd->changeCameraCinematic;
		sd->changeCameraCinematic = false;
		sd->Show(lower(npc_names(keys[0].npc)), list, pos_of(defaultNpcPoint, go->position() + Vec2(0, 2)),
			[cached] {
				if (SimpleDialog::Instance)
					SimpleDialog::Instance->changeCameraCinematic = cached;
			},
			0, [this](int i) { ChangedPhrase(i); });
		co_await wait_while([] { return SimpleDialog::Instance && SimpleDialog::Instance->IsShowing; });
		if (GameSaveData *d = save_data())
			d->rescued[npc_name()] = true;
		if (SaveLoadManager::Instance)
			SaveLoadManager::Instance->SaveData();
		co_await wait_seconds(0.5f);
		if (canvas()) {
			canvas()->Flash();
			canvas()->ShowMainCanvas();
		}
		sfx("event:/SFX/SurfacesProps/ScreenFlash");
		if (CameraFolow::_camera)
			CameraFolow::_camera->ReturnToFollowMombo();
		co_await wait_seconds(0.2f);
		default_control();
		if (BaseMombo *m = mombo())
			m->canUseController = true;
		destroy(go);
	}
	void ChangedPhrase(int index)
	{
		if (index + 1 >= (int)keys.size() || !SimpleDialog::Instance)
			return;
		const Phrase &next = keys[index + 1];
		if (!tomeShowed && next.npc == 0) {
			tome_show(tomeAnim);
			tomeShowed = true;
			SimpleDialog::Instance->SetWaitForNext(0.8f);
		}
		if (keys[index].npc != next.npc) {
			GameObject *p = next.npc == 0 ? tomePoint : defaultNpcPoint;
			SimpleDialog::Instance->ChangeDialogPositionOnNext(pos_of(p, go->position() + Vec2(0, 2)));
			SimpleDialog::Instance->ChangeTitle(lower(npc_names(next.npc)));
		}
	}
};
#define MQ_LOST(Name)                                                                                                 \
	class Name : public LostNPC {                                                                                     \
	public:                                                                                                           \
		MQ_CLONE(Name)                                                                                                \
	};                                                                                                                \
	MQ_BEHAVIOUR(Name, #Name)
MQ_LOST(LostAlfredo);
MQ_LOST(LostFilomena);
MQ_LOST(LostUrsula);
MQ_LOST(LostAdamastor);
MQ_LOST(LostBarbaVelha);

// TomeOnFreeArea: Thoma in the free rooms, with a tip each time the Mombo talks to him.
class TomeOnFreeArea : public Component {
public:
	Animator *tomeAnim = nullptr;
	std::vector<std::string> keysValidated;
	GameObject *dialogPosition = nullptr, *interactButton = nullptr, *alertIcon = nullptr;
	int indexKey = 0;
	bool isNear = false, dialoging = false, isHided = true;
	MQ_CLONE(TomeOnFreeArea)
	void awake() override
	{
		tomeAnim = ref_field<Animator>("tomeAnim");
		dialogPosition = ref_object_field("dialogPosition");
		interactButton = ref_object_field("interactButton");
		alertIcon = ref_object_field("alertIcon");
	}
	void start() override
	{
		for (const Json &k : field("keys").elements())
			if (k.is_string() && !localization::numbered_keys(k.str()).empty())
				keysValidated.push_back(k.str());
		if (isHided)
			Show();
		ensure_dialog(ref_object_field("simpleDialogObject"));
	}
	void update(float) override
	{
		BaseMombo *m = mombo();
		if (!isHided && isNear && m && m->grounded && !dialoging && input::get_button_down("InteractNPC"))
			ShowDialog();
	}
	void on_trigger_enter(Collider *c) override
	{
		if (isHided || !is_base_mombo(c->go))
			return;
		isNear = true;
		if (!dialoging) {
			interact_control();
			set_go(interactButton, true);
			set_go(alertIcon, false);
		}
	}
	void on_trigger_exit(Collider *c) override
	{
		if (isHided || !is_base_mombo(c->go))
			return;
		isNear = false;
		if (!dialoging) {
			default_control();
			if (SimpleDialog::Instance)
				SimpleDialog::Instance->Close();
		}
		set_go(interactButton, false);
		set_go(alertIcon, true);
	}
	void ShowDialog()
	{
		if (keysValidated.empty() || !SimpleDialog::Instance)
			return;
		dialoging = true;
		set_go(interactButton, false);
		std::string scene = SceneManager::ActiveSceneName();
		GameSaveData *d = save_data();
		int saved = d && d->tomeOnFreeAreaDialogs.count(scene) ? d->tomeOnFreeAreaDialogs[scene] : 0;
		indexKey = Mathf::Clamp(saved, 0, (int)keysValidated.size() - 1);
		std::vector<std::string> phrases = localization::numbered_keys(keysValidated[indexKey]);
		indexKey++;
		if ((int)keysValidated.size() <= indexKey)
			indexKey = 0;
		if (d)
			d->tomeOnFreeAreaDialogs[scene] = indexKey;
		SimpleDialog::Instance->changeCameraPosition = true;
		SimpleDialog::Instance->Show("tome", phrases, pos_of(dialogPosition, go->position() + Vec2(0, 2)), [this] {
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
		if (indexKey > 0) {
			if (isNear) {
				interact_control();
				set_go(interactButton, true);
			} else
				default_control();
		} else {
			default_control();
			Close();
			set_go(alertIcon, false);
		}
	}
	void Close()
	{
		isHided = true;
		tome_hide(tomeAnim);
	}
	void Show()
	{
		isHided = false;
		tome_show(tomeAnim);
		set_go(alertIcon, true);
	}
};
MQ_BEHAVIOUR(TomeOnFreeArea, "TomeOnFreeArea");

// TomeAfterArena: Thoma in a cleared arena, with advice for what the Mombo lacks.
class TomeAfterArena : public Component {
public:
	static TomeAfterArena *Instance;
	Animator *tomeAnim = nullptr;
	GameObject *dialogPosition = nullptr;
	std::string currentKey;
	int currentIndex = 0;
	bool isNear = false, initialized = false, isHided = true;
	MQ_CLONE(TomeAfterArena)
	void awake() override
	{
		Instance = this;
		tomeAnim = ref_field<Animator>("tomeAnim");
		dialogPosition = ref_object_field("dialogPosition");
	}
	void on_destroy() override
	{
		if (Instance == this)
			Instance = nullptr;
	}
	void start() override { Initialize(); }
	std::vector<std::string> key_list() const
	{
		std::vector<std::string> list;
		GameSaveData *d = save_data();
		if (!d)
			return list;
		std::string much = fstring(this, "muchCrystalKey"), noItem = fstring(this, "dontHasItemKey"),
					noUpgrade = fstring(this, "hasFormButNoUpgradeKey"), lives = fstring(this, "only3LifesKey");
		if (!much.empty() && d->totalCrystals >= fint(this, "crystalCount", 5000))
			list.push_back(much);
		// No Alfredo items in this port yet.
		if (!noItem.empty())
			list.push_back(noItem);
		if (!noUpgrade.empty()) {
			bool anyBoss = false;
			for (auto &kv : d->bossKilled)
				anyBoss |= kv.second;
			if (anyBoss)
				list.push_back(noUpgrade);
		}
		int base = God::_god ? God::_god->baseLifeAmount : 0;
		if (!lives.empty() && base + d->upgradeLevels[0] <= 3)
			list.push_back(lives);
		return list;
	}
	void Initialize()
	{
		GameSaveData *d = save_data();
		std::string scene = SceneManager::ActiveSceneName();
		bool cleared = d && d->levels.count(scene) && d->levels[scene].clearedArena;
		if (BaseSceneManager::_baseSceneManager && BaseSceneManager::_baseSceneManager->_thisSceneSavedData.clearedArena)
			cleared = true;
		bool npc = God::_god && God::_god->enterInSceneWay == God::NPC;
		if (cleared && !npc && !key_list().empty()) {
			if (isHided)
				Show();
			ensure_dialog(ref_object_field("simpleDialogObject"));
		} else {
			go->set_active(false);
		}
	}
	void on_trigger_enter(Collider *) override
	{
		isNear = true;
		ShowDialog();
	}
	void on_trigger_exit(Collider *) override
	{
		isNear = false;
		if (SimpleDialog::Instance)
			SimpleDialog::Instance->Close();
	}
	void ShowDialog()
	{
		if (!initialized) {
			initialized = true;
			std::vector<std::string> list = key_list();
			if (list.empty())
				currentKey.clear();
			else if (list.size() > 1) {
				currentKey = list[currentIndex];
				currentIndex = (currentIndex + 1) % (int)list.size();
			} else {
				currentKey = list[0];
				currentIndex = 0;
			}
		}
		if (!currentKey.empty() && SimpleDialog::Instance)
			SimpleDialog::Instance->SimpleShow(currentKey, pos_of(dialogPosition, go->position() + Vec2(0, 2)));
	}
	void Show()
	{
		go->set_active(true);
		isHided = false;
		tome_show(tomeAnim);
	}
};
TomeAfterArena *TomeAfterArena::Instance = nullptr;
MQ_BEHAVIOUR(TomeAfterArena, "TomeAfterArena");

// ================================================================================================= arenas

// ArenaPortal: opens where a wave's enemies come in, lets them out one by one, and closes.
class ArenaPortal : public Component {
public:
	struct Spawn {
		float delay = 0;
		int enemyType = 0;
	};
	float direction = 0, startDelay = 0;
	Vec2 spawnPosition;
	std::vector<Spawn> spawnSequence;
	std::vector<GameObject *> enemyArray;
	Animator *_anim = nullptr;
	bool spawn = false, set = false;
	MQ_CLONE(ArenaPortal)
	void awake() override { _anim = ref_field<Animator>("_anim"); }
	void start() override { SetPortalProprietires(); }
	void SetPortalProprietires()
	{
		go->set_position(spawnPosition);
		if (direction == 1) {
			Vec3 s = go->local_scale;
			s.x *= -1;
			go->set_local_scale(s);
		}
	}
	Co PortalStance()
	{
		for (const Spawn &s : spawnSequence) {
			spawn = false;
			if (_anim)
				_anim->play("SpawningEnemy");
			co_await wait_until([this] { return spawn; });
			GameObject *prefab = s.enemyType >= 0 && s.enemyType < (int)enemyArray.size() ? enemyArray[s.enemyType] : nullptr;
			if (GameObject *g = instantiate(prefab, spawnPosition))
				if (BaseEnemy *e = g->get<BaseEnemy>()) {
					e->Blink();
					if (direction == 1)
						e->Flip();
				}
			co_await wait_seconds(s.delay);
		}
		if (_anim)
			_anim->play("PortalClosing");
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "StartSpawnEnemy") {
			start_coroutine(this, PortalStance());
			return true;
		}
		if (name == "SpawnTrue") {
			spawn = true;
			return true;
		}
		if (name == "DestryIt") {
			destroy(go);
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(ArenaPortal, "ArenaPortal");

// Arena: the room's scene manager. Touching the corrupted totem seals the exits and brings the waves of its
// ArenaData; when all are down the totem is purified (it teleports from then on) and the room is a checkpoint.
class Arena : public BaseSceneManager {
public:
	struct Portal {
		float direction = 0, startDelay = 0;
		Vec2 spawnPosition;
		std::vector<ArenaPortal::Spawn> spawnSequence;
	};
	std::vector<std::vector<Portal>> waves;
	std::vector<int> enemyInEachWave;
	std::vector<GameObject *> enemyArray, createdEvilBlocks;
	GameObject *portalPrefab = nullptr, *evilBlock = nullptr, *teleporte = nullptr;
	bool isActive = false;
	int doorOffset = 0, deadEnemies = 0, enemiesSpawnedByOtherEnemy = 0;
	MQ_CLONE(Arena)
	void awake() override
	{
		BaseSceneManager::awake();
		portalPrefab = ref_object_field("portalPrefab");
		evilBlock = ref_object_field("evilBlock");
		if (Component *t = ref_field<Component>("_teleporte"))
			teleporte = t->go;
		doorOffset = fint(this, "doorOffset");
		enemiesSpawnedByOtherEnemy = fint(this, "enemiesSpawnedByOtherEnemy");
		SetArenaData();
	}
	void start() override
	{
		BaseSceneManager::start();
		if (God::_god && God::_god->enterInSceneWay == God::NPC) {
			if (teleporte)
				teleporte->send("ActivateArena");
		} else if (_thisSceneSavedData.clearedArena && teleporte) {
			teleporte->send("ClearedArena");
		}
	}
	void SetArenaData()
	{
		const Json &obj = fscriptable(this, "_arenaDataObj");
		for (const Json &e : obj["enemyArray"].elements())
			enemyArray.push_back(ref_object(e));
		std::string text = obj["_JSON_Data"].is_string() ? obj["_JSON_Data"].str() : std::string();
		Json data = Json::parse(text.data(), text.size());
		int num = 0;
		waves.clear();
		enemyInEachWave.clear();
		for (const Json &w : data["waves"].elements()) {
			std::vector<Portal> portals;
			for (const Json &p : w["portals"].elements()) {
				Portal po;
				po.direction = p["direction"].f();
				po.startDelay = p["startDelay"].f();
				po.spawnPosition = jvec2(p["spawnPosition"]);
				for (const Json &s : p["spawnSequence"].elements()) {
					po.spawnSequence.push_back({ s["delay"].f(), s["enemyType"].i() });
					num++;
				}
				portals.push_back(std::move(po));
			}
			waves.push_back(std::move(portals));
			enemyInEachWave.push_back(num);
		}
		maxSceneCombo = num + enemiesSpawnedByOtherEnemy;
	}
	void CollideWithCorrutedTeleport() { start_coroutine(this, StartWaves()); }
	Co StartWaves()
	{
		co_await wait_fixed();
		sfx("event:/SFX/Arena/ArenaTotemOn");
		for (Exit *e : _exits) {
			if (!e)
				continue;
			GameObject *b = instantiate(evilBlock);
			if (!b)
				continue;
			createdEvilBlocks.push_back(b);
			Vec2 p = exit_object(e)->position();
			Vec2 off = p.x < 0 ? Vec2((float)(3 - doorOffset), 0) : Vec2((float)(-3 + doorOffset), 0);
			b->set_position(p + off);
		}
		shake_screen(1);
		isActive = true;
		// The fight is played on a still camera between the closing blocks.
		if (CameraFolow::_camera && createdEvilBlocks.size() >= 2) {
			float x0 = 1e9f, x1 = -1e9f;
			for (GameObject *b : createdEvilBlocks) {
				x0 = std::min(x0, b->position().x);
				x1 = std::max(x1, b->position().x);
			}
			CameraFolow::_camera->LockX((x0 + x1) / 2);
		}
		co_await wait_seconds(1);
		float lastTimer = 0;
		for (size_t j = 0; j < waves.size(); j++) {
			for (const Portal &p : waves[j]) {
				float seconds = p.startDelay - lastTimer;
				lastTimer = p.startDelay;
				co_await wait_seconds(seconds);
				if (GameObject *g = instantiate(portalPrefab))
					if (ArenaPortal *ap = g->get<ArenaPortal>()) {
						ap->direction = p.direction;
						ap->startDelay = p.startDelay;
						ap->spawnPosition = p.spawnPosition;
						ap->spawnSequence = p.spawnSequence;
						ap->enemyArray = enemyArray;
						ap->SetPortalProprietires();
						ap->set = true;
					}
				sfx("event:/SFX/Arena/ArenaPortalsOpen");
			}
			while (enemyInEachWave[j] > deadEnemies)
				co_await wait_seconds(0.5f);
		}
		while (deadEnemies < maxSceneCombo)
			co_await wait_seconds(0.1f);
		sceneChanging = true;
		co_await wait_seconds(1);
		if (CameraFolow::_camera)
			CameraFolow::_camera->xLocked = false;
		std::string scene = GetSceneName();
		GameSaveData *d = save_data();
		if (d && !_thisSceneSavedData.clearedArena)
			d->unlockedTeleport[scene] = true;
		_thisSceneSavedData.clearedArena = true;
		if (d)
			d->checkPointScene = scene;
		if (canvas())
			canvas()->MarkedCheckpoint();
		if (MomboManager::Instance && MomboManager::Instance->collectedMomboComboCoinInThisLevel && d) {
			d->totalCoins++;
			MomboManager::Instance->collectedMomboComboCoinInThisLevel = false;
		}
		SaveSceneData();
		if (teleporte)
			teleporte->send("ClearArena");
		if (TomeAfterArena::Instance)
			TomeAfterArena::Instance->Initialize();
	}
	void DeleteEvilBlocks()
	{
		if (God::_god && God::_god->enterInSceneWay == God::NPC)
			start_coroutine(this, [](Arena *self) -> Co {
				if (BaseMombo *m = mombo())
					m->canUseController = false;
				sfx("event:/SFX/SurfacesProps/ScreenFlash");
				co_await wait_seconds(0.2f);
				self->LoadSceneDirectly("OPouso");
			}(this));
		for (GameObject *b : createdEvilBlocks)
			destroy(b);
		createdEvilBlocks.clear();
		sceneChanging = false;
	}
	void EnemyDeath() override { deadEnemies++; }
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "CollideWithCorrutedTeleport") {
			CollideWithCorrutedTeleport();
			return true;
		}
		if (name == "DeleteEvilBlocks") {
			DeleteEvilBlocks();
			return true;
		}
		return BaseSceneManager::message(name, arg);
	}
	static Arena *current() { return dynamic_cast<Arena *>(BaseSceneManager::_baseSceneManager); }
};
MQ_BEHAVIOUR(Arena, "Arena");

// FirstArenaTuto: Thoma at the first arena, warning about the corrupted totem, and once it's purified showing how
// it takes the Mombo to the village and back.
class FirstArenaTuto : public Component {
public:
	Animator *anim = nullptr;
	GameObject *textBox = nullptr, *arenaTeleporte = nullptr;
	Text *tomeText = nullptr;
	MQ_CLONE(FirstArenaTuto)
	void awake() override
	{
		anim = ref_field<Animator>("anim");
		textBox = ref_object_field("textBox");
		tomeText = ref_field<Text>("tomeText");
		if (Component *t = ref_field<Component>("arenaTeleporte"))
			arenaTeleporte = t->go;
	}
	void start() override
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (s && s->_thisSceneSavedData.clearedArena)
			destroy(go);
		else
			start_coroutine(this, TutoArena());
	}
	bool cleared() const
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		return s && s->_thisSceneSavedData.clearedArena;
	}
	Co TutoArena()
	{
		while (mombo_x() < 1.5f)
			co_await next_frame();
		if (anim)
			anim->play("NpcTomeTeleportInverse1");
		co_await wait_seconds(0.5f);
		if (tomeText)
			tomeText->text = localization::get("tomeArena1");
		set_go(textBox, true);
		while (!Arena::current() || !Arena::current()->isActive) {
			co_await next_frame();
			if (mombo_x() > 12)
				co_await BackMombo();
		}
		set_go(textBox, false);
		if (anim)
			anim->play("NpcTomeTeleport1");
		while (!cleared())
			co_await next_frame();
		// Purified: Thoma says the totem goes to the village and back, and keeps the Mombo by it until it's used.
		if (anim)
			anim->play("NpcTomeTeleportInverse1");
		if (tomeText)
			tomeText->text = localization::get("tomeArena2");
		set_go(textBox, true);
		for (;;) {
			if (mombo() && std::fabs(mombo_x() - 8) > 2)
				co_await PositionMombo();
			co_await wait_seconds(0.1f);
		}
	}
	Co PositionMombo()
	{
		ui_control();
		enter_cinematic();
		if (BaseMombo *m = mombo())
			m->canUseController = false;
		while (mombo() && std::fabs(mombo_x() - 8) > 1) {
			steer_mombo(8);
			co_await next_frame();
		}
		stop_mombo();
		if (BaseMombo *m = mombo())
			m->canUseController = true;
		if (canvas())
			canvas()->ShowMainCanvas();
		interact_control();
	}
	Co BackMombo()
	{
		ui_control();
		enter_cinematic();
		if (BaseMombo *m = mombo())
			m->canUseController = false;
		while (mombo() && mombo_x() > 10.5f) {
			mombo()->moveLeft = true;
			mombo()->moveRight = false;
			co_await next_frame();
		}
		for (int i = 0; i < 2; i++) {
			if (BaseMombo *m = mombo()) {
				m->moveLeft = false;
				m->moveRight = true;
			}
			co_await next_frame();
		}
		stop_mombo();
		if (BaseMombo *m = mombo())
			m->canUseController = true;
		if (canvas())
			canvas()->ShowMainCanvas();
		default_control();
	}
};
MQ_BEHAVIOUR(FirstArenaTuto, "FirstArenaTuto");

// ================================================================================================= the miniboss

// SpikeMiniBossDinossaur: one of the spikes the Pigosaur shoots in a fan.
class SpikeMiniBossDinossaur : public BaseEnemy {
public:
	float timeToLive = 2, fadeTime = 1;
	Color activeColor, inactiveColor;
	Collider *_collider = nullptr;
	MQ_CLONE(SpikeMiniBossDinossaur)
	void awake() override
	{
		if (read_fields) {
			read_enemy_fields();
			read_fields = false;
		}
		activeColor = fcolor(this, "activeColor", Color(1, 1, 1, 1));
		inactiveColor = fcolor(this, "inactiveColor", Color(1, 1, 1, 0));
		_collider = ref_field<Collider>("_collider");
	}
	void start() override {}
	void SetDirection(float angle, float v, Vec2 pos, float radius, float life, float fade)
	{
		timeToLive = life;
		fadeTime = fade;
		if (_renderer)
			_renderer->color = activeColor;
		go->set_active(true);
		set_enabled(_collider, true);
		stop_all_coroutines(this);
		float a = angle * Mathf::Deg2Rad;
		Vec2 d(std::sin(a), std::cos(a));
		go->set_position(d * radius + pos);
		go->set_local_rotation(-angle - 90);
		if (_rigid)
			_rigid->velocity = d * v;
		start_coroutine(this, LifeCoroutine());
	}
	Co LifeCoroutine()
	{
		float startFadeTime = Time::time() + timeToLive - fadeTime;
		while (startFadeTime > Time::time())
			co_await next_frame();
		float t = 0;
		while (t < 1) {
			t = Mathf::Clamp01(t + Time::deltaTime() / std::max(fadeTime, 0.0001f));
			if (_renderer)
				_renderer->color = Color(lerpf(activeColor.r, inactiveColor.r, t), lerpf(activeColor.g, inactiveColor.g, t),
					lerpf(activeColor.b, inactiveColor.b, t), lerpf(activeColor.a, inactiveColor.a, t));
			if (t < 0.5f)
				set_enabled(_collider, false);
			co_await next_frame();
		}
		go->set_active(false);
	}
};
MQ_BEHAVIOUR(SpikeMiniBossDinossaur, "SpikeMiniBossDinossaur");

class MiniBossSceneController;

// MiniBossDinossaur: the Pigosaur. It fires a fan of spikes, then hops across the room to the far wall, turns, and
// does it again; ten stomps beat it, with a moment after each hit when stomps don't count.
class MiniBossDinossaur : public BaseEnemy {
public:
	enum BossState { stopped, Jumping, Spikes };
	float initialDelay = 3, initalLife = 1, hitTimer = 0, hitSoundDelay = 0;
	int state = stopped;
	Animator *_anim = nullptr;
	Image *lifeBar = nullptr;
	GameObject *lifeCanvas = nullptr, *center = nullptr, *controller = nullptr;
	float jumpForceY = 50, jumpForceX = 10, delayBetweenJump = 1.5f, delayBeforeJumpAttack = 3, delayAfterJumpAttack = 3;
	float wallDistanceToStartAttack = 2, spikeLifeTime = 3, spikeFadeTime = 1, delayBeforeSpikesAttack = 5,
		  delayAfterSpikesAttack = 5, spikeVel = 3, radius = 0.25f;
	int spikesCount = 5;
	std::vector<SpikeMiniBossDinossaur *> spikes;
	bool atack = false;
	MQ_CLONE(MiniBossDinossaur)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		initialDelay = ffloat(this, "initialDelay", 3);
		_anim = ref_field<Animator>("_anim");
		lifeBar = ref_field<Image>("lifeBar");
		lifeCanvas = ref_object_field("lifeCanvas");
		center = ref_object_field("center");
		if (Component *c = ref_field<Component>("bossSceneController"))
			controller = c->go;
		jumpForceY = ffloat(this, "jumpForceY", 50);
		jumpForceX = ffloat(this, "jumpForceX", 10);
		delayBetweenJump = ffloat(this, "delayBetweenJump", 1.5f);
		delayBeforeJumpAttack = ffloat(this, "delayBeforeJumpAttack", 3);
		delayAfterJumpAttack = ffloat(this, "delayAfterJumpAttack", 3);
		wallDistanceToStartAttack = ffloat(this, "wallDistanceToStartAttack", 2);
		spikesCount = fint(this, "spikesCount", 5);
		spikeLifeTime = ffloat(this, "spikeLifeTime", 3);
		spikeFadeTime = ffloat(this, "spikeFadeTime", 1);
		delayBeforeSpikesAttack = ffloat(this, "delayBeforeSpikesAttack", 5);
		delayAfterSpikesAttack = ffloat(this, "delayAfterSpikesAttack", 5);
		spikeVel = ffloat(this, "spikeVel", 3);
		radius = ffloat(this, "radius", 0.25f);
		spikes = fref_list<SpikeMiniBossDinossaur>(this, "spikes");
		state = stopped;
		initalLife = (float)life;
		if (lifeBar)
			lifeBar->fill_amount = (float)life / initalLife;
	}
	void start() override
	{
		start_coroutine(this, BossBehaiviour());
		start_coroutine(this, WallCheck());
	}
	void MomboHit(int d, bool) override
	{
		BaseMombo *m = mombo();
		if (hitTimer > Time::time()) {
			if (m)
				m->EnemyJump(go->position(), size, life, false);
			if (hitSoundDelay < Time::time()) {
				sfx("event:/SFX/Bosses/NoDamageHit");
				hitSoundDelay = Time::time() + 0.25f;
			}
		} else {
			if (m)
				m->EnemyJump(go->position(), size, life, true);
			Damage(d);
			hitTimer = Time::time() + 1;
			hitSoundDelay = Time::time() + 0.25f;
		}
	}
	void Damage(int d) override;
	void Blink() override
	{
		if (_canBlink && _renderer)
			start_coroutine(this, BlinkCoroutine(0.15f));
	}
	void Flip() override
	{
		Vec3 s = go->local_scale;
		s.x *= -1;
		go->set_local_scale(s);
		dir *= -1;
	}
	bool wall_ahead(float dist) const
	{
		if (!wallChecker)
			return false;
		return dist <= 0 ? point_hits(wallChecker->position(), whatIsWall)
						 : (bool)physics::raycast(wallChecker->position(), Vec2((float)dir, 0), dist, whatIsWall);
	}
	Co WallCheck() override
	{
		if (groundChecker)
			wasGrounded = physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround) != nullptr;
		if (!wasGrounded)
			Flip();
		co_await wait_fixed();
		while (alive) {
			if (wall_ahead(0)) {
				if (state == Jumping)
					state = Spikes;
				else if (state == stopped)
					Flip();
			}
			if (groundChecker && point_hits(groundChecker->position(), whatIsGround)) {
				wasGrounded = true;
				if (_rigid)
					_rigid->velocity = Vec2();
			}
			co_await wait_fixed();
		}
	}
	Co BossBehaiviour()
	{
		co_await wait_seconds(initialDelay);
		set_go(lifeCanvas, true);
		while (alive) {
			co_await SpikesAttack();
			if (_rigid)
				_rigid->velocity = Vec2();
			co_await wait_seconds(delayAfterSpikesAttack);
			state = stopped;
			co_await wait_seconds(delayBeforeJumpAttack);
			co_await JumpingAttack();
			if (_rigid)
				_rigid->velocity = Vec2();
			co_await wait_seconds(delayAfterJumpAttack);
			Flip();
			state = stopped;
			co_await wait_seconds(delayBeforeSpikesAttack);
		}
	}
	Co JumpingAttack()
	{
		state = Jumping;
		while (!wall_ahead(wallDistanceToStartAttack) && state == Jumping) {
			sfx("event:/SFX/Bosses/MiniBoss/MiniBossJump");
			if (_rigid)
				_rigid->add_force(Vec2(10 * jumpForceX * (float)dir, 10 * jumpForceY));
			if (_anim)
				_anim->play("Jump", 0, 0);
			co_await wait_seconds(0.5f);
			wasGrounded = false;
			while (!wasGrounded)
				co_await wait_fixed();
			if (_rigid)
				_rigid->velocity = Vec2();
			co_await wait_seconds(delayBetweenJump);
		}
	}
	Co SpikesAttack()
	{
		if (wall_ahead(wallDistanceToStartAttack))
			Flip();
		if (_anim)
			_anim->play("PreAtack", 0, 0);
		atack = false;
		while (!atack)
			co_await next_frame();
		float step = (float)(180 / std::max(spikesCount - 1, 1));
		sfx("event:/SFX/Bosses/MiniBoss/MiniBossSpikes");
		Vec2 c = pos_of(center, go->position());
		for (int i = 0; i < spikesCount && i < (int)spikes.size(); i++)
			if (spikes[i])
				spikes[i]->SetDirection(step * (float)i - 90, spikeVel, c, radius, spikeLifeTime, spikeFadeTime);
		while (atack)
			co_await next_frame();
	}
	bool WaitingDelayHit() override { return hitTimer > Time::time(); }
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "Atack") {
			atack = true;
			return true;
		}
		if (name == "EndAtack") {
			atack = false;
			return true;
		}
		return BaseEnemy::message(name, arg);
	}
};
MQ_BEHAVIOUR(MiniBossDinossaur, "MiniBossDinossaur");

// MiniBossSceneController: the room before the forest. The Nightmare King waits there, taunts the Mombo, and calls
// the Pigosaur; the room is sealed until it falls.
class MiniBossSceneController : public Component {
public:
	static int currentDalogWhenBattleAgain;
	Animator *nightmareKingAnimator = nullptr;
	GameObject *dialogPosition = nullptr, *tome = nullptr;
	MiniBossDinossaur *miniBoss = nullptr;
	std::vector<GameObject *> wallBlocks, bossExplosions;
	int numberOfExplosiions = 10;
	bool dialoging = false;
	MQ_CLONE(MiniBossSceneController)
	void awake() override
	{
		nightmareKingAnimator = ref_field<Animator>("nightmareKingAnimator");
		dialogPosition = ref_object_field("dialogPosition");
		tome = ref_object_field("tome");
		miniBoss = ref_field<MiniBossDinossaur>("miniBoss");
		wallBlocks = fobj_list(this, "wallBlocks");
		bossExplosions = fobj_list(this, "bossExplosions");
		numberOfExplosiions = fint(this, "numberOfExplosiions", 10);
		if (BaseSceneManager::_baseSceneManager && miniBoss)
			BaseSceneManager::_baseSceneManager->AddEnemyInScene(fint(miniBoss, "life", 10));
	}
	GameObject *boss_root() const { return miniBoss && miniBoss->go->parent ? miniBoss->go->parent : (miniBoss ? miniBoss->go : nullptr); }
	void set_blocks(bool on)
	{
		for (GameObject *g : wallBlocks)
			set_go(g, on);
	}
	static bool npc_way() { return God::_god && God::_god->enterInSceneWay == God::NPC; }
	void start() override
	{
		set_go(boss_root(), false);
		set_blocks(false);
		GameSaveData *d = save_data();
		bool killed = d && d->bossKilled["MiniBoss"];
		if (!killed || npc_way()) {
			if (npc_way()) {
				set_blocks(true);
				if (God::_god)
					God::_god->bossTimer = Time::time() - 1;
			}
			start_coroutine(this, WaitingMombo());
		} else if (nightmareKingAnimator) {
			nightmareKingAnimator->go->set_active(false);
		}
	}
	Co WaitingMombo()
	{
		co_await wait_end_of_frame();
		bool isAdamastor = npc_way();
		GameSaveData *d = save_data();
		bool evilKilled = d && d->EvilMomboKilled;
		float bossTimer = God::_god ? God::_god->bossTimer : 0;
		bool againUsed = bossTimer >= Time::time() &&
			(int)localization::numbered_keys("npc_reidospesadelos_miniboss_death").size() <= currentDalogWhenBattleAgain;
		if ((isAdamastor || evilKilled || againUsed) && nightmareKingAnimator)
			nightmareKingAnimator->go->set_active(false);
		if (!isAdamastor)
			while (!mombo() || std::fabs(mombo_x() - go->position().x) > 12)
				co_await next_frame();
		if (AudioManager::Instance)
			AudioManager::Instance->StopMusic();
		ui_control();
		enter_cinematic();
		if (BaseMombo *m = mombo())
			m->canUseController = false;
		if (CameraFolow::_camera)
			CameraFolow::_camera->TargetCamera(camera_size(), Vec2(11, 3.5f));
		sfx("event:/SFX/Bosses/MiniBoss/MiniBossCutscene");
		while (mombo() && std::fabs(mombo_x() - go->position().x) > 6) {
			steer_mombo(go->position().x);
			co_await next_frame();
		}
		stop_mombo();
		if (!isAdamastor && !evilKilled && !againUsed && SimpleDialog::Instance) {
			std::vector<std::string> phrases;
			if (bossTimer < Time::time())
				phrases = localization::numbered_keys("npc_reidospesadelos_miniboss");
			else {
				std::vector<std::string> death = localization::numbered_keys("npc_reidospesadelos_miniboss_death");
				if (currentDalogWhenBattleAgain < (int)death.size())
					phrases.push_back(death[currentDalogWhenBattleAgain++]);
			}
			if (!phrases.empty()) {
				dialoging = true;
				SimpleDialog *sd = SimpleDialog::Instance;
				bool cached = sd->changeCameraCinematic;
				sd->changeCameraCinematic = false;
				sd->Show("nighmareKing", phrases, pos_of(dialogPosition, go->position() + Vec2(0, 3)), [this, cached] {
					if (SimpleDialog::Instance)
						SimpleDialog::Instance->changeCameraCinematic = cached;
					dialoging = false;
				});
				co_await wait_until([this] { return !dialoging; });
			}
		}
		if (God::_god)
			God::_god->bossTimer = Time::time() + 120;
		set_blocks(true);
		set_go(boss_root(), true);
		if (BaseMombo *m = mombo())
			m->invulnerable = true;
		sfx("event:/SFX/Bosses/MiniBoss/MiniBossAppear");
		co_await wait_seconds(1.8f);
		sfx("event:/SFX/Bosses/MiniBoss/MiniBossGrowl");
		co_await wait_seconds(0.2f);
		if (!isAdamastor && !evilKilled && !againUsed) {
			if (nightmareKingAnimator)
				nightmareKingAnimator->play("Teleporting");
			sfx("event:/SFX/Bosses/NightmareKing/TeleportVanish");
		}
		if (AudioManager::Instance)
			AudioManager::Instance->PlayerMusic("MINIBOSS");
		co_await wait_seconds(0.5f);
		if (BaseMombo *m = mombo())
			co_await m->Dash(-1);
		default_control();
		if (BaseMombo *m = mombo()) {
			m->canUseController = true;
			m->invulnerable = false;
		}
		if (canvas())
			canvas()->ShowMainCanvas();
		// The fight is played on a still camera over the whole closed arena (the blocks at x -0.5 and 21.5 fit
		// the screen); it follows the Mombo again once the boss is gone.
		if (CameraFolow::_camera) {
			CameraFolow::_camera->LockX(10.5f);
			CameraFolow::_camera->ReturnToFollowMombo();
		}
		co_await wait_seconds(1.5f);
		if (nightmareKingAnimator)
			nightmareKingAnimator->go->set_active(false);
	}
	void BossKilled(Vec2 at)
	{
		if (BaseSceneManager::_baseSceneManager)
			BaseSceneManager::_baseSceneManager->sceneChanging = true;
		if (GameSaveData *d = save_data())
			d->bossKilled["MiniBoss"] = true;
		start_coroutine(this, Explode(at));
	}
	Co Explode(Vec2 at)
	{
		sfx("event:/SFX/Bosses/BossDeath");
		size_t current = 0;
		for (int i = 0; i < numberOfExplosiions && !bossExplosions.empty(); i++) {
			shake_screen(0.5f);
			if (GameObject *e = bossExplosions[current]) {
				e->set_active(false);
				e->set_active(true);
				e->set_position(at + Vec2(Random::Range(-1.0f, 1.0f), Random::Range(-1.0f, 1.0f)));
			}
			current = (current + 1) % bossExplosions.size();
			co_await wait_realtime(0.35f);
		}
		if (canvas())
			canvas()->Flash();
		sfx("event:/SFX/SurfacesProps/ScreenFlash");
		if (!npc_way())
			set_go(tome, true);
		co_await wait_seconds(0.2f);
		set_blocks(false);
		set_go(boss_root(), false);
		if (CameraFolow::_camera)
			CameraFolow::_camera->xLocked = false;
		sfx("event:/SFX/Bosses/BossDeathOff");
		GameSaveData *d = save_data();
		if (AudioManager::Instance && d)
			AudioManager::Instance->PlayerMusic(map_data::region_name(d->currentRegion));
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		if (npc_way()) {
			if (BaseMombo *m = mombo())
				m->canUseController = false;
			co_await next_frame();
			if (s)
				s->LoadSceneDirectly("OPouso");
			co_return;
		}
		if (MomboManager::Instance && MomboManager::Instance->collectedMomboComboCoinInThisLevel && d) {
			d->totalCoins++;
			MomboManager::Instance->collectedMomboComboCoinInThisLevel = false;
		}
		if (s)
			s->SaveSceneData();
		// A boss room's data isn't written out on its own: the win is.
		if (SaveLoadManager::Instance)
			SaveLoadManager::Instance->SaveData();
		if (s)
			s->sceneChanging = false;
	}
};
int MiniBossSceneController::currentDalogWhenBattleAgain = 0;
MQ_BEHAVIOUR(MiniBossSceneController, "MiniBossSceneController");

void MiniBossDinossaur::Damage(int d)
{
	hitTimer = Time::time() + 0.6f;
	life -= d;
	if (MomboManager::Instance)
		MomboManager::Instance->EnemyComboTrailFx(go->position());
	if (lifeBar)
		lifeBar->fill_amount = (float)life / initalLife;
	if (_canBlink)
		Blink();
	if (life <= 0 && alive) {
		alive = false;
		if (_anim)
			_anim->speed = 0;
		stop_all_coroutines(this);
		set_go(lifeCanvas, false);
		if (_rigid) {
			_rigid->body_type = 1;
			_rigid->velocity = Vec2();
		}
		if (controller)
			if (auto *c = controller->get<MiniBossSceneController>())
				c->BossKilled(pos_of(center, go->position()));
	}
}

// TomeAfterBoss: Thoma after the Pigosaur, telling where the forest leads.
class TomeAfterBoss : public Component {
public:
	Animator *tomeAnim = nullptr;
	GameObject *dialogPosition = nullptr, *tutorialPanel = nullptr;
	std::string currentKey;
	bool isMiniboss = false, isHided = true, dialoging = false;
	MQ_CLONE(TomeAfterBoss)
	void awake() override
	{
		tomeAnim = ref_field<Animator>("tomeAnim");
		dialogPosition = ref_object_field("dialogPosition");
		tutorialPanel = ref_object_field("tutorialPanel");
		isMiniboss = fbool(this, "isMiniboss");
	}
	void start() override
	{
		set_go(tutorialPanel, false);
		GameSaveData *d = save_data();
		std::string boss = fstring(this, "bossKilled");
		bool killed = d && d->bossKilled.count(boss) && d->bossKilled[boss];
		// Only the miniboss's talk is in this port (the region bosses come later).
		int region = fint(this, "region");
		std::string key = region == 0 ? "tome_AfterFirstMiniboss" : region == 4 ? "tome_AfterDesertMiniboss" : "";
		if (killed && isMiniboss && !key.empty() && !d->DialogUsed(key)) {
			currentKey = key;
			start_coroutine(this, ShowingDialog());
		} else {
			go->set_active(false);
		}
	}
	Co ShowingDialog()
	{
		dialoging = true;
		if (BaseMombo *m = mombo()) {
			m->canUseController = false;
			stop_mombo();
		}
		if (isHided) {
			isHided = false;
			tome_show(tomeAnim);
			co_await wait_seconds(0.5f);
		}
		std::vector<std::string> phrases = localization::numbered_keys(currentKey);
		if (phrases.empty() || !SimpleDialog::Instance) {
			EndDialog();
			co_return;
		}
		Vec2 dp = pos_of(dialogPosition, go->position() + Vec2(0, 2));
		if (CameraFolow::_camera)
			CameraFolow::_camera->TargetCamera(camera_size(), dp + Vec2(1, -1));
		if (GameSaveData *d = save_data())
			d->AddDialogUsed(currentKey);
		co_await AdjustMomboPosition();
		SimpleDialog::Instance->Show("tome", phrases, dp, [this] { EndDialog(); });
	}
	Co AdjustMomboPosition()
	{
		if (BaseMombo *m = mombo()) {
			m->canUseController = false;
			m->_normalizeHorizontalSpeed = 1;
		}
		float target = go->position().x + 1.75f;
		while (mombo() && std::fabs(mombo_x() - target) > 0.1f) {
			steer_mombo(target);
			co_await next_frame();
		}
		if (BaseMombo *m = mombo()) {
			m->moveRight = false;
			m->moveLeft = true;
		}
		co_await next_frame();
		stop_mombo();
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
		default_control();
		if (SaveLoadManager::Instance)
			SaveLoadManager::Instance->SaveData();
		isHided = true;
		tome_hide(tomeAnim);
	}
};
MQ_BEHAVIOUR(TomeAfterBoss, "TomeAfterBoss");

} // namespace mq
