// The pause menu (SetupCanvas) and the settings panel it and the title menu open (SettingsCanvas).
#include "scripts.h"

namespace mq {

// A UnityEngine.UI.Slider driven from code: left to right, its fill and handle follow the value.
struct SliderRef {
	Component *c = nullptr;
	GameObject *fill = nullptr, *handle = nullptr;
	float min = 0, max = 1, value = 1;

	void bind(Component *slider)
	{
		c = slider;
		if (!c)
			return;
		fill = c->ref_object_field("m_FillRect");
		handle = c->ref_object_field("m_HandleRect");
		min = ffloat(c, "m_MinValue", 0);
		max = ffloat(c, "m_MaxValue", 1);
		value = ffloat(c, "m_Value", 1);
		show();
	}
	// Slider.value: clamped; returns whether it changed (onValueChanged fires only then).
	bool set(float v)
	{
		v = std::clamp(v, min, max);
		if (v == value)
			return false;
		value = v;
		show();
		return true;
	}
	void show()
	{
		float k = max > min ? (value - min) / (max - min) : 0;
		if (fill) {
			// Unity's horizontal Slider: fill over 0..value, handle at value, both the full height.
			fill->rect.anchor_min = { 0, 0 };
			fill->rect.anchor_max = { k, 1 };
			fill->invalidate();
		}
		if (handle) {
			handle->rect.anchor_min = { k, 0 };
			handle->rect.anchor_max = { k, 1 };
			handle->invalidate();
		}
	}
};

class SettingsCanvas;

class SetupCanvas : public Component {
public:
	MQ_CLONE(SetupCanvas)
	GameObject *mainGroup = nullptr, *settingsGroup = nullptr;
	std::vector<Image *> buttons;
	std::vector<int> buttonSprites;
	int currentSelected = 0;
	int lastControllerMap = 0;
	bool fieldsRead = false;

