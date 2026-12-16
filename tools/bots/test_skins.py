"""Skin bots: the Konami code on the title menu (up up down down left right left right B A) unlocking the King Mombo
skin, kept in the player prefs and put in every save; and the village skin totem (X opens the skin panel, up and down
go through the skins, B puts on the one shown, a locked one is refused)."""
import os
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor

from botlib import DATA, Pad, Report, run, save_with

KONAMI = ["up", "up", "down", "down", "left", "right", "left", "right", "b", "a"]
TOTEM_X = 31.5  # the skin totem of OPouso (MomboChangeSkinTotem at 31.97)
MENU_READY = 260  # frames until the title menu takes input (its intro animation)


def menu_pad(seq, start=MENU_READY, gap=10):
    pad = Pad()
    f = start
    for b in seq:
        pad.press(f, b)
        f += gap
    return pad, f


def test_konami(rep):
    t = "Konami no menu"
    pad, end = menu_pad(KONAMI)
    r = run("skins_konami", "NewGame", save_with(), end + 60, pad, shots=(end - 5, end + 30))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    rep.check(t, r.last().get("konami") == 1, f"codigo completo desbloqueia (konami={r.last().get('konami')})")
    rep.check(t, "KingMomboUnlocked\t1" in r.prefs, "o desbloqueio fica gravado nas preferencias")
    rep.check(t, r.last().get("scene") in (None, "NewGame"), f"o A final nao inicia o jogo (cena={r.last().get('scene')})")


def test_konami_wrong(rep):
    t = "Konami errado"
    for name, seq in (("faltando", KONAMI[:6] + KONAMI[7:]), ("trocado", KONAMI[:8] + ["a", "b"]),
                      ("sem_a", KONAMI[:9])):
        pad, end = menu_pad(seq)
        r = run("skins_konami_" + name, "NewGame", save_with(), end + 60, pad)
        for e in r.errors:
            rep.check(t, False, f"{name}: erro: " + e)
        rep.check(t, r.last().get("konami") == 0, f"{name}: nao desbloqueia (konami={r.last().get('konami')})")
        rep.check(t, "KingMomboUnlocked" not in r.prefs, f"{name}: nada gravado")
    # a slip, then the whole code: it still counts
    pad, end = menu_pad(["up", "left"] + KONAMI)
    r = run("skins_konami_retry", "NewGame", save_with(), end + 60, pad)
    rep.check(t, r.last().get("konami") == 1, f"erro e depois o codigo certo desbloqueia (konami={r.last().get('konami')})")


def test_konami_profiles(rep):
    # a profile signed in copies the old save/slotN.json into its folder once (SaveLoadManager::SetProfile): what
    # these runs make there goes afterwards
    made = [os.path.join(DATA, "save", n) for n in ("Jogador1", "Jogador2", "profiles_migrated.txt")]
    made = [m for m in made if not os.path.exists(m)]
    try:
        konami_profiles(rep)
    finally:
        for m in made:
            if os.path.isdir(m):
                shutil.rmtree(m, ignore_errors=True)
            elif os.path.exists(m):
                os.remove(m)


def konami_profiles(rep):
    t = "Konami por usuario"
    pad, end = menu_pad(KONAMI)
    r = run("skins_konami_p1", "NewGame", save_with(), end + 60, pad, env="MQ_GAMERTAG=Jogador1")
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    rep.check(t, r.last().get("konami") == 1, f"Jogador1 desbloqueia (konami={r.last().get('konami')})")
    rep.check(t, "KingMomboUnlocked_Jogador1\t1" in r.prefs, "gravado so para o Jogador1")
    rep.check(t, "KingMomboUnlocked\t" not in r.prefs, "nada gravado para o console todo")
    p1 = r.prefs
    r = run("skins_konami_p2", "NewGame", save_with(), 300, env="MQ_GAMERTAG=Jogador2", prefs=p1)
    rep.check(t, r.last().get("konami") == 0, f"Jogador2 nao recebe a skin do Jogador1 (konami={r.last().get('konami')})")
    r = run("skins_konami_p1b", "NewGame", save_with(), 300, env="MQ_GAMERTAG=Jogador1", prefs=p1)
    rep.check(t, r.last().get("konami") == 1, f"Jogador1 continua com ela (konami={r.last().get('konami')})")


def test_unlock_in_save(rep):
    t = "Desbloqueio no save"
    r = run("skins_prefs_load", "OPouso", save_with(receivedKingSkin=False), 60, prefs="KingMomboUnlocked\t1\n")
    rep.check(t, r.last().get("king") == 1, f"save sem a coroa recebe a skin pelo Konami (king={r.last().get('king')})")
    r = run("skins_noprefs_load", "OPouso", save_with(receivedKingSkin=False), 60)
    rep.check(t, r.last().get("king") == 0, f"sem o Konami a skin segue bloqueada (king={r.last().get('king')})")


