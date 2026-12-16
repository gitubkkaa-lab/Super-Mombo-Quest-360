// The game's scripts that other scripts call: their C++ declarations. Each is ported from the C# file of the
// same name in Assets/Scripts/Assembly-CSharp.
#pragma once

#include <cstring>
#include <map>

#include "../unity.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- localization

namespace localization {
bool load();
bool has_language(const std::string &name);
void set_language(const std::string &name);
const std::string &language();
// LocalizationManager.GetAllLanguages.
const std::vector<std::string> &languages();
std::string system_language();
// The translation of a term in the current language; empty when it has none.
std::string get(const std::string &term);
bool has_term(const std::string &term);
// LocalizationExtension.GetKeys: prefix1, prefix2... while the term has a translation (lines starting "@" are notes).
std::vector<std::string> numbered_keys(const std::string &prefix);
} // namespace localization

// GetComponent<BaseMombo>() != null: the object is one of the playable Mombos.
bool is_base_mombo(const GameObject *g);
std::string shop_probe();  // the shopkeepers and whether each shows, for the PC test bots
std::string store_probe(); // the open store's state, for the PC test bots

// ShakeEffect._shake.ShakeForce: shakes the camera, when the scene has a ShakeEffect.
void shake_screen(float force = 1);

// ------------------------------------------------------------------------------------------------- managers

class God : public Component {
public:
	enum Mombos { BaseMombo, FireMombo, LeafMombo, RockMombo, EletricMombo, EvilMombo };
	enum EnterInSceneWays { Exit, Teleport, NPC, Tome, Healing, LoadDirectly, GhostShipArena };
	static God *_god;
	bool developmentBuild = false, customBuild = false, checkVersion = false;
	bool isFirstLoad = true;
	bool enableSkinTotem = false, useRecoverRward = false;
	std::string playerName, gameVersion;
	int totalCoins = 200;
	float delayToFirstClickDialog = 0.75f, delayToClickDialog = 0.25f;
	int baseLifeAmount = 0;
	float bossTimer = 0, timeMultiplyer = 1;
	int enterInSceneWay = 0;
	bool adsShieldReceived = false;
	float gameFrameRate = 1;
	MQ_CLONE(God)
	void awake() override;
	void on_destroy() override;
	void GoToScene(int s, bool restart);
	void GameSavedConfig();
	void SetLanguage(const std::string &name);
};

class GameInputManager : public Component {
public:
	static GameInputManager *Instance;
	bool vibrate = true;
	float axisX = 0, axisY = 0;
	int currentControllerMap = 0; // 0 default, 1 interact NPC, 2 UI
	// Store canvases open: while any is, the UI map stays on whatever an NPC's trigger asks (on the console the
	// Mombo's colliders left and touched the shopkeeper's trigger again, which handed the pad back to the NPC map:
	// the store took no input and Y opened the map).
	static int storesOpen;
	bool switchMomboButonsEnabled = false;
	MQ_CLONE(GameInputManager)
	void awake() override;
	void on_destroy() override;
	void update(float dt) override;
	void InteractNPCControl();
	void UIControl();
	void DefaultController();
	void ChangeJoystickControllerEnableStatus(bool enable);
	void Vibrate(float amount, float duration);
};

