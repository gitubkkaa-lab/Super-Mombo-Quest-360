// Enemies and what breaks under the Mombo: BaseEnemy and the tutorial's enemies (EnemyJoaninha, EnemyWorm), the
// death and combo-trail effects, Mushroom, Barrier and CrystalStone.
#include "scripts.h"

namespace mq {

static BaseMombo *mombo() { return MomboManager::Instance ? MomboManager::Instance->_baseMombo : nullptr; }

// Physics2D.Raycast(p, dir, 0, mask): a zero-length cast is a point test.
static bool point_hits(const GameObject *g, uint32_t mask) { return g && physics::overlap_point(g->position(), mask); }

// ------------------------------------------------------------------------------------------------- BaseEnemy

void BaseEnemy::read_enemy_fields()
{
	vel = ffloat(this, "vel");
	life = fint(this, "life", 1);
	size = ffloat(this, "size", 0.5f);
	damage = fint(this, "damage", 1);
	_damageType = fint(this, "_damageType");
	constantCollision = fbool(this, "constantCollision");
	invulnerable = fbool(this, "invulnerable");
	isWallSpikes = fbool(this, "isWallSpikes");
	dir = fint(this, "dir", 1);
	verifyPositionRate = ffloat(this, "verifyPositionRate", 0.1f);
	enemyDeathSprite = fsprite(this, "enemyDeathSprite");
	_rigid = ref_field<Rigidbody2D>("_rigid");
	wallChecker = ref_object_field("wallChecker");
	groundChecker = ref_object_field("groundChecker");
	whatIsWall = fmask(this, "whatIsWall");
	whatIsGround = fmask(this, "whatIsGround");
	_canBlink = fbool(this, "_canBlink");
	_renderer = ref_field<SpriteRenderer>("_renderer");
	_amount = fint(this, "_amount");
	_duration = ffloat(this, "_duration");
	_interval = ffloat(this, "_interval");
}

void BaseEnemy::Blink()
{
	if (_canBlink && _renderer)
		start_coroutine(this, BlinkCoroutine(0));
}

// fade: how much less each flash is than the last (the bosses' flashes fade out).
Co BaseEnemy::BlinkCoroutine(float fade)
{
	float amount = 1;
	for (int i = 0; i < _amount; i++) {
		if (_renderer)
			_renderer->flash = amount;
		co_await wait_seconds(_duration);
		if (_renderer)
			_renderer->flash = 0;
		co_await wait_seconds(_interval);
		amount -= fade;
	}
}

void BaseEnemy::awake()
{
	if (read_fields)
		read_enemy_fields();
	SetVelocity();
	initialLife = life;
	if (BaseSceneManager::_baseSceneManager && _damageType != Spike)
		BaseSceneManager::_baseSceneManager->AddEnemyInScene(initialLife);
}

void BaseEnemy::start()
{
	if (groundChecker && wallChecker)
		start_coroutine(this, WallCheck());
}

void BaseEnemy::Damage(int d)
{
	life -= d;
	if (_canBlink)
		Blink();
	if (MomboManager::Instance)
		MomboManager::Instance->EnemyComboTrailFx(go->position());
	if (life <= 0 && alive)
		Death();
}

void BaseEnemy::Death()
{
	alive = false;
	if (MomboManager::Instance)
		MomboManager::Instance->SetEnemyDeath(go->position(), enemyDeathSprite, dir);
	stop_all_coroutines(this);
	destroy(go);
}

void BaseEnemy::MomboHit(int d, bool)
{
	bool hasDamage = alive;
	Damage(d);
	if (BaseMombo *m = mombo())
		m->EnemyJump(go->position(), size, life, hasDamage);
}

void BaseEnemy::SetVelocity()
{
	if (_rigid)
		_rigid->velocity = { vel * (float)dir, _rigid->velocity.y };
}

void BaseEnemy::Flip()
{
	Vec3 s = go->local_scale;
	s.x *= -1;
	go->set_local_scale(s);
	dir *= -1;
	SetVelocity();
}

Co BaseEnemy::WallCheck()
{
	wasGrounded = point_hits(groundChecker, whatIsGround) ||
		physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround);
	if (!wasGrounded)
		Flip();
	while (alive) {
		if (point_hits(wallChecker, whatIsWall))
			Flip();
		else if (!point_hits(groundChecker, whatIsGround)) {
			if (point_hits(go, whatIsGround))
				Flip();
		} else
			wasGrounded = true;
		co_await wait_seconds(verifyPositionRate);
	}
}