def totem_run(name, save, presses, frames, shots=()):
    pad = Pad()
    for f, b in presses:
        pad.press(f, b)
    return run(name, "OPouso", save, frames, pad, [f"10 tp {TOTEM_X} 0.3"], shots=shots)


def test_totem_locked(rep):
    t = "Totem sem a coroa"
    r = totem_run("skins_totem_locked", save_with(receivedKingSkin=False), ((40, "x"), (70, "up"), (95, "up"), (130, "b")),
                  200, shots=(85, 110))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    s = r.at(60)
    rep.check(t, s.get("map") == 2, f"X abre o painel (mapa={s.get('map')})")
    rep.check(t, s.get("ts") == 0, f"o jogo para com o painel aberto (ts={s.get('ts')})")
    s = r.at(180)
    rep.check(t, s.get("skin") == 0, f"skins bloqueadas sao recusadas (skin={s.get('skin')})")
    rep.check(t, s.get("map") == 1 and s.get("ts") == 1, f"B fecha e o jogo volta (mapa={s.get('map')} ts={s.get('ts')})")


def test_totem_king(rep):
    t = "Totem com a coroa"
    # up twice: gold (locked) then the King's; B puts it on
    r = totem_run("skins_totem_king", save_with(receivedKingSkin=True),
                  ((40, "x"), (70, "up"), (95, "up"), (130, "b"), (220, "x"), (250, "down"), (275, "down"), (310, "b")),
                  400, shots=(120, 160, 300, 360))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    s = r.at(170)
    rep.check(t, s.get("skin") == 2, f"escolhe a skin de coroa (skin={s.get('skin')})")
    rep.check(t, s.get("map") == 1 and s.get("ts") == 1, f"B fecha e o jogo volta (mapa={s.get('map')} ts={s.get('ts')})")
    s = r.at(380)
    rep.check(t, s.get("skin") == 0, f"volta para a skin normal (skin={s.get('skin')})")
    # walk away and back: the panel opens again and the Mombo walks
    pad = Pad()
    pad.press(40, "x")
    pad.press(70, "up")
    pad.press(95, "up")
    pad.press(130, "b")
    pad.hold(180, 40, "left")
    r = run("skins_totem_walk", "OPouso", save_with(receivedKingSkin=True), 260, pad, [f"10 tp {TOTEM_X} 0.3"])
    x0, x1 = r.at(175).get("x", 0), r.at(225).get("x", 0)
    rep.check(t, x0 - x1 > 1.0, f"depois o Mombo anda (x {x0:.2f} -> {x1:.2f})")
    rep.check(t, r.at(250).get("map") == 0, f"longe do totem o controle volta ao normal (mapa={r.at(250).get('map')})")


def test_skin_kept(rep):
    t = "Skin salva"
    r = run("skins_kept", "OPouso", save_with(receivedKingSkin=True, momboBasicSkin=2), 60, shots=(50,))
    rep.check(t, r.last().get("skin") == 2, f"a skin de coroa volta ao carregar o save (skin={r.last().get('skin')})")


def test_totem_dash(rep):
    t = "Totem andando"
    fails = 0
    opened_any = 0
    for i, f in enumerate(range(56, 86, 3)):  # he walks into the totem's trigger near frame 55
        pad = Pad()
        pad.hold(20, f - 15, "right")  # still walking when X goes
        pad.press(f, "x")
        pad.press(f + 60, "b")
        r = run(f"skins_totem_dash{i}", "OPouso", save_with(receivedKingSkin=True), f + 140, pad,
                [f"10 tp {TOTEM_X - 3} 0.3"], nodraw=True)
        opened = any(s.get("map") == 2 for s in r.states)
        if not opened:
            continue
        opened_any += 1
        end = r.last()
        if r.errors or end.get("ts") != 1 or end.get("map") not in (0, 1):
            fails += 1
            rep.check(t, False, f"X no frame {f}: travou (mapa={end.get('map')} ts={end.get('ts')}) {r.errors[:1]}")
    rep.check(t, opened_any >= 5, f"o painel abriu andando em {opened_any} de 10 tempos")
    rep.check(t, fails == 0, "abrir o painel andando nunca trava o jogo")


def main():
    rep = Report()
    tests = [test_konami, test_konami_profiles, test_konami_wrong, test_unlock_in_save, test_totem_locked, test_totem_king, test_skin_kept,
             test_totem_dash]
    only = sys.argv[1:]
    with ThreadPoolExecutor(2) as ex:
        list(ex.map(lambda f: f(rep), [f for f in tests if not only or f.__name__ in only]))
    print("\n".join(sorted(rep.lines, key=lambda l: l[6:])))
    print(f"\n{rep.failed} falha(s)")
    sys.exit(1 if rep.failed else 0)


if __name__ == "__main__":
    main()
