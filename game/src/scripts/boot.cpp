// The start of the game: the logo, the controller notice, and the managers God keeps for the whole run.
#include "scripts.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- LogoSceneManager

class LogoSceneManager : public Component {
public:
	MQ_CLONE(LogoSceneManager)
	void start() override { start_coroutine(this, ShowLogo()); }
	Co ShowLogo()
	{
		co_await wait_seconds(ffloat(this, "timeToWait"));
		SceneManager::LoadScene(fstring(this, "sceneToLoad"));
	}
};
MQ_BEHAVIOUR(LogoSceneManager, "LogoSceneManager");

// ------------------------------------------------------------------------------------------------- God

God *God::_god = nullptr;

void God::awake()
{
	if (_god) {
		destroy(go);
		return;
	}
	_god = this;
	developmentBuild = false; // the console build never shows the debug tools
	customBuild = fbool(this, "customBuild");
	checkVersion = fbool(this, "checkVersion");
	totalCoins = fint(this, "totalCoins", 200);
	gameVersion = fstring(this, "gameVersion");
	delayToFirstClickDialog = ffloat(this, "delayToFirstClickDialog", 0.75f);
	delayToClickDialog = ffloat(this, "delayToClickDialog", 0.25f);
	baseLifeAmount = fint(this, "baseLifeAmount");
	bossTimer = ffloat(this, "bossTimer");
	timeMultiplyer = ffloat(this, "timeMultiplyer", 1);
	enableSkinTotem = fbool(this, "enableSkinTotem");
	useRecoverRward = fbool(this, "useRecoverRward");
	dont_destroy_on_load(go);
	const char *managers[] = { "xboxController", "inputManager", "audioManager", "canvasManager", "steamController",
		"adsManager", "iapManager", "notificationspManager", "googlePlayManager" };
	for (const char *m : managers) {
		if (!std::strcmp(m, "inputManager") && GameInputManager::Instance)
			continue;
		if (!std::strcmp(m, "audioManager") && AudioManager::Instance)
			continue;
		if (!std::strcmp(m, "canvasManager") && CanvasManager::_canvasManager)
			continue;
		if (GameObject *prefab = ref_object_field(m))
			dont_destroy_on_load(instantiate(prefab));
	}
	playerName = PlayerPrefs::GetString("PlayerName");
}

void God::on_destroy()
{
	if (_god == this)
		_god = nullptr;
}

void God::GoToScene(int s, bool restart)
{
	if (MomboManager::Instance)
		destroy(MomboManager::Instance->go);
	if (!restart && SaveLoadManager::Instance)
		SaveLoadManager::Instance->data().lastLoadedScene = "";
	SceneManager::LoadScene(s);
}

void God::GameSavedConfig()
{
	if (AudioManager::Instance) {
		AudioManager::Instance->SetMusicVolume(PlayerPrefs::HasKey("Music_Volume") ? PlayerPrefs::GetFloat("Music_Volume")
																					 : AudioManager::Instance->defaultVolume);
		AudioManager::Instance->SetSFXVolume(PlayerPrefs::HasKey("Sfx_Volume") ? PlayerPrefs::GetFloat("Sfx_Volume")
																				 : AudioManager::Instance->defaultVolume);
	}
	if (PlayerPrefs::HasKey("Language"))
		SetLanguage(PlayerPrefs::GetString("Language"));
	else
		SetLanguage(localization::system_language());
	if (PlayerPrefs::HasKey("Vibrate") && GameInputManager::Instance)
		GameInputManager::Instance->vibrate = PlayerPrefs::GetInt("Vibrate") == 1;
}

void God::SetLanguage(const std::string &name)
{
	if (localization::has_language(name))
		localization::set_language(name);
}

MQ_BEHAVIOUR(God, "God");

// ------------------------------------------------------------------------------------------------- XBoxControlllerSceneManager