class AudioManager : public Component {
public:
	static AudioManager *Instance;
	float defaultVolume = 0.8f;
	float musicVolume = 0.8f, sfxVolume = 0.8f;
	// The music playing isn't a region's (the menu theme, the intro story): the next level starts its region's,
	// as MapManager.LoadLevelData does while mapDataFile is still null.
	static bool regionMusicPending;
	MQ_CLONE(AudioManager)
	void awake() override;
	void on_destroy() override;
	void SetMusicVolume(float v);
	void SetSFXVolume(float v);
	// FMOD events by path ("event:/..."), played through the port's mixer (audio.cpp).
	void PlaySFX(const std::string &event);
	void PlayMusic(const std::string &event);
	void PlayerMusic(const std::string &region);
	void StopMusic();
	void PlayCursor() { PlaySFX("event:/SFX/UI/Cursor"); }
	void PlayConfirm() { PlaySFX("event:/SFX/UI/Confirm"); }
	void PlayCancel() { PlaySFX("event:/SFX/UI/Cancel"); }
	void PlayGenericFx(const std::string &event) { PlaySFX(event); }
	void PlayHitFx(int fxType, bool bullBoss = false)
	{
		(void)fxType;
		PlaySFX(bullBoss ? "event:/SFX/Bosses/MechBullBoss/MechBullHit" : "event:/SFX/Enemies/EnemyHit");
	}
	void PlayCrystalSpawnFx(int) { PlaySFX("event:/SFX/SurfacesProps/CrystalSpawn"); }
	void PlayMomboJump() { PlaySFX("event:/SFX/Mombo/MomboBasic/Jump"); }
	void PlayMomboDoubleJump() { PlaySFX("event:/SFX/Mombo/MomboBasic/DoubleJump"); }
	void PlayLandingFx() { PlaySFX("event:/SFX/Mombo/MomboBasic/NormalLanding"); }
	void PlayStompLandingFx() { PlaySFX("event:/SFX/Mombo/MomboBasic/StompLanding"); }
	void PlayMomboWallStick() { PlaySFX("event:/SFX/Mombo/MomboBasic/Stick"); }
	void PlayGroundStomp() { PlaySFX("event:/SFX/Mombo/MomboBasic/StompJump"); }
	void PlayStomp() { PlaySFX("event:/SFX/Mombo/MomboBasic/Stomp"); }
	void PlayWallJump() { PlaySFX("event:/SFX/Mombo/MomboBasic/WallJump"); }
	void PlayWallStomp() { PlaySFX("event:/SFX/Mombo/MomboBasic/WallStomp"); }
	void PlayMomboDamage() { PlaySFX("event:/SFX/Mombo/MomboVoice/BarkDamage"); }
	void PlayPause() { PlaySFX("event:/SFX/UI/Pause"); }
	void PlayCollectedCrystal() { PlaySFX("event:/SFX/Mombo/MomboEvents/GetCrystal"); }
	void SetMomboHeightVolume(float) {}
};

class CanvasManager : public Component {
public:
	static CanvasManager *_canvasManager;
	MQ_CLONE(CanvasManager)
	void awake() override;
	void start() override;
	void on_destroy() override;
	void HideMainCanvas();
	void ShowMainCanvas();
	void ActiveCanvas(bool b);
	void EnterCinematic()
	{
		if (GameObject *c = ref_object_field("cinematicCanvas")) {
			c->set_active(false);
			c->set_active(true);
		}
	}
	void Flash(float speed = 1)
	{
		if (GameObject *f = ref_object_field("flash")) {
			if (Animator *a = f->get<Animator>())
				a->speed = speed;
			f->set_active(true);
		}
	}
	void OpenSaveInfoPanel(bool open)
	{
		if (GameObject *p = ref_object_field("saveInfoPanel"))
			p->set_active(open);
	}
	// The playing HUD: lives, hearts, crystals, combo bar, pause.
	void set_object_active(const char *field_name, bool on)
	{
		if (GameObject *g = ref_object_field(field_name))
			g->set_active(on);
	}
	void set_text(const char *field_name, const std::string &t)
	{
		if (Text *x = ref_field<Text>(field_name))
			x->text = t;
	}
	int max_lives() const;
	int collectedComboCoins = 0;
	bool comboQuestsWasSet = false, cristalQuestsWasSet = false, crystalQuestComplete = false, comboCoinQuestsWasSet = false;
	void SetComboCoinQuest(bool hasCoin, bool collected);
	// The HUD turns gold once every quest of the room is done.
	void CheckPlatinedSprites();
	void hide_quest(const char *animator);
	void CheckQuestMomboCombo(int gotMaxCombo);
	void SetCollectedComboCoins();
	void SetLife();
	void RecoverLife();
	void SetCrystalsText(int collected);
	void UpdateScrenInfo();
	void FadeIn() { set_object_active("blackScreen", true); }
	void FadeOut();
	void EnterInAPlayableScene();
	void ExitOfAPlayableScene()
	{
		DesactiveComboHud();
		FadeIn();
	}
	void ShowPauseCanvas() { set_object_active("setupCanvas", true); }
	void HidePauseCanvas() { set_object_active("setupCanvas", false); }
	void UpdateComboBar(float amount);
	void DesactiveComboHud()
	{
		set_object_active("comboGroup", false);
		set_object_active("comboBarGroup", false);
	}
	void SetCombo(int combo);
	void HideQuestText();
	void ChangeTopLeftVisibility(bool visible)
	{
		for (GameObject *g : fobj_list(this, "topLeftList"))
			if (g)
				g->set_active(visible);
	}
	void MarkedCheckpoint() { set_object_active("checkpointFeedback", true); }
	bool CinematicIsShowing() const
	{
		GameObject *c = ref_object_field("cinematicCanvas");
		return c && c->active_self;
	}
	bool ComboBarIsShowing() const
	{
		Component *b = ref_field<Component>("comboBar");
		return b && b->go->active_in_hierarchy();
	}
	void SetCollectableCrystalsQuest(int current, int total);
	bool jailQuestsWasSet = false;
	void SetJailQuest(bool hasJail, bool opened);
};