bool BaseEnemy::message(const std::string &name, const Json *arg)
{
	if (name == "MomboHit") {
		MomboHit(arg ? arg->i(1) : 1, false);
		return true;
	}
	return false;
}

MQ_BEHAVIOUR(BaseEnemy, "BaseEnemy");

// ------------------------------------------------------------------------------------------------- EnemyJoaninha

// The ladybug going up and down between two points.
class EnemyJoaninha : public BaseEnemy {
public:
	Vec2 topTargetPosition, bottomTargetPosition;
	float waitTime = 0;
	MQ_CLONE(EnemyJoaninha)
	void awake() override
	{
		read_enemy_fields();
		read_fields = false;
		waitTime = ffloat(this, "waitTime");
		GameObject *top = ref_object_field("topTarget"), *bottom = ref_object_field("bottonTarget");
		topTargetPosition = top ? top->position() : go->position();
		bottomTargetPosition = bottom ? bottom->position() : go->position();
		initialLife = life;
		if (BaseSceneManager::_baseSceneManager)
			BaseSceneManager::_baseSceneManager->AddEnemyInScene(life);
	}
	void start() override
	{
		if (topTargetPosition.y - bottomTargetPosition.y > 0.1f)
			start_coroutine(this, WallCheck());
	}
	void SetVelocity() override
	{
		if (_rigid)
			_rigid->velocity = { 0, vel * (float)dir };
	}
	void Flip() override { dir *= -1; }
	Co WallCheck() override
	{
		SetVelocity();
		for (;;) {
			Vec2 p = go->position();
			bool turn = dir == 1 ? distance(p, topTargetPosition) < 0.5f
								 : distance(p + Vec2(0, 0.5f), bottomTargetPosition) < 0.4f;
			if (turn) {
				dir *= -1;
				if (_rigid)
					_rigid->velocity = {};
				co_await wait_seconds(waitTime);
				SetVelocity();
			}
			co_await wait_seconds(verifyPositionRate);
		}
	}
};
MQ_BEHAVIOUR(EnemyJoaninha, "EnemyJoaninha");

// ------------------------------------------------------------------------------------------------- EnemyWorm

class EnemyWorm : public BaseEnemy {
public:
	MQ_CLONE(EnemyWorm)
	Co WallCheck() override
	{
		wasGrounded = physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround);
		while (alive) {
			if (physics::raycast(wallChecker->position(), Vec2((float)dir, 0), 0.1f, whatIsWall))
				Flip();
			else if (!physics::overlap_circle(groundChecker->position(), 0.1f, whatIsGround)) {
				if (wasGrounded)
					Flip();
			} else
				wasGrounded = true;
			SetVelocity();
			co_await wait_seconds(verifyPositionRate);
		}
	}
};
MQ_BEHAVIOUR(EnemyWorm, "EnemyWorm");

// ------------------------------------------------------------------------------------------------- EnemyDeath

// The dead enemy's sprite tumbling off the screen.
class EnemyDeath : public Component {
public:
	SpriteRenderer *_renderer = nullptr;
	GameObject *spriteObject = nullptr;
	Rigidbody2D *_rigidbody = nullptr;
	Animator *_anim = nullptr;
	float animaFactorCombo = 0.3f, spin = 0;
	MQ_CLONE(EnemyDeath)
	void awake() override
	{
		_renderer = ref_field<SpriteRenderer>("_renderer");
		spriteObject = ref_object_field("spriteObject");
		_rigidbody = ref_field<Rigidbody2D>("_rigidbody");
		_anim = ref_field<Animator>("_anim");
		animaFactorCombo = ffloat(this, "animaFactorCombo", 0.3f);
	}
	void update(float dt) override
	{
		// Rigidbody2D.angularVelocity, which the physics here leaves alone.
		if (spin != 0)
			go->local_rot += spin * dt;
		go->invalidate();
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name != "SetDeathParameters" || !arg)
			return false;
		int combo = (*arg)["combo"].i(), d = (*arg)["dir"].i(1), sprite = (*arg)["sprite"].i(-1);
		go->set_active(false);
		go->set_active(true);
		if (spriteObject)
			spriteObject->set_local_scale({ (float)-d, 1, 1 });
		stop_all_coroutines(this);
		go->set_position(Vec2((*arg)["x"].f(), (*arg)["y"].f()));
		go->local_rot = 0;
		int sign = combo % 2 == 1 ? -1 : 1;
		if (_rigidbody)
			_rigidbody->velocity = { Mathf::Clamp((Random::Range(2.0f, 5.0f) + combo) * sign, -23.0f, 23.0f),
				Mathf::Clamp(Random::Range(3.0f, 6.0f) + combo, -25.0f, 25.0f) };
		spin = (float)std::clamp((40 + combo * 10) * sign, -240, 240);
		if (_renderer && sprite >= 0)
			_renderer->sprite = sprite;
		if (_anim)
			_anim->speed = 0.4f + 0.05f * combo * animaFactorCombo;
		start_coroutine(this, Disable());
		return true;
	}
	Co Disable()
	{
		co_await wait_seconds(2);
		go->set_active(false);
	}
};
MQ_BEHAVIOUR(EnemyDeath, "EnemyDeath");