class XBoxControlllerSceneManager : public Component {
public:
	MQ_CLONE(XBoxControlllerSceneManager)
	void start() override
	{
		start_coroutine(this, ShowLogo());
		if (GameInputManager::Instance)
			GameInputManager::Instance->UIControl();
		if (CanvasManager::_canvasManager)
			CanvasManager::_canvasManager->HideMainCanvas();
	}
	Co ShowLogo()
	{
		co_await wait_until([] { return God::_god != nullptr; });
		co_await wait_seconds(ffloat(this, "timeToWait"));
		CanvasGroup *cg = ref_field<CanvasGroup>("cg");
		float fade = ffloat(this, "fadeTime", 0.5f);
		float t = 1;
		while (t > 0) {
			t = Mathf::Clamp01(t - Time::fixedDeltaTime() * (1.0f / fade));
			if (cg)
				cg->alpha = t;
			co_await next_frame();
		}
		if (God::_god->customBuild) {
			GameInputManager::Instance->DefaultController();
			CanvasManager::_canvasManager->ShowMainCanvas();
		}
		SceneManager::LoadScene(God::_god->checkVersion ? fstring(this, "sceneToCheckVersion") : fstring(this, "sceneToLoad"));
	}
};
MQ_BEHAVIOUR(XBoxControlllerSceneManager, "XBoxControlllerSceneManager");

// ------------------------------------------------------------------------------------------------- GameInputManager

GameInputManager *GameInputManager::Instance = nullptr;

void GameInputManager::awake()
{
	if (Instance && Instance != this) {
		destroy(go);
		return;
	}
	Instance = this;
	dont_destroy_on_load(go);
	DefaultController();
}

void GameInputManager::on_destroy()
{
	if (Instance == this)
		Instance = nullptr;
}

int GameInputManager::storesOpen = 0;

void GameInputManager::InteractNPCControl()
{
	if (storesOpen > 0) {
		UIControl();
		return;
	}
	input::set_category_enabled(0, false);
	input::set_category_enabled(1, true);
	input::set_category_enabled(2, false);
	currentControllerMap = 1;
}

void GameInputManager::UIControl()
{
	if (MomboManager::Instance)
		MomboManager::Instance->OnUIRewiredMapSet();
	input::set_category_enabled(0, false);
	input::set_category_enabled(1, false);
	input::set_category_enabled(2, true);
	currentControllerMap = 2;
}

void GameInputManager::DefaultController()
{
	if (storesOpen > 0) {
		UIControl();
		return;
	}
	input::set_category_enabled(0, true);
	input::set_category_enabled(1, false);
	input::set_category_enabled(2, false);
	currentControllerMap = 0;
}

void GameInputManager::ChangeJoystickControllerEnableStatus(bool enable)
{
	input::set_all_enabled(enable);
	if (enable) {
		if (currentControllerMap == 1)
			InteractNPCControl();
		else if (currentControllerMap == 2)
			UIControl();
		else
			DefaultController();
	}
}

void GameInputManager::update(float)
{
	axisX = input::get_axis("AxisX");
	axisY = input::get_axis("AxisY");
}

void GameInputManager::Vibrate(float amount, float duration)
{
	if (vibrate)
		input::set_vibration(amount, duration);
}

MQ_BEHAVIOUR(GameInputManager, "GameInputManager");

// ------------------------------------------------------------------------------------------------- CanvasManager

CanvasManager *CanvasManager::_canvasManager = nullptr;

void CanvasManager::awake()
{
	if (!_canvasManager) {
		_canvasManager = this;
		dont_destroy_on_load(go);
	}
}

void CanvasManager::on_destroy()
{
	if (_canvasManager == this)
		_canvasManager = nullptr;
}

void CanvasManager::start()
{
	if (GameObject *m = ref_object_field("mapCanvas"))
		m->set_active(false);
	set_object_active("iapBtn", false);
}

void CanvasManager::HideMainCanvas()
{
	if (Canvas *c = ref_field<Canvas>("mainCanvas"))
		c->enabled = false;
}

void CanvasManager::ShowMainCanvas()
{
	if (Canvas *c = ref_field<Canvas>("mainCanvas"))
		c->enabled = true;
	if (GameObject *cin = ref_object_field("cinematicCanvas"))
		if (Animator *a = cin->get<Animator>())
			a->play("Hide");
}

void CanvasManager::ActiveCanvas(bool b)
{
	if (GameObject *c = ref_object_field("mainCanvas"))
		c->set_active(b);
}

MQ_BEHAVIOUR(CanvasManager, "CanvasManager");

} // namespace mq

// ------------------------------------------------------------------------------------------------- CanvasManager HUD