// The arrow over the Mombo pointing at the room's recover shrine (or an arena door).
class RecoveryArrow : public Component {
public:
	RecoveryArrow *other = nullptr;
	GameObject *target = nullptr, *sprite = nullptr;
	Vec2 offset { 0, 0.37f };
	float min = 2, max = 1e9f;
	std::string recoverySceneName;
	int targetGeneration = -1; // the target belongs to the scene of this generation
	MQ_CLONE(RecoveryArrow)
	void awake() override;
	void fixed_update(float) override;
	void Show(const std::string &scene, GameObject *t, float distMin = 2, float distMax = 1e9f);
	void SetRotation();
};

// What the scene saves about itself (SavedLevelData).
struct SavedLevelData {
	std::string levelName;
	bool wasDiscovered = false;
	int comboStats = 0, crystalsStats = 0, momboCoinStats = 0;
	bool clearedArena = false, openedJail = false;
	std::vector<bool> openedPinata, interactedObject;
};

// The save: GameSaveData's fields, kept as a JSON document of the same names.
struct GameSaveData {
	std::string lastLoadedScene, currentScene = "Lair_Tuto1", checkPointScene = "Lair_Tuto1";
	int currentLives = 3, currentHP = 2;
	int activeMombo = 0;
	bool completedTutorial = false;
	bool stomp = true, dash = true, wallJump = true, WallDash = true, map = true, changeMombo = false;
	float timePlayed = 0, timeAttack = 0;
	int enterInSceneWay = 0;
	bool currentSceneIsBoss = false;
	std::string lastTotemRoom;
	int currentRegion = 0;
	int totalCrystals = 0, totalCoins = 0;
	std::map<std::string, bool> bossKilled { { "Fire", false }, { "Leaf", false }, { "Rock", false },
		{ "Eletric", false }, { "Evil", false }, { "MiniBoss", false } };
	std::vector<int> upgradeLevels = std::vector<int>(18, 0); // GameSaveData.UpgradeTye, bought from Filomena/Ursula
	std::map<std::string, SavedLevelData> levels;
	// The village: rescued shopkeepers and animals, finished houses, Thoma's talk at the coin door.
	std::map<std::string, bool> rescued, unlockedAnimals, animalHouseQuest;
	// Coin doors opened in rooms whose BaseSceneManager doesn't list them as persistent: "scene/door name".
	std::map<std::string, bool> openedDoors;
	int coinsCollectedInTutorial = 0;
	bool tomeOnDsiCoinDoorTalked = false, EvilMomboKilled = false, finalHistoryShowed = false;
	// Thoma's one-time talks (AddDialogUsed), his line in each free room (tomeOnFreeAreaDialogs), the arenas whose
	// totem now teleports (unlockedTeleport).
	std::map<std::string, bool> dialogsUsed, unlockedTeleport;
	std::map<std::string, int> tomeOnFreeAreaDialogs;
	bool DialogUsed(const std::string &k) const { return dialogsUsed.count(k) && dialogsUsed.at(k); }
	void AddDialogUsed(const std::string &k) { dialogsUsed[k] = true; }
	// Upgrades (Filomena's and Ursula's) and Alfredo's items (ItemType): bought, and up to maxItemSlots() equipped.
	std::vector<bool> alfredoItemsBool = std::vector<bool>(16, false);
	std::vector<int> equipedItems;
	// Skins: each Mombo's current one (0 the default), and the ones received.
	int momboBasicSkin = 0;
	bool receivedGoldSkin = false, receivedKingSkin = false;
	int GetUpgrade(int t) const { return t >= 0 && t < (int)upgradeLevels.size() ? upgradeLevels[t] : 0; }
	bool itemIsEquiped(int item) const
	{
		for (int e : equipedItems)
			if (e == item)
				return true;
		return false;
	}
	bool itemBought(int item) const { return item >= 0 && item < (int)alfredoItemsBool.size() && alfredoItemsBool[item]; }
	int maxItemSlots() const { return 1 + GetUpgrade(1); }
	bool hasEmptyItemSlot() const { return (int)equipedItems.size() < maxItemSlots(); }
	void EquipItem(int item)
	{
		if (hasEmptyItemSlot() && !itemIsEquiped(item))
			equipedItems.push_back(item);
	}
	void UnequipItem(int item)
	{
		for (size_t i = 0; i < equipedItems.size(); i++)
			if (equipedItems[i] == item) {
				equipedItems.erase(equipedItems.begin() + (long)i);
				return;
			}
	}
	bool MomboIsUnlocked(int mombo) const
	{
		static const char *const boss[] = { "", "Fire", "Leaf", "Rock", "Eletric" };
		if (mombo >= 1 && mombo <= 4)
			return bossKilled.count(boss[mombo]) && bossKilled.at(boss[mombo]);
		if (mombo == 5)
			return finalHistoryShowed;
		return true;
	}
};

