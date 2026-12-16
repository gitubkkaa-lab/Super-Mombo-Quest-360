// The title menu of the NewGame scene: NewGameScreen, SavedSlotScreen and its slot items.
#include "scripts.h"

#include "../platform.h"

namespace mq {

class SavedSlotScreen;

// Fields of scripts not ported yet, read from their data: SettingsCanvas and CreditsScroll.
static GameObject *field_object(Component *c, const char *name) { return c ? c->ref_object_field(name) : nullptr; }
static bool active_self(GameObject *g) { return g && g->active_self; }

class NewGameScreen : public Component {
public:
	MQ_CLONE(NewGameScreen)
	SavedSlotScreen *savedSlotScreen = nullptr;
	GameObject *panelHome = nullptr, *panelSlots = nullptr, *confirmDeleteSavedLevel = nullptr, *selector = nullptr;
	Component *settingsGroup = nullptr, *creditsScroll = nullptr;
	std::vector<GameObject *> buttons, activeButtons;
	Text *versionText = nullptr;
	Animator *fadeAnima = nullptr;
	Image *fadeImage = nullptr;
	float posiSelected = 30;
	float btnStartPosition = 0;
	int selectedButton = 0;
	bool selected = false, endAniamtion = false;
	int konami = 0; // how much of the Konami code has been put in
	bool KonamiStep();
	// Profiles (platform::accounts()): the gamertag the slots shown belong to, and the frames input waits after the
	// system's sign-in panel closes, so the press that closed it doesn't reach the menu.
	std::string shownTag;
	int quietFrames = 0, pollIn = 0;
	bool relayouting = false;
	void ApplyProfile(const std::string &tag, bool openContinue);
	Co Relayout(bool openContinue);

	void awake() override;
	void start() override { start_coroutine(this, Start()); }
	Co Start();
	void update(float) override;
	bool message(const std::string &name, const Json *) override
	{
		if (name == "EndAnimation") {
			endAniamtion = true;
			return true;
		}
		if (name == "ConfirmButton") {
			ConfirmButton();
			return true;
		}
		if (name == "Cancel") {
			Cancel();
			return true;
		}
		if (name == "CloseSettings") {
			CloseSettings();
			return true;
		}
		if (name == "ClickConfirmDeleteSave") {
			start_coroutine(this, ChangeScene(true));
			return true;
		}
		return false;
	}

	bool settings_open() const
	{
		return active_self(settingsGroup ? settingsGroup->go : nullptr) ||
			active_self(field_object(settingsGroup, "controllersSettingsGroup")) ||
			active_self(field_object(settingsGroup, "joysticsSettingsGroup"));
	}
	void place_buttons()
	{
		for (GameObject *b : activeButtons) {
			Vec2 p = ui_position(b);
			set_ui_position(b, { btnStartPosition, p.y });
		}
		Vec2 p = ui_position(activeButtons[selectedButton]);
		set_ui_position(activeButtons[selectedButton], { btnStartPosition + posiSelected, p.y });
	}
	void ChangeSelected(int dir);
	void OpenSettings()
	{
		panelHome->set_active(false);
		if (settingsGroup)
			settingsGroup->go->set_active(true);
	}
	void CloseSettings()
	{
		selector->set_active(true);
		panelHome->set_active(true);
		if (settingsGroup)
			settingsGroup->go->set_active(false);
	}
	void ConfirmButton();
	void Cancel();
	void StartNewGame();
	void LoadGame();
	Co ChangeScene(bool newGame);
};

class SavedSlotScreen : public Component {
public:
	MQ_CLONE(SavedSlotScreen)
	NewGameScreen *newGameScreen = nullptr;
	GameObject *frameObj = nullptr;
	std::vector<Button *> buttons;
	Button *selectedButton = nullptr;
	bool isNewGame = false, IsOpened = false;
	// The press that opened the panel is still down this frame: it must not pick a slot too.
	bool skipInput = false;

