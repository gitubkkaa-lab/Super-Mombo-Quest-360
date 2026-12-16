// Test bots for the PC build (never in the Xbox build: CMakeLists adds this file to mombo_pc only).
//
//   MQ_BOT_SLOT=1          load save/slot1.json as the scene wakes (to start a scene with a save's state)
//   MQ_BOT=script.txt      commands at given frames, one a line: "<frame> <command> [args]"
//       tp X Y             put the Mombo at X,Y, standing still
//       damage N           the Mombo takes N damage, as from a non-spike enemy beside it
//       hit N              the nearest enemy hits the Mombo for N
//       comboT V / combo N the combo bar's time / the combo count
//       maxcombo           the Mombo Combo's reward, as reaching the room's combo gives it
//       crystal            the Mombo picks up a crystal where it stands
//       hp N / lives N     set the current HP or lives (the HUD follows on the next hit or heal)
//       scene NAME         load a scene, as a teleport does
//       mark TEXT          print "BOT mark TEXT" (to find a moment in the log)
//   MQ_BOT_LOG=N           print the game's state every N frames (default 1), as "BOT f=... key=value ..."
//
// The log goes to stderr; tools/bots/*.py run the game, read it and check what each test expects.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "game.h"
#include "physics.h"
#include "unity.h"
#include "scripts/scripts.h"

namespace mq::platform {
bool frame_is_shot(); // platform_pc.cpp
}