class SaveLoadManager : public Component {
public:
	static SaveLoadManager *Instance;
	int currentSaveSlot = 0, maxSlot = 3;
	GameSaveData loadedData;
	MQ_CLONE(SaveLoadManager)
	GameSaveData &data() { return loadedData; }
	void awake() override;
	void on_destroy() override;
	void NewGame() { NewGame(currentSaveSlot); }
	void NewGame(int slot);
	void LoadSavedData(int slot, bool clear = false);
	void SaveData();
	bool SaveDataFileExist(int slot) const;
	bool haveSavedData() const;
	// The signed-in profile the slots belong to: save/<profile>/slotN.json. Without profiles (PC) the slots are
	// save/slotN.json; with them and nobody signed in there are none.
	std::string profile;
	void SetProfile(const std::string &gamertag);
	// The player pref of the King Mombo skin from the Konami code: one per profile, as the saves; "" with nobody signed in.
	std::string KingSkinPref() const;
	bool HasProfile() const;
	void ClearLoadedData() { loadedData = GameSaveData(); }
	GameSaveData LoadSaveDataFile(int slot);
};

class BaseMombo;

// CrystalText.SetText (props.cpp): the "+N" over what gave crystals.
void crystal_text_set(Component *c, const std::string &text, Vec2 pos, int comboHits);

class MomboManager : public Component {
public:
	static MomboManager *Instance;
	static bool lastsceneDied, comboLost;
	BaseMombo *_baseMombo = nullptr;
	BaseMombo *_mombo = nullptr, *_fireMombo = nullptr, *_leafMombo = nullptr, *_rockMombo = nullptr, *_eletricMombo = nullptr,
			  *_evilMombo = nullptr;
	// Fx
	GameObject *jumpFx = nullptr, *hitFx = nullptr, *landingFx = nullptr, *landingImpactFx = nullptr, *dashFx = nullptr,
			   *doubleJumpFx = nullptr, *wallJumpFx = nullptr, *wallStomp = nullptr, *deathFx = nullptr;
	std::vector<GameObject *> stoneFx, collectRewardFx;
	std::vector<Component *> crystalPool, crystalFx, crystalTextFx;
	int currentCrystalTextFx = 0;
	void SetCrystalReceivedFx(int total, Vec2 pos, bool enemyHit);
	Component *_floatingLife = nullptr;
	// Combo
	Curve comboCurve, comboLossCurve;
	int currentCombo = 0, killedEnemiesSequence = 0, crystalsToReceive = 0, currentCrystal = 0, collectedCrystals = 0;
	float comboTimer = 0, miniComboTimer = 0, maxcomboTimer = 4, firstHitBonus = 1.5f, enemyHitTimeAmount = 1.25f,
		  crystalTimeValue = 0.18f, getHarderToCompletePoint = 0.75f, percentageAfterHarderPoint = 2, pointAfterRecoverLife = 0.3f,
		  arenaBonusTimer = 1;
	Vec2 lastEnemyPos;
	bool collectedMomboComboCoinInThisLevel = false, collectedTimeCrystalInThisLevel = false, changedScene = false;
	// Mombo's shared objects
	GameObject *wallChecker = nullptr, *groundCheck = nullptr, *spriteObject = nullptr, *momboTrailFx = nullptr, *walkFX = nullptr;
	Animator *anim = nullptr;
	SpriteRenderer *_renderer = nullptr;
	uint32_t whatIsGround = 0, whatIsWall = 0, objectsLayerMask = 0;
	GameObject *arenaShield = nullptr, *platineMedalShield = nullptr, *adsShield = nullptr, *stompBlockDestroyer = nullptr;
	GameObject *screenColorPanelFx = nullptr;
	Image *screenColorImageFx = nullptr;
	Color damageColorFx { 1, 0, 0, 1 };
	// Alfredo's artifacts (MomboManager.UpdateEquipmentStatus sets these from the equipped ones)
	bool oldClockIsEquiped = false, magicShieldIsActive = false, magicShield = false, evilRing = false;
	float oldClockTimeFactor = 0, oldClockVel = 1, oldClockTimer = 0, freezeTimer = 0, magicFeather = 1;
	float manicCrystalFactor = 1, manicCrystalFreezeFactor = 0, abundaciaCristalina = 1, vampiricAmulet = 0;
	float magicShielTimer = 0, currentMagicShieldTimer = 0;
	GameObject *magnet = nullptr, *evilRingExplosion = nullptr, *magicShieldObject = nullptr, *cuecaFx = nullptr;
	Color arenaShieldColorFx { 0, 1, 1, 1 }, adsShieldColorFx { 1, 1, 1, 1 }, gatunoShortColorFx { 1, 1, 1, 1 };
	Co MagicShieldEffect();
	void SetEquipmentOnEnter(); // the arena shield, the Locket of Renewal and the Platinum Medal, on entering a room
	void SetPlatineHeart(bool on);
	static float item_value(int item);
	static float item_extra(int item);
	// Walk and saliva fx
	std::vector<Animator *> walkPoolFX;
	int currentWalkFx = 0, lastWalkFxAnimationRnd = 0, currentStoneFx = 0, currentRewardFx = 0, currentCystalFx = 0;
	float walkTimeInterval = 0.75f, walkDistanceInterval = 0.5f, rewardFxTimer = 0;
	GameObject *pointSaliva = nullptr;
	std::vector<SpriteRenderer *> momboSalivaFx;
	int currentSalivaFx = 0;
	float lastPointY = 0;
	bool MomboIsDead = false;
	MQ_CLONE(MomboManager)