	bool fieldsRead = false;
	// The serialized fields: read on first use too, as the menu calls in while this panel is still inactive.
	void read_fields()
	{
		if (fieldsRead)
			return;
		fieldsRead = true;
		newGameScreen = ref_field<NewGameScreen>("newGameScreen");
		frameObj = ref_object_field("frameObj");
		buttons = fref_list<Button>(this, "buttons");
		buttons.erase(std::remove(buttons.begin(), buttons.end(), nullptr), buttons.end());
	}
	void awake() override { read_fields(); }
	void on_enable() override
	{
		read_fields();
		skipInput = true;
		if (buttons.empty())
			return;
		selectedButton = buttons[0];
		SetFramePosition();
	}
	void on_disable() override
	{
		if (!buttons.empty())
			selectedButton = buttons[0];
	}
	void update(float) override
	{
		if (!newGameScreen)
			return;
		if (skipInput) {
			skipInput = false;
			return;
		}
		if (newGameScreen->quietFrames > 0 || (platform::accounts() && platform::system_ui_open()))
			return;
		bool deleting = newGameScreen->confirmDeleteSavedLevel->active_self;
		if (input::get_button_down("UIConfirm") && !deleting && selectedButton) {
			invoke_event(selectedButton, selectedButton->field("m_OnClick"));
			return;
		}
		if (input::get_button_down("UIBack") && !deleting) {
			CloseScreen();
			return;
		}
		if (input::get_button_down("Up") || input::get_button_down("HUDUp"))
			Move(-1);
		else if (input::get_button_down("Down") || input::get_button_down("HUDDown"))
			Move(1);
	}
	void OpenScreen(bool newGame)
	{
		read_fields();
		isNewGame = newGame;
		newGameScreen->panelSlots->set_active(true);
		for (Button *b : buttons) // the profile may have changed since they last looked
			b->go->send("Refresh");
		newGameScreen->panelHome->set_active(false);
		newGameScreen->selector->set_active(false);
		IsOpened = true;
	}
	void CloseScreen()
	{
		read_fields();
		newGameScreen->panelHome->set_active(true);
		newGameScreen->panelSlots->set_active(false);
		newGameScreen->selector->set_active(true);
		IsOpened = false;
	}
	void Move(int dir)
	{
		if (newGameScreen->confirmDeleteSavedLevel->active_self || buttons.empty())
			return;
		int n = (int)(std::find(buttons.begin(), buttons.end(), selectedButton) - buttons.begin());
		n = (n + dir + (int)buttons.size()) % (int)buttons.size();
		selectedButton = buttons[n];
		SetFramePosition();
	}
	void SetFramePosition()
	{
		if (!newGameScreen || !selectedButton)
			return;
		for (Button *b : buttons) {
			Vec2 p = ui_position(b->go);
			set_ui_position(b->go, { newGameScreen->btnStartPosition - newGameScreen->posiSelected, p.y });
		}
		Vec2 p = ui_position(selectedButton->go);
		set_ui_position(selectedButton->go, { newGameScreen->btnStartPosition, p.y });
		if (frameObj) {
			GameObject *b = selectedButton->go;
			frameObj->set_parent(b, false);
			frameObj->set_local_scale(b->local_scale);
			frameObj->rect.pivot = b->rect.pivot;
			frameObj->rect.anchor_min = frameObj->rect.anchor_max = { 0.5f, 0.5f };
			frameObj->rect.size = rect_of(b).size();
			frameObj->rect.anchored = { 0, 0 };
			frameObj->invalidate();
		}
	}
	void ItemSelected(int slot)
	{
		read_fields();
		SaveLoadManager *sl = SaveLoadManager::Instance;
		sl->currentSaveSlot = slot;
		if (sl->SaveDataFileExist(slot)) {
			if (isNewGame) {
				start_coroutine(this, WaitAndOpenConfirmationPanel());
				return;
			}
			sl->LoadSavedData(slot);
			start_coroutine(newGameScreen, newGameScreen->ChangeScene(false));
		} else {
			newGameScreen->StartNewGame();
		}
	}
	Co WaitAndOpenConfirmationPanel()
	{
		co_await wait_end_of_frame();
		newGameScreen->confirmDeleteSavedLevel->set_active(true);
	}
};
MQ_BEHAVIOUR(SavedSlotScreen, "SavedSlotScreen");

class SavedSlotScreenItem : public Component {
public:
	MQ_CLONE(SavedSlotScreenItem)
	void start() override { Refresh(); }
	void Refresh()
	{
		int slot = fint(this, "slot");
		Text *text = ref_field<Text>("text");
		Text *count = ref_field<Text>("comboCointCount");
		if (SaveLoadManager::Instance->SaveDataFileExist(slot)) {
			GameSaveData d = SaveLoadManager::Instance->LoadSaveDataFile(slot);
			if (text)
				text->text = std::to_string(d.totalCoins) + " Combo coins ";
		} else {
			if (count)
				count->text = "";
			if (text)
				text->text = "Empty";
		}
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "Refresh") {
			Refresh();
			return true;
		}
		if (name != "Click")
			return false;
		if (auto *s = ref_field<SavedSlotScreen>("savedSlotScreen"))
			s->ItemSelected(fint(this, "slot"));
		return true;
	}
};
MQ_BEHAVIOUR(SavedSlotScreenItem, "SavedSlotScreenItem");