namespace mq {

namespace {

struct Cmd {
	long frame;
	std::string name, args;
};

std::vector<Cmd> cmds;
long frame = 0, every = 1;

bool on(GameObject *g) { return g && g->active_in_hierarchy(); }

void log_state(Scene &sc)
{
	MomboManager *mm = MomboManager::Instance;
	BaseMombo *m = mm ? mm->_baseMombo : nullptr;
	GameSaveData *d = SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr;
	std::ostringstream o;
	o << "BOT f=" << frame << " scene=" << SceneManager::ActiveSceneName() << " ts=" << g_time.scale;
	if (m) {
		o << " x=" << m->pos().x << " y=" << m->pos().y;
		if (m->_rigidbody)
			o << " vx=" << m->vel().x << " vy=" << m->vel().y;
		o << " g=" << m->grounded << " cu=" << m->canUseController << " cav=" << m->canApplyVelocity
		  << " stomp=" << m->stomped << " dash=" << m->isDashing << " inv=" << m->invulnerable
		  << " anim=" << (m->anim ? m->anim->current_state_name() : std::string("-"));
	}
	if (GameInputManager::Instance)
		o << " map=" << GameInputManager::Instance->currentControllerMap;
	{
		std::string key = SaveLoadManager::Instance ? SaveLoadManager::Instance->KingSkinPref() : "";
		o << " konami=" << (key.empty() ? 0 : PlayerPrefs::GetInt(key));
	}
	o << " stores=" << GameInputManager::storesOpen << " store=" << store_probe() << " npcs=" << shop_probe();
	if (mm) {
		o << " collected=" << mm->collectedCrystals << " combo=" << mm->currentCombo << " comboT=" << mm->comboTimer
		  << " magnet=" << on(mm->magnet) << " mshield=" << on(mm->magicShieldObject)
		  << " mshieldOn=" << mm->magicShieldIsActive << " evil=" << on(mm->evilRingExplosion)
		  << " arena=" << on(mm->arenaShield) << " platine=" << on(mm->platineMedalShield) << " cueca=" << on(mm->cuecaFx)
		  << " feather=" << mm->magicFeather << " abund=" << mm->abundaciaCristalina << " maniac=" << mm->manicCrystalFactor
		  << " clock=" << mm->oldClockIsEquiped << " clockVel=" << mm->oldClockVel << " vamp=" << mm->vampiricAmulet;
	}
	if (CanvasManager::_canvasManager)
		o << " maxLives=" << CanvasManager::_canvasManager->max_lives();
	int enemies = 0;
	for (auto &obj : sc.objects)
		if (!obj->destroyed && obj->active_in_hierarchy())
			for (auto &c : obj->components)
				if (auto *e = dynamic_cast<BaseEnemy *>(c.get()); e && e->enabled && e->alive && !e->isWallSpikes)
					enemies++;
	o << " enemies=" << enemies;
	if (BaseSceneManager *bs = BaseSceneManager::_baseSceneManager)
		o << " arenaScene=" << (bs->isArena || bs->bossScene);
	if (d) {
		o << " hp=" << d->currentHP << " lives=" << d->currentLives << " total=" << d->totalCrystals
		  << " coins=" << d->totalCoins << " skin=" << d->momboBasicSkin << " king=" << d->receivedKingSkin << " equip=";
		for (size_t i = 0; i < d->equipedItems.size(); i++)
			o << (i ? "," : "") << d->equipedItems[i];
		o << " bought=";
		for (bool b : d->alfredoItemsBool)
			o << (b ? '1' : '0');
		o << " up=";
		for (size_t i = 0; i < d->upgradeLevels.size(); i++)
			o << (i ? "," : "") << d->upgradeLevels[i];
	}
	fprintf(stderr, "%s\n", o.str().c_str());
}

void run(const Cmd &c)
{
	MomboManager *mm = MomboManager::Instance;
	BaseMombo *m = mm ? mm->_baseMombo : nullptr;
	GameSaveData *d = SaveLoadManager::Instance ? &SaveLoadManager::Instance->loadedData : nullptr;
	std::istringstream a(c.args);
	if (c.name == "tp" && m) {
		float x = 0, y = 0;
		a >> x >> y;
		m->go->set_position(Vec2(x, y));
		if (m->_rigidbody)
			m->vel() = Vec2(0, 0);
	} else if (c.name == "damage" && m) {
		int n = 1;
		a >> n;
		m->Damage(m->pos() + Vec2(m->_isFacingRight ? 0.5f : -0.5f, 0), n, nullptr);
	} else if (c.name == "hit" && m) {
		// An enemy's hit: the nearest live enemy that is not spikes hits the Mombo (what the Thief's Shorts dodge
		// and the Platinum Medal blocks).
		BaseEnemy *best = nullptr;
		float bd = 1e9f;
		for (auto &obj : current_scene()->objects)
			if (!obj->destroyed && obj->active_in_hierarchy())
				for (auto &cc : obj->components)
					if (auto *e = dynamic_cast<BaseEnemy *>(cc.get()); e && e->alive && !e->isWallSpikes) {
						float dd = (obj->position() - m->pos()).length();
						if (dd < bd) {
							bd = dd;
							best = e;
						}
					}
		int n = 1;
		a >> n;
		m->Damage(best ? best->go->position() : m->pos() + Vec2(0.5f, 0), n, best);
		if (!best) {
			fprintf(stderr, "BOT error f=%ld hit: no enemy in the scene\n", frame);
			return;
		}
	} else if (c.name == "ledges" && m) {
		// Every ledge in the box x0 y0 x1 y1 the Mombo stands on: a floor that ends in a drop of at least half a
		// unit. "BOT ledge x y dir": the corner, and the side the drop is on.
		float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
		a >> x0 >> y0 >> x1 >> y1;
		uint32_t mask = m->whatIsGround;
		std::vector<Collider *> hits;
		auto solid = [&](float x, float y) {
			hits.clear();
			physics::overlap_area_all(Vec2(x - 0.01f, y - 0.01f), Vec2(x + 0.01f, y + 0.01f), mask, hits);
			for (Collider *h : hits)
				if (!h->is_trigger && h->go->active_in_hierarchy())
					return true;
			return false;
		};
		const float s = 0.125f;
		int n = 0;
		for (float x = x0; x <= x1; x += s)
			for (float y = y0; y <= y1; y += s) {
				if (!solid(x, y) || solid(x, y + s))
					continue;
				for (int d = -1; d <= 1; d += 2) {
					float nx = x + d * s;
					if (solid(nx, y) || solid(nx, y + s) || solid(nx, y - 0.5f))
						continue;
					float in = x, out = nx; // the edge, to a hundredth
					for (int k = 0; k < 7; k++) {
						float mid = (in + out) / 2;
						(solid(mid, y - 0.03f) ? in : out) = mid;
					}
					float lo = y, hi = y + s; // the top
					for (int k = 0; k < 7; k++) {
						float mid = (lo + hi) / 2;
						(solid(in - d * 0.05f, mid) ? lo : hi) = mid;
					}
					fprintf(stderr, "BOT ledge %.3f %.3f %d\n", in, lo, d);
					n++;
				}
			}
		fprintf(stderr, "BOT ledges %d\n", n);
	} else if (c.name == "comboT" && mm) {
		a >> mm->comboTimer;
	} else if (c.name == "combo" && mm) {
		a >> mm->currentCombo;
	} else if (c.name == "maxcombo" && mm) {
		start_coroutine(mm, mm->MaxComboFx());
	} else if (c.name == "crystal" && mm && m) {
		mm->CollectCrystals(m->pos());
	} else if (c.name == "hp" && d) {
		a >> d->currentHP;
	} else if (c.name == "lives" && d) {
		a >> d->currentLives;
	} else if (c.name == "scene" && BaseSceneManager::_baseSceneManager) {
		std::string s;
		a >> s;
		BaseSceneManager::_baseSceneManager->LoadSceneDirectly(s);
	} else if (c.name == "mark") {
		fprintf(stderr, "BOT mark f=%ld %s\n", frame, c.args.c_str());
		return;
	} else {
		fprintf(stderr, "BOT error f=%ld unknown or unavailable command: %s\n", frame, c.name.c_str());
		return;
	}
	fprintf(stderr, "BOT did f=%ld %s %s\n", frame, c.name.c_str(), c.args.c_str());
}

void on_frame(Scene &sc)
{
	frame++;
	// MQ_BOT_STAY: the run ends as soon as the Mombo leaves the room it started in.
	static std::string first_scene;
	if (getenv("MQ_BOT_STAY")) {
		std::string now = SceneManager::ActiveSceneName();
		if (frame == 3)
			first_scene = now;
		else if (frame > 3 && now != first_scene) {
			if (every > 0)
				log_state(sc);
			fprintf(stderr, "BOT left f=%ld %s\n", frame, now.c_str());
			fflush(stderr);
			std::_Exit(0);
		}
	}
	for (const Cmd &c : cmds)
		if (c.frame == frame)
			run(c);
	if (every > 0 && frame % every == 0)
		log_state(sc);
}

int save_slot()
{
	const char *s = getenv("MQ_BOT_SLOT");
	return s ? atoi(s) : -1;
}

struct Install {
	Install()
	{
		if (getenv("MQ_BOT_NODRAW"))
			g_test.draw = [] { return platform::frame_is_shot(); };
		if (getenv("MQ_BOT_SLOT"))
			g_test.save_slot = save_slot;
		if (const char *p = getenv("MQ_BOT_PREFS"))
			g_test.prefs_file = p;
		const char *script = getenv("MQ_BOT");
		const char *log_every = getenv("MQ_BOT_LOG");
		if (log_every)
			every = atol(log_every);
		if (!script && !log_every)
			return;
		if (script) {
			std::ifstream f(script);
			std::string line;
			while (std::getline(f, line)) {
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				std::istringstream l(line);
				Cmd c;
				if (!(l >> c.frame >> c.name))
					continue;
				std::getline(l, c.args);
				if (!c.args.empty() && c.args[0] == ' ')
					c.args.erase(0, 1);
				cmds.push_back(c);
			}
		}
		g_test.frame = on_frame;
	}
} install;

} // namespace

} // namespace mq