// ------------------------------------------------------------------------------------------------- CrystalComboTrail

// The spark flying from a hit enemy to the combo bar at the bottom of the screen.
class CrystalComboTrail : public Component {
public:
	Vec2 launch;
	float maxArcHeght = 1, arch = 0, t = 0;
	TrailRenderer *trail = nullptr;
	MQ_CLONE(CrystalComboTrail)
	void awake() override
	{
		maxArcHeght = ffloat(this, "maxArcHeght", 1);
		trail = ref_field<TrailRenderer>("trail");
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name != "SetPosition" || !arg)
			return false;
		arch = Random::Range(-maxArcHeght, maxArcHeght);
		launch = { (*arg)["x"].f(), (*arg)["y"].f() };
		go->set_position(Vec3(launch.x, launch.y, -0.5f));
		t = 0;
		if (trail)
			trail->points.clear();
		go->set_active(true);
		return true;
	}
	void update(float dt) override
	{
		Camera *cam = Camera::main();
		if (!cam)
			return;
		Vec2 target = cam->screen_to_world().apply(Vec2(640, 720)); // the bottom middle of the screen
		t += 2.5f * dt;
		Vec2 control((launch.x + target.x) * 0.5f, (launch.y + target.y) * 0.5f + arch);
		Vec2 p = launch * ((1 - t) * (1 - t)) + control * (2 * t * (1 - t)) + target * (t * t);
		go->set_position(Vec3(p.x, p.y, -0.5f));
		if (distance(target, p) < 0.3f || t >= 1)
			go->set_active(false);
	}
};
MQ_BEHAVIOUR(CrystalComboTrail, "CrystalComboTrail");

// ------------------------------------------------------------------------------------------------- MomboManager pools

void MomboManager::SetEnemyDeath(Vec2 pos, int sprite, int d)
{
	if (!enemyDeathFx.empty()) {
		if (currentEnemyExplosionFx >= (int)enemyDeathFx.size())
			currentEnemyExplosionFx = 0;
		if (GameObject *fx = enemyDeathFx[currentEnemyExplosionFx]) {
			std::string a = "{\"x\":" + std::to_string(pos.x) + ",\"y\":" + std::to_string(pos.y) + ",\"combo\":" +
				std::to_string(currentCombo) + ",\"dir\":" + std::to_string(d) + ",\"sprite\":" + std::to_string(sprite) + "}";
			Json arg = Json::parse(a.data(), a.size());
			fx->send("SetDeathParameters", &arg);
		}
		currentEnemyExplosionFx = (currentEnemyExplosionFx + 1) % (int)enemyDeathFx.size();
	}
	killedEnemiesSequence++;
	if (!BaseSceneManager::_baseSceneManager || !BaseSceneManager::_baseSceneManager->isGhostShip)
		{
			int n = currentCombo + 5;
			// Crystalline Hunger (Filomena): twice the crystals for the basic Mombo.
			if (SaveLoadManager::Instance && SaveLoadManager::Instance->loadedData.GetUpgrade(2) > 0 &&
				SaveLoadManager::Instance->loadedData.activeMombo == 0)
				n *= 2;
			crystalsToReceive += n / 2; // God.IsPremium ? all : half: the game as released gives half
		}
	lastEnemyPos = pos;
	if (BaseSceneManager::_baseSceneManager)
		BaseSceneManager::_baseSceneManager->EnemyDeath();
	miniComboTimer = 0;
	ShakeFx();
}

void MomboManager::EnemyAlert(GameObject *enemy, float enemySize, Vec2 offset)
{
	std::vector<GameObject *> pool = fobj_list(this, "enemyAlertFx");
	if (pool.empty() || !enemy)
		return;
	if (currentEnemyAlert >= (int)pool.size())
		currentEnemyAlert = 0;
	if (GameObject *fx = pool[currentEnemyAlert]) {
		fx->set_active(false);
		fx->set_position(enemy->position() + Vec2(0, enemySize + 0.25f) + offset);
		fx->set_active(true);
	}
	currentEnemyAlert = (currentEnemyAlert + 1) % (int)pool.size();
}

