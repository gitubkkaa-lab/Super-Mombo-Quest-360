// CameraFolow: the camera following Mombo inside the scene's limits, panning to NPCs and to targets.
#include "scripts.h"

namespace mq {

GameObject *intro_mombo_object(); // intro.cpp: the running Mombo of the Intro scene

CameraFolow *CameraFolow::_camera = nullptr;

static constexpr float ASPECT = 16.0f / 9.0f; // Screen.width / Screen.height: the Xbox output is 1280x720

// Camera.main.orthographicSize in the levels. The game sets 5.0625 and a phone's 20:9 screen shows 22.5 units
// across; on the 16:9 Xbox the same width (the phone's view, rooms and arenas fitting the screen whole so the camera
// holds still) needs a taller view.
static constexpr float LEVEL_SIZE = 5.0625f * (20.0f / 9.0f) / ASPECT;

static GameObject *mombo_object() { return MomboManager::Instance ? MomboManager::Instance->player() : nullptr; }
static Camera *main_camera() { return Camera::main(); }

static float snap32(float v) { return std::round(v * 32) / 32; }

void CameraFolow::awake()
{
	_camera = this;
	offSetX = ffloat(this, "offSetX");
	minY = ffloat(this, "minY");
	maxY = ffloat(this, "maxY");
	minX = ffloat(this, "minX");
	maxX = ffloat(this, "maxX");
	cameraState = fint(this, "cameraState");
	cameraStartPosition = fvec2(this, "cameraStartPosition");
	offsetIntroScene = fvec2(this, "offsetIntroScene", { 0, 0.1f });
	momboIntro = ref_object_field("momboIntro");
}

void CameraFolow::on_destroy()
{
	if (_camera == this)
		_camera = nullptr;
}

void CameraFolow::start() { start_coroutine(this, Start()); }

Co CameraFolow::Start()
{
	if (cameraState == MomboIntro) {
		if (GameObject *m = intro_mombo_object())
			momboIntro = m;
		else if (mombo_object())
			momboIntro = mombo_object();
		co_return;
	}
	if (!BaseSceneManager::_baseSceneManager)
		co_await wait_until([] { return BaseSceneManager::_baseSceneManager != nullptr; });
	Camera *cam = main_camera();
	if (cam) {
		// The sky behind the level rides on the camera, sized for the game's view: grown with it, it still fills
		// the screen.
		if (!skyScaled) {
			skyScaled = true;
			float k = LEVEL_SIZE / 5.0625f;
			for (GameObject *c : cam->go->children) {
				Vec3 p = c->local_pos, s = c->local_scale;
				c->set_local_position({ p.x * k, p.y * k, p.z });
				c->set_local_scale({ s.x * k, s.y * k, s.z });
			}
		}
	}
	viewSize = LEVEL_SIZE;
	cameraStartPosition = { minX, 0 };
	BaseSceneManager *bsm = BaseSceneManager::_baseSceneManager;
	if (bsm && bsm->tileMap) {
		// The view's edges stop at x -2.5 and the scene's width - 1.5, y -2.5 and its height - 2, as the limits
		// below put them: a room smaller than the wide view would show the void past its tiles. There the view
		// is only as big as the room.
		Rect lb = bsm->tileMap->local_bounds;
		float tall = ((float)(int)lb.y1 + 0.5f) / 2, wide = ((float)(int)lb.x1 + 1 + offSetX) / (2 * ASPECT);
		viewSize = std::max(3.5f, std::min(LEVEL_SIZE, std::min(tall, wide)));
	}
	if (cam)
		cam->ortho_size = viewSize;
	if (bsm && bsm->tileMap) {
		Rect b = bsm->tileMap->local_bounds;
		int sceneWidth = (int)b.x1, sceneHeight = (int)b.y1;
		float screenHeightInUnits = viewSize * 2;
		float screenWidthInUnits = screenHeightInUnits * ASPECT;
		if (screenWidthInUnits > b.size().x - 3)
			minX = (b.size().x - 3) / 2 - 1.5f;
		else
			minX = screenWidthInUnits / 2 - 2.5f - offSetX;
		minY = screenHeightInUnits / 2 - 2.5f;
		maxY = (float)sceneHeight - screenHeightInUnits / 2 - 2;
		maxX = (float)sceneWidth - screenWidthInUnits / 2 - 1.5f;
		cameraStartPosition = { minX, minY };
		hasEdges = true;
		edgeL = minX - screenWidthInUnits / 2;
		edgeR = (float)sceneWidth - 1.5f;
		edgeB = -2.5f;
		edgeT = (float)sceneHeight - 2;
	}
	if (!mombo_object())
		co_await wait_until([] { return mombo_object() != nullptr; });
	SetCameraPosition();
	initialized = true;
}

Vec2 CameraFolow::keep_inside(Vec2 p) const
{
	Camera *cam = main_camera();
	if (!hasEdges || !cam || (BaseSceneManager::_baseSceneManager && BaseSceneManager::_baseSceneManager->isCreditScene))
		return p;
	float hh = cam->ortho_size, hw = hh * ASPECT;
	auto fit = [](float v, float lo, float hi) { return hi < lo ? (lo + hi) / 2 : std::min(std::max(v, lo), hi); };
	return { fit(p.x, edgeL + hw, edgeR - hw), fit(p.y, edgeB + hh, edgeT - hh) };
}

void CameraFolow::late_update(float)
{
	if (cameraState == MomboIntro)
		CameraFolowIntro();
	else if (mombo_object() && cameraWasSet)
		CameraFolowSmooth();
	if (cameraWasSet && cameraState != GoingToMombo) {
		Vec2 p = go->position(), q = keep_inside(p);
		if (q.x != p.x || q.y != p.y)
			go->set_position(q);
	}
}

// Clamps a coordinate to [lo, hi], or lo when the scene is smaller than the screen.
static float clamp_axis(float v, float lo, float hi)
{
	if (hi <= lo || lo > v)
		return lo;
	return hi < v ? hi : v;
}

void CameraFolow::SetCameraPosition()
{
	cameraWasSet = true;
	if (cameraState != FollowMombo || !mombo_object())
		return;
	Vec2 m = mombo_object()->position();
	_x = m.x < 5 ? minX - 1 : maxX + 1;
	_y = clamp_axis(m.y, minY, maxY);
	targetPosition = keep_inside({ snap32(_x), snap32(_y) });
	go->set_position(targetPosition);
}

void CameraFolow::CameraFolowSmooth()
{
	if (cameraState == GoingToMombo)
		return;
	Vec2 cur = go->position();
	if (cameraState == FollowMombo) {
		Vec2 m = mombo_object()->position();
		Vec2 d = m - cur;
		camVel = 6;
		if (xLocked)
			_x = lockedX;
		else if (maxX <= minX || minX > m.x)
			_x = minX;
		else if (maxX < m.x)
			_x = maxX;
		else if (d.x > 1 || d.x < -1)
			_x = m.x;
		_y = clamp_axis(m.y, minY, maxY);
	} else if (cameraState == InteractingNPC) {
		camVel = 6;
		Camera *cam = main_camera();
		_x = NPCPosition.x + (cam ? cam->ortho_size : viewSize) * 2 * ASPECT / 4;
		_y = NPCPosition.y + 2;
	} else if (cameraState == TargetCameraState) {
		camVel = 3;
		_x = Mathf::Clamp(NPCPosition.x, minX, std::max(minX, maxX));
		_y = Mathf::Clamp(NPCPosition.y, minY, std::max(minY, maxY));
		if (_x > maxX)
			_x = maxX;
		if (_y > maxY)
			_y = maxY;
	}
	Vec2 to(_x, _y);
	if ((to - cur).length() < 0.1f)
		return;
	targetPosition = lerp(cur, to, Time::deltaTime() * camVel);
	go->set_position(targetPosition);
}

void CameraFolow::CameraFolowIntro()
{
	if (cameraState == GoingToMombo || !momboIntro)
		return;
	Vec2 m = momboIntro->position();
	camVel = 6;
	_x = m.x;
	_y = clamp_axis(m.y, minY, maxY);
	targetPosition = lerp(go->position(), Vec2(_x + offsetIntroScene.x, _y + offsetIntroScene.y), Time::deltaTime() * camVel);
	go->set_position(targetPosition);
}

void CameraFolow::InteractWithNPC(float size, Vec2 npcPos)
{
	NPCPosition = npcPos;
	cameraState = InteractingNPC;
	start_coroutine(this, CameraPan(size));
}

void CameraFolow::TargetCamera(float size, Vec2 npcPos)
{
	NPCPosition = npcPos;
	cameraState = TargetCameraState;
	start_coroutine(this, CameraPan(size));
}

void CameraFolow::ReturnToFollowMombo()
{
	stop_all_coroutines(this);
	cameraState = FollowMombo;
	start_coroutine(this, CameraPan(viewSize > 0 ? viewSize : LEVEL_SIZE));
}

static void apply_time_scale()
{
	if (God::_god)
		Time::setTimeScale(God::_god->timeMultiplyer * God::_god->gameFrameRate);
}

Co CameraFolow::GoToMombo(Vec2 p, float vel, float timeToStayPaused, float dist)
{
	cameraState = GoingToMombo;
	if (God::_god)
		God::_god->timeMultiplyer = 0.01f;
	apply_time_scale();
	Vec2 cur = go->position();
	Vec2 d = p - cur;
	camVel = vel;
	if (!BaseSceneManager::_baseSceneManager || !BaseSceneManager::_baseSceneManager->isCreditScene) {
		if (maxX <= minX || minX > p.x)
			_x = minX;
		else if (maxX < p.x)
			_x = maxX;
		else if (d.x > 1 || d.x < -1)
			_x = p.x;
	}
	_y = clamp_axis(p.y, minY, maxY);
	while (distance(go->position(), keep_inside(Vec2(_x, _y))) > dist) {
		targetPosition = keep_inside(lerp(go->position(), Vec2(_x, _y), Time::unscaledDeltaTime() * camVel));
		go->set_position(targetPosition);
		co_await next_frame();
	}
	start_coroutine(this, FadeTimeScale(timeToStayPaused));
}

Co CameraFolow::FadeTimeScale(float timeToStayPaused)
{
	float t = 0;
	while (t < 1) {
		t = Mathf::Clamp01(t + 0.05f * (1 / timeToStayPaused));
		if (God::_god)
			God::_god->timeMultiplyer = t;
		apply_time_scale();
		co_await wait_realtime(0.05f);
	}
	if (God::_god)
		God::_god->timeMultiplyer = 1;
	apply_time_scale();
}

Co CameraFolow::CameraPan(float ortoSize)
{
	Camera *cam = main_camera();
	if (!cam)
		co_return;
	// No zoom shows past the level: a pan wider than the room stops at the room's size.
	if (hasEdges && !(BaseSceneManager::_baseSceneManager && BaseSceneManager::_baseSceneManager->isCreditScene))
		ortoSize = std::min(ortoSize, std::max(viewSize, std::min((edgeT - edgeB) / 2, (edgeR - edgeL) / (2 * ASPECT))));
	while (std::fabs(cam->ortho_size - ortoSize) > 0.02f) {
		cam->ortho_size = Mathf::Lerp(cam->ortho_size, ortoSize, Time::deltaTime() * 12);
		co_await next_frame();
	}
	cam->ortho_size = ortoSize;
}

void CameraFolow::ResetStart()
{
	if (initialized) {
		awake();
		start_coroutine(this, Start());
	}
}

MQ_BEHAVIOUR(CameraFolow, "CameraFolow");

} // namespace mq
