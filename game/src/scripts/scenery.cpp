// Scenery behaviours: parallax, clouds, leaves, birds, animators that sleep off screen, and Mombo detectors.
#include "scripts.h"

namespace mq {

bool is_base_mombo(const GameObject *g)
{
	static const char *const kinds[] = { "BaseMombo", "MomboController", "FireMomboController", "LeafMomboController",
		"RockMomboController", "EletricMomboController", "EvilMomboController" };
	if (!g)
		return false;
	for (auto &c : g->components)
		for (const char *k : kinds)
			if (c->type == k)
				return true;
	return false;
}

// Renderer.isVisible: its bounds overlap the main camera's view.
static bool visible(const GameObject *g)
{
	Camera *cam = Camera::main();
	if (!cam || !g)
		return true;
	Renderer *r = g->get<Renderer>();
	if (!r)
		return true;
	return r->bounds().overlaps(cam->view_rect());
}

// OnBecameVisible / OnBecameInvisible, raised by watching visibility each frame.
struct VisibilityWatch {
	bool known = false, was = false;
	// 1 became visible, -1 became invisible, 0 unchanged.
	int step(const GameObject *g)
	{
		bool v = visible(g);
		int r = known && v != was ? (v ? 1 : -1) : 0;
		known = true;
		was = v;
		return r;
	}
};

// ------------------------------------------------------------------------------------------------- ParalaxFx

class ParalaxFx : public Component {
public:
	float paralaxFactor = 0;
	Vec2 offset, startPosition, startCameraPosition;
	bool lockX = false, lockY = false, initialSceneBG = false;
	MQ_CLONE(ParalaxFx)
	void awake() override
	{
		paralaxFactor = ffloat(this, "paralaxFactor");
		offset = fvec2(this, "offset");
		lockX = fbool(this, "lockX");
		lockY = fbool(this, "lockY");
		initialSceneBG = fbool(this, "initialSceneBG");
		startPosition = go->position() + offset;
	}
	void start() override
	{
		if (CameraFolow::_camera)
			startCameraPosition = CameraFolow::_camera->go->position();
	}
	void on_enable() override
	{
		startPosition = go->position() + offset;
		if (initialSceneBG && CameraFolow::_camera)
			startCameraPosition = CameraFolow::_camera->go->position();
	}
	void late_update(float) override
	{
		CameraFolow *cam = CameraFolow::_camera;
		if (!cam)
			return;
		Vec2 d = cam->go->position() - (initialSceneBG ? startCameraPosition : cam->cameraStartPosition);
		go->set_position(startPosition + Vec2(d.x * (lockX ? 1 : paralaxFactor), d.y * (lockY ? 1 : paralaxFactor)));
	}
};
MQ_BEHAVIOUR(ParalaxFx, "ParalaxFx");

// ------------------------------------------------------------------------------------------------- Clowds

class Clowds : public Component {
public:
	float vel = 0;
	Rigidbody2D *_rigid = nullptr;
	SpriteRenderer *_renderer = nullptr;
	MQ_CLONE(Clowds)
	void awake() override
	{
		vel = ffloat(this, "vel");
		_rigid = ref_field<Rigidbody2D>("_rigid");
		_renderer = ref_field<SpriteRenderer>("_renderer");
	}
	void start() override
	{
		if (_rigid)
			_rigid->velocity = { vel, 0 };
		start_coroutine(this, CheckPosition());
	}
	Co CheckPosition()
	{
		for (;;) {
			co_await wait_seconds(1);
			BaseSceneManager *bsm = BaseSceneManager::_baseSceneManager;
			if (!bsm || !bsm->tileMap || !_renderer)
				continue;
			float w = _renderer->bounds().size().x, maxx = bsm->tileMap->local_bounds.x1;
			Vec2 p = go->position();
			if (vel < 0) {
				if (p.x + w < 0)
					go->set_position(Vec2(maxx + w, p.y));
			} else if (p.x > w + maxx) {
				go->set_position(Vec2(-w, p.y));
			}
		}
	}
};
MQ_BEHAVIOUR(Clowds, "Clowds");

// ------------------------------------------------------------------------------------------------- Leaf

class Leaf : public Component {
public:
	Rigidbody2D *_rigid = nullptr;
	Animator *_anim = nullptr;
	int frameRate = 0;
	VisibilityWatch watch;
	MQ_CLONE(Leaf)
	void awake() override
	{
		_rigid = ref_field<Rigidbody2D>("_rigid");
		_anim = ref_field<Animator>("_anim");
	}
	void start() override
	{
		if (_anim)
			_anim->play("ML_Leaf" + std::to_string(Random::Range(1, 4)), 0, 0);
		SetVelocity();
	}
	void on_enable() override { RestartPosition(); }
	void SetVelocity()
	{
		if (_rigid)
			_rigid->velocity = { -(float)Random::Range(3, 7), -Random::Range(0.5f, 1.5f) };
	}
	void RestartPosition()
	{
		Camera *cam = Camera::main();
		if (!cam)
			return;
		// ScreenToWorldPoint of a point just right of the screen at a random height.
		Vec2 sp(1280 * Random::Range(1.05f, 1.3f), (float)Random::Range(0, 720));
		go->set_position(cam->screen_to_world().apply(sp));
		SetVelocity();
	}
	void update(float) override
	{
		if (++frameRate >= 10) {
			frameRate = 0;
			Camera *cam = Camera::main();
			if (cam) {
				Vec2 c = cam->go->position(), p = go->position();
				if (p.y < c.y - cam->ortho_size || p.x < c.x - cam->ortho_size * 2)
					RestartPosition();
			}
		}
		if (int v = watch.step(go); v && _anim)
			set_enabled(_anim, v > 0);
	}
};
MQ_BEHAVIOUR(Leaf, "Leaf");

// ------------------------------------------------------------------------------------------------- Bird

class Bird : public Component {
public:
	Animator *_anim = nullptr;
	float _vel = 2;
	bool flying = false;
	int dir = 1;
	VisibilityWatch watch;
	MQ_CLONE(Bird)
	void awake() override
	{
		_anim = ref_field<Animator>("_anim");
		_vel = ffloat(this, "_vel", 2);
	}
	void on_trigger_enter(Collider *c) override
	{
		if (flying || !is_base_mombo(c->go))
			return;
		flying = true;
		dir = c->go->position().x > go->position().x ? 1 : -1;
		go->set_local_scale({ (float)dir, 1, 1 });
		if (_anim)
			_anim->play("BirdFly");
	}
	void update(float dt) override
	{
		if (flying)
			translate(go, Vec2(-dir * _vel * dt, _vel * dt));
		if (watch.step(go) < 0 && flying)
			go->set_active(false);
	}
};
MQ_BEHAVIOUR(Bird, "Bird");

// ------------------------------------------------------------------------------------------------- DesactiveAnimator

class DesactiveAnimator : public Component {
public:
	Animator *_anim = nullptr;
	VisibilityWatch watch;
	MQ_CLONE(DesactiveAnimator)
	void awake() override { _anim = ref_field<Animator>("_anim"); }
	void update(float) override
	{
		if (int v = watch.step(go); v && _anim)
			set_enabled(_anim, v > 0);
	}
};
MQ_BEHAVIOUR(DesactiveAnimator, "DesactiveAnimator");

// ------------------------------------------------------------------------------------------------- DetectMombo

class DetectMombo : public Component {
public:
	MQ_CLONE(DetectMombo)
	void on_trigger_enter(Collider *c) override
	{
		if (is_base_mombo(c->go))
			invoke_event(this, field("OnEnter"));
	}
	void on_trigger_exit(Collider *c) override
	{
		if (is_base_mombo(c->go))
			invoke_event(this, field("OnExit"));
	}
};
MQ_BEHAVIOUR(DetectMombo, "DetectMombo");

} // namespace mq