// ------------------------------------------------------------------------------------------------- NewGameScreen

void NewGameScreen::awake()
{
	savedSlotScreen = ref_field<SavedSlotScreen>("savedSlotScreen");
	panelHome = ref_object_field("panelHome");
	panelSlots = ref_object_field("panelSlots");
	settingsGroup = ref_component(field("settingsGroup"));
	creditsScroll = ref_component(field("creditsScroll"));
	buttons = fobj_list(this, "buttons");
	confirmDeleteSavedLevel = ref_object_field("confirmDeleteSavedLevel");
	selector = ref_object_field("selector");
	posiSelected = ffloat(this, "posiSelected", 30);
	fadeAnima = ref_field<Animator>("fadeAnima");
	fadeImage = ref_field<Image>("fadeImage");
	versionText = ref_field<Text>("versionText");
	SaveLoadManager::Instance->ClearLoadedData();
}

Co NewGameScreen::Start()
{
	if (versionText)
		versionText->text = God::_god->gameVersion;
	CanvasManager::_canvasManager->OpenSaveInfoPanel(false);
	if (fadeAnima)
		fadeAnima->play("FadeOut", 0, 0);
	SaveLoadManager::Instance->loadedData.currentRegion = 0; // Regions.OPOUSO
	GameInputManager::Instance->UIControl();
	CanvasManager::_canvasManager->HideMainCanvas();
	God::_god->GameSavedConfig();
	if (platform::accounts()) {
		shownTag = platform::gamertag();
		SaveLoadManager::Instance->SetProfile(shownTag);
	}
	buttons[0]->set_active(SaveLoadManager::Instance->haveSavedData());
	for (GameObject *b : buttons)
		if (b && b->active_self)
			activeButtons.push_back(b);
	// A console has no Exit: the last button goes, as the Xbox One build hid it.
	activeButtons.back()->set_active(false);
	selector->set_active(false);
	co_await wait_end_of_frame();
	AudioManager::Instance->PlayerMusic("THEME");
	co_await wait_until([this] { return endAniamtion; });
	co_await wait_end_of_frame();
	btnStartPosition = ui_position(activeButtons[selectedButton]).x;
	selector->set_active(true);
	if (Component *layout = panelHome->get("VerticalLayoutGroup"))
		layout->enabled = false;
	place_buttons();
	// Nobody signed in: the system's sign-in panel opens over the menu.
	if (platform::accounts() && shownTag.empty())
		platform::show_signin();
}

// A profile signed in or out: its slots, Continue shown only if it has saves, and on a sign-in its slots open to
// pick one (B goes back to New Game and Options).
void NewGameScreen::ApplyProfile(const std::string &tag, bool openContinue)
{
	shownTag = tag;
	SaveLoadManager::Instance->SetProfile(tag);
	log("menu: profile %s", tag.empty() ? "(nobody)" : tag.c_str());
	if (confirmDeleteSavedLevel->active_self)
		confirmDeleteSavedLevel->set_active(false);
	if (savedSlotScreen && savedSlotScreen->IsOpened)
		savedSlotScreen->CloseScreen();
	start_coroutine(this, Relayout(openContinue));
}