	void read_fields()
	{
		if (fieldsRead)
			return;
		fieldsRead = true;
		mainGroup = ref_object_field("mainGroup");
		settingsGroup = ref_object_field("settingsGroup");
		buttons = fref_list<Image>(this, "buttons");
		for (const Json &s : field("buttonSprites").elements())
			buttonSprites.push_back(fsprite(this, s));
		currentSelected = fint(this, "currentSelected");
	}
	void awake() override { read_fields(); }
	void start() override { ChangeSelected(false); }
	void on_enable() override
	{
		read_fields();
		lastControllerMap = GameInputManager::Instance->currentControllerMap;
		GameInputManager::Instance->UIControl();
	}
	void on_disable() override
	{
		if (!GameInputManager::Instance)
			return;
		if (lastControllerMap == 0)
			GameInputManager::Instance->DefaultController();
		else
			GameInputManager::Instance->InteractNPCControl();
	}
	void OpenSettings()
	{
		mainGroup->set_active(false);
		settingsGroup->set_active(true);
	}
	void CloseSettings()
	{
		mainGroup->set_active(true);
		settingsGroup->set_active(false);
	}
	void ChangeSelected(bool sound = true)
	{
		for (size_t i = 0; i < buttons.size(); i++)
			if (buttons[i] && buttonSprites.size() >= 2)
				buttons[i]->sprite = buttonSprites[(int)i == currentSelected ? 0 : 1];
		if (sound)
			AudioManager::Instance->PlayCursor();
	}
	void Confirm()
	{
		switch (currentSelected) {
		case 0:
			UnpauseGame();
			break;
		case 1:
			GameInputManager::Instance->DefaultController();
			CanvasManager::_canvasManager->HidePauseCanvas();
			if (bsm())
				bsm()->RestartScene();
			break;
		case 2:
			OpenSettings();
			break;
		case 3:
			UnpauseGame();
			if (bsm())
				bsm()->ExitGame();
			break;
		}
		AudioManager::Instance->PlayConfirm();
	}
	static BaseSceneManager *bsm() { return BaseSceneManager::_baseSceneManager; }
	static void UnpauseGame()
	{
		if (bsm())
			bsm()->PauseGame();
		AudioManager::Instance->PlayCancel();
	}
	void update(float) override
	{
		if (!mainGroup || !mainGroup->active_self)
			return;
		if (input::get_button_up("UIConfirm"))
			Confirm();
		if (input::get_button_down("UIBack"))
			UnpauseGame();
		if (input::get_button_down("Up") || input::get_button_down("HUDUp")) {
			if (--currentSelected < 0)
				currentSelected = (int)buttons.size() - 1;
			ChangeSelected();
		} else if (input::get_button_down("Down") || input::get_button_down("HUDDown")) {
			if (++currentSelected >= (int)buttons.size())
				currentSelected = 0;
			ChangeSelected();
		}
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "CloseSettings") {
			CloseSettings();
			return true;
		}
		if (name == "OpenSettings") {
			OpenSettings();
			return true;
		}
		if (name == "Confirm") {
			Confirm();
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(SetupCanvas, "SetupCanvas");

class SettingsCanvas : public Component {
public:
	MQ_CLONE(SettingsCanvas)
	Image *vibrationImage = nullptr;
	Text *resolution = nullptr, *language = nullptr, *vibration = nullptr, *touchController = nullptr;
	GameObject *customizeTouchController = nullptr, *creditPanelTxt = nullptr;
	GameObject *controllersSettingsBtn = nullptr, *joysticsSettingsBtn = nullptr;
	std::vector<Text *> buttons;
	std::vector<GameObject *> buttonsObj;
	Color selectedColor;
	int currentSelected = 0;
	int onSprite = -1, offSprite = -1;
	SliderRef sfxSlider, musicSlider;
	SetupCanvas *setupCanvas = nullptr;
	Component *newGameCanvas = nullptr;
	bool fieldsRead = false;
	int repeatId = 0;

	void read_fields()
	{
		if (fieldsRead)
			return;
		fieldsRead = true;
		vibrationImage = ref_field<Image>("vibrationImage");
		resolution = ref_field<Text>("resolution");
		language = ref_field<Text>("language");
		vibration = ref_field<Text>("vibration");
		touchController = ref_field<Text>("touchController");
		customizeTouchController = ref_object_field("customizeTouchController");
		creditPanelTxt = ref_object_field("creditPanelTxt");
		controllersSettingsBtn = ref_object_field("controllersSettingsBtn");
		joysticsSettingsBtn = ref_object_field("joysticsSettingsBtn");
		buttons = fref_list<Text>(this, "buttons");
		buttonsObj = fobj_list(this, "buttonsObj");
		selectedColor = fcolor(this, "selectedColor");
		currentSelected = fint(this, "currentSelected");
		onSprite = fsprite(this, "onSprite");
		offSprite = fsprite(this, "offSprite");
		sfxSlider.bind(ref_component(field("sfxSlider")));
		musicSlider.bind(ref_component(field("musicSlider")));
		setupCanvas = ref_field<SetupCanvas>("setupCanvas");
		newGameCanvas = ref_component(field("newGameCanvas"));
	}
	void awake() override { read_fields(); }
	void start() override
	{
		SetSelectedButtonCollor();
		SetLanguageString();
		SetVibrationButton();
		sfxSlider.set(AudioManager::Instance->sfxVolume);
		musicSlider.set(AudioManager::Instance->musicVolume);
	}
	void on_enable() override
	{
		read_fields();
		// The console build: no touch controls, no window resolution, no key or button remapping and no credits
		// roll, as the Switch build hid them; a pad is always there, so vibration stays.
		auto hide = [](GameObject *g) {
			if (g)
				g->set_active(false);
		};
		if (touchController)
			touchController->go->set_active(false);
		hide(customizeTouchController);
		if (resolution)
			resolution->go->set_active(false);
		hide(controllersSettingsBtn);
		hide(joysticsSettingsBtn);
		hide(creditPanelTxt);
		if (vibration)
			vibration->go->set_active(true);
		if (!buttonsObj.empty() && (currentSelected >= (int)buttonsObj.size() || !buttonsObj[currentSelected] ||
										!buttonsObj[currentSelected]->active_self))
			currentSelected = 0;
		if (PlayerPrefs::HasKey("Sfx_Volume"))
			sfxSlider.set(PlayerPrefs::GetFloat("Sfx_Volume"));
		if (PlayerPrefs::HasKey("Music_Volume"))
			musicSlider.set(PlayerPrefs::GetFloat("Music_Volume"));
		if (PlayerPrefs::HasKey("Language"))
			SetLanguage(PlayerPrefs::GetString("Language"));
		if (PlayerPrefs::HasKey("Vibrate"))
			GameInputManager::Instance->vibrate = PlayerPrefs::GetInt("Vibrate") == 1;
		SetVibrationButton();
		SetSelectedButtonCollor();
	}
	void on_disable() override
	{
		repeatId++;
		if (AudioManager::Instance)
			AudioManager::Instance->PlayCancel();
		PlayerPrefs::Save();
	}
	void Close()
	{
		if (setupCanvas)
			setupCanvas->CloseSettings();
		if (newGameCanvas)
			newGameCanvas->go->send("CloseSettings");
		currentSelected = 0;
		ChangeSelected();
	}
	void SetLanguage(const std::string &name)
	{
		PlayerPrefs::SetString("Language", name);
		if (localization::has_language(name))
			localization::set_language(name);
		SetLanguageString();
	}
	void ChangeLanguage(int d)
	{
		const std::vector<std::string> &list = localization::languages();
		if (list.empty())
			return;
		int n = 0;
		for (size_t i = 0; i < list.size(); i++)
			if (list[i] == localization::language())
				n = (int)i;
		n += d;
		if (n >= (int)list.size())
			n = 0;
		else if (n < 0)
			n = (int)list.size() - 1;
		SetLanguage(list[n]);
	}
	void SetLanguageString()
	{
		if (language)
			language->text = localization::get("language");
	}
	void ChangeSFX(float d)
	{
		if (sfxSlider.set(sfxSlider.value + d)) {
			AudioManager::Instance->SetSFXVolume(sfxSlider.value);
			PlayerPrefs::SetFloat("Sfx_Volume", sfxSlider.value);
		}
	}
	void ChangeMusic(float d)
	{
		if (musicSlider.set(musicSlider.value + d)) {
			AudioManager::Instance->SetMusicVolume(musicSlider.value);
			PlayerPrefs::SetFloat("Music_Volume", musicSlider.value);
		}
	}
	void ChageVibration()
	{
		GameInputManager::Instance->vibrate = !GameInputManager::Instance->vibrate;
		PlayerPrefs::SetInt("Vibrate", GameInputManager::Instance->vibrate ? 1 : 0);
		AudioManager::Instance->PlayConfirm();
		SetVibrationButton();
	}
	void SetVibrationButton()
	{
		if (vibrationImage)
			vibrationImage->sprite = GameInputManager::Instance->vibrate ? onSprite : offSprite;
	}
	// RepeatAction: steps while the direction is held, faster and faster.
	Co RepeatAction(const char *a, const char *b, bool music, float d, int id)
	{
		float rate = 0.65f;
		while (id == repeatId && (input::get_button(a) || input::get_button(b))) {
			if (music)
				ChangeMusic(d);
			else
				ChangeSFX(d);
			co_await wait_realtime(rate);
			rate = std::clamp(rate - 0.15f, 0.05f, 1.0f);
		}
	}
	void Confirm()
	{
		switch (currentSelected) {
		case 4:
			ChageVibration();
			break;
		case 10:
			if (setupCanvas)
				setupCanvas->CloseSettings();
			break;
		}
	}
	void Step(bool up)
	{
		int n = (int)buttons.size();
		for (int tries = 0; tries < n; tries++) {
			currentSelected += up ? -1 : 1;
			if (currentSelected < 0)
				currentSelected = n - 1;
			else if (currentSelected >= n)
				currentSelected = 0;
			if (currentSelected < (int)buttonsObj.size() && buttonsObj[currentSelected] &&
				buttonsObj[currentSelected]->active_self)
				break;
		}
	}
	void ChangeSelected()
	{
		SetSelectedButtonCollor();
		AudioManager::Instance->PlayCursor();
	}
	void SetSelectedButtonCollor()
	{
		for (size_t i = 0; i < buttons.size(); i++)
			if (buttons[i])
				buttons[i]->color = (int)i == currentSelected ? selectedColor : Color(1, 1, 1, 1);
	}
	void Side(int d)
	{
		const char *a = d < 0 ? "Left" : "Right", *b = d < 0 ? "HUDLeft" : "HUDRight";
		switch (currentSelected) {
		case 0:
			ChangeLanguage(d);
			break;
		case 2:
		case 3:
			start_coroutine(this, RepeatAction(a, b, currentSelected == 3, 0.05f * d, ++repeatId));
			break;
		case 4:
			ChageVibration();
			break;
		}
	}
	void update(float) override
	{
		if (input::get_button_up("UIConfirm"))
			Confirm();
		if (input::get_button_up("UIBack")) {
			Close();
			return;
		}
		if (input::get_button_down("Up") || input::get_button_down("HUDUp")) {
			Step(true);
			ChangeSelected();
		} else if (input::get_button_down("Down") || input::get_button_down("HUDDown")) {
			Step(false);
			ChangeSelected();
		}
		if (input::get_button_down("Left") || input::get_button_down("HUDLeft"))
			Side(-1);
		else if (input::get_button_down("Right") || input::get_button_down("HUDRight"))
			Side(1);
	}
	bool message(const std::string &name, const Json *) override
	{
		if (name == "ChangeSFXVolume" || name == "ChangeMusicVolume")
			return true; // the sliders' onValueChanged: the volume is set where the value changes
		if (name == "Close") {
			Close();
			return true;
		}
		return false;
	}
};
MQ_BEHAVIOUR(SettingsCanvas, "SettingsCanvas");

} // namespace mq