namespace mq {

// God.baseLifeAmount + Filomena's Extra Life levels + Alfredo's Turtle Life (5) when equipped.
int CanvasManager::max_lives() const
{
	int n = God::_god ? God::_god->baseLifeAmount : 0;
	if (SaveLoadManager::Instance) {
		const GameSaveData &d = SaveLoadManager::Instance->loadedData;
		n += d.GetUpgrade(0) + (d.itemIsEquiped(10) ? 5 : 0);
	}
	return n;
}

void CanvasManager::SetLife()
{
	if (!SaveLoadManager::Instance)
		return;
	GameSaveData &d = SaveLoadManager::Instance->loadedData;
	int n = max_lives();
	if (d.currentLives > n)
		d.currentLives = n;
	set_text("totalLife", std::to_string(d.currentLives) + "/" + std::to_string(n));
	std::vector<GameObject *> hearts = fobj_list(this, "hearts");
	for (int i = 0; i < 2 && i < (int)hearts.size(); i++)
		if (hearts[i])
			hearts[i]->set_active(d.currentHP > i);
}

void CanvasManager::RecoverLife()
{
	if (Animator *a = ref_field<Animator>("recorverLifeBarAnimator"))
		a->play("ComboBarRecoverLife", 0, 0);
}

void CanvasManager::UpdateScrenInfo()
{
	if (!SaveLoadManager::Instance)
		return;
	set_text("collectedCrystalsText", std::to_string(SaveLoadManager::Instance->loadedData.totalCrystals));
	set_text("collectedCoins", std::to_string(SaveLoadManager::Instance->loadedData.totalCoins));
}

void CanvasManager::SetCrystalsText(int collected)
{
	set_object_active("collectedInSceneGroup", collected > 0);
	if (collected > 0)
		set_text("collectedInSceneText", "+" + std::to_string(collected));
	UpdateScrenInfo();
}

void CanvasManager::FadeOut()
{
	set_object_active("blackScreen", true);
	if (Animator *a = ref_field<Animator>("backScreenAnimator"))
		a->play("FadeOut");
}

void CanvasManager::EnterInAPlayableScene()
{
	FadeOut();
	set_object_active("comboGroup", false);
	set_object_active("comboBarGroup", false);
	comboQuestsWasSet = cristalQuestsWasSet = crystalQuestComplete = comboCoinQuestsWasSet = false;
	collectedComboCoins = 0;
	// No shop on the console.
	set_object_active("iapBtn", false);
	SetLife();
	SetCollectedComboCoins();
	jailQuestsWasSet = false;
	if (BaseSceneManager *s = BaseSceneManager::_baseSceneManager) {
		SetJailQuest(s->ref_object_field("jail") != nullptr, s->_thisSceneSavedData.momboCoinStats == 2);
		SetComboCoinQuest(s->ref_object_field("collectableComboCoin") != nullptr, s->_thisSceneSavedData.momboCoinStats == 2);
	}
	CheckPlatinedSprites();
}

void CanvasManager::SetJailQuest(bool hasJail, bool opened)
{
	set_object_active("questJailGroup", hasJail);
	if (!hasJail)
		return;
	const Json &sprites = field("questComboFrontSprites");
	Image *front = ref_field<Image>("questJailFront");
	if (opened) {
		set_object_active("questJailBack", false);
		set_text("jailOpenedCounter", "1/1");
		if (front && sprites.size() > 1)
			front->sprite = fsprite(this, sprites[(size_t)1]);
		if (!jailQuestsWasSet) {
			if (Animator *a = ref_field<Animator>("jailQuestAnimator"))
				a->play("HideQuestText", 0, 1);
			return;
		}
		collectedComboCoins++;
		SetCollectedComboCoins();
		CheckPlatinedSprites();
	} else {
		if (front && sprites.size() > 0)
			front->sprite = fsprite(this, sprites[(size_t)0]);
		set_text("jailOpenedCounter", "0/1");
		set_object_active("questJailBack", true);
		if (Animator *a = ref_field<Animator>("jailQuestAnimator"))
			a->play("ShowQuestText", 0, 0);
	}
	jailQuestsWasSet = true;
}

void CanvasManager::UpdateComboBar(float amount)
{
	if (Image *bar = ref_field<Image>("comboBar")) {
		bar->fill_amount = amount;
		if (MomboManager::comboLost)
			bar->color = fcolor(this, "disabledComboColor", bar->color);
		else
			bar->color = fgradient(field("comboBarGradient"), 1 - amount);
	}
}

void CanvasManager::SetCombo(int combo)
{
	OpenSaveInfoPanel(false);
	if (GameObject *g = ref_object_field("comboGroup")) {
		g->set_active(false);
		g->set_active(true);
	}
	set_text("timerText", localization::get(MomboManager::comboLost ? "comboLost" : "comboTimer"));
	int max = BaseSceneManager::_baseSceneManager ? BaseSceneManager::_baseSceneManager->maxSceneCombo : 0;
	set_text("momboComboHitNumber", "/" + std::to_string(max));
	set_text("comboText", std::to_string(combo));
	set_text("comboShostText", std::to_string(combo));
	Color c = MomboManager::comboLost ? fcolor(this, "disabledComboColor") : Color(1, 1, 1, 1);
	for (Image *i : fref_list<Image>(this, "imagesToDisableColor"))
		if (i)
			i->color = c;
	for (Text *t : fref_list<Text>(this, "textsToDisableColor"))
		if (t)
			t->color = c;
	for (Text *t : fref_list<Text>(this, "textsMeshToDisableColor"))
		if (t)
			t->color = c;
	set_object_active("momboComboBadge", max == combo);
	set_object_active("comboBarGroup", true);
}

void CanvasManager::SetCollectableCrystalsQuest(int current, int total)
{
	if (crystalQuestComplete)
		return;
	set_object_active("crystalQuestGroup", total != 0);
	if (total == 0)
		return;
	const Json &sprites = field("questCrystalFrontSprites");
	Image *front = ref_field<Image>("questCrystalFront");
	if (current == total) {
		crystalQuestComplete = true;
		set_text("crystalcollectedText", std::to_string(total) + "/" + std::to_string(total));
		if (front && sprites.size() > 1)
			front->sprite = fsprite(this, sprites[(size_t)1]);
		set_object_active("questCrystalBack", false);
		if (!cristalQuestsWasSet) {
			if (Animator *a = ref_field<Animator>("crystalQuestAnimator"))
				a->play("HideQuestText", 0, 1);
			CheckPlatinedSprites();
			return;
		}
		set_object_active("completedHourglassText", true);
		collectedComboCoins++;
		SetCollectedComboCoins();
		CheckPlatinedSprites();
	} else {
		if (current == 0)
			if (Text *t = ref_field<Text>("crystalcollectedText"))
				t->go->set_active(true);
		set_text("crystalcollectedText", std::to_string(current) + "/" + std::to_string(total));
		if (front && sprites.size() > 0)
			front->sprite = fsprite(this, sprites[(size_t)0]);
		set_object_active("questCrystalBack", true);
	}
	if (!cristalQuestsWasSet) {
		cristalQuestsWasSet = true;
		if (Animator *a = ref_field<Animator>("crystalQuestAnimator"))
			a->play("ShowQuestText", 0, 0);
	}
}

void CanvasManager::SetComboCoinQuest(bool hasCoin, bool collected)
{
	set_object_active("questMomboCoinGroup", hasCoin);
	if (!hasCoin)
		return;
	const Json &sprites = field("questComboFrontSprites");
	Image *front = ref_field<Image>("questMomboCoinFront");
	if (collected) {
		set_object_active("questMomboCoinBack", false);
		set_text("collectedMomboCoins", "1/1");
		if (front && sprites.size() > 1)
			front->sprite = fsprite(this, sprites[(size_t)1]);
		if (!comboCoinQuestsWasSet) {
			if (Animator *a = ref_field<Animator>("momboCoinQuestAnimator"))
				a->play("HideQuestText", 0, 1);
			return;
		}
		CheckPlatinedSprites();
		set_object_active("completeColectedCoinText", true);
		collectedComboCoins++;
		SetCollectedComboCoins();
	} else {
		if (front && sprites.size() > 0)
			front->sprite = fsprite(this, sprites[(size_t)0]);
		set_text("collectedMomboCoins", "0/1");
		set_object_active("questMomboCoinBack", true);
		if (Animator *a = ref_field<Animator>("momboCoinQuestAnimator"))
			a->play("ShowQuestText", 0, 0);
	}
	comboCoinQuestsWasSet = true;
}

void CanvasManager::hide_quest(const char *animator)
{
	if (Animator *a = ref_field<Animator>(animator))
		if (a->go->active_self && a->is_in_state("ShowQuestText"))
			a->play("HideQuestText", 0, 0);
}

void CanvasManager::HideQuestText()
{
	hide_quest("comboQuestAnimator");
	hide_quest("crystalQuestAnimator");
	hide_quest("momboCoinQuestAnimator");
	hide_quest("jailQuestAnimator");
}

void CanvasManager::CheckPlatinedSprites()
{
	BaseSceneManager *s = BaseSceneManager::_baseSceneManager;
	if (!s)
		return;
	const SavedLevelData &d = s->_thisSceneSavedData;
	bool gold = true;
	if (s->isArena)
		gold = d.comboStats > 1;
	else if (s->ref_object_field("jail"))
		gold = d.openedJail;
	else {
		if (d.comboStats != 2 && s->maxSceneCombo > 0)
			gold = false;
		if (d.crystalsStats < 2 && s->totalCrystalsInScene > 0)
			gold = false;
		if (s->ref_object_field("collectableComboCoin") && d.momboCoinStats < 2)
			gold = false;
	}
	for (const Json &p : field("spritePairs").elements())
		if (Image *img = ref<Image>(p["renderer"]))
			img->sprite = fsprite(this, gold ? p["spritePlatined"] : p["sprite"]);
		else if (SpriteRenderer *sr = ref<SpriteRenderer>(p["renderer"]))
			sr->sprite = fsprite(this, gold ? p["spritePlatined"] : p["sprite"]);
	for (const Json &p : field("textPairs").elements())
		if (Text *t = ref<Text>(p["text"])) {
			int f = ffont(this, gold ? p["fontPlatined"] : p["font"]);
			if (f >= 0)
				t->font = f;
		}
	for (const Json &p : field("colorPairs").elements())
		if (Image *img = ref<Image>(p["image"]))
			img->color = fcolor(gold ? p["colorPlatined"] : p["color"]);
	for (const Json &p : field("textColorPairs").elements())
		if (Text *t = ref<Text>(p["image"]))
			t->color = fcolor(gold ? p["colorPlatined"] : p["color"]);
}

// The "N HITS" quest under the crystals one: 0 hides it, 1 shows it to do, 2 done (the Mombo Combo was made).
void CanvasManager::CheckQuestMomboCombo(int gotMaxCombo)
{
	set_object_active("questMomboComboGroup", gotMaxCombo != 0);
	if (gotMaxCombo == 0)
		return;
	if (BaseSceneManager::_baseSceneManager)
		set_text("questMomboComboHits", std::to_string(BaseSceneManager::_baseSceneManager->maxSceneCombo) + " HITS");
	const Json &sprites = field("questComboFrontSprites");
	Image *front = ref_field<Image>("questComboFront");
	if (gotMaxCombo == 2) {
		if (front && sprites.size() > 1)
			front->sprite = fsprite(this, sprites[(size_t)1]);
		set_object_active("questComboBack", false);
		if (!comboQuestsWasSet) {
			if (Animator *a = ref_field<Animator>("comboQuestAnimator"))
				a->play("HideQuestText", 0, 1);
			return;
		}
		set_object_active("completeComboQuestText", true);
		collectedComboCoins++;
		SetCollectedComboCoins();
		CheckPlatinedSprites();
	} else {
		if (front && sprites.size() > 0)
			front->sprite = fsprite(this, sprites[(size_t)0]);
		set_object_active("questComboBack", true);
	}
	if (!comboQuestsWasSet) {
		comboQuestsWasSet = true;
		if (Animator *a = ref_field<Animator>("comboQuestAnimator"))
			if (a->go->active_in_hierarchy())
				a->play("ShowQuestText", 0, 0);
	}
}

// The "+N" coins of this visit beside the coin count.
void CanvasManager::SetCollectedComboCoins()
{
	set_object_active("colelctedCoinsGroup", collectedComboCoins > 0);
	if (collectedComboCoins > 0)
		set_text("momboCoinsColectedText", "+" + std::to_string(collectedComboCoins));
		CheckPlatinedSprites();
	UpdateScrenInfo();
}

} // namespace mq