Co NewGameScreen::Relayout(bool openContinue)
{
	relayouting = true;
	bool saved = SaveLoadManager::Instance->haveSavedData();
	buttons[0]->set_active(saved);
	activeButtons.clear();
	for (size_t i = 0; i + 1 < buttons.size(); i++) // Exit stays hidden
		if (buttons[i] && buttons[i]->active_self)
			activeButtons.push_back(buttons[i]);
	selectedButton = 0;
	Component *layout = panelHome->get("VerticalLayoutGroup");
	if (layout) {
		layout->enabled = true;
		co_await wait_end_of_frame();
		co_await wait_end_of_frame();
		layout->enabled = false;
	}
	btnStartPosition = ui_position(activeButtons[0]).x;
	place_buttons();
	relayouting = false;
	if (openContinue && saved)
		savedSlotScreen->OpenScreen(false);
}

void NewGameScreen::update(float)
{
	if (!endAniamtion)
		return;
	if (platform::accounts()) {
		if (platform::system_ui_open()) {
			quietFrames = 10;
			return;
		}
		if (quietFrames > 0) {
			quietFrames--;
			return;
		}
		if (--pollIn <= 0 && !relayouting && !selected) {
			pollIn = 15; // a quarter second
			std::string tag = platform::gamertag();
			if (tag != shownTag)
				ApplyProfile(tag, !tag.empty());
		}
	}
	if (relayouting)
		return;
	if (settings_open() || active_self(field_object(creditsScroll, "creditPanel"))) {
		selector->set_active(false);
		return;
	}
	set_ui_position(selector, ui_position(activeButtons[selectedButton]));
	if (selected)
		return;
	if (KonamiStep())
		return; // its last press, A, isn't the menu's
	if (input::get_button_down("UIConfirm"))
		ConfirmButton();
	if (input::get_button_down("UIBack"))
		Cancel();
	if (!confirmDeleteSavedLevel->active_self && !panelSlots->active_self) {
		if (input::get_button_down("Up") || input::get_button_down("HUDUp"))
			ChangeSelected(-1);
		if (input::get_button_down("Down") || input::get_button_down("HUDDown"))
			ChangeSelected(1);
	}
}

// The Konami code on the title menu (up up down down left right left right B A) unlocks the King Mombo skin, the
// crowned one, for the profile signed in: kept in the player prefs under that profile, put in its saves as they load.
bool NewGameScreen::KonamiStep()
{
	if (confirmDeleteSavedLevel->active_self || panelSlots->active_self) {
		konami = 0;
		return false;
	}
	static const char *const code[10] = { "Up", "Up", "Down", "Down", "Left", "Right", "Left", "Right", "UIBack", "UIConfirm" };
	auto pressed = [](const char *b) -> bool {
		std::string n = b;
		if (input::get_button_down(b))
			return true;
		return n.size() <= 5 && input::get_button_down(("HUD" + n).c_str()); // the d-pad's twins of Up/Down/Left/Right
	};
	const char *got = nullptr;
	for (const char *b : { "Up", "Down", "Left", "Right", "UIBack", "UIConfirm" })
		if (pressed(b)) {
			got = b;
			break;
		}
	if (!got)
		return false;
	if (std::string(got) == code[konami])
		konami++;
	else
		konami = std::string(got) == code[0] ? 1 : 0;
	if (konami < 10)
		return false;
	konami = 0;
	std::string key = SaveLoadManager::Instance->KingSkinPref();
	if (key.empty()) { // nobody signed in: no saves to give it to
		AudioManager::Instance->PlayCancel();
		return true;
	}
	PlayerPrefs::SetInt(key, 1);
	PlayerPrefs::Save();
	if (CanvasManager::_canvasManager)
		CanvasManager::_canvasManager->Flash();
	if (AudioManager::Instance) {
		AudioManager::Instance->PlayGenericFx("event:/SFX/SurfacesProps/ScreenFlash");
		AudioManager::Instance->PlayGenericFx("event:/SFX/Mombo/MomboEvents/MomboCombo");
	}
	return true;
}

