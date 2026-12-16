// The playable Mombo: MomboManager (its shared objects, effects, lives, crystals and combo) and BaseMombo /
// MomboController (running, jumping, double jump, wall slide and wall jump, dash, wall dash, stomp).
#include "scripts.h"
#include <cstdlib>

namespace mq {

MomboManager *MomboManager::Instance = nullptr;
bool MomboManager::lastsceneDied = false;
bool MomboManager::comboLost = false;

static GameSaveData &save() { return SaveLoadManager::Instance->loadedData; }
static bool have_save() { return SaveLoadManager::Instance != nullptr; }
static AudioManager *audio() { return AudioManager::Instance; }
static BaseSceneManager *bsm() { return BaseSceneManager::_baseSceneManager; }
static float now() { return Time::time(); }
static float fdt() { return Time::fixedDeltaTime(); }

static void apply_time_scale()
{
	if (God::_god)
		Time::setTimeScale(God::_god->timeMultiplyer * God::_god->gameFrameRate);
	else
		Time::setTimeScale(1);
}

// ================================================================================================= MomboManager

void MomboManager::awake()
{
	if (Instance) {
		destroy(go);
		return;
	}
	Instance = this;
	dont_destroy_on_load(go);

	_mombo = ref_field<BaseMombo>("_mombo");
	_fireMombo = ref_field<BaseMombo>("_fireMombo");
	_leafMombo = ref_field<BaseMombo>("_leafMombo");
	_rockMombo = ref_field<BaseMombo>("_rockMombo");
	_eletricMombo = ref_field<BaseMombo>("_eletricMombo");
	_evilMombo = ref_field<BaseMombo>("_evilMombo");
	_baseMombo = ref_field<BaseMombo>("_baseMombo");

	jumpFx = ref_object_field("jumpFx");
	hitFx = ref_object_field("hitFx");
	landingFx = ref_object_field("landingFx");
	landingImpactFx = ref_object_field("landingImpactFx");
	dashFx = ref_object_field("dashFx");
	doubleJumpFx = ref_object_field("doubleJumpFx");
	wallJumpFx = ref_object_field("wallJumpFx");
	wallStomp = ref_object_field("wallStomp");
	deathFx = ref_object_field("deathFx");
	stoneFx = fobj_list(this, "stoneFx");
	collectRewardFx = fobj_list(this, "collectRewardFx");
	crystalPool = fref_list<Component>(this, "crystalPool");
	crystalFx = fref_list<Component>(this, "crystalFx");
	crystalTextFx = fref_list<Component>(this, "_crystalTextFx");
	enemyDeathFx = fobj_list(this, "enemyDeathFx");
	enemyComboTrails = fobj_list(this, "enemyComboTrails");
	_floatingLife = ref_field<Component>("_floatingLife");

	comboCurve = fcurve(this, "comboCurve");
	wallChecker = ref_object_field("wallChecker");
	groundCheck = ref_object_field("groundCheck");
	spriteObject = ref_object_field("spriteObject");
	momboTrailFx = ref_object_field("momboTrailFx");
	walkFX = ref_object_field("walkFX");
	anim = ref_field<Animator>("anim");
	_renderer = ref_field<SpriteRenderer>("_renderer");
	whatIsGround = fmask(this, "whatIsGround");
	whatIsWall = fmask(this, "whatIsWall");
	objectsLayerMask = fmask(this, "objectsLayerMask");
	arenaShield = ref_object_field("arenaShield");
	platineMedalShield = ref_object_field("platineMedalShield");
	magnet = ref_object_field("magnet");
	evilRingExplosion = ref_object_field("evilRingExplosion");
	magicShieldObject = ref_object_field("magicShieldObject");
	cuecaFx = ref_object_field("cuecaFx");
	arenaShieldColorFx = fcolor(this, "arenaShieldColorFx", arenaShieldColorFx);
	adsShieldColorFx = fcolor(this, "adsShieldColorFx", adsShieldColorFx);
	gatunoShortColorFx = fcolor(this, "gatunoShortColorFx", gatunoShortColorFx);
	adsShield = ref_object_field("adsShield");
	stompBlockDestroyer = ref_object_field("stompBlockDestroyer");
	screenColorPanelFx = ref_object_field("screenColorPanelFx");
	screenColorImageFx = ref_field<Image>("screenColorImageFx");
	damageColorFx = fcolor(this, "damageColorFx", damageColorFx);
	walkPoolFX = fref_list<Animator>(this, "walkPoolFX");
	walkTimeInterval = ffloat(this, "walkTimeInterval", 0.75f);
	walkDistanceInterval = ffloat(this, "walkDistanceInterval", 0.5f);
	pointSaliva = ref_object_field("pointSaliva");
	momboSalivaFx = fref_list<SpriteRenderer>(this, "momboSalivaFx");
}

void MomboManager::on_destroy()
{
	if (Instance == this)
		Instance = nullptr;
}

GameObject *MomboManager::player() const { return _baseMombo ? _baseMombo->go : nullptr; }
Vec2 MomboManager::mombo_pos() const { return _baseMombo ? _baseMombo->pos() : go->position(); }

void MomboManager::start()
{
	if (bsm() && bsm()->isCreditScene) {
		ChangeMombo(have_save() ? save().activeMombo : 0);
		if (_baseMombo)
			_baseMombo->moveRight = true;
		return;
	}
	if (have_save() && save().currentLives <= 0)
		save().currentLives = CanvasManager::_canvasManager ? CanvasManager::_canvasManager->max_lives() : 3;
	UpdateEquipmentStatus();
	start_coroutine(this, ComboCoroutine());
	SetLife(false);
	ChangeMombo(have_save() ? save().activeMombo : 0);
	if (have_save() && save().momboBasicSkin > 0)
		ChangeMomboSkin(save().momboBasicSkin);
	if (God::_god && God::_god->adsShieldReceived && adsShield)
		adsShield->set_active(true);
}

// GameSaveData.alfredoItemsData: each artifact's effectorVariable and extraValue.
float MomboManager::item_value(int item)
{
	static const float v[16] = { 1, 1.5f, 1.5f, 0.35f, 1, 1, 1, 1, 1, 35, 5, 1, 1.2f, 1, 3, 1 };
	return item >= 0 && item < 16 ? v[item] : 0;
}
float MomboManager::item_extra(int item)
{
	switch (item) {
	case 2: return 0.35f; // ManiacCrystal
	case 3: return 0.25f; // OldClock
	case 10: return 1.25f; // turtleLife
	default: return 0;
	}
}

// ItemType: 0 escudoProvidencial, 1 abundaciaCristalina, 2 ManiacCrystal, 3 OldClock, 4 EvilRing, 5 Magnet,
// 6 coracaoVivaz, 7 amuletoRecomeco, 8 medalhaoPlatina, 9 shortDeGatuno, 10 turtleLife, 11 ExtraCoin, 12 MagicFeather,
// 13 VampiricAmulet, 14 MagicShield, 15 moedaMagica.
void MomboManager::UpdateEquipmentStatus()
{
	oldClockIsEquiped = false;
	manicCrystalFactor = 1;
	oldClockVel = 1;
	manicCrystalFreezeFactor = 0;
	magicShield = false;
	abundaciaCristalina = 1;
	magicFeather = 1;
	if (magnet)
		magnet->set_active(false);
	evilRing = false;
	if (evilRingExplosion)
		evilRingExplosion->set_active(false);
	vampiricAmulet = 0;
	if (magicShieldObject)
		magicShieldObject->set_active(false);
	if (!have_save())
		return;
	const GameSaveData &d = save();
	if (d.itemIsEquiped(3)) {
		oldClockTimeFactor = item_value(3);
		oldClockVel = item_extra(3);
		oldClockIsEquiped = true;
	}
	if (d.itemIsEquiped(2)) {
		manicCrystalFactor = item_value(2);
		manicCrystalFreezeFactor = item_extra(2);
	}
	if (d.itemIsEquiped(14)) {
		magicShield = true;
		magicShielTimer = item_value(14);
	}
	if (d.itemIsEquiped(1))
		abundaciaCristalina = 3;
	if (d.itemIsEquiped(12))
		magicFeather = item_value(12);
	if (d.itemIsEquiped(5) && magnet)
		magnet->set_active(true);
	if (d.itemIsEquiped(4))
		evilRing = true;
	if (d.itemIsEquiped(13))
		vampiricAmulet = item_value(13);
}

// Escudo Providencial: a shield in arenas and boss rooms. Amuleto do Recomeco: the heart balloon back on entering a
// room through an exit. Medalhao de Platina: a shield against enemies in rooms already completed.
void MomboManager::SetEquipmentOnEnter()
{
	BaseSceneManager *s = bsm();
	if (!have_save() || !s)
		return;
	GameSaveData &d = save();
	if (arenaShield)
		arenaShield->set_active(d.itemIsEquiped(0) && (s->isArena || s->bossScene));
	if (d.itemIsEquiped(7) && BaseSceneManager::changeSceneWithExit) {
		if (d.currentHP < 2)
			RecoverLife(false, false);
		BaseSceneManager::changeSceneWithExit = false;
	}
	bool platine = false;
	if (d.itemIsEquiped(8)) {
		const auto &sd = s->_thisSceneSavedData;
		platine = true;
		if (s->isArena)
			platine = sd.comboStats > 1;
		else if (s->ref_object_field("jail"))
			platine = sd.openedJail;
		else {
			if (sd.comboStats != 2 && s->maxSceneCombo > 0)
				platine = false;
			if (sd.crystalsStats < 2 && s->totalCrystalsInScene > 0)
				platine = false;
			if (s->ref_object_field("collectableComboCoin") && sd.momboCoinStats < 2)
				platine = false;
		}
	}
	if (platineMedalShield)
		platineMedalShield->set_active(platine);
	SetPlatineHeart(platine);
}

// CanvasManager.SetPlatineHeart: the HUD's two hearts in platinum while the medal's shield is up.
void MomboManager::SetPlatineHeart(bool on)
{
	CanvasManager *cm = CanvasManager::_canvasManager;
	if (!cm)
		return;
	std::vector<GameObject *> hearts = fobj_list(cm, "hearts");
	const Json &spr = cm->field(on ? "heartPlatineSprites" : "heartSprites");
	for (int i = 0; i < 2 && i < (int)hearts.size(); i++)
		if (hearts[i] && (size_t)i < spr.size())
			if (Image *img = hearts[i]->get<Image>())
				img->sprite = fsprite(cm, spr[(size_t)i]);
}

// The Magic Shield: after a hit, some seconds untouchable.
Co MomboManager::MagicShieldEffect()
{
	magicShieldIsActive = true;
	if (magicShieldObject)
		magicShieldObject->set_active(true);
	currentMagicShieldTimer = now() + magicShielTimer;
	while (magicShield && currentMagicShieldTimer - 1 > now())
		co_await next_frame();
	if (magicShieldObject)
		if (Animator *a = magicShieldObject->get<Animator>())
			a->play("MagicShieldExit", 0, 0);
	while (magicShield && currentMagicShieldTimer > now())
		co_await next_frame();
	magicShieldIsActive = false;
	if (magicShieldObject)
		magicShieldObject->set_active(false);
}

void MomboManager::update(float)
{
	BaseSceneManager *s = bsm();
	if (!s || !GameInputManager::Instance)
		return;
	if (_baseMombo && _baseMombo->canUseController && !s->sceneChanging && (Time::timeScale() > 0 || s->IsPaused()) && !MomboIsDead &&
		input::get_button_down("Pause") && (GameInputManager::Instance->currentControllerMap != 2 || s->IsPaused()))
		s->PauseGame();
	// The map shows while the Map button is held, the game stopped behind it.
	if (input::get_button_down("Map") && GameInputManager::storesOpen == 0) // never over a store
		s->ShowMap(true);
	else if (input::get_button_up("Map"))
		s->ShowMap(false);
}

void MomboManager::SetSlidingFx()
{
	if (momboSalivaFx.empty() || !pointSaliva || !_baseMombo)
		return;
	if (_baseMombo->wallCol && (_baseMombo->wallCol->go->tag == "SandBlock" || _baseMombo->wallCol->go->tag == "LabBlock")) {
		EndSlidingFx();
		return;
	}
	SpriteRenderer *s = momboSalivaFx[currentSalivaFx];
	if (!s)
		return;
	Vec2 p = pointSaliva->position();
	if (!s->go->active_self) {
		lastPointY = p.y;
		s->color.a = 1;
		s->go->set_position(p);
		s->go->set_local_scale({ (float)_baseMombo->lookingDirection, s->go->local_scale.y, 1 });
		s->size.y = 0;
		s->go->set_active(true);
	}
	float num = lastPointY - p.y;
	if (num > 0) {
		s->size.y = num;
		s->go->set_position(p);
	}
}

void MomboManager::EndSlidingFx()
{
	if (momboSalivaFx.empty())
		return;
	SpriteRenderer *s = momboSalivaFx[currentSalivaFx];
	if (s && s->go->active_self) {
		if (Animator *a = s->go->get<Animator>())
			a->play("Hide");
		currentSalivaFx = (currentSalivaFx + 1) % (int)momboSalivaFx.size();
	}
}

void MomboManager::ChangeMomboSkin(int skin)
{
	BaseMombo *b = _baseMombo;
	if (!b || !b->anim)
		return;
	const Json &skins = b->field("skins");
	if (skins.size() == 0)
		return;
	if (defaultMomboController < 0)
		defaultMomboController = b->anim->controller;
	if (skin < 0 || skin >= (int)skins.size())
		skin = 0;
	int c = defaultMomboController + (skins[(size_t)skin]["ctrl"].i(0) - skins[(size_t)0]["ctrl"].i(0));
	if (have_save())
		save().momboBasicSkin = skin;
	if (b->anim->controller == c)
		return;
	b->anim->controller = c;
	b->anim->rebind();
}

void MomboManager::ChangeMombo(int mombo, bool ignoreIfSame)
{
	BaseMombo *from = _baseMombo, *to = _baseMombo;
	if (have_save())
		save().activeMombo = mombo;
	switch (mombo) {
	case God::FireMombo: to = _fireMombo; break;
	case God::BaseMombo: to = _mombo; break;
	case God::LeafMombo: to = _leafMombo; break;
	case God::RockMombo: to = _rockMombo; break;
	case God::EletricMombo: to = _eletricMombo; break;
	case God::EvilMombo: to = _evilMombo; break;
	}
	if (!to)
		to = _mombo;
	if (!to)
		return;
	if (!from)
		from = to;
	if (to == from && ignoreIfSame)
		return;
	DisableAllMomboScrips();
	_baseMombo = to;
	set_enabled(_baseMombo, true);
	_baseMombo->_isFacingRight = from->_isFacingRight;
	_baseMombo->SwitchToThisMombo();
	_baseMombo->SetAllReferences(true);
	_baseMombo->SetMomboStats(from);
	if (from != to)
		from->ResetMomboStats();
}

void MomboManager::DisableAllMomboScrips()
{
	for (BaseMombo *m : { _fireMombo, _mombo, _leafMombo, _rockMombo, _eletricMombo, _evilMombo })
		if (m)
			set_enabled(m, false);
}

void MomboManager::LooseLife(int damage)
{
	if (magicShieldIsActive || !have_save())
		return;
	save().currentHP -= damage;
	ScreenColorEffect(damageColorFx);
	if (evilRing && evilRingExplosion)
		evilRingExplosion->set_active(true);
	if (save().currentHP <= 0) {
		save().currentHP = 0;
		if (GameInputManager::Instance)
			GameInputManager::Instance->Vibrate(1, 0.7f);
		if (audio())
			audio()->PlayGenericFx("event:/SFX/Mombo/MomboEvents/Death");
		_baseMombo->OnMomboDeath();
		start_coroutine(this, MomboDeath());
	} else {
		if (GameInputManager::Instance)
			GameInputManager::Instance->Vibrate(1, 0.25f);
		if (audio())
			audio()->PlayMomboDamage();
		if (_floatingLife)
			_floatingLife->go->send("LooseLife");
		if (magicShield && !magicShieldIsActive)
			start_coroutine(this, MagicShieldEffect());
	}
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetLife();
}

void MomboManager::ScreenColorEffect(Color color)
{
	if (!screenColorPanelFx)
		return;
	screenColorPanelFx->set_active(false);
	if (screenColorImageFx)
		screenColorImageFx->color = color;
	screenColorPanelFx->set_active(true);
}

void MomboManager::SetLife(bool isCombo)
{
	if (_floatingLife) {
		Json arg = Json::of(isCombo ? 1.0 : 0.0);
		_floatingLife->go->send("RestartPosition", &arg);
	}
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetLife();
}

void MomboManager::RecoverLife(bool shrine, bool isCombo)
{
	if (!shrine && audio())
		audio()->PlayGenericFx("event:/SFX/Mombo/MomboEvents/EnergyRecover");
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->RecoverLife();
	if (have_save() && save().currentHP == 1) {
		save().currentHP = 2;
		SetLife(isCombo);
		if (_floatingLife)
			_floatingLife->go->send("RecoverLifeAnimation");
		_baseMombo->OnLifeRecovery(true);
	} else if (_baseMombo) {
		_baseMombo->OnLifeRecovery(false);
	}
}

void MomboManager::RecoverInShrine()
{
	RecoverLife(true, false);
	if (audio())
		audio()->PlayGenericFx("event:/SFX/Mombo/MomboEvents/FountainRecover");
	int n = CanvasManager::_canvasManager ? CanvasManager::_canvasManager->max_lives() : 3;
	if (have_save() && save().currentLives <= n)
		save().currentLives = n;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetLife();
}

Co MomboManager::MomboDeath()
{
	if (deathFx && _baseMombo) {
		deathFx->set_position(_baseMombo->pos());
		deathFx->set_local_scale({ _baseMombo->go->local_scale.x, 1, 1 });
		deathFx->set_active(true);
	}
	// The Magic Coin (moedaMagica): the room's crystals are kept instead of scattering.
	if (have_save() && save().itemIsEquiped(15))
		save().totalCrystals += collectedCrystals;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetCrystalsText(0);
	_baseMombo->SetTrailActive(false);
	_baseMombo->DisableThisMombo();
	MomboIsDead = true;
	co_await wait_realtime(1.2f);
	co_await wait_until([] { return !bsm() || !bsm()->IsPaused(); });
	if (deathFx)
		deathFx->set_active(false);
	lastsceneDied = true;
	save().currentLives--;
	save().currentHP = 2;
	if (bsm())
		bsm()->RestartScene();
}

void MomboManager::replay(GameObject *fx, Vec2 at)
{
	if (!fx)
		return;
	fx->set_active(false);
	fx->set_position(at);
	fx->set_active(true);
}

void MomboManager::WallJumpFx(int dir)
{
	if (!wallJumpFx)
		return;
	wallJumpFx->set_active(false);
	wallJumpFx->set_local_scale({ (float)-dir, 1, 1 });
	wallJumpFx->set_position(mombo_pos());
	wallJumpFx->set_active(true);
}

void MomboManager::WallStompFx(int dir)
{
	if (!wallStomp)
		return;
	wallStomp->set_active(false);
	wallStomp->set_local_scale({ (float)-dir, 1, 1 });
	wallStomp->set_position(mombo_pos());
	wallStomp->set_active(true);
}

void MomboManager::SetWalkFx()
{
	if (walkPoolFX.empty() || !_baseMombo)
		return;
	if (Animator *w = walkPoolFX[currentWalkFx]) {
		w->go->set_active(false);
		w->go->set_position(mombo_pos() + Vec2(0, -0.05f));
		w->go->set_local_scale({ (float)_baseMombo->lookingDirection, 1, 1 });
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

void MomboManager::SetCollectRewardFx()
{
	if (rewardFxTimer > now() || collectRewardFx.empty())
		return;
	if (GameObject *f = collectRewardFx[currentRewardFx]) {
		f->set_position(mombo_pos());
		f->set_active(true);
	}
	rewardFxTimer = now() + 0.2f;
	currentRewardFx = (currentRewardFx + 1) % (int)collectRewardFx.size();
}

void MomboManager::HitAnEnemy(Vec2, int type, bool addHit)
{
	if (!addHit)
		return;
	AddHit();
	AddComboTimer(enemyHitTimeAmount);
	start_coroutine(this, Slowdown());
	if (hitFx) {
		hitFx->set_position(mombo_pos());
		hitFx->set_active(true);
		if (Animator *a = hitFx->get<Animator>())
			a->play("HitFx_" + std::to_string(type), 0, 0);
	}
}

void MomboManager::AddHit()
{
	if (currentCombo == 0 && _baseMombo)
		_baseMombo->SetTrailActive(true);
	currentCombo++;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetCombo(currentCombo);
	if (bsm() && bsm()->maxSceneCombo == currentCombo)
		start_coroutine(this, MaxComboFx());
}

// Every enemy of the room hit in one combo: the "Mombo Combo" splash, the room's combo coin and a life back.
Co MomboManager::MaxComboFx()
{
	co_await wait_seconds(0.1f);
	if (GameObject *c = ref_object_field("maxComboCanvas")) {
		c->set_active(false);
		c->set_active(true);
	}
	if (Image *img = ref_field<Image>("momboInMomboComboFx")) {
		// momboFormSprites[activeMombo].sprites[skin]: skins aren't in the port, so the first.
		const Json &forms = field("momboFormSprites");
		int m = have_save() ? save().activeMombo : 0;
		if (m >= 0 && m < (int)forms.size() && forms[(size_t)m]["sprites"].size() > 0)
			img->sprite = fsprite(this, forms[(size_t)m]["sprites"][(size_t)0]);
	}
	if (Image *fx = ref_field<Image>("momboComboFxImage"))
		set_enabled(fx, true);
	BaseSceneManager *s = bsm();
	int wasCollected = s ? s->_thisSceneSavedData.comboStats : 2;
	if (s) {
		s->_thisSceneSavedData.comboStats = 2;
		s->_thisSceneSavedData.momboCoinStats = 2;
	}
	if (God::_god)
		God::_god->gameFrameRate = 0.05f;
	apply_time_scale();
	if (audio())
		audio()->PlayGenericFx("event:/SFX/Mombo/MomboEvents/MomboCombo");
	co_await wait_seconds(0.05f);
	if (God::_god)
		God::_god->gameFrameRate = 1;
	apply_time_scale();
	if (wasCollected != 2) {
		collectedMomboComboCoinInThisLevel = true;
		if (CanvasManager::_canvasManager) {
			CanvasManager::_canvasManager->CheckQuestMomboCombo(2);
			CanvasManager::_canvasManager->SetCollectedComboCoins();
		}
		comboTimer = maxcomboTimer;
		SpawnMomboCoin("rewardMomboCoinImage");
	}
	// The Vampiric Amulet: the lives filled up.
	if (Random::Range(0.0f, 1.0f) < vampiricAmulet && have_save()) {
		save().currentLives++;
		int n = CanvasManager::_canvasManager ? CanvasManager::_canvasManager->max_lives() : 3;
		if (save().currentLives <= n)
			save().currentLives = n;
	}
	RecoverLife(false, true);
}

void MomboManager::AddComboTimer(float amount, bool isEnemy)
{
	BaseSceneManager *s = bsm();
	if (!s)
		return;
	if (currentCombo == s->maxSceneCombo && amount < 0.5f)
		return;
	float num = 1;
	if (s->isArena || s->bossScene) {
		num = arenaBonusTimer;
		if (s->isGhostShip)
			num *= 0.75f;
	}
	if (comboTimer < 1)
		comboTimer += amount * firstHitBonus * num;
	else if (comboTimer < getHarderToCompletePoint * maxcomboTimer)
		comboTimer += amount * num;
	else
		comboTimer += percentageAfterHarderPoint * amount * num;
	if (isEnemy && comboTimer >= maxcomboTimer * 0.95f && have_save()) {
		if (save().itemIsEquiped(6) && save().currentHP == 2) {
			// The Lively Heart (coracaoVivaz): a full combo bar with the balloon on gives a life.
			int n = CanvasManager::_canvasManager ? CanvasManager::_canvasManager->max_lives() : 3;
			if (save().currentLives < n) {
				save().currentLives++;
				SetLife(true);
				if (_floatingLife)
					_floatingLife->go->send("RecoverLifeAnimation");
				comboTimer = maxcomboTimer * pointAfterRecoverLife;
			} else if (_baseMombo) {
				_baseMombo->OnLifeRecovery(false);
			}
		} else if (save().currentHP == 1) {
			RecoverLife(false, true);
			comboTimer = maxcomboTimer * pointAfterRecoverLife;
		}
	}
	if (comboTimer >= maxcomboTimer)
		comboTimer = maxcomboTimer;
}

void MomboManager::CollectCrystalFx(Vec2 pos)
{
	if (crystalFx.empty())
		return;
	if (Component *c = crystalFx[currentCystalFx]) {
		c->go->set_position(pos);
		Json arg = Json::of(0.0);
		c->go->send("SetCrystalColor", &arg);
	}
	currentCystalFx = (currentCystalFx + 1) % (int)crystalFx.size();
}

void MomboManager::BrakeStoneFx(Vec2 pos)
{
	if (stoneFx.empty())
		return;
	if (GameObject *s = stoneFx[currentStoneFx]) {
		s->set_position(pos);
		s->set_active(true);
	}
	if (audio())
		audio()->PlayGenericFx("event:/SFX/Mombo/MomboBasic/Break");
	currentStoneFx = (currentStoneFx + 1) % (int)stoneFx.size();
	if (GameInputManager::Instance)
		GameInputManager::Instance->Vibrate(1, 0.1f);
}

void MomboManager::CollectCrystals(Vec2 pos)
{
	if (currentCombo > 0) {
		freezeTimer = now() + manicCrystalFreezeFactor;
		AddComboTimer(crystalTimeValue * manicCrystalFactor, false);
	}
	CollectCrystalFx(pos);
	ReceiveCrystals((int)(1 * abundaciaCristalina));
	if (BaseSceneManager *s = bsm()) {
		s->totalCrystalsCollected += 1;
		SetCollectedCrystals(s->totalCrystalsCollected, s->totalCrystalsInScene);
	}
}

void MomboManager::ReceiveCrystals(int c)
{
	collectedCrystals += c;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetCrystalsText(collectedCrystals);
}

void MomboManager::SpawnCrystals(int amount, Vec2 pos, bool dropedByEnemy)
{
	if (crystalPool.empty())
		return;
	float num = dropedByEnemy ? (float)(currentCombo / 2 + 1) : (float)std::min(amount, 30);
	float c = comboCurve.empty() ? 1 : comboCurve.eval((currentCombo + 1) * 0.5f);
	for (int i = 0; i < num; i++) {
		float x = Random::Range(c / 20, c * 6), y = Random::Range(c / 10, c * 2);
		if (Random::Range(0, 10) > 5)
			x = -x;
		if (Random::Range(0.0f, 10.0f) < 5)
			y -= 1;
		Vec2 off = dropedByEnemy ? Vec2(x, y) : Vec2(Random::Range(-3.0f, 3.0f), 0);
		if (Component *cr = crystalPool[currentCrystal]) {
			Vec2 p = pos + off;
			// Crystals.SetPosition(pos, type, dropedByEnemy)
			std::string a = "{\"x\":" + std::to_string(p.x) + ",\"y\":" + std::to_string(p.y) + ",\"type\":" +
				std::to_string(Random::Range(1, 4)) + ",\"enemy\":" + (dropedByEnemy ? "true" : "false") + "}";
			Json arg = Json::parse(a.data(), a.size());
			cr->go->send("SetPosition", &arg);
		}
		currentCrystal = (currentCrystal + 1) % (int)crystalPool.size();
	}
}

void MomboManager::BrakeCrystalBlock(int amount, Vec2 pos)
{
	amount /= 2; // God.IsPremium ? all : half: the game as released gives half
	ReceiveCrystals(amount);
	SpawnCrystals(amount, pos, false);
	SetCrystalReceivedFx(amount, pos, false);
}

void MomboManager::LoseCrystals()
{
	if (!have_save() || save().itemIsEquiped(15))
		return;
	float pct = ffloat(this, "crystalsPercentLoseOnDeath", 10);
	int lost = (int)((float)save().totalCrystals * (pct / 100.0f));
	save().totalCrystals -= lost;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->UpdateScrenInfo();
	if (lost == 0)
		return;
	std::vector<Component *> red = fref_list<Component>(this, "_crystalTextRedFx");
	if (red.empty())
		return;
	if (currentCrystalTextRedFx >= (int)red.size())
		currentCrystalTextRedFx = 0;
	start_coroutine(this, LosingCrystalFX(red[currentCrystalTextRedFx], lost));
	currentCrystalTextRedFx = (currentCrystalTextRedFx + 1) % (int)red.size();
}

// The red "-N" over the Mombo counting up to what was lost, the gems bursting out of him.
Co MomboManager::LosingCrystalFX(Component *crystalText, int maxCrystals)
{
	float steps = 20, maxTime = 0.5f;
	if (maxCrystals < 5) {
		steps = 1;
		maxTime = 1.5f;
	}
	float interval = maxTime / steps, t = 0, value = 0;
	float offY = ffloat(this, "crystalsLoseOnDeathOffsetY", 1);
	GameObject *fx = ref_object_field("crystalDeathFx");
	auto show = [&](int v) {
		Json arg = Json::object_of({ { "text", Json::of("-" + std::to_string(v)) }, { "x", Json::of((double)mombo_pos().x) },
			{ "y", Json::of((double)(mombo_pos().y + offY)) } });
		crystalText->go->send("SetDeathText", &arg);
	};
	while (t < maxTime) {
		t = std::min(t + interval, maxTime);
		value = std::min(value + (float)maxCrystals / steps, (float)maxCrystals);
		show((int)value);
		if (fx)
			if (GameObject *g = instantiate(fx, mombo_pos())) {
				if (ParticleSystem *ps = g->get<ParticleSystem>())
					ps->settings.rate[0] = ps->settings.rate[1] = 50; // emissionRate = 50
				destroy(g, 3);
			}
		co_await wait_seconds(interval);
	}
	show(maxCrystals);
	crystalText->go->send("Close");
}

// The "+N" over what gave the crystals; for a kill it carries the multi-kill badge.
void MomboManager::SetCrystalReceivedFx(int total, Vec2 pos, bool enemyHit)
{
	if (crystalTextFx.empty())
		return;
	if (currentCrystalTextFx >= (int)crystalTextFx.size())
		currentCrystalTextFx = 0;
	if (Component *c = crystalTextFx[currentCrystalTextFx])
		crystal_text_set(c, "+" + std::to_string(total), pos, enemyHit ? killedEnemiesSequence : 0);
	currentCrystalTextFx = (currentCrystalTextFx + 1) % (int)crystalTextFx.size();
}

void MomboManager::GiveEnemyCrystals()
{
	miniComboTimer = 0;
	if (crystalsToReceive > 0) {
		ReceiveCrystals(crystalsToReceive);
		SetCrystalReceivedFx(crystalsToReceive, lastEnemyPos, true);
		SpawnCrystals(crystalsToReceive, mombo_pos(), true);
	}
	crystalsToReceive = 0;
	killedEnemiesSequence = 0;
}

void MomboManager::SetCollectedCrystals(int collected, int total)
{
	BaseSceneManager *s = bsm();
	if (!s)
		return;
	if (collected == total && s->_thisSceneSavedData.crystalsStats != 2 && collected > 0) {
		s->_thisSceneSavedData.crystalsStats = 2;
		if (audio())
			audio()->PlayGenericFx("event:/SFX/Mombo/MomboEvents/CrystalCollectionComplete");
		collectedTimeCrystalInThisLevel = true;
		SpawnMomboCoin("crystalQuestReward");
	}
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetCollectableCrystalsQuest(s->_thisSceneSavedData.crystalsStats == 2 ? total : collected, total);
}

void MomboManager::GetHPUp(int amount)
{
	save().currentLives += amount;
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->SetLife();
}

void MomboManager::ExitScene()
{
	if (_baseMombo)
		_baseMombo->go->set_active(false);
	if (have_save()) {
		save().totalCrystals += collectedCrystals;
		if (collectedMomboComboCoinInThisLevel)
			save().totalCoins++;
		if (collectedTimeCrystalInThisLevel)
			save().totalCoins++;
	}
	collectedMomboComboCoinInThisLevel = collectedTimeCrystalInThisLevel = false;
	currentCombo = 0;
	comboTimer = 0;
	collectedCrystals = 0;
	if (God::_god)
		God::_god->gameFrameRate = 1;
	apply_time_scale();
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->ExitOfAPlayableScene();
}

void MomboManager::EnterScene(Vec2 p, bool isMombo)
{
	comboLost = false;
	changedScene = true;
	MomboIsDead = false;
	CanvasManager *cm = CanvasManager::_canvasManager;
	if (cm) {
		cm->set_object_active("momboSelectorPanel", false);
		if (bsm() && bsm()->isCreditScene)
			cm->HideMainCanvas();
		else
			cm->EnterInAPlayableScene();
	}
	if (!_baseMombo)
		ChangeMombo(have_save() ? save().activeMombo : 0);
	if (!_baseMombo)
		return;
	if (!isMombo)
		_baseMombo->go->set_position(p);
	SetComboBarVariables();
	_baseMombo->enteringInScene = true;
	_baseMombo->go->set_active(true);
	_baseMombo->ResetMomboStats();
	UpdateEquipmentStatus();
	if (cm)
		cm->SetCrystalsText(0);
	if (cm && bsm())
		cm->CheckQuestMomboCombo(bsm()->_thisSceneSavedData.comboStats);
	if (_floatingLife) {
		Json arg = Json::of(0.0);
		_floatingLife->go->send("SetPosition", &arg);
	}
	// Points at the room's recover shrine until it is the checkpoint.
	if (BaseSceneManager *s = bsm())
		if (s->healingTransform && s->healingTransform->get("RecoverShrine") && s->GetSceneName() != "OPouso")
			if (RecoveryArrow *arrow = ref_field<RecoveryArrow>("recoveryArrow"))
				arrow->Show(s->GetSceneName(), s->healingTransform);
	if (God::_god && God::_god->enterInSceneWay != God::GhostShipArena && God::_god->enterInSceneWay != God::NPC)
		God::_god->enterInSceneWay = God::Exit;
	SetEquipmentOnEnter();
}

void MomboManager::SetComboBarVariables()
{
	const char *kind = "Basic";
	if (bsm() && (bsm()->bossScene || bsm()->forceBossScene))
		kind = "Boss";
	else if (bsm() && bsm()->isArena)
		kind = "Arena";
	auto f = [&](const char *base, float fallback) { return ffloat(this, (std::string(base) + kind).c_str(), fallback); };
	maxcomboTimer = f("maxcomboTimer", 4);
	firstHitBonus = f("firstHitBonus", 1.5f);
	enemyHitTimeAmount = f("enemyHitTimeAmount", 1.25f);
	crystalTimeValue = f("crystalTimeValue", 0.18f);
	getHarderToCompletePoint = f("getHarderToCompletePoint", 0.75f);
	percentageAfterHarderPoint = f("percentageAfterHarderPoint", 2);
	pointAfterRecoverLife = f("pointAfterRecoverLife", 0.3f);
	arenaBonusTimer = f("arenaBonusTimer", 1);
	comboLossCurve = fcurve(this, (std::string("comboLossCurve") + kind).c_str());
}

Co MomboManager::ComboCoroutine()
{
	for (;;) {
		if (currentCombo == 0) {
			co_await wait_seconds(0.05f);
			continue;
		}
		changedScene = false;
		while (comboTimer > 0) {
			BaseMombo *m = _baseMombo;
			if (m && freezeTimer < now() && (m->canApplyVelocity || m->_momboState == BaseMombo::SecondAbilityState || m->isDashing || m->isWalDashing) &&
				(m->canUseController || m->_momboState == BaseMombo::SecondAbilityState || m->isDashing)) {
				float loss = comboLossCurve.empty() ? 1 : comboLossCurve.eval(GetNormalizedComboTimer());
				comboTimer -= 0.05f * loss * (m->ComboLossRate * oldClockVel);
			}
			if (bsm() && currentCombo == bsm()->maxSceneCombo)
				comboTimer = maxcomboTimer;
			if (killedEnemiesSequence > 0) {
				miniComboTimer += 0.05f;
				if (miniComboTimer > 0.15f)
					GiveEnemyCrystals();
			}
			if (CanvasManager::_canvasManager)
				CanvasManager::_canvasManager->UpdateComboBar(GetNormalizedComboTimer());
			co_await wait_seconds(0.05f);
		}
		if (!changedScene && bsm() && bsm()->_thisSceneSavedData.comboStats < 2 && currentCombo != bsm()->maxSceneCombo && currentCombo > 0)
			comboLost = true;
		changedScene = false;
		comboTimer = 0;
		currentCombo = 0;
		if (_baseMombo)
			_baseMombo->SetTrailActive(false);
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->DesactiveComboHud();
	}
}

Co MomboManager::Slowdown()
{
	Time::setTimeScale(0);
	co_await wait_realtime(0.01f);
	apply_time_scale();
}

void MomboManager::Jump()
{
	if (_baseMombo)
		_baseMombo->PressedJumpButton();
}

void MomboManager::Stomp()
{
	if (_baseMombo && !_baseMombo->stomped)
		_baseMombo->PressStompButton();
}

void MomboManager::Dash()
{
	if (_baseMombo && !_baseMombo->isDashing) {
		_baseMombo->pressingDashButton = false;
		_baseMombo->PressedDashButton();
	}
}

bool MomboManager::message(const std::string &name, const Json *arg)
{
	if (name == "Jump") { Jump(); return true; }
	if (name == "Stomp") { Stomp(); return true; }
	if (name == "Dash") { Dash(); return true; }
	if (name == "ShakeFx") { ShakeFx(); return true; }
	if (name == "RecoverInShrine") { RecoverInShrine(); return true; }
	if (name == "SetCollectRewardFx") { SetCollectRewardFx(); return true; }
	if (name == "GetHPUp") { GetHPUp(arg ? arg->i(1) : 1); return true; }
	return false;
}

MQ_BEHAVIOUR(MomboManager, "MomboManager");

// ================================================================================================= BaseMombo

void BaseMombo::awake()
{
	_rigidbody = go->get<Rigidbody2D>();
	anim = ref_field<Animator>("anim");
	_isFacingRight = fbool(this, "_isFacingRight", true);
	canUseController = fbool(this, "canUseController", true);
	canApplyVelocity = fbool(this, "canApplyVelocity", true);
	velMultiplyer = ffloat(this, "velMultiplyer", 1);
	antigravityEnemyJumpMult = ffloat(this, "antigravityEnemyJumpMult", 0.75f);
	_momboState = (MomboState)fint(this, "_momboState");
}

void BaseMombo::start() { SetAllReferences(false); }

void BaseMombo::on_disable() { stop_all_coroutines(this); }

void BaseMombo::SetAllReferences(bool force)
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
	if (MomboManager *m = MomboManager::Instance) {
		wallChecker = m->wallChecker;
		anim = m->anim ? m->anim : anim;
		groundCheck = m->groundCheck;
		whatIsGround = m->whatIsGround;
		whatIsWall = m->whatIsWall;
		objectsLayerMask = m->objectsLayerMask;
		momboTrailFx = m->momboTrailFx;
		_renderer = m->_renderer;
		walkFX = m->walkFX;
	}
}

void BaseMombo::SetWalkFx()
{
	MomboManager *m = MomboManager::Instance;
	if (!m)
		return;
	if (now() - lastWalkTime > m->walkTimeInterval || distance(lastWalkPosition, pos()) > m->walkDistanceInterval) {
		lastWalkTime = now();
		lastWalkPosition = pos();
		m->SetWalkFx();
	}
}

void BaseMombo::fixed_update(float)
{
	MomboManager *mm = MomboManager::Instance;
	if (!_rigidbody || !mm || mm->_baseMombo != this)
		return;
	if (canUseController && !(bsm() && bsm()->isCreditScene))
		HandleInput();
	if (canApplyVelocity && _momboState != VineSliding && (velMultiplyer != 0 || _momboState != WallSliding))
		Move();
	wasGrounded = grounded;
	lookingDirection = _isFacingRight ? 1 : -1;
	Vec2 gc = groundCheck ? groundCheck->position() : pos();
	Collider *ground = physics::overlap_area(gc, gc + Vec2(groundRadius.x * lookingDirection, groundRadius.y), whatIsGround);
	// The check reaches 0.124 behind the Mombo but only 0.096 ahead, while its box's flat bottom is 0.121 to each side:
	// standing on a ledge by its front, it rested on the corner, never grounded, and the jump, fall or stomp it was in
	// never ended (a stomp locks the controls until it lands). Over the whole flat bottom, it lands on any ledge it
	// stands on; past the flat part the rounded corner slides it off.
	if (!ground) {
		if (!bodyBox)
			for (auto &c : go->components)
				if (Collider *col = dynamic_cast<Collider *>(c.get()); col && col->kind == ShapeKind::Box && !col->is_trigger) {
					bodyBox = col;
					break;
				}
		if (bodyBox && bodyBox->enabled) {
			float half = bodyBox->size.x * 0.5f, x0 = std::min(gc.x, gc.x + groundRadius.x * lookingDirection), x1 = std::max(gc.x, gc.x + groundRadius.x * lookingDirection);
			x0 = std::min(x0, pos().x - half);
			x1 = std::max(x1, pos().x + half);
			ground = physics::overlap_area(Vec2(x0, gc.y), Vec2(x1, gc.y + groundRadius.y), whatIsGround);
		}
	}
	Json one = Json::of(1.0);
	if (ground && ground->go->tag == "SandBlock")
		ground->go->send("CollideWithMombo", &one);
	grounded = ground && vel().y < 1;
	Vec2 wc = wallChecker ? wallChecker->position() : pos();
	wallCol = physics::overlap_area(wc, wc + Vec2(lookingDirection * 0.05f, -0.05f), whatIsWall);
	if (wallCol && wallCol->go->tag == "SandBlock")
		wallCol->go->send("CollideWithMombo", &one);
	hasWall = wallCol != nullptr;
	if (!stomped && mm->stompBlockDestroyer && mm->stompBlockDestroyer->active_self)
		mm->stompBlockDestroyer->set_active(false);

	float dt = fdt();
	if (_momboState == Moving) {
		if (canApplyVelocity) {
			float add = _normalizeHorizontalSpeed != 0 ? velAditive : velAditive * 0.5f;
			Vec2 b(maxSpeed * ((float)_normalizeHorizontalSpeed + add) * velMultiplyer, vel().y);
			vel() = lerp(vel(), b, dt * (_normalizeHorizontalSpeed != 0 ? acel : desacel));
		}
		if (grounded) {
			wallSlideDirection = 0;
			if (!wasGrounded) {
				if (stomped) {
					CheckInteractableObjects(2);
					mm->LandingImpactFx();
					mm->ShakeFx();
					if (audio())
						audio()->PlayStompLandingFx();
					OnEndAirStomp();
				} else if (!enteringInScene) {
					if (audio()) {
						audio()->SetMomboHeightVolume(highestHeight - pos().y);
						audio()->PlayLandingFx();
					}
					mm->LandingFx();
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
				if (anim)
					anim->set_bool("Sliding", false);
			} else {
				posJump = now() + 0.1f;
			}
			if (std::fabs(vel().x) > 0.1f)
				SetWalkFx();
		} else if (walkFX) {
			walkFX->set_active(false);
		}
		if (hasWall && ((moveRight && _isFacingRight) || (moveLeft && !_isFacingRight)) && !stomped) {
			if (preDash > now()) {
				preDash = 0;
				start_coroutine(this, WallDash());
			} else if (!grounded && vel().y < velYWallJump && have_save() && save().wallJump && velMultiplyer != 0 && !isGliding) {
				_momboState = WallSliding;
				stomped = false;
				if (anim) {
					anim->set_bool("Sliding", true);
					anim->play("Sliding", 0, 0);
				}
				wallSlideTimer = now() + 0.2f;
				wallSlideDirection = _isFacingRight ? -1 : 1;
				_rigidbody->gravity_scale = 0;
				vel() = Vec2((float)-wallSlideDirection, 0);
				if (walkFX)
					walkFX->set_active(false);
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
				mm->SetSlidingFx();
			}
			if ((moveRight && wallSlideDirection == -1 && hasWall && !grounded) || (moveLeft && wallSlideDirection == 1 && hasWall && !grounded && !stomped)) {
				wallSlideTimer = now() + 0.05f;
			} else {
				_rigidbody->gravity_scale = initialGravityScale;
				_momboState = Moving;
				if (audio())
					audio()->PlayGenericFx("event:/SFX/Mombo/MomboBasic/StickRelease");
				if (anim)
					anim->set_bool("Sliding", false);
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
	enteringInScene = false;
	if (_momboState != WallSliding)
		mm->EndSlidingFx();
}

void BaseMombo::HandleInput()
{
	float axisX = GameInputManager::Instance ? GameInputManager::Instance->axisX : input::get_axis("AxisX");
	moveRight = axisX > 0.1f;
	moveLeft = axisX < -0.1f;
	if (input::get_button("Jump"))
		PressedJumpButton();
	else
		pressingJumpBt = false;
	if (input::get_button_down("Stomp"))
		PressStompButton();
	if (input::get_button("Dash"))
		PressedDashButton();
	else
		pressingDashButton = false;
}

void BaseMombo::Move()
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

void BaseMombo::Flip()
{
	_isFacingRight = !_isFacingRight;
	Vec3 s = go->local_scale;
	s.x *= -1;
	go->set_local_scale(s);
}

void BaseMombo::EnemyJump(Vec2 enemyPos, float enemySize, int enemyHp, bool hasDamage, bool bullboss)
{
	MomboManager *mm = MomboManager::Instance;
	int num = 1;
	if (hasDamage && audio())
		audio()->PlayHitFx(enemyHp, bullboss);
	float feather = mm ? mm->magicFeather : 1;
	float baseGravity = fscriptable(this, "_momboVariables")["initialGravityScale"].f(1);
	float anti = initialGravityScale >= baseGravity || !onAntiGravityArea ? 1 : antigravityEnemyJumpMult;
	if (_momboState == Moving || _momboState == WallSliding) {
		if (stomped) {
			num = 5;
			stompSpamTimer = 0.1f;
			vel().y = enemyJumpForce * anti * 1.5f * feather;
		} else {
			if (vel().y < enemyJumpForce * feather)
				vel().y = enemyJumpForce * anti * feather;
			num = Random::Range(1, 4);
		}
		currentWalljumpTimer = 0;
		_rigidbody->gravity_scale = initialGravityScale;
		if (anim)
			anim->play("Jumping");
		if (mm)
			mm->HitAnEnemy(Vec2(pos().x, enemyPos.y + 0.6f * enemySize), num, hasDamage);
		_momboState = Moving;
		ResetJumpsBehaviours();
	} else if (mm) {
		mm->HitAnEnemy(Vec2(pos().x, enemyPos.y + 0.6f * enemySize), Random::Range(1, 4), hasDamage);
	}
	lastEnemyHitTimer = now() + 0.05f;
}

void BaseMombo::SetKilledByBlock()
{
	isKilledByBlock = true;
	Damage(pos(), 3);
	isKilledByBlock = false;
}

void BaseMombo::Damage(Vec2 v, int damageAmount, BaseEnemy *enemy)
{
	MomboManager *mm = MomboManager::Instance;
	if (!mm || mm->magicShieldIsActive || (invulnerable && !isKilledByBlock) || !(danoTimer < now()))
		return;
	danoTimer = now() + invulnerableAfterHitedTime;
	// Iron Skin (NoKnockBack): longer blinking, and no stagger nor recoil.
	bool ironSkin = have_save() && save().GetUpgrade(11) > 0;
	if (ironSkin)
		danoTimer = now() + invulnerableAfterHitedTime * 1.25f;
	if (anim) {
		if (!ironSkin)
			anim->play("TakingDamage", 0, 0);
		anim->play("Damage", 1, 0);
	}
	float blink = danoTimer - now();
	start_coroutine(this, [](BaseMombo *self, float t) -> Co {
		co_await wait_seconds(t);
		if (self->anim)
			self->anim->play("NoneFx", 1, 0);
	}(this, blink));
	if (_momboState == Moving)
		start_coroutine(this, Recoil(v.x));
	if (_momboState != QuickSand) {
		_momboState = Moving;
		_rigidbody->gravity_scale = initialGravityScale;
	}
	// The Platinum Medal's shield takes the enemies' hits (not the spikes' nor the hazards').
	if (mm->platineMedalShield && mm->platineMedalShield->active_self && enemy && !enemy->isWallSpikes)
		return;
	if (mm->adsShield && mm->adsShield->active_self) {
		mm->ScreenColorEffect(mm->adsShieldColorFx);
		mm->adsShield->set_active(false);
		if (God::_god)
			God::_god->adsShieldReceived = false;
	} else if (mm->arenaShield && mm->arenaShield->active_self) {
		mm->ScreenColorEffect(mm->arenaShieldColorFx);
		mm->arenaShield->set_active(false);
	} else if (enemy && have_save() && save().itemIsEquiped(9) &&
		(float)Random::Range(0, 100) < MomboManager::item_value(9)) {
		// The Thief's Shorts (shortDeGatuno): some enemy hits miss.
		if (mm->cuecaFx) {
			mm->cuecaFx->set_active(false);
			mm->cuecaFx->set_active(true);
		}
		mm->ScreenColorEffect(mm->gatunoShortColorFx);
	} else {
		mm->LooseLife(damageAmount);
	}
}

void BaseMombo::EnemyColision(BaseEnemy *b)
{
	if (!b || !b->alive)
		return;
	Vec2 bp = b->go->position();
	switch (b->_damageType) {
	case BaseEnemy::Simple:
		if (JumpOnTopOfObject(bp, b->size))
			b->MomboHit(1, stomped);
		else
			Damage(bp, b->damage, b);
		break;
	case BaseEnemy::Spike:
		if (b->isWallSpikes)
			Damage(Vec2(pos().x + (_isFacingRight ? 1.0f : -1.0f), pos().y), b->damage, b);
		else
			Damage(bp, b->damage, b);
		break;
	case BaseEnemy::SpikeTemp:
		if (_momboState == SecondAbilityState)
			b->MomboHit(1, stomped);
		Damage(bp, b->damage, b);
		break;
	case BaseEnemy::NoDamage:
		if (JumpOnTopOfObject(bp, b->size))
			b->MomboHit(1, stomped);
		break;
	default:
		break;
	}
}

void BaseMombo::GroundStomp()
{
	ResetJumpsBehaviours();
	vel() = Vec2(0, groundStopForce.y);
	if (anim)
		anim->play("StompRolling", 0, 0);
	CheckInteractableObjects(2);
	if (MomboManager *mm = MomboManager::Instance) {
		mm->ShakeFx();
		mm->LandingImpactFx();
	}
	if (audio())
		audio()->PlayStompLandingFx();
}

Co BaseMombo::Dash(int dir_, bool isChangeMombo)
{
	isDashing = true;
	float dir = (float)dir_;
	canApplyVelocity = false;
	ResetJumpsBehaviours();
	float currentVelAdictive = velAditive;
	auto dash_x = [&] { return groundStopForce.x * dir * (1 + velAditive * 0.75f * go->local_scale.x); };
	if (!isChangeMombo) {
		vel() = Vec2(dash_x(), groundStopForce.y);
		if (anim)
			anim->play("JumpFlipping", 0, 0);
		if (audio())
			audio()->PlayGroundStomp();
		if (MomboManager::Instance)
			MomboManager::Instance->LandingImpactFx();
		currentDashTimer = groundStompTimer;
	} else {
		Vec2 v = vel();
		if (anim)
			anim->play("JumpFlipping");
		co_await wait_fixed();
		vel() = v;
	}
	while (currentDashTimer > 0 && !stomped && _momboState == Moving) {
		if (currentVelAdictive != velAditive) {
			if (std::fabs(vel().x) > std::fabs(dash_x()))
				vel().x = dash_x();
			currentVelAdictive = velAditive;
		}
		float num = (groundStopForce.x - maxSpeed) / groundStompTimer * fdt() * (1 - velAditive);
		currentDashTimer -= fdt();
		vel().x -= num * dir;
		if (std::fabs(vel().x) < 2)
			currentDashTimer = 0;
		co_await wait_fixed();
	}
	isDashing = false;
	canApplyVelocity = true;
}

void BaseMombo::PressedJumpButton()
{
	if (pressingJumpBt)
		return;
	preJump = now() + 0.1f;
	pressingJumpBt = true;
	start_coroutine(this, Jump());
}

void BaseMombo::PressStompButton()
{
	if (wallSlideTimer < now()) {
		if (!grounded && posJump < now()) {
			if (!stomped)
				AirStomp();
		} else if (grounded) {
			GroundStomp();
		}
	} else {
		AirStomp();
	}
}

void BaseMombo::PressedDashButton()
{
	if (pressingDashButton)
		return;
	preDash = now() + 0.05f;
	pressingDashButton = true;
	if (wallSlideTimer < now()) {
		if (grounded)
			start_coroutine(this, Dash(_isFacingRight ? 1 : -1));
		else
			start_coroutine(this, SecondAbility());
	} else {
		start_coroutine(this, WallDash());
	}
}

Co BaseMombo::SecondAbility() { co_return; }

Co BaseMombo::Jump(bool isRejump)
{
	MomboManager *mm = MomboManager::Instance;
	if (_momboState == Moving) {
		if (!canApplyVelocity && !wallJumping && !isDashing)
			co_return;
		if (grounded || posJump > now()) {
			posJump = 0;
			if (!isRejump) {
				if (anim)
					anim->play("Jumping");
				if (walkFX)
					walkFX->set_active(false);
				if (mm)
					mm->JumpFx();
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
				co_await wait_seconds(fdt());
			}
		} else if (wallSlideTimer > now()) {
			stomped = false;
			start_coroutine(this, WallJump());
		} else if (!doubleJumped) {
			stomped = false;
			doubleJumped = true;
			_rigidbody->gravity_scale = initialGravityScale;
			if (anim)
				anim->play("JumpFlipping");
			if (mm)
				mm->DoubleJumpFx();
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
		if (anim)
			anim->play("JumpFalling");
	} else if (_momboState == QuickSand) {
		go->set_position(pos() + Vec2(0, 0.2f));
	}
}

void BaseMombo::StompJump()
{
	if (stompSpamTimer > now())
		return;
	if (audio())
		audio()->PlayGroundStomp();
	if (MomboManager *mm = MomboManager::Instance) {
		mm->LandingImpactFx();
		mm->ShakeFx();
	}
	vel().y = dobleJumpForce;
}

void BaseMombo::AirStomp()
{
	if (grudWall)
		return;
	MomboManager *mm = MomboManager::Instance;
	if (lastEnemyHitTimer > now()) {
		vel().y = enemyJumpForce * 1.5f * (mm ? mm->magicFeather : 1);
		return;
	}
	_momboState = Moving;
	_rigidbody->gravity_scale = initialGravityScale;
	jumpTimer = 0;
	stomped = true;
	currentWalljumpTimer = 0;
	if (mm)
		mm->DashFx();
	if (audio())
		audio()->PlayStomp();
	if (anim)
		anim->play("StompRolling", 0, 0);
	vel().y = -maxFallSpeed;
	if (mm && mm->stompBlockDestroyer)
		mm->stompBlockDestroyer->set_active(true);
}

void BaseMombo::StickyWallEnter(bool vertical, Vec2 stickyPosition)
{
	velMultiplyer = 0;
	grudWall = true;
	grudIsVertical = vertical;
	if (!vertical) {
		vel().x = 0;
		return;
	}
	if (stickyPosition.x < pos().x) {
		if (_isFacingRight)
			Flip();
		go->set_position(pos() - Vec2(0.05f, 0));
	} else {
		if (!_isFacingRight)
			Flip();
		go->set_position(pos() + Vec2(0.05f, 0));
	}
	_momboState = WallSliding;
	wallSlideTimer = now() + 0.05f;
	wallSlideDirection = _isFacingRight ? -1 : 1;
	_rigidbody->gravity_scale = 0;
	vel() = Vec2();
	if (anim) {
		anim->set_bool("Sliding", true);
		anim->play("Sliding");
	}
	if (walkFX)
		walkFX->set_active(false);
	if (audio())
		audio()->PlayMomboWallStick();
	ResetJumpsBehaviours();
}

void BaseMombo::GenericJump(float force)
{
	float y = force * (stomped ? 1.5f : 1.0f);
	if (y > vel().y)
		vel().y = y;
	_rigidbody->gravity_scale = initialGravityScale;
	ResetJumpsBehaviours();
	if (anim)
		anim->play("Jumping");
}

void BaseMombo::EnemyTutoJump(Vec2 enemyPos, float enemySize)
{
	int num;
	if (stomped) {
		num = 5;
		vel().y = enemyJumpForce * 1.5f;
	} else {
		vel().y = enemyJumpForce;
		num = Random::Range(1, 4);
	}
	currentWalljumpTimer = 0;
	if (anim)
		anim->play("Jumping");
	stomped = false;
	if (MomboManager::Instance)
		MomboManager::Instance->HitAnEnemy(Vec2(pos().x, enemyPos.y + 0.6f * enemySize), num, false);
	ResetJumpsBehaviours();
}

void BaseMombo::BrakeBoxJump()
{
	grounded = false;
	vel().y = dobleJumpForce;
	ResetJumpsBehaviours();
	if (anim)
		anim->play("StompRolling");
}

Co BaseMombo::Recoil(float posX)
{
	if (have_save() && save().GetUpgrade(11) > 0)
		co_return;
	isRecoiling = true;
	canApplyVelocity = false;
	_normalizeHorizontalSpeed = 0;
	vel() = Vec2(pos().x - posX < 0 ? -5.0f : 5.0f, 5);
	co_await wait_seconds(0.3f);
	canApplyVelocity = true;
	isRecoiling = false;
}

bool BaseMombo::JumpOnTopOfObject(Vec2 enemyPosition, float enemySize)
{
	float num = 0.75f, num2 = 0;
	Vec2 v = pos();
	if (danoTimer > now() && !wasGrounded)
		enemyPosition.y -= 0.2f;
	if (vel().y < -0.5f)
		num2 = 0.2f;
	if (wasGrounded && v.y - 0.1f < enemyPosition.y)
		return false;
	if (num > enemySize)
		return v.y > enemyPosition.y - (num - enemySize) - num2;
	return v.y + num > enemyPosition.y + enemySize;
}

Co BaseMombo::WallDash(bool isChangeMombo)
{
	isWalDashing = true;
	canApplyVelocity = false;
	wallJumping = true;
	if (_momboState == WallSliding)
		_momboState = Moving;
	ResetJumpsBehaviours();
	wallSlideTimer = 0;
	_normalizeHorizontalSpeed = wallSlideDirection;
	_rigidbody->gravity_scale = initialGravityScale;
	float currentVelAdictive = velAditive;
	auto dash_x = [&] { return wallStompForce.x * wallSlideDirection * (1 - velAditive * 0.75f * go->local_scale.x); };
	if (!isChangeMombo) {
		if (MomboManager::Instance)
			MomboManager::Instance->WallStompFx(wallSlideDirection);
		if (audio())
			audio()->PlayWallStomp();
		vel() = Vec2(dash_x(), wallStompForce.y);
		int num = _isFacingRight ? 1 : -1;
		Vec2 wc = wallChecker ? wallChecker->position() : pos();
		if (physics::raycast(wc, Vec2((float)num, 0), 0.05f, whatIsGround))
			Flip();
		if (anim)
			anim->play("JumpFlipping", 0, 0);
		currentDashTimer = wallStompTimer;
	} else {
		if (anim)
			anim->play("JumpFlipping", 0, 0);
		Vec2 v = vel();
		co_await wait_fixed();
		vel() = v;
	}
	float factorX = (wallStompForce.x - maxSpeed) / wallStompTimer * fdt() * 0.5f;
	while (currentDashTimer > 0 && !grounded && !stomped && _momboState == Moving) {
		if (currentVelAdictive != velAditive) {
			if (std::fabs(vel().x) > std::fabs(dash_x()))
				vel().x = dash_x();
			currentVelAdictive = velAditive;
		}
		currentDashTimer -= fdt();
		vel().x -= factorX * _normalizeHorizontalSpeed;
		if (std::fabs(vel().x) < 5)
			currentDashTimer = 0;
		co_await wait_fixed();
	}
	if (_momboState != SecondAbilityState) {
		wallJumping = false;
		if (_momboState != WallSliding && !stomped && !doubleJumped && !wallJumping && !isGliding && _momboState != VineSliding && !grounded &&
			anim)
			anim->play("Jumping");
		canApplyVelocity = true;
		isWalDashing = true; // as the original leaves it
	}
}

void BaseMombo::ResetMomboStats()
{
	EnableThisMombo();
	_momboState = Moving;
	grudWall = doubleJumped = grounded = wasGrounded = moveLeft = moveRight = stomped = false;
	invulnerable = isDashing = isGliding = usedSecondHability = isRecoiling = false;
	danoTimer = 0;
	velAditive = 0;
	canApplyVelocity = true;
	if (_rigidbody) {
		vel() = Vec2();
		_rigidbody->gravity_scale = initialGravityScale;
	}
	_normalizeHorizontalSpeed = 0;
	stompTimer = 0;
	if (anim)
		anim->play("NoneFx", 1, 0);
}

void BaseMombo::SetMomboStats(BaseMombo *last)
{
	EnableThisMombo();
	if (!last || last == this || !_rigidbody || !last->_rigidbody)
		return;
	posJump = last->posJump;
	doubleJumped = last->doubleJumped;
	grounded = last->grounded;
	danoTimer = last->danoTimer;
	velAditive = last->velAditive;
	wasGrounded = last->wasGrounded;
	moveLeft = last->moveLeft;
	moveRight = last->moveRight;
	if (!last->grudWall) {
		vel() = last->_rigidbody->velocity;
		_rigidbody->gravity_scale = last->_rigidbody->gravity_scale;
	}
	stomped = last->stomped;
	_normalizeHorizontalSpeed = last->_normalizeHorizontalSpeed;
	initialGravityScale = last->initialGravityScale;
	maxFallSpeed = last->maxFallSpeed;
	isDashing = last->isDashing;
	usedSecondHability = last->usedSecondHability;
	jumpTimer = last->jumpTimer;
	_momboState = last->_momboState == WallSliding || last->_momboState == Moving ? last->_momboState : Moving;
	canApplyVelocity = last->canApplyVelocity || last->isRecoiling;
	if (last->_isFacingRight != _isFacingRight)
		Flip();
}

bool BaseMombo::CheckInteractableObjects(int stp)
{
	Vec2 off(0.35f, -0.1f);
	RaycastHit a = physics::raycast(pos() - off, Vec2(0, -1), 0.25f, objectsLayerMask);
	RaycastHit b = physics::raycast(pos() + off, Vec2(0, -1), 0.25f, objectsLayerMask);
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
	return true;
}

Co BaseMombo::WallJump()
{
	wallJumping = true;
	if (_momboState == WallSliding)
		_momboState = Moving;
	if (anim)
		anim->set_bool("Sliding", false);
	ResetJumpsBehaviours();
	wallSlideTimer = 0;
	_normalizeHorizontalSpeed = wallSlideDirection;
	_rigidbody->gravity_scale = initialGravityScale;
	Flip();
	if (anim)
		anim->play("Jumping");
	currentWalljumpTimer = wallJumpTimer;
	if (MomboManager::Instance)
		MomboManager::Instance->WallJumpFx(wallSlideDirection);
	if (audio())
		audio()->PlayWallJump();
	float factorX = (wallJumpForce.x - maxSpeed) / wallJumpTimer * fdt();
	canStillJump = true;
	jumpTimer = now() + 0.2f;
	vel() = Vec2(wallJumpForce.x * wallSlideDirection * 3, jumpForce);
	while (jumpTimer > now() && pressingJumpBt && _momboState == Moving && canStillJump) {
		float t = jumpTimer - now();
		vel().y = jumpForce + 15 * t * t;
		vel().x += factorX * _normalizeHorizontalSpeed;
		co_await wait_seconds(fdt());
	}
	wallJumping = false;
	canApplyVelocity = true;
}

void BaseMombo::EnterInAntiGravity(float gravity, float fallSpeed)
{
	onAntiGravityArea = true;
	initialGravityScale *= gravity;
	maxFallSpeed = fallSpeed;
	_rigidbody->gravity_scale = isGliding ? 0.5f : initialGravityScale;
}

void BaseMombo::ExitAntiGravity()
{
	onAntiGravityArea = false;
	const Json &v = fscriptable(this, "_momboVariables");
	initialGravityScale = v["initialGravityScale"].f(1);
	maxFallSpeed = v["maxFallSpeed"].f();
	_rigidbody->gravity_scale = isGliding ? 0.5f : initialGravityScale;
}

void BaseMombo::OnEndAirStomp()
{
	if (MomboManager::Instance && MomboManager::Instance->stompBlockDestroyer)
		MomboManager::Instance->stompBlockDestroyer->set_active(false);
}

bool BaseMombo::message(const std::string &name, const Json *arg)
{
	if (name == "GenericJump") {
		GenericJump(arg ? arg->f() : jumpForce);
		return true;
	}
	if (name == "BrakeBoxJump") {
		BrakeBoxJump();
		return true;
	}
	if (name == "StompJump") {
		StompJump();
		return true;
	}
	if (name == "SetKilledByBlock") {
		SetKilledByBlock();
		return true;
	}
	return false;
}

MQ_BEHAVIOUR(BaseMombo, "BaseMombo");

// MomboController: the base Mombo, whose stomp, dash and wall dash wait for their abilities.
class MomboController : public BaseMombo {
public:
	MQ_CLONE(MomboController)
	void PressStompButton() override
	{
		if (have_save() && !save().stomp)
			return;
		BaseMombo::PressStompButton();
	}
	void PressedDashButton() override
	{
		if (pressingDashButton || (have_save() && !save().dash))
			return;
		preDash = now() + 0.05f;
		pressingDashButton = true;
		if (wallSlideTimer < now()) {
			if (grounded)
				start_coroutine(this, Dash(_isFacingRight ? 1 : -1));
			else if (!usedSecondHability)
				start_coroutine(this, SecondAbility());
		} else if (!have_save() || save().WallDash) {
			start_coroutine(this, WallDash());
		}
	}
	// Triple Jump (Filomena): the dash button in the air jumps a third time.
	Co SecondAbility() override
	{
		if (have_save() && save().GetUpgrade(12) > 0 && !usedSecondHability) {
			stomped = false;
			_momboState = SecondAbilityState;
			usedSecondHability = true;
			wallJumping = false;
			_rigidbody->gravity_scale = initialGravityScale;
			if (anim)
				anim->play("JumpFlipping");
			if (MomboManager *mm = MomboManager::Instance)
				mm->DoubleJumpFx();
			if (audio())
				audio()->PlayMomboDoubleJump();
			vel().y = dobleJumpForce;
			_momboState = Moving;
		}
		co_return;
	}
};
MQ_BEHAVIOUR(MomboController, "MomboController");

// The other forms share BaseMombo's moves until their own abilities are ported.
#define MQ_MOMBO_FORM(Class)                                                                                          \
	class Class : public BaseMombo {                                                                                  \
	public:                                                                                                           \
		MQ_CLONE(Class)                                                                                               \
	};                                                                                                                \
	MQ_BEHAVIOUR(Class, #Class)
MQ_MOMBO_FORM(FireMomboController);
MQ_MOMBO_FORM(LeafMomboController);
MQ_MOMBO_FORM(RockMomboController);
MQ_MOMBO_FORM(EletricMomboController);
MQ_MOMBO_FORM(EvilMomboController);

} // namespace mq

namespace mq {

void MomboManager::SpawnMomboCoin(const char *hud_field)
{
	CanvasManager *cm = CanvasManager::_canvasManager;
	Camera *cam = Camera::main();
	GameObject *prefab = ref_object_field("comboCoin");
	GameObject *img = cm ? cm->ref_object_field(hud_field) : nullptr;
	if (!cm || !cam || !prefab || !img || !img->active_in_hierarchy())
		return;
	Vec2 p = ui_position(img);
	Vec2 w = cam->screen_to_world().apply(Vec2(p.x, 720 - p.y));
	if (GameObject *coin = instantiate(prefab, w))
		coin->set_parent(cam->go, true);
}

// ComboMedal: the Mombo Coin grows where it appears, then flies along an arc into the Mombo.
class ComboMedal : public Component {
public:
	MQ_CLONE(ComboMedal)
	void start() override { start_coroutine(this, UpdatePosition()); }
	static Vec2 target()
	{
		BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
		return s ? s->momboPosition : Vec2();
	}
	Co UpdatePosition()
	{
		float scaleStart = ffloat(this, "scaleStart", 1.5f);
		float arc = 0; // ArchHeigth is never set in the game
		Vec3 s0 = go->local_scale;
		for (float k = 0; k < 1;) {
			k = std::min(1.0f, k + Time::deltaTime() * 2);
			float v = s0.x + (scaleStart - s0.x) * k;
			go->set_local_scale(Vec3(v, v, v));
			co_await next_frame();
		}
		Vec2 start = go->position();
		float dist0 = std::max(0.01f, (start - target()).length());
		Vec3 s1 = go->local_scale;
		float speed = 0, factor = 0, k = 0;
		for (;;) {
			float n = (go->position() - target()).length() / dist0;
			if (go->local_scale.x > 0.6f) {
				k = std::min(1.0f, k + Time::deltaTime() * 5);
				float v = s1.x + (n - s1.x) * k;
				go->set_local_scale(Vec3(v, v, v));
			}
			Vec2 t = target();
			factor += Time::deltaTime() * 0.05f;
			speed += factor;
			Vec2 c((start.x + t.x) * 0.5f, (start.y + t.y) * 0.5f + arc);
			float u = speed;
			Vec2 p = start * ((1 - u) * (1 - u)) + c * (2 * u * (1 - u)) + t * (u * u);
			go->set_position(p);
			if ((t - p).length() < 0.6f)
				break;
			co_await next_frame();
		}
		if (MomboManager::Instance)
			MomboManager::Instance->SetCollectRewardFx();
		go->set_active(false);
	}
};
MQ_BEHAVIOUR(ComboMedal, "ComboMedal");

} // namespace mq
