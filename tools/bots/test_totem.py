"""Totem bots: the teleport (the village's own place refused, there and back to an arena) and the old freeze, walking
into a totem with a dash and a stomp at every timing: afterwards the Mombo must walk and the pause menu open."""
import sys
from concurrent.futures import ThreadPoolExecutor

from botlib import BASE, Pad, Report, run, save_with

CLEARED = {"wasDiscovered": True, "clearedArena": True, "comboStats": 2, "crystalsStats": 2, "momboCoinStats": 2}
TOTEMS = {"OPouso": 74.08, "tdm_a_FirstArena": 8.0}


def totem_save():
    return save_with(levels=dict(BASE.get("levels") or {}, tdm_a_FirstArena=CLEARED))


def test_teleport(rep):
    t = "Teleporte"
    pad = Pad()
    for f, b in ((40, "x"), (80, "a"), (120, "b"), (160, "x"), (200, "right"), (230, "a"), (270, "a")):
        pad.press(f, b)
    # in the arena: walk, back to the totem, X, A (the menu starts on the village)
    pad.hold(330, 20, "left")
    pad.hold(352, 20, "right")
    for f, b in ((420, "x"), (490, "a")):  # the menu opens on the village
        pad.press(f, b)
    pad.hold(600, 20, "left")
    r = run("totem_teleport", "OPouso", totem_save(), 660, pad, ["10 tp 73.0 0.3"], shots=(100, 300, 470, 640))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    s = r.at(70)
    rep.check(t, s.get("map") == 2 and s.get("cu") == 0, "X no totem do vilarejo abre o teleporte")
    s = r.at(110)
    rep.check(t, s.get("scene") == "OPouso" and s.get("map") == 2, "escolher o proprio vilarejo nao teleporta (como no original)")
    s = r.at(140)
    rep.check(t, s.get("map") == 1 and s.get("cu") == 1, "B fecha o teleporte e devolve o controle")
    s = r.at(300)
    rep.check(t, s.get("scene") == "tdm_a_FirstArena", f"vai para a arena ({s.get('scene')})")
    rep.check(t, s.get("cu") == 1, "chega na arena podendo jogar")
    a, b = r.at(331), r.at(350)
    rep.check(t, abs(b.get("x", 0) - a.get("x", 0)) > 0.3, f"anda na arena ({a.get('x')} -> {b.get('x')})")
    rep.check(t, r.at(450).get("map") == 2, "o totem da arena abre o teleporte")
    s = r.at(580)
    rep.check(t, s.get("scene") == "OPouso", f"volta ao vilarejo ({s.get('scene')})")
    rep.check(t, s.get("cu") == 1 and s.get("map") in (0, 1), "chega no vilarejo podendo jogar")
    a, b = r.at(601), r.at(620)
    rep.check(t, abs(b.get("x", 0) - a.get("x", 0)) > 0.3, f"anda no vilarejo ({a.get('x')} -> {b.get('x')})")
    rep.check(t, all(s.get("ts") == 1 for s in r.between(560, 660)), "o tempo corre normal")


def test_dash_stomp(rep, scene):
    t = f"Totem + dash + pisao ({scene})"
    tx = TOTEMS[scene]
    pad, script, trials, f = Pad(), [], [], 20
    for d in range(10, 60, 5):  # the dash, walking towards the totem from 5 units away
        for k in (0, 2, 5, 9):  # the stomp after it
            script.append(f"{f} tp {tx - 5:.2f} 0.3")
            pad.hold(f + 5, 70, "right")
            pad.press(f + 5 + d, "right+rb", 3)
            pad.press(f + 5 + d + k, "right+x", 3)
            pad.press(f + 95, "b")  # closes the teleport menu if the X opened it
            pad.hold(f + 110, 15, "left")
            pad.press(f + 140, "start")  # the pause menu
            pad.press(f + 165, "start")
            trials.append((f, d, k))
            f += 200
    r = run(f"totem_dash_{scene}", scene, totem_save(), f + 10, pad, script, nodraw=True)
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    bad = []
    for f0, d, k in trials:
        moved = abs(r.at(f0 + 125).get("x", 0) - r.at(f0 + 110).get("x", 0)) > 0.3
        paused = r.at(f0 + 155).get("ts") == 0
        back = r.at(f0 + 195).get("ts") == 1 and r.at(f0 + 195).get("cu") == 1
        if not (moved and paused and back and r.at(f0 + 195).get("scene") == scene):
            s = r.at(f0 + 125)
            bad.append(f"dash {d}q pisao +{k}q: anda={moved} pausa={paused} volta={back} (anim {s.get('anim')} map {s.get('map')} cu {s.get('cu')})")
    rep.check(t, not bad, f"{len(trials)} combinacoes: o Mombo anda e a pausa abre/fecha em todas" + ("" if not bad else ". Travou em: " + "; ".join(bad[:6])))


if __name__ == "__main__":
    rep = Report()
    with ThreadPoolExecutor(1) as ex:
        list(ex.map(lambda fn: fn(), [lambda: test_teleport(rep), lambda: test_dash_stomp(rep, "OPouso"),
                                       lambda: test_dash_stomp(rep, "tdm_a_FirstArena")]))
    print("\n".join(sorted(rep.lines, key=lambda l: l[6:])))
    print(f"\n{rep.failed} falha(s)")
    sys.exit(1 if rep.failed else 0)