void NewGameScreen::ChangeSelected(int dir)
{
	if (!endAniamtion)
		return;
	AudioManager::Instance->PlayCursor();
	for (size_t tries = 0; tries <= activeButtons.size(); tries++) {
		selectedButton += dir;
		if (selectedButton < 0)
			selectedButton = (int)activeButtons.size() - 1;
		else if (selectedButton >= (int)activeButtons.size())
			selectedButton = 0;
		if (activeButtons[selectedButton]->active_self)
			break;
	}
	place_buttons();
}

void NewGameScreen::ConfirmButton()
{
	if (!endAniamtion)
		return;
	if (confirmDeleteSavedLevel->active_self)
		start_coroutine(this, ChangeScene(true));
	if (panelSlots->active_self || settings_open())
		return;
	bool saved = SaveLoadManager::Instance->haveSavedData();
	// No profile signed in: New Game asks for one instead of starting (Options still opens).
	if (!SaveLoadManager::Instance->HasProfile() && selectedButton == 0) {
		AudioManager::Instance->PlayConfirm();
		platform::show_signin();
		return;
	}
	if (selectedButton == 0) {
		if (saved) {
			savedSlotScreen->OpenScreen(false);
			return;
		}
		SaveLoadManager::Instance->currentSaveSlot = 1;
		start_coroutine(this, ChangeScene(true));
	} else if (selectedButton == 1) {
		if (saved)
			savedSlotScreen->OpenScreen(true);
		else
			OpenSettings();
	} else if (selectedButton == 2 && saved) {
		OpenSettings();
	}
}

void NewGameScreen::Cancel()
{
	if (!endAniamtion)
		return;
	AudioManager::Instance->PlayCancel();
	if (confirmDeleteSavedLevel->active_self)
		confirmDeleteSavedLevel->set_active(false);
	else if (savedSlotScreen && savedSlotScreen->IsOpened)
		savedSlotScreen->CloseScreen();
}

void NewGameScreen::StartNewGame()
{
	if (!endAniamtion)
		return;
	God::_god->enterInSceneWay = God::LoadDirectly;
	GameInputManager::Instance->DefaultController();
	SaveLoadManager::Instance->NewGame();
	SceneManager::LoadScene("Intro");
}

void NewGameScreen::LoadGame()
{
	SaveLoadManager *sl = SaveLoadManager::Instance;
	if (!endAniamtion || !sl->haveSavedData())
		return;
	God::_god->enterInSceneWay = sl->loadedData.enterInSceneWay;
	GameInputManager::Instance->DefaultController();
	CanvasManager::_canvasManager->ShowMainCanvas();
	if (!sl->loadedData.currentSceneIsBoss || sl->loadedData.lastTotemRoom.empty())
		SceneManager::LoadScene(sl->loadedData.currentScene);
	else
		SceneManager::LoadScene(sl->loadedData.lastTotemRoom);
}

Co NewGameScreen::ChangeScene(bool newGame)
{
	AudioManager::Instance->PlayConfirm();
	selected = true;
	if (fadeImage)
		fadeImage->color = Color(0, 0, 0, 1);
	if (fadeAnima)
		fadeAnima->go->set_active(true);
	co_await wait_seconds(0.5f);
	if (newGame) {
		SaveLoadManager::Instance->NewGame();
		AudioManager::Instance->StopMusic();
		StartNewGame();
		co_return;
	}
	LoadGame();
}

MQ_BEHAVIOUR(NewGameScreen, "NewGameScreen");

// SetActiveFalse: an animation event (the black screen's FadeOut, menu panels) hides the object.
class SetActiveFalse : public Component {
public:
	MQ_CLONE(SetActiveFalse)
	bool message(const std::string &name, const Json *) override
	{
		if (name != "SetThisObjectDisable")
			return false;
		go->set_active(false);
		return true;
	}
};
MQ_BEHAVIOUR(SetActiveFalse, "SetActiveFalse");

} // namespace mq