	GameObject *player() const;
	Vec2 mombo_pos() const;
	void awake() override;
	void start() override;
	void update(float) override;
	void on_destroy() override;
	void UpdateEquipmentStatus();
	void ChangeMombo(int mombo, bool ignoreIfSame = false);
	// The basic Mombo's skin: BaseMombo.skins[skin], an override of its animator controller (0 the default).
	void ChangeMomboSkin(int skin);
	int defaultMomboController = -1;
	void DisableAllMomboScrips();
	void LooseLife(int damage);
	void ScreenColorEffect(Color color);
	void SetLife(bool isCombo);
	void RecoverLife(bool shrine, bool isCombo);
	void RecoverInShrine();
	Co MomboDeath();
	void SetSlidingFx();
	void EndSlidingFx();
	void OnUIRewiredMapSet() {}
	static void replay(GameObject *fx, Vec2 at);
	void DashFx() { replay(dashFx, mombo_pos()); }
	void JumpFx() { replay(jumpFx, mombo_pos()); }
	void DoubleJumpFx() { replay(doubleJumpFx, mombo_pos()); }
	void LandingFx() { replay(landingFx, mombo_pos()); }
	void LandingImpactFx() { replay(landingImpactFx, mombo_pos()); }
	void WallJumpFx(int dir);
	void WallStompFx(int dir);
	void ShakeFx() { shake_screen(1); }
	void SetWalkFx();
	void SetCollectRewardFx();
	void HitAnEnemy(Vec2 v, int type, bool addHit);
	void AddHit();
	Co MaxComboFx();
	// A Mombo Coin flies from the CanvasManager image named by `hud_field` to the Mombo (the comboCoin prefab).
	void SpawnMomboCoin(const char *hud_field);
	void AddComboTimer(float amount, bool isEnemy = true);
	void CollectCrystalFx(Vec2 pos);
	void BrakeStoneFx(Vec2 pos);
	void CollectCrystals(Vec2 pos);
	void ReceiveCrystals(int c);
	void SpawnCrystals(int amount, Vec2 pos, bool dropedByEnemy);
	void BrakeCrystalBlock(int amount, Vec2 pos);
	void SetEnemyDeath(Vec2 pos, int sprite, int dir);
	void EnemyComboTrailFx(Vec2 pos);
	// The "!" over an enemy that has seen the Mombo (the enemyAlertFx pool).
	void EnemyAlert(GameObject *enemy, float enemySize, Vec2 offset);
	int currentEnemyAlert = 0;
	std::vector<GameObject *> enemyDeathFx, enemyComboTrails;
	int currentEnemyExplosionFx = 0, currentEnemyTrail = 0;
	void GiveEnemyCrystals();
	void SetCollectedCrystals(int collected, int total);
	void GetHPUp(int amount);
	void ExitScene();
	void EnterScene(Vec2 pos, bool isMombo = false);
	// Game over: back at the last healing point, 10% (crystalsPercentLoseOnDeath) of the gems are lost.
	void LoseCrystals();
	Co LosingCrystalFX(Component *crystalText, int maxCrystals);
	int currentCrystalTextRedFx = 0;
	void SetComboBarVariables();
	float GetNormalizedComboTimer() const { return maxcomboTimer > 0 ? comboTimer / maxcomboTimer : 0; }
	Co ComboCoroutine();
	Co Slowdown();
	void Jump();
	void Stomp();
	void Dash();
	void OnEndStomp() {}
	void OnEndGroundStomp() {}
	void OnEndDash() {}
	bool message(const std::string &name, const Json *arg) override;
};