void MomboManager::EnemyComboTrailFx(Vec2 pos)
{
	if (enemyComboTrails.empty())
		return;
	if (currentEnemyTrail >= (int)enemyComboTrails.size())
		currentEnemyTrail = 0;
	if (GameObject *t = enemyComboTrails[currentEnemyTrail]) {
		std::string a = "{\"x\":" + std::to_string(pos.x) + ",\"y\":" + std::to_string(pos.y) + "}";
		Json arg = Json::parse(a.data(), a.size());
		t->send("SetPosition", &arg);
	}
	currentEnemyTrail = (currentEnemyTrail + 1) % (int)enemyComboTrails.size();
}

// ------------------------------------------------------------------------------------------------- Mushroom

// Bounces the Mombo up when it lands on it.
class Mushroom : public Component {
public:
	Animator *_anim = nullptr;
	float jumpForce = 0;
	MQ_CLONE(Mushroom)
	void awake() override
	{
		_anim = go->get<Animator>();
		jumpForce = ffloat(this, "jumpForce");
	}
	static bool falling()
	{
		BaseMombo *m = mombo();
		return m && m->_rigidbody && m->_rigidbody->velocity.y < -1;
	}
	void on_trigger_enter(Collider *c) override
	{
		if (is_base_mombo(c->go) && falling())
			MomboJump();
	}
	void on_trigger_stay(Collider *c) override { on_trigger_enter(c); }
	void on_collision_enter(Collider *c, Vec2) override
	{
		if (is_base_mombo(c->go))
			MomboJump();
	}
	void on_collision_stay(Collider *c, Vec2 n) override { on_collision_enter(c, n); }
	void MomboJump()
	{
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/Mushroom");
		if (BaseMombo *m = mombo())
			m->GenericJump(jumpForce);
		if (_anim)
			_anim->play("MushroomJumping", 0, 0);
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "CollideWithMombo") {
			MomboJump();
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(Mushroom, "Mushroom");

// ------------------------------------------------------------------------------------------------- Barrier, CrystalStone

// A block the stomp (2) or the dash (3) breaks. A stomp from above only breaks it with nothing stacked on it.
class Breakable : public Component {
public:
	uint32_t blockLayer = 0;
	void awake() override { blockLayer = fmask(this, "blockLayer"); }
	virtual void DestroyIt() = 0;
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "DestroyIt") {
			DestroyIt();
			return true;
		}
		if (name != "CollideWithMombo")
			return false;
		int stomp = arg ? arg->i() : 0;
		BaseMombo *m = mombo();
		if (stomp < 2)
			return true;
		if (stomp == 2) {
			if (m)
				m->BrakeBoxJump();
			if (!physics::raycast(go->position() + Vec2(0, 1), Vec2(0, -1), 0.15f, blockLayer))
				DestroyIt();
		} else if (stomp == 3) {
			if (m)
				m->AddDashTimer();
			DestroyIt();
		} else {
			DestroyIt();
		}
		return true;
	}
};

class Barrier : public Breakable {
public:
	MQ_CLONE(Barrier)
	void DestroyIt() override
	{
		if (MomboManager::Instance)
			MomboManager::Instance->BrakeStoneFx(go->position());
		destroy(go);
	}
};
MQ_BEHAVIOUR(Barrier, "Barrier");

class CrystalStone : public Breakable {
public:
	int amountCrystals = 0;
	MQ_CLONE(CrystalStone)
	void awake() override
	{
		Breakable::awake();
		amountCrystals = fint(this, "amountCrystals");
		if (Animator *a = ref_field<Animator>("anim")) {
			a->speed = Random::Range(0.8f, 1.2f);
			a->play("CrystalShine", 0, Random::Range(0.0f, 1.0f));
		}
	}
	void DestroyIt() override
	{
		if (MomboManager::Instance) {
			MomboManager::Instance->BrakeCrystalBlock(amountCrystals, go->position());
			MomboManager::Instance->BrakeStoneFx(go->position());
		}
		destroy(go);
	}
};
MQ_BEHAVIOUR(CrystalStone, "CrystalStone");

// StompBlockDestroyer: the ground stomp's area breaks the sand blocks it touches.
class StompBlockDestroyer : public Component {
public:
	MQ_CLONE(StompBlockDestroyer)
	void on_trigger_enter(Collider *c) override
	{
		if (c->go->tag == "SandBlock")
			c->go->send("DestroyIt");
	}
	void on_trigger_stay(Collider *c) override { on_trigger_enter(c); }
};
MQ_BEHAVIOUR(StompBlockDestroyer, "StompBlockDestroyer");

} // namespace mq
