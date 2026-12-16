// The Intro scene: Mombo running through an endless strip of scenery while the story plays.
// SceneControllerIntro, SceneObjectIntro, MomboManagerIntro, MomboIntro and ShakeEffect.
#include "scripts.h"

namespace mq {

class MomboIntro;

// ------------------------------------------------------------------------------------------------- ShakeEffect

class ShakeEffect : public Component {
public:
	static ShakeEffect *_shake;
	float shakeStrength = 0.1f, shakeDecay = 0.005f;
	float shake_intensity = 0;
	Vec3 originPosition;
	uint32_t running = 0;
	MQ_CLONE(ShakeEffect)
	void awake() override
	{
		shakeStrength = ffloat(this, "shakeStrength", 0.1f);
		shakeDecay = ffloat(this, "shakeDecay", 0.005f);
	}
	void start() override
	{
		_shake = this;
		originPosition = go->local_pos;
	}
	void on_destroy() override
	{
		if (_shake == this)
			_shake = nullptr;
	}
	Co ShakeIt()
	{
		while (shake_intensity > 0) {
			Vec2 r = random_inside_circle() * shake_intensity;
			Vec3 v(originPosition.x + r.x, originPosition.y + r.y, go->local_pos.z);
			go->set_local_position({ std::round(v.x * 32) / 32, std::round(v.y * 32) / 32, go->local_pos.z });
			shake_intensity -= shakeDecay;
			co_await next_frame();
		}
		// ShakingStopped: back onto the parent.
		go->set_local_position({ 0, 0, go->local_pos.z });
		go->set_local_rotation(0);
	}
	void Shake() { ShakeForce(1); }
	void ShakeForce(float force)
	{
		originPosition = go->local_pos;
		shake_intensity = shakeStrength * force;
		if (running)
			stop_coroutine(running);
		running = start_coroutine(this, ShakeIt());
	}
};
ShakeEffect *ShakeEffect::_shake = nullptr;
MQ_BEHAVIOUR(ShakeEffect, "ShakeEffect");

void shake_screen(float force)
{
	if (ShakeEffect::_shake)
		ShakeEffect::_shake->ShakeForce(force);
}

// ------------------------------------------------------------------------------------------------- scenery

class SceneObjectIntro : public Component {
public:
	Tilemap *tileMap = nullptr;
	int offsetX = 0;
	MQ_CLONE(SceneObjectIntro)
	void awake() override
	{
		tileMap = ref_field<Tilemap>("tileMap");
		offsetX = fint(this, "offsetX");
	}
	// STETilemap.MapBounds: the tiles' local bounds.
	Rect map_bounds() const { return tileMap ? tileMap->local_bounds : Rect {}; }
	float PositionEnd_X() const { return go->position().x + map_bounds().x1 - (float)offsetX; }
	float PositionStart_X() const { return go->position().x + map_bounds().x0 - (float)offsetX; }
};
MQ_BEHAVIOUR(SceneObjectIntro, "SceneObjectIntro");

class MomboManagerIntro;

class SceneControllerIntro : public Component {
public:
	MomboManagerIntro *momboManager = nullptr;
	GameObject *momboTarget = nullptr;
	std::vector<GameObject *> scenePrefabs, scenePrefabs_Back, cameraSky;
	std::vector<SceneObjectIntro *> scenesActive, scenesActive_Back;
	float distanceToSpawn = 15, distanceToDestroy = 16;
	int currentIndex = 0, currentIndex_Back = 0;
	bool waitUpdate = false;
	MQ_CLONE(SceneControllerIntro)
	void awake() override
	{
		momboManager = ref_field<MomboManagerIntro>("momboManager");
		scenePrefabs = fobj_list(this, "scenePrefabs");
		scenePrefabs_Back = fobj_list(this, "scenePrefabs_Back");
		cameraSky = fobj_list(this, "cameraSky");
		distanceToSpawn = ffloat(this, "distanceToSpawn", 15);
		distanceToDestroy = ffloat(this, "distanceToDestroy", 16);
	}
	void start() override;
	void update(float) override;
	static SceneObjectIntro *scene_of(GameObject *g) { return g ? g->get<SceneObjectIntro>() : nullptr; }
	static void erase(std::vector<SceneObjectIntro *> &v, SceneObjectIntro *s) { v.erase(std::remove(v.begin(), v.end(), s), v.end()); }
	void ChangeSkyScene(int index, Color color) { start_coroutine(this, ChangingScene(index, color)); }
	Co ChangingScene(int index, Color color)
	{
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->Flash();
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/ScreenFlash");
		co_await wait_seconds(0.2f);
		for (GameObject *g : cameraSky)
			if (g)
				g->set_active(false);
		if (index >= 0 && index < (int)cameraSky.size() && cameraSky[index])
			cameraSky[index]->set_active(true);
		if (Camera *c = Camera::main())
			c->background = color;
	}
	bool message(const std::string &name, const Json *arg) override
	{
		if (name == "ChangeSkyScene" && arg) {
			ChangeSkyScene((*arg)["index"].i(), fcolor((*arg)["color"]));
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(SceneControllerIntro, "SceneControllerIntro");

// ------------------------------------------------------------------------------------------------- MomboManagerIntro

class MomboManagerIntro : public Component {
public:
	static MomboManagerIntro *Instance;
	std::vector<GameObject *> stoneFx;
	float borderLeft = 1.5f, borderRight = 23.5f;
	MomboIntro *mombo = nullptr;
	GameObject *jumpFx = nullptr, *hitFx = nullptr, *landingFx = nullptr, *landingImpactFx = nullptr, *dashFx = nullptr,
			   *doubleJumpFx = nullptr, *wallJumpFx = nullptr, *wallStomp = nullptr, *walkFX = nullptr, *momboTrailFx = nullptr;
	std::vector<Animator *> walkPoolFX;
	float walkTimeInterval = 0.75f, walkDistanceInterval = 0.5f;
	int currentWalkFx = 0, lastWalkFxAnimationRnd = 0, currentStoneFx = 0;
	GameObject *wallChecker = nullptr, *groundCheck = nullptr, *spriteObject = nullptr;
	Animator *anim = nullptr;
	SpriteRenderer *_renderer = nullptr;
	uint32_t whatIsGround = 0, whatIsWall = 0, objectsLayerMask = 0;
	bool waitingStomp = false, waitingDash = false;
	MQ_CLONE(MomboManagerIntro)

	void awake() override
	{
		Instance = this;
		stoneFx = fobj_list(this, "stoneFx");
		borderLeft = ffloat(this, "borderLeft", 1.5f);
		borderRight = ffloat(this, "borderRight", 23.5f);
		mombo = ref_field<MomboIntro>("mombo");
		jumpFx = ref_object_field("jumpFx");
		hitFx = ref_object_field("hitFx");
		landingFx = ref_object_field("landingFx");
		landingImpactFx = ref_object_field("landingImpactFx");
		dashFx = ref_object_field("dashFx");
		doubleJumpFx = ref_object_field("doubleJumpFx");
		wallJumpFx = ref_object_field("wallJumpFx");
		wallStomp = ref_object_field("wallStomp");
		walkFX = ref_object_field("walkFX");
		momboTrailFx = ref_object_field("momboTrailFx");
		walkPoolFX = fref_list<Animator>(this, "walkPoolFX");
		walkTimeInterval = ffloat(this, "walkTimeInterval", 0.75f);
		walkDistanceInterval = ffloat(this, "walkDistanceInterval", 0.5f);
		wallChecker = ref_object_field("wallChecker");
		groundCheck = ref_object_field("groundCheck");
		spriteObject = ref_object_field("spriteObject");
		anim = ref_field<Animator>("anim");
		_renderer = ref_field<SpriteRenderer>("_renderer");
		whatIsGround = fmask(this, "whatIsGround");
		whatIsWall = fmask(this, "whatIsWall");
		objectsLayerMask = fmask(this, "objectsLayerMask");
	}
	void on_destroy() override
	{
		if (Instance == this)
			Instance = nullptr;
	}
	void start() override;

	Vec2 mombo_pos() const;
	static void replay(GameObject *fx, Vec2 at)
	{
		if (!fx)
			return;
		fx->set_active(false);
		fx->set_position(at);
		fx->set_active(true);
	}
	void BrakeStoneFx(Vec2 pos)
	{
		if (stoneFx.empty())
			return;
		replay(stoneFx[currentStoneFx], pos);
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/Mombo/MomboBasic/Break");
		currentStoneFx = (currentStoneFx + 1) % (int)stoneFx.size();
		if (GameInputManager::Instance)
			GameInputManager::Instance->Vibrate(1, 0.1f);
	}
	void SetWalkFx();
	void JumpFx() { replay(jumpFx, mombo_pos()); }
	void DashFx() { replay(dashFx, mombo_pos()); }
	void DoubleJumpFx() { replay(doubleJumpFx, mombo_pos()); }
	void LandingFx() { replay(landingFx, mombo_pos()); }
	void LandingImpactFx() { replay(landingImpactFx, mombo_pos()); }
	void ShakeFx() { shake_screen(1); }
	void WallJumpFx(int dir)
	{
		if (!wallJumpFx)
			return;
		wallJumpFx->set_active(false);
		wallJumpFx->set_local_scale({ (float)-dir, 1, 1 });
		wallJumpFx->set_position(mombo_pos());
		wallJumpFx->set_active(true);
	}
	void WallStompFx(int dir)
	{
		if (!wallStomp)
			return;
		wallStomp->set_active(false);
		wallStomp->set_local_scale({ (float)-dir, 1, 1 });
		wallStomp->set_position(mombo_pos());
		wallStomp->set_active(true);
	}
	void HitAnEnemy(Vec2, int type, bool addHit)
	{
		if (!addHit || !hitFx)
			return;
		hitFx->set_position(mombo_pos());
		hitFx->set_active(true);
		if (Animator *a = hitFx->get<Animator>())
			a->play("HitFx_" + std::to_string(type), 0, 0);
	}
	void Jump();
	void Stomp();
	void Dash();
	void OnEndStomp() { waitingStomp = false; }
	void OnEndGroundStomp() { waitingStomp = false; }
	void OnEndDash() { waitingDash = false; }
	bool message(const std::string &name, const Json *) override
	{
		if (name == "Jump") { Jump(); return true; }
		if (name == "Stomp") { Stomp(); return true; }
		if (name == "Dash") { Dash(); return true; }
		if (name == "ShakeFx") { ShakeFx(); return true; }
		return false;
	}
};
MomboManagerIntro *MomboManagerIntro::Instance = nullptr;
MQ_BEHAVIOUR(MomboManagerIntro, "MomboManagerIntro");

// ------------------------------------------------------------------------------------------------- MomboIntro

class MomboIntro : public Component {
public:
	enum MomboState { Moving, WallSliding, VineSliding, SecondAbility, Gliding, QuickSand };
	MomboManagerIntro *momboMnager = nullptr;
	// MomboVariables
	float jumpForce = 0, vineSlidingVel = 0, maxSpeed = 0, acel = 0, desacel = 0, initialGravityScale = 1, dobleJumpForce = 0,
		  enemyJumpForce = 0, maxFallSpeed = 0, velYWallJump = 0, stompDelay = 0, wallSlideVelY = 0, wallJumpTimer = 0,
		  wallStompTimer = 0, groundStompTimer = 0, invulnerableAfterHitedTime = 0;
	Vec2 wallJumpForce, wallStompForce, groundStopForce;
	Vec3 groundRadius;

	Animator *anim = nullptr;
	Rigidbody2D *_rigidbody = nullptr;
	uint32_t objectsLayerMask = 0;
	GameObject *momboTrailFx = nullptr;
	MomboState _momboState = Moving;
	bool canApplyVelocity = false, _isFacingRight = true;
	bool moveLeft = false, moveRight = false, doubleJumped = false, pressingJumpBt = false, stomped = false, wallJumping = false;
	bool isDashing = false, isGliding = false, usedSecondHability = false, canStillJump = false, pressingDashButton = false;
	bool grudWall = false, grounded = true, wasGrounded = false, referenceSetted = false, shootAnimationEnded = false;
	float lastEnemyHitTimer = 0, jumpTimer = 0, preDash = 0, preJump = 0, posJump = 0, highestHeight = 0;
	float currentWalljumpTimer = 0, wallSlideTimer = 0, currentDashTimer = 0, stompSpamTimer = 0;
	int _normalizeHorizontalSpeed = 0, wallSlideDirection = 0, lookingDirection = 1;
	float velMultiplyer = 1, velAditive = 0;
	Vec2 lastWalkPosition;
	float lastWalkTime = 0;
	MQ_CLONE(MomboIntro)

	Vec2 &vel() { return _rigidbody->velocity; }
	Vec2 pos() const { return go->position(); }
	float now() const { return Time::time(); }

	void awake() override
	{
		momboMnager = ref_field<MomboManagerIntro>("momboMnager");
		anim = ref_field<Animator>("anim");
		_rigidbody = go->get<Rigidbody2D>();
		_isFacingRight = fbool(this, "_isFacingRight", true);
		canApplyVelocity = fbool(this, "canApplyVelocity", false);
		velMultiplyer = ffloat(this, "velMultiplyer", 1);
	}
	void start() override
	{
		SetAllReferences(false);
		canApplyVelocity = true;
		ResetJumpsBehaviours();
	}

	void SetAllReferences(bool force)
	{
		if (referenceSetted && !force)
			return;
		referenceSetted = true;
		const Json &v = fscriptable(this, "_momboVariables");
		jumpForce = v["jumpForce"].f();
		vineSlidingVel = v["vineSlidingVel"].f();
		maxSpeed = v["maxSpeed"].f();
		acel = v["acel"].f();
		desacel = v["desacel"].f();
		initialGravityScale = v["initialGravityScale"].f(1);
		dobleJumpForce = v["dobleJumpForce"].f();
		enemyJumpForce = v["enemyJumpForce"].f();
		maxFallSpeed = v["maxFallSpeed"].f();
		velYWallJump = v["velYWallJump"].f();
		wallJumpForce = jvec2(v["wallJumpForce"]);
		stompDelay = v["stompDelay"].f();
		wallSlideVelY = v["wallSlideVelY"].f();
		wallJumpTimer = v["wallJumpTimer"].f();
		wallStompTimer = v["wallStompTimer"].f();
		groundStompTimer = v["groundStompTimer"].f();
		groundRadius = jvec3(v["groundRadius"]);
		wallStompForce = jvec2(v["wallStompForce"]);
		groundStopForce = jvec2(v["groundStopForce"]);
		invulnerableAfterHitedTime = v["invulnerableAfterHitedTime"].f();
		if (momboMnager) {
			anim = momboMnager->anim ? momboMnager->anim : anim;
			objectsLayerMask = momboMnager->objectsLayerMask;
			momboTrailFx = momboMnager->momboTrailFx;
		}
	}

	void play(const char *state, int layer = -1, float t = -1)
	{
		if (anim)
			anim->play(state, layer, t);
	}
	void set_bool(const char *p, bool b)
	{
		if (anim)
			anim->set_bool(p, b);
	}
	AudioManager *audio() const { return AudioManager::Instance; }

	void SetWalkFx()
	{
		if (now() - lastWalkTime > momboMnager->walkTimeInterval || distance(lastWalkPosition, pos()) > momboMnager->walkDistanceInterval) {
			lastWalkTime = now();
			lastWalkPosition = pos();
			momboMnager->SetWalkFx();
		}
	}

	void fixed_update(float) override
	{
		if (!_rigidbody || !momboMnager)
			return;
		if (canApplyVelocity && _momboState != VineSliding && (velMultiplyer != 0 || _momboState != WallSliding))
			Move();
		wasGrounded = grounded;
		lookingDirection = _isFacingRight ? 1 : -1;
		Vec2 gc = momboMnager->groundCheck ? momboMnager->groundCheck->position() : pos();
		grounded = physics::overlap_area(gc, gc + Vec2(groundRadius.x * lookingDirection, groundRadius.y), momboMnager->whatIsGround) &&
			vel().y < 1;
		Vec2 wc = momboMnager->wallChecker ? momboMnager->wallChecker->position() : pos();
		bool flag = physics::overlap_area(wc, wc + Vec2(lookingDirection * 0.05f, -0.05f), momboMnager->whatIsWall) != nullptr;
		float dt = Time::fixedDeltaTime();
		if (_momboState == Moving) {
			if (canApplyVelocity) {
				float add = _normalizeHorizontalSpeed != 0 ? velAditive : velAditive * 0.5f;
				Vec2 b(maxSpeed * ((float)_normalizeHorizontalSpeed + add) * velMultiplyer, vel().y);
				vel() = lerp(vel(), b, dt * (_normalizeHorizontalSpeed != 0 ? acel : desacel));
			}
			if (grounded) {
				if (!wasGrounded) {
					if (stomped) {
						momboMnager->LandingImpactFx();
						momboMnager->ShakeFx();
						if (audio())
							audio()->PlayStompLandingFx();
						CheckInteractableObjects(2);
						momboMnager->OnEndStomp();
					} else {
						if (audio()) {
							audio()->SetMomboHeightVolume(highestHeight - pos().y);
							audio()->PlayLandingFx();
						}
						momboMnager->LandingFx();
						CheckInteractableObjects(0);
					}
					highestHeight = 0;
					ResetJumpsBehaviours();
					if (preJump > now()) {
						preJump = 0;
						start_coroutine(this, Jump());
					}
					if (preDash > now()) {
						preDash = 0;
						start_coroutine(this, Dash(_isFacingRight ? 1 : -1));
					}
					set_bool("Sliding", false);
				} else {
					posJump = now() + 0.1f;
				}
				if (std::fabs(vel().x) > 0.1f)
					SetWalkFx();
			} else if (momboMnager->walkFX) {
				momboMnager->walkFX->set_active(false);
			}
			if (flag && ((moveRight && _isFacingRight) || (moveLeft && !_isFacingRight)) && !stomped) {
				if (preDash > now()) {
					preDash = 0;
					start_coroutine(this, WallDash());
				} else if (!grounded && vel().y < velYWallJump && SaveLoadManager::Instance && SaveLoadManager::Instance->loadedData.wallJump &&
					velMultiplyer != 0 && !isGliding) {
					_momboState = WallSliding;
					stomped = false;
					set_bool("Sliding", true);
					wallSlideTimer = now() + 0.2f;
					wallSlideDirection = _isFacingRight ? -1 : 1;
					_rigidbody->gravity_scale = 0;
					vel() = Vec2((float)-wallSlideDirection, 0);
					play("Sliding", 0, 0);
					if (momboMnager->walkFX)
						momboMnager->walkFX->set_active(false);
					if (audio())
						audio()->PlayMomboWallStick();
					ResetJumpsBehaviours();
				}
			}
			if (vel().y < -maxFallSpeed)
				vel().y = -maxFallSpeed;
			else if (highestHeight < pos().y)
				highestHeight = pos().y;
		} else if (_momboState == WallSliding) {
			if (velMultiplyer != 0) {
				if (canApplyVelocity) {
					Move();
					vel() = lerp(vel(), Vec2((float)-wallSlideDirection, wallSlideVelY * velMultiplyer), dt * 2);
				}
				if ((moveRight && wallSlideDirection == -1 && flag && !grounded) ||
					(moveLeft && wallSlideDirection == 1 && flag && !grounded && !stomped)) {
					wallSlideTimer = now() + 0.05f;
				} else {
					_rigidbody->gravity_scale = initialGravityScale;
					_momboState = Moving;
					if (audio())
						audio()->PlayGenericFx("event:/SFX/Mombo/MomboBasic/StickRelease");
					set_bool("Sliding", false);
					CheckInteractableObjects(0);
				}
			} else {
				_rigidbody->gravity_scale = 0;
				vel() = Vec2((float)-wallSlideDirection, 0);
				wallSlideTimer = now() + 0.25f;
			}
		} else if (_momboState == QuickSand) {
			Vec2 b(maxSpeed * ((float)_normalizeHorizontalSpeed + velAditive) * velMultiplyer * 0.2f, vel().y);
			vel() = lerp(vel(), b, dt * acel);
		}
		if (anim) {
			anim->set_bool("Grounded", grounded);
			anim->set_float("Speed", std::fabs(vel().x));
			anim->set_float("VelY", vel().y);
		}
	}

	void Flip()
	{
		_isFacingRight = !_isFacingRight;
		Vec3 s = go->local_scale;
		s.x *= -1;
		go->set_local_scale(s);
	}

	void Move()
	{
		if (moveRight) {
			_normalizeHorizontalSpeed = 1;
			if (!_isFacingRight)
				Flip();
		} else if (moveLeft) {
			_normalizeHorizontalSpeed = -1;
			if (_isFacingRight)
				Flip();
		} else {
			_normalizeHorizontalSpeed = 0;
		}
	}

	bool GroundStomp()
	{
		ResetJumpsBehaviours();
		vel() = Vec2(0, groundStopForce.y);
		play("StompRolling", 0, 0);
		CheckInteractableObjects(2);
		momboMnager->ShakeFx();
		if (audio())
			audio()->PlayStompLandingFx();
		momboMnager->LandingImpactFx();
		momboMnager->OnEndGroundStomp();
		return true;
	}

	Co Dash(int dir_)
	{
		isDashing = true;
		float dir = (float)dir_;
		canApplyVelocity = false;
		ResetJumpsBehaviours();
		vel() = Vec2(groundStopForce.x * dir * (1 + velAditive * 0.75f * go->local_scale.x), groundStopForce.y);
		play("JumpFlipping", 0, 0);
		if (audio())
			audio()->PlayGroundStomp();
		momboMnager->LandingImpactFx();
		currentDashTimer = groundStompTimer;
		while (currentDashTimer > 0 && !stomped && _momboState == Moving) {
			float num = (groundStopForce.x - maxSpeed) / groundStompTimer * Time::fixedDeltaTime() * (1 - velAditive);
			currentDashTimer -= Time::fixedDeltaTime();
			vel().x -= num * dir;
			if (std::fabs(vel().x) < 2)
				currentDashTimer = 0;
			co_await wait_fixed();
		}
		isDashing = false;
		canApplyVelocity = true;
		momboMnager->OnEndDash();
	}

	void SetTrailActive(bool b)
	{
		if (momboTrailFx)
			momboTrailFx->set_active(b);
	}

	void PressedJumpButton()
	{
		if (pressingJumpBt)
			return;
		preJump = now() + 0.1f;
		pressingJumpBt = true;
		start_coroutine(this, Jump());
	}

	bool PressStompButton()
	{
		if (wallSlideTimer < now()) {
			if (!grounded && posJump < now()) {
				if (!stomped)
					return AirStomp();
			} else if (grounded) {
				return GroundStomp();
			}
			return false;
		}
		return AirStomp();
	}

	void PressedDashButton()
	{
		if (pressingDashButton)
			return;
		preDash = now() + 0.05f;
		pressingDashButton = true;
		if (wallSlideTimer < now()) {
			if (grounded)
				start_coroutine(this, Dash(_isFacingRight ? 1 : -1));
		} else {
			start_coroutine(this, WallDash());
		}
	}

	Co Jump(bool isRejump = false)
	{
		if (_momboState == Moving) {
			if (!canApplyVelocity && !wallJumping && !isDashing)
				co_return;
			if (grounded || posJump > now()) {
				posJump = 0;
				if (!isRejump) {
					play("Jumping");
					if (momboMnager->walkFX)
						momboMnager->walkFX->set_active(false);
					momboMnager->JumpFx();
					if (audio())
						audio()->PlayMomboJump();
					jumpTimer = now() + 0.2f;
					vel().y = jumpForce;
				}
				canStillJump = true;
				while (jumpTimer > now() && pressingJumpBt && _momboState == Moving && canStillJump) {
					stomped = false;
					float t = jumpTimer - now();
					vel().y = jumpForce + 8 * t * t;
					co_await wait_seconds(Time::fixedDeltaTime());
				}
			} else if (wallSlideTimer > now()) {
				stomped = false;
				start_coroutine(this, WallJump());
			} else if (!doubleJumped) {
				stomped = false;
				doubleJumped = true;
				_rigidbody->gravity_scale = initialGravityScale;
				play("JumpFlipping");
				momboMnager->DoubleJumpFx();
				if (audio())
					audio()->PlayMomboDoubleJump();
				vel().y = dobleJumpForce;
			}
		} else if (_momboState == WallSliding) {
			start_coroutine(this, WallJump());
		} else if (_momboState == VineSliding) {
			_momboState = Moving;
			_rigidbody->gravity_scale = initialGravityScale;
			vel().y = dobleJumpForce;
			vel().x += 12.0f * lookingDirection;
			play("JumpFalling");
		} else if (_momboState == QuickSand) {
			go->set_position(pos() + Vec2(0, 0.2f));
		}
	}

	bool AirStomp()
	{
		if (grudWall)
			return false;
		if (lastEnemyHitTimer > now()) {
			vel().y = enemyJumpForce * 1.5f;
			return false;
		}
		_momboState = Moving;
		_rigidbody->gravity_scale = initialGravityScale;
		jumpTimer = 0;
		stomped = true;
		currentWalljumpTimer = 0;
		momboMnager->DashFx();
		if (audio())
			audio()->PlayStomp();
		play("StompRolling", 0, 0);
		vel().y = -maxFallSpeed;
		return true;
	}

	void GenericJump(float force)
	{
		vel().y = force * (stomped ? 1.5f : 1.0f);
		_rigidbody->gravity_scale = initialGravityScale;
		ResetJumpsBehaviours();
		play("Jumping");
	}

	Co WallDash()
	{
		canApplyVelocity = false;
		wallJumping = true;
		if (_momboState == WallSliding)
			_momboState = Moving;
		ResetJumpsBehaviours();
		wallSlideTimer = 0;
		_normalizeHorizontalSpeed = wallSlideDirection;
		_rigidbody->gravity_scale = initialGravityScale;
		momboMnager->WallStompFx(wallSlideDirection);
		if (audio())
			audio()->PlayWallStomp();
		vel() = Vec2(wallStompForce.x * wallSlideDirection * (1 - velAditive * 0.75f * go->local_scale.x), wallStompForce.y);
		int num = _isFacingRight ? 1 : -1;
		Vec2 wc = momboMnager->wallChecker ? momboMnager->wallChecker->position() : pos();
		if (physics::raycast(wc, Vec2((float)num, 0), 0.05f, momboMnager->whatIsGround))
			Flip();
		play("JumpFlipping", 0, 0);
		currentDashTimer = wallStompTimer;
		float factorX = (wallStompForce.x - maxSpeed) / wallStompTimer * Time::fixedDeltaTime() * 0.5f;
		while (currentDashTimer > 0 && !grounded && !stomped && _momboState == Moving) {
			currentDashTimer -= Time::fixedDeltaTime();
			vel().x -= factorX * _normalizeHorizontalSpeed;
			if (std::fabs(vel().x) < 5)
				currentDashTimer = 0;
			co_await wait_fixed();
		}
		if (_momboState != WallSliding)
			wallJumping = false;
		if (!stomped && !doubleJumped && !wallJumping && !isGliding && _momboState != VineSliding && !grounded)
			play("Jumping");
		canApplyVelocity = true;
		momboMnager->OnEndDash();
	}

	Co WallJump()
	{
		wallJumping = true;
		if (_momboState == WallSliding)
			_momboState = Moving;
		set_bool("Sliding", false);
		ResetJumpsBehaviours();
		wallSlideTimer = 0;
		_normalizeHorizontalSpeed = wallSlideDirection;
		_rigidbody->gravity_scale = initialGravityScale;
		Flip();
		play("Jumping");
		currentWalljumpTimer = wallJumpTimer;
		momboMnager->WallJumpFx(wallSlideDirection);
		if (audio())
			audio()->PlayWallJump();
		float factorX = (wallJumpForce.x - maxSpeed) / wallJumpTimer * Time::fixedDeltaTime();
		canStillJump = true;
		jumpTimer = now() + 0.2f;
		vel() = Vec2(wallJumpForce.x * wallSlideDirection * 3, jumpForce);
		while (jumpTimer > now() && pressingJumpBt && _momboState == Moving && canStillJump) {
			float t = jumpTimer - now();
			vel().y = jumpForce + 15 * t * t;
			vel().x += factorX * _normalizeHorizontalSpeed;
			co_await wait_seconds(Time::fixedDeltaTime());
		}
		wallJumping = false;
		canApplyVelocity = true;
	}

	void ResetMomboStats()
	{
		go->set_active(true);
		_momboState = Moving;
		grudWall = doubleJumped = grounded = wasGrounded = moveLeft = moveRight = stomped = isDashing = isGliding = usedSecondHability = false;
		velAditive = 0;
		canApplyVelocity = true;
		vel() = Vec2();
		_normalizeHorizontalSpeed = 0;
		_rigidbody->gravity_scale = initialGravityScale;
		play("NoneFx", 1, 0);
	}

	// IInteractableObject.CollideWithMombo on whatever is under Mombo's feet.
	void CheckInteractableObjects(int stp)
	{
		Vec2 off(0.35f, 0);
		Vec2 gc = momboMnager->groundCheck ? momboMnager->groundCheck->position() : pos();
		RaycastHit a = physics::raycast(pos() - off, Vec2(0, -1), 0.25f, objectsLayerMask);
		RaycastHit b = physics::raycast(gc + off, Vec2(0, -1), 0.25f, objectsLayerMask);
		Json arg = Json::of((double)stp);
		if (a && b && a.object() == b.object()) {
			a.object()->send("CollideWithMombo", &arg);
		} else if (a || b) {
			if (a)
				a.object()->send("CollideWithMombo", &arg);
			if (b)
				b.object()->send("CollideWithMombo", &arg);
		} else {
			stompSpamTimer = now() + stompDelay;
		}
	}

	void ResetJumpsBehaviours()
	{
		doubleJumped = false;
		stomped = false;
		usedSecondHability = false;
	}

	bool message(const std::string &name, const Json *) override
	{
		if (name == "AnimationShootEnd") {
			shootAnimationEnded = true;
			return true;
		}
		if (name == "ShootAnimation") {
			shootAnimationEnded = false;
			play("Shoot");
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(MomboIntro, "MomboIntro");

// ------------------------------------------------------------------------------------------------- definitions needing MomboIntro

Vec2 MomboManagerIntro::mombo_pos() const { return mombo ? mombo->pos() : go->position(); }

void MomboManagerIntro::start()
{
	if (mombo)
		mombo->moveRight = true;
}

void MomboManagerIntro::SetWalkFx()
{
	if (walkPoolFX.empty() || !mombo)
		return;
	Animator *w = walkPoolFX[currentWalkFx];
	if (w) {
		w->go->set_active(false);
		w->go->set_position(mombo->pos() + Vec2(0, -0.05f));
		w->go->set_local_scale({ (float)mombo->lookingDirection, 1, 1 });
		w->go->set_active(true);
		int num;
		do
			num = Random::Range(1, 5);
		while (num == lastWalkFxAnimationRnd);
		lastWalkFxAnimationRnd = num;
		w->play("Walk_" + std::to_string(num));
	}
	currentWalkFx = (currentWalkFx + 1) % (int)walkPoolFX.size();
}

void MomboManagerIntro::Jump()
{
	if (mombo)
		mombo->PressedJumpButton();
}

void MomboManagerIntro::Stomp()
{
	waitingStomp = true;
	if (mombo && !mombo->stomped)
		mombo->PressStompButton();
}

void MomboManagerIntro::Dash()
{
	if (mombo && !mombo->isDashing) {
		waitingDash = true;
		mombo->pressingDashButton = false;
		mombo->PressedDashButton();
	}
}

void SceneControllerIntro::start()
{
	if (momboManager && momboManager->mombo)
		momboTarget = momboManager->mombo->go;
	for (GameObject *g : scenePrefabs)
		if (g)
			g->set_active(false);
	if (!scenePrefabs.empty() && scenePrefabs[0]) {
		scenePrefabs[0]->set_active(true);
		scenesActive.push_back(scene_of(scenePrefabs[0]));
		currentIndex = 1 % (int)scenePrefabs.size();
	}
	for (GameObject *g : scenePrefabs_Back)
		if (g)
			g->set_active(false);
	if (!scenePrefabs_Back.empty() && scenePrefabs_Back[0]) {
		scenePrefabs_Back[0]->set_active(true);
		scenesActive_Back.push_back(scene_of(scenePrefabs_Back[0]));
		currentIndex_Back = 1 % (int)scenePrefabs_Back.size();
	}
}

void SceneControllerIntro::update(float)
{
	if (waitUpdate) {
		waitUpdate = false;
		return;
	}
	if (!momboTarget || scenesActive.empty() || !scenesActive.back())
		return;
	float mx = momboTarget->position().x;
	if (std::fabs(mx - scenesActive.back()->PositionEnd_X()) <= distanceToSpawn) {
		GameObject *next = scenePrefabs[currentIndex];
		next->set_position(Vec3(scenesActive.back()->PositionEnd_X(), 0, 0));
		next->set_active(false);
		next->set_active(true);
		SceneObjectIntro *s = scene_of(next);
		erase(scenesActive, s);
		scenesActive.push_back(s);
		Vec2 p = s->go->position();
		p.x -= s->map_bounds().x0;
		s->go->set_position(p);
		currentIndex = (currentIndex + 1) % (int)scenePrefabs.size();
		waitUpdate = true;
	}
	if (scenesActive.size() > 1 && mx > scenesActive[0]->PositionEnd_X() &&
		std::fabs(scenesActive[0]->PositionEnd_X() - mx) >= distanceToDestroy) {
		scenesActive[0]->go->set_active(false);
		scenesActive.erase(scenesActive.begin());
	}
	if (scenesActive_Back.empty() || !scenesActive_Back.back())
		return;
	if (std::fabs(mx - scenesActive_Back.back()->PositionEnd_X()) <= distanceToSpawn) {
		GameObject *next = scenePrefabs_Back[currentIndex_Back];
		SceneObjectIntro *last = scenesActive_Back.back();
		next->set_position(Vec3(last->PositionEnd_X(), last->go->position().y, 0));
		next->set_active(false);
		next->set_active(true);
		SceneObjectIntro *s = scene_of(next);
		erase(scenesActive_Back, s);
		scenesActive_Back.push_back(s);
		s->go->set_active(false);
		Vec2 p = s->go->position();
		p.x -= s->map_bounds().x0;
		s->go->set_position(p);
		s->go->set_active(true);
		currentIndex_Back = (currentIndex_Back + 1) % (int)scenePrefabs_Back.size();
	}
	if (scenesActive_Back.size() > 1 && mx > scenesActive_Back[0]->PositionEnd_X() &&
		std::fabs(mx - scenesActive_Back[0]->PositionEnd_X()) >= distanceToDestroy) {
		scenesActive_Back[0]->go->set_active(false);
		scenesActive_Back.erase(scenesActive_Back.begin());
	}
}

} // namespace mq

namespace mq {
GameObject *intro_mombo_object()
{
	if (MomboManagerIntro::Instance && MomboManagerIntro::Instance->mombo)
		return MomboManagerIntro::Instance->mombo->go;
	return nullptr;
}

// ------------------------------------------------------------------------------------------------- IntroScreenManager

// The story stills before the tutorial: one image and line per press of confirm, then Lair_Tuto1.
class IntroScreenManager : public Component {
public:
	std::vector<GameObject *> imageSequence;
	std::vector<std::string> localizedTextKey;
	Text *textIntro = nullptr;
	GameObject *confirmButton = nullptr, *finalText = nullptr;
	Animator *_anim = nullptr;
	int currentImage = 0;
	bool clicked = false;
	MQ_CLONE(IntroScreenManager)
	void awake() override
	{
		imageSequence = fobj_list(this, "imageSequence");
		const Json &keys = field("localizedTextKey");
		if (keys.is_array())
			for (size_t i = 0; i < keys.size(); i++)
				localizedTextKey.push_back(keys[i].str());
		textIntro = ref_field<Text>("textIntro");
		confirmButton = ref_object_field("confirmButton");
		finalText = ref_object_field("finalText");
		_anim = ref_field<Animator>("_anim");
	}
	void start() override
	{
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->HideMainCanvas();
		start_coroutine(this, TellStory());
	}
	Co TellStory()
	{
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		for (currentImage = 0; currentImage < (int)imageSequence.size(); currentImage++) {
			if (_anim)
				_anim->play("Enter", 0, 0);
			if (textIntro && currentImage < (int)localizedTextKey.size())
				textIntro->text = localization::get(localizedTextKey[currentImage]);
			if (confirmButton)
				confirmButton->set_active(true);
			if (imageSequence[currentImage])
				imageSequence[currentImage]->set_active(true);
			if (AudioManager::Instance) {
				AudioManager::Instance->PlayGenericFx("event:/SFX/Cutscenes/Intro0" + std::to_string(currentImage + 1));
				if (currentImage == 0)
					AudioManager::Instance->PlayerMusic("INTRONIGHT");
				if (currentImage == 2)
					AudioManager::Instance->PlayerMusic("INTROLAIR");
			}
			co_await wait_seconds(1);
			clicked = false;
			co_await wait_until([this] { return clicked; });
			if (imageSequence[currentImage])
				imageSequence[currentImage]->set_active(false);
		}
		if (_anim)
			_anim->play("Exit");
		co_await wait_seconds(1.2f);
		if (AudioManager::Instance)
			AudioManager::Instance->PlayGenericFx("event:/SFX/Cutscenes/Intro06");
		if (finalText)
			finalText->set_active(true);
		if (confirmButton)
			confirmButton->set_active(false);
		co_await wait_seconds(1);
		clicked = false;
		if (confirmButton)
			confirmButton->set_active(true);
		co_await wait_until([this] { return clicked; });
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->FadeIn();
		co_await wait_seconds(0.4f);
		if (finalText)
			finalText->set_active(false);
		if (GameInputManager::Instance)
			GameInputManager::Instance->DefaultController();
		request_scene("Lair_Tuto1");
	}
	void update(float) override
	{
		if (input::get_button_down("UIConfirm"))
			clicked = true;
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "ConfirmButton") {
			clicked = true;
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(IntroScreenManager, "IntroScreenManager");

} // namespace mq