// BaseEnemy: what the Mombo touches that hurts or can be stomped. Enemies themselves come later; spikes use it now.
class BaseEnemy : public Component {
public:
	enum DamageType { Simple, Spike, NoDamage, Object, SpikeTemp, Ignore };
	float vel = 0, size = 0.5f, verifyPositionRate = 0.1f;
	int life = 1, damage = 1, dir = 1, initialLife = 1;
	int _damageType = Simple;
	int enemyDeathSprite = -1;
	bool constantCollision = false, invulnerable = false, alive = true, isWallSpikes = false, wasGrounded = false;
	bool read_fields = true; // false when made at runtime (EnemySpike under Spikes)
	Rigidbody2D *_rigid = nullptr;
	GameObject *wallChecker = nullptr, *groundChecker = nullptr;
	uint32_t whatIsWall = 0, whatIsGround = 0;
	// Blink: the white flash when hit.
	bool _canBlink = false;
	SpriteRenderer *_renderer = nullptr;
	int _amount = 0;
	float _duration = 0, _interval = 0;
	MQ_CLONE(BaseEnemy)
	void read_enemy_fields();
	virtual void Blink();
	Co BlinkCoroutine(float fade);
	// The boss's hits land only after a delay; the Mombo checks this before hurting itself on it.
	virtual bool WaitingDelayHit() { return false; }
	void awake() override;
	void start() override;
	virtual void Damage(int d);
	virtual void Death();
	virtual void MomboHit(int damage, bool stompState);
	virtual void SetVelocity();
	virtual void Flip();
	virtual Co WallCheck();
	bool message(const std::string &name, const Json *arg) override;
};

// BaseMombo and MomboController: the playable Mombo.
class BaseMombo : public Component {
public:
	enum MomboState { Moving, WallSliding, VineSliding, SecondAbilityState, Gliding, QuickSand };
	float jumpForce = 0, vineSlidingVel = 0, maxSpeed = 0, acel = 0, desacel = 0, initialGravityScale = 1, dobleJumpForce = 0,
		  enemyJumpForce = 0, maxFallSpeed = 0, velYWallJump = 0, stompDelay = 0, wallSlideVelY = 0, wallJumpTimer = 0,
		  wallStompTimer = 0, groundStompTimer = 0, invulnerableAfterHitedTime = 0, lastEnemyHitTimer = 0;
	Vec2 wallJumpForce, wallStompForce, groundStopForce;
	Vec3 groundRadius;
	Collider *bodyBox = nullptr; // the body's own box, for the ground check over its flat bottom
	Animator *anim = nullptr;
	Rigidbody2D *_rigidbody = nullptr;
	GameObject *wallChecker = nullptr, *groundCheck = nullptr, *momboTrailFx = nullptr, *walkFX = nullptr;
	SpriteRenderer *_renderer = nullptr;
	uint32_t whatIsGround = 0, whatIsWall = 0, objectsLayerMask = 0;
	int thisMomboAnimator = -1;
	std::vector<int> skins;
	MomboState _momboState = Moving;
	bool canApplyVelocity = true, _isFacingRight = true, canUseController = true;
	bool moveLeft = false, doubleJumped = false, moveRight = false, pressingJumpBt = false, stomped = false, wallJumping = false;
	bool invulnerable = false, isDashing = false, isGliding = false, usedSecondHability = false, canStillJump = false;
	bool pressingDashButton = false, grudWall = false, grudIsVertical = false, grounded = true, wasGrounded = true;
	bool isWalDashing = false, isRecoiling = false, hasWall = false, isKilledByBlock = false, onAntiGravityArea = false;
	bool referenceSetted = false, enteringInScene = false;
	float danoTimer = 0, jumpTimer = 0, preDash = 0, preJump = 0, posJump = 0, highestHeight = 0, currentWalljumpTimer = 0;
	float wallSlideTimer = 0, stompTimer = 0, currentDashTimer = 0, stompSpamTimer = 0;
	int _normalizeHorizontalSpeed = 0, wallSlideDirection = 0, lookingDirection = 1;
	float velMultiplyer = 1, velAditive = 0, antigravityEnemyJumpMult = 0.75f, ComboLossRate = 1;
	Collider *wallCol = nullptr;
	Vec2 lastWalkPosition;
	float lastWalkTime = 0;
	MQ_CLONE(BaseMombo)

	Vec2 &vel() { return _rigidbody->velocity; }
	Vec2 pos() const { return go->position(); }
	void awake() override;
	void start() override;
	void on_disable() override;
	void fixed_update(float) override;
	virtual void HandleInput();
	void Move();
	void Flip();
	void SetWalkFx();
	void EnemyJump(Vec2 enemyPos, float enemySize, int enemyHp, bool hasDamage, bool bullboss = false);
	void SetKilledByBlock();
	void Damage(Vec2 v, int damageAmount, BaseEnemy *enemy = nullptr);
	void EnemyColision(BaseEnemy *b);
	void GroundStomp();
	Co Dash(int dir, bool isChangeMombo = false);
	void SetTrailActive(bool b)
	{
		if (momboTrailFx)
			momboTrailFx->set_active(b);
	}
	void PressedJumpButton();
	virtual void PressStompButton();
	virtual void PressedDashButton();
	virtual Co SecondAbility();
	Co Jump(bool isRejump = false);
	void StompJump();
	void AirStomp();
	void StickyWallEnter(bool vertical, Vec2 stickyPosition);
	void StickyWallExit(bool) { grudWall = false; velMultiplyer = 1; }
	void GenericJump(float force);
	void EnemyTutoJump(Vec2 enemyPos, float enemySize);
	void BrakeBoxJump();
	virtual void AddDashTimer() {}
	void DisableThisMombo() { go->set_active(false); }
	void EnableThisMombo() { go->set_active(true); }
	Co Recoil(float posX);
	bool JumpOnTopOfObject(Vec2 enemyPosition, float enemySize);
	Co WallDash(bool isChangeMombo = false);
	void ResetMomboStats();
	void SetMomboStats(BaseMombo *lastBase);
	bool CheckInteractableObjects(int stp);
	void ResetJumpsBehaviours() { doubleJumped = stomped = usedSecondHability = false; }
	Co WallJump();
	void EnterInAntiGravity(float gravity, float fallSpeed);
	void ExitAntiGravity();
	void SetAllReferences(bool force);
	void OnEndAirStomp();
	virtual void OnLifeRecovery(bool) {}
	virtual void OnMomboDeath() {}
	virtual void SwitchToThisMombo() {}
	bool message(const std::string &name, const Json *arg) override;
};

// The scene's manager: entering and leaving rooms, the scene's saved state, pause.
class BaseSceneManager : public Component {
public:
	enum ExitOffsetReference { LeftTop, RightTop, LeftBottom, RightBottom };
	static BaseSceneManager *_baseSceneManager;
	static bool changeSceneWithExit;
	bool isPlayableScene = false, bossScene = false, isGhostShip = false, isArena = false, isCreditScene = false;
	bool forceBossScene = false, isEvilMombo = false, isNightmareKingBoss = false, isFirstTime = false, sceneChanging = false;
	bool paused = false;
	std::string bossTotemRoomName;
	int maxSceneCombo = 0, totalCrystalsInScene = 0, totalCrystalsCollected = 0, _thisRegion = 9;
	Vec2 momboPosition;
	std::vector<class Exit *> _exits;
	void SaveSceneData(bool saveGame = true);
	SavedLevelData _thisSceneSavedData;
	Tilemap *tileMap = nullptr;
	GameObject *npcPosition = nullptr, *ghostShipNPC = nullptr, *teleportPosition = nullptr, *healingTransform = nullptr;
	float questPanelMax = 10, questPanelMin = 1.5f;
	MQ_CLONE(BaseSceneManager)
	void awake() override;
	void start() override;
	void fixed_update(float) override;
	void on_destroy() override;
	bool IsPaused() const { return paused; }
	void PauseGame();
	void ShowMap(bool b);
	std::string GetSceneName() const { return SceneManager::ActiveSceneName(); }
	void AddEnemyInScene(int hp)
	{
		if (!isArena)
			maxSceneCombo += hp;
	}
	void GetSceneData();
	// Arena counts the enemies that die; others ignore it.
	virtual void EnemyDeath() {}
	void CollectComboCoin();
	void CollidedWithExit(const std::string &level);
	void LoadSceneDirectly(const std::string &level);
	void RestartScene();
	void SetExitStrings();
	Vec2 GetExitPosition();
	void ExitGame();
};

// An Exit's object and which corner of the room it is (level.cpp).
GameObject *exit_object(Exit *e);
int exit_reference(Exit *e);

// The region maps: each room's neighbours (MapManager and LevelData).
namespace map_data {
struct ExitData {
	std::string roomName;
	int exitId = -1;
	Vec2 exitPosition;
};
struct LevelData {
	std::string levelName;
	int region = 0;
	Vec2 roomPosition, roomSize;
	ExitData exits[4]; // LeftTop, RightTop, LeftBottom, RightBottom
	int levelType = 0;
	bool found = false;
};
const char *region_name(int region);
LevelData level(int region, const std::string &scene);
std::vector<std::string> room_names(int region);
} // namespace map_data

class CameraFolow : public Component {
public:
	enum CameraState { FollowMombo, InteractingNPC, TargetCameraState, GoingToMombo, MomboIntro };
	static CameraFolow *_camera;
	float offSetX = 0, minY = 0, maxY = 0, minX = 0, maxX = 0;
	float _x = 0, _y = 0, camVel = 0;
	Vec2 targetPosition, NPCPosition, offsetIntroScene { 0, 0.1f }, cameraStartPosition;
	bool cameraWasSet = false, initialized = false, skyScaled = false;
	float viewSize = 0; // this scene's orthographic size: the wide view, cut to what the level is tall
	// The level's drawn area (the limits' frame): no view, panning to an NPC or zoomed, shows past it.
	bool hasEdges = false;
	float edgeL = 0, edgeR = 0, edgeB = 0, edgeT = 0;
	Vec2 keep_inside(Vec2 p) const;
	// Arena and boss fights: the camera holds this x (the closed arena fits the screen) and only follows up and down.
	bool xLocked = false;
	float lockedX = 0;
	void LockX(float x) { xLocked = true; lockedX = x; }
	int cameraState = FollowMombo;
	GameObject *momboIntro = nullptr;
	MQ_CLONE(CameraFolow)
	void awake() override;
	void start() override;
	void on_destroy() override;
	void late_update(float) override;
	Co Start();
	void SetCameraPosition();
	void CameraFolowSmooth();
	void CameraFolowIntro();
	void InteractWithNPC(float size, Vec2 npcPos);
	void TargetCamera(float size, Vec2 npcPos);
	void ReturnToFollowMombo();
	Co GoToMombo(Vec2 newMomboPosition, float vel, float timeToStayPaused, float distance);
	Co FadeTimeScale(float timeToStayPaused);
	Co CameraPan(float ortoSize);
	void ResetStart();
};

// ------------------------------------------------------------------------------------------------- SimpleDialog

// The dialog box NPCs speak through (village.cpp). A talk can change speaker between lines: onChangePhrase(i) runs
// after line i is confirmed, and may move the box, retitle it or ask for a pause before the next line.
class SimpleDialog : public Component {
public:
	static SimpleDialog *Instance;
	GameObject *panel = nullptr, *confirmKeyObj = nullptr;
	Text *textTitle = nullptr, *text = nullptr;
	bool changeCameraPosition = true, changeCameraCinematic = true;
	std::vector<std::string> phrases;
	std::function<void()> callback;
	std::function<void(int)> onChangePhrase;
	int currentPhrase = 0;
	float extraTime = 0, timeToWaitNext = 0;
	bool IsShowing = false, clicked = false, needWaitForNext = false, needChangePosition = false, needChangeTitle = false;
	Vec2 newPosition;
	std::string newTitle;
	MQ_CLONE(SimpleDialog)
	void awake() override;
	void on_destroy() override;
	void update(float) override;
	GameObject *title_box() const { return textTitle ? textTitle->go->parent : nullptr; }
	void Show(const std::string &title, std::vector<std::string> list, Vec2 position, std::function<void()> done = {},
		float extra = 0, std::function<void(int)> changed = {});
	// A line that stays while the Mombo is near (no confirm key, no cinematic); without a title, no title box.
	void SimpleShow(const std::string &title, const std::string &phrase, Vec2 position);
	void SimpleShow(const std::string &phrase, Vec2 position) { SimpleShow(std::string(), phrase, position); }
	void Close()
	{
		if (panel)
			panel->set_active(false);
	}
	void SetWaitForNext(float t)
	{
		needWaitForNext = true;
		timeToWaitNext = t;
	}
	void ChangeDialogPositionOnNext(Vec2 p)
	{
		needChangePosition = true;
		newPosition = p;
	}
	void ChangeTitle(const std::string &t)
	{
		needChangeTitle = true;
		newTitle = t;
	}
	Co Showing();
};

} // namespace mq
