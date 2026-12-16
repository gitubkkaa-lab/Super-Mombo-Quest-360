"""Bots for Alfredo's 16 artifacts and Filomena's and Ursula's upgrades in the port's scope.

Each test plays a room of the Trilha dos Monstros with the artifact equipped and, where the effect is a difference,
once more without it, and compares. tdm_GoombaFlat: the Mombo starts at x=-2 on the floor; falling from (11.5, 4)
he lands on a Goomba (a kill, the combo starts at about frame 29). tdm_a_FirstArena is an arena."""
import sys
from concurrent.futures import ThreadPoolExecutor

from botlib import Pad, Report, run, save_with

ROOM, ARENA = "tdm_GoombaFlat", "tdm_a_FirstArena"
STOMP = "20 tp 11.5 4.0"  # lands on a Goomba
HIT = 120  # frames between hits: the blinking after one lasts 1.75 s


def items_save(equip=(), up=None, **kw):
    levels = [0] * 18
    levels[1] = 2  # 3 slots
    for k, v in (up or {}).items():
        levels[k] = v
    return save_with(rescued={"Alfredo": True, "Filomena": True, "Ursula": True}, alfredoItemsBool=[True] * 16,
                     equipedItems=list(equip), upgradeLevels=levels, **kw)


def go(name, scene, save, frames, script=(), pad=None, shots=()):
    return run(name, scene, save, frames, pad, list(script), shots=shots or (frames,))


def no_errors(rep, t, *runs):
    for r in runs:
        rep.check(t, not r.errors, f"sem erros em {r.name}" + ("" if not r.errors else ": " + r.errors[0][:160]))
        rep.check(t, len(r.states) > 0, f"{r.name} rodou")


def first(r, cond, a=0, b=10 ** 9):
    for s in r.between(a, b):
        if cond(s):
            return s
    return None


# ---- the artifacts ----

def t00_escudo(rep):
    t = "00 Escudo Providencial"
    script = ["60 damage 1", f"{60 + HIT} damage 1"]
    a = go("it00_arena", ARENA, items_save([0]), 260, script)
    b = go("it00_room", ROOM, items_save([0]), 100)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(50).get("arena") == 1, "escudo ligado na arena")
    rep.check(t, b.at(50).get("arena") == 0, "sem escudo numa sala comum")
    rep.check(t, a.at(70).get("hp") == 2 and a.at(70).get("arena") == 0, "o escudo absorve o 1o golpe e some")
    rep.check(t, a.at(70 + HIT).get("hp") == 1, "o 2o golpe tira vida")


def t01_abundancia(rep):
    t = "01 Abundancia Cristalina"
    script = ["40 crystal", "45 crystal"]
    a = go("it01_on", ROOM, items_save([1]), 60, script)
    b = go("it01_off", ROOM, items_save([]), 60, script)
    no_errors(rep, t, a, b)
    da, db = a.at(55)["collected"] - a.at(35)["collected"], b.at(55)["collected"] - b.at(35)["collected"]
    rep.check(t, da == 6 and db == 2, f"2 cristais valem {da} com o item, {db} sem (esperado 6 e 2)")


def combo_runs(name, item):
    # a combo of 1 held at 3 s, a crystal at 60; how the bar moves.
    script = ["40 combo 1", "40 comboT 3", "60 crystal"]
    return go(name, ROOM, items_save([item] if item is not None else []), 200, script)


def t02_maniac(rep):
    t = "02 Cristal Maniaco"
    a, b = combo_runs("it02_on", 2), combo_runs("it02_off", None)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(50).get("maniac") == 1.5, f"fator {a.at(50).get('maniac')}")
    # after the crystal the bar stays still for 0.35 s with the item; without it, it falls.
    fa = a.at(62)["comboT"] - a.at(80)["comboT"]
    fb = b.at(62)["comboT"] - b.at(80)["comboT"]
    rep.check(t, fa < fb * 0.5, f"a barra quase nao cai logo apos o cristal ({fa:.3f} com o item, {fb:.3f} sem)")
    ga = a.at(62)["comboT"] - a.at(58)["comboT"]
    gb = b.at(62)["comboT"] - b.at(58)["comboT"]
    rep.check(t, ga > gb, f"o cristal enche mais a barra ({ga:.3f} com o item, {gb:.3f} sem)")


def t03_clock(rep):
    t = "03 Relogio Antigo"
    a, b = combo_runs("it03_on", 3), combo_runs("it03_off", None)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(50).get("clock") == 1, "relogio ativo")
    fa = a.at(100)["comboT"] - a.at(190)["comboT"]
    fb = b.at(100)["comboT"] - b.at(190)["comboT"]
    rep.check(t, 0 < fa < fb * 0.5, f"a barra cai mais devagar ({fa:.3f} com o item, {fb:.3f} sem em 1,5 s)")


def t04_evil(rep):
    t = "04 Anel Maligno"
    # beside the Goomba that starts at (14.5, -1), then an enemy's hit: the burst (radius 0.8) reaches it.
    script = ["8 tp 15.2 -0.95", "9 hit 1"]
    a = go("it04_on", ROOM, items_save([4]), 80, script, shots=(13, 40))
    b = go("it04_off", ROOM, items_save([]), 80, script)
    no_errors(rep, t, a, b)
    rep.check(t, first(a, lambda s: s.get("evil") == 1, 9, 30) is not None, "a explosao aparece ao levar dano")
    ka = a.at(7)["enemies"] - a.at(60)["enemies"]
    kb = b.at(7)["enemies"] - b.at(60)["enemies"]
    rep.check(t, ka >= 1 and kb == 0, f"a explosao derrota inimigos ({ka} com o anel, {kb} sem)")
    rep.check(t, a.at(60).get("combo", 0) >= 1, f"conta no combo (combo {a.at(60).get('combo')})")


def t05_magnet(rep):
    t = "05 Ima"
    a = go("it05_on", ROOM, items_save([5]), 60)
    b = go("it05_off", ROOM, items_save([]), 60)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(50).get("magnet") == 1 and b.at(50).get("magnet") == 0, "o ima so liga com o item")


def t06_coracao(rep):
    t = "06 Coracao Vivaz"
    script = ["10 lives 2", "26 combo 1", "26 comboT 3.9", STOMP]
    a = go("it06_on", ROOM, items_save([6]), 80, script)
    b = go("it06_off", ROOM, items_save([]), 80, script)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(70).get("lives") == 3, f"ganha uma vida com a barra cheia e o balao (vidas {a.at(70).get('lives')})")
    rep.check(t, b.at(70).get("lives") == 2, f"sem o item nao ganha (vidas {b.at(70).get('lives')})")


def t07_amuleto(rep):
    t = "07 Amuleto do Recomeco"
    pad = Pad()
    pad.hold(30, 60, "left")  # out through the room's left exit
    script = ["20 hp 1"]
    a = go("it07_on", ROOM, items_save([7]), 200, script, pad)
    b = go("it07_off", ROOM, items_save([]), 200, script, pad)
    no_errors(rep, t, a, b)
    sa, sb = a.last(), b.last()
    rep.check(t, sa.get("scene") != ROOM and sb.get("scene") != ROOM, f"saiu da sala ({sa.get('scene')})")
    rep.check(t, sa.get("hp") == 2, f"o balao volta ao entrar na sala (hp {sa.get('hp')})")
    rep.check(t, sb.get("hp") == 1, f"sem o item continua sem balao (hp {sb.get('hp')})")


def t08_platina(rep):
    t = "08 Medalhao de Platina"
    done = {"tdm_GoombaFlat": {"wasDiscovered": True, "comboStats": 2, "crystalsStats": 2, "momboCoinStats": 2}}
    script = [STOMP, "90 hit 1"]
    sv = items_save([8])
    sv["levels"] = dict(sv.get("levels") or {}, **done)
    a = go("it08_done", ROOM, sv, 130, script)
    b = go("it08_new", ROOM, items_save([8]), 130, script)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(50).get("platine") == 1, "escudo de platina numa sala completa")
    rep.check(t, b.at(50).get("platine") == 0, "sem escudo numa sala incompleta")
    rep.check(t, a.at(120).get("hp") == 2, f"inimigos nao machucam (hp {a.at(120).get('hp')})")
    rep.check(t, b.at(120).get("hp") == 1, f"na sala incompleta machucam (hp {b.at(120).get('hp')})")


def t09_short(rep):
    t = "09 Short de Gatuno"
    n = 24
    script = [STOMP] + [f"{90 + i * HIT} hp 2\n{91 + i * HIT} hit 1" for i in range(n)]
    a = go("it09_on", ROOM, items_save([9]), 100 + n * HIT, script)
    b = go("it09_off", ROOM, items_save([]), 100 + 3 * HIT, [STOMP] + [f"{90 + i * HIT} hp 2\n{91 + i * HIT} hit 1" for i in range(3)])
    no_errors(rep, t, a, b)
    dodged = sum(1 for i in range(n) if a.at(100 + i * HIT).get("hp") == 2)
    rep.check(t, 2 <= dodged <= 17, f"desviou {dodged} de {n} golpes (35% esperado)")
    rep.check(t, all(b.at(100 + i * HIT).get("hp") == 1 for i in range(3)), "sem o short todo golpe acerta")
    rep.check(t, any(s.get("cueca") == 1 for s in a.states), "o efeito do short aparece")


def t10_turtle(rep):
    t = "10 Vida de Tartaruga"
    a = go("it10_on", ROOM, items_save([10]), 40)
    b = go("it10_off", ROOM, items_save([]), 40)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(30).get("maxLives") == b.at(30).get("maxLives", 0) + 5,
              f"vidas maximas {a.at(30).get('maxLives')} com, {b.at(30).get('maxLives')} sem")


def t11_extracoin(rep):
    t = "11 Moeda Extra"
    a = go("it11_on", ROOM, items_save([11]), 120, [STOMP])
    no_errors(rep, t, a)
    rep.check(t, str(a.at(30).get("equip")) == "11", "equipa sem problema (o item nao tem efeito no jogo original)")


def t12_feather(rep):
    t = "12 Pena Magica"
    a = go("it12_on", ROOM, items_save([12]), 50, [STOMP])
    b = go("it12_off", ROOM, items_save([]), 50, [STOMP])
    no_errors(rep, t, a, b)
    va = max(s.get("vy", 0) for s in a.between(25, 40))
    vb = max(s.get("vy", 0) for s in b.between(25, 40))
    rep.check(t, a.at(30).get("feather") == 1.2, "fator 1.2")
    rep.check(t, vb > 0 and abs(va / vb - 1.2) < 0.06, f"pulo no inimigo {va:.2f} com, {vb:.2f} sem")


def t13_vamp(rep):
    t = "13 Amuleto Vampirico"
    script = ["10 lives 1", "40 maxcombo"]
    # the Mombo Combo slows the game to 5% for 0.05 s: about a second.
    a = go("it13_on", ROOM, items_save([13]), 200, script)
    b = go("it13_off", ROOM, items_save([]), 200, script)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(190).get("lives") == a.at(190).get("maxLives"), f"o Mombo Combo enche as vidas ({a.at(190).get('lives')}/{a.at(190).get('maxLives')})")
    rep.check(t, b.at(190).get("lives") == 1, f"sem o amuleto nao ({b.at(190).get('lives')})")
    rep.check(t, a.at(190).get("ts") == 1, "o tempo volta ao normal")


def t14_mshield(rep):
    t = "14 Escudo Magico"
    script = ["40 damage 1", f"{40 + HIT} hp 2", f"{41 + HIT} damage 1"]
    a = go("it14_on", ROOM, items_save([14]), 400, script, shots=(60,))
    b = go("it14_off", ROOM, items_save([]), 200, script)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(50).get("hp") == 1 and a.at(50).get("mshieldOn") == 1 and a.at(50).get("mshield") == 1,
              "apos o golpe, a bolha aparece")
    rep.check(t, a.at(50 + HIT).get("hp") == 2, "a bolha segura o golpe seguinte")
    rep.check(t, b.at(50 + HIT).get("hp") == 1, "sem o item o golpe seguinte acerta")
    off = first(a, lambda s: s.get("mshieldOn") == 0, 50)
    rep.check(t, off is not None and 200 <= off["f"] <= 240, f"a bolha some depois de 3 s (quadro {off and off['f']})")


def t15_moeda(rep):
    t = "15 Moeda Magica"
    script = ["30 crystal", "32 crystal", "34 crystal", "40 hp 1", "41 damage 1"]
    a = go("it15_on", ROOM, items_save([15]), 220, script)
    b = go("it15_off", ROOM, items_save([]), 220, script)
    no_errors(rep, t, a, b)
    ta, tb = a.at(30)["total"], b.at(30)["total"]
    rep.check(t, a.last().get("total") == ta + 3, f"guarda os cristais ao morrer ({ta} -> {a.last().get('total')})")
    rep.check(t, b.last().get("total") == tb, f"sem a moeda, os cristais da sala se perdem ({tb} -> {b.last().get('total')})")
    rep.check(t, a.last().get("lives") == a.at(30)["lives"] - 1, "morreu e voltou")


def t_three_slots(rep):
    t = "Slots: 3 artefatos juntos"
    a = go("it_three", ROOM, items_save([1, 5, 12]), 40)
    no_errors(rep, t, a)
    s = a.at(30)
    rep.check(t, s.get("abund") == 3 and s.get("magnet") == 1 and s.get("feather") == 1.2,
              f"os 3 efeitos ativos (abund={s.get('abund')} ima={s.get('magnet')} pena={s.get('feather')})")


# ---- Filomena's and Ursula's upgrades ----

def u00_extra_life(rep):
    t = "Filomena: Vida Extra"
    a = go("up00_on", ROOM, items_save(up={0: 2}), 40)
    b = go("up00_off", ROOM, items_save(), 40)
    no_errors(rep, t, a, b)
    rep.check(t, a.at(30).get("maxLives") == b.at(30).get("maxLives", 0) + 2,
              f"vidas maximas {a.at(30).get('maxLives')} com nivel 2, {b.at(30).get('maxLives')} sem")


def u02_hunger(rep):
    t = "Filomena: Fome Cristalina"
    a = go("up02_on", ROOM, items_save(up={2: 1}), 120, [STOMP])
    b = go("up02_off", ROOM, items_save(), 120, [STOMP])
    no_errors(rep, t, a, b)
    ca, cb = a.last().get("collected", 0), b.last().get("collected", 0)
    rep.check(t, cb > 0 and ca == 2 * cb, f"cristais do inimigo: {ca} com, {cb} sem (o dobro)")


def u11_iron(rep):
    t = "Filomena: Sem Recuo"
    script = [STOMP, "90 hit 1"]
    a = go("up11_on", ROOM, items_save(up={11: 1}), 140, script)
    b = go("up11_off", ROOM, items_save(), 140, script)
    no_errors(rep, t, a, b)
    ta = [s.get("anim") for s in a.between(91, 110)]
    tb = [s.get("anim") for s in b.between(91, 110)]
    rep.check(t, "TakingDamage" not in ta, f"nao cambaleia ({sorted(set(ta))})")
    rep.check(t, "TakingDamage" in tb, "sem o upgrade cambaleia")
    rep.check(t, a.at(100).get("hp") == 1, "mas leva o dano")


def u12_triple(rep):
    t = "Filomena: Pulo Triplo"
    pad = Pad()
    pad.press(40, "a", 6)
    pad.press(58, "a", 6)
    pad.press(76, "rb", 4)
    a = go("up12_on", ROOM, items_save(up={12: 1}), 130, (), pad, shots=(85,))
    b = go("up12_off", ROOM, items_save(), 130, (), pad)
    no_errors(rep, t, a, b)
    va = max(s.get("vy", 0) for s in a.between(77, 84))
    vb = max(s.get("vy", 0) for s in b.between(77, 84))
    rep.check(t, va > 3, f"o 3o pulo sobe (vy {va:.2f})")
    rep.check(t, vb <= 3, f"sem o upgrade, o botao faz o dash (vy {vb:.2f})")
    rep.check(t, a.last().get("g") == 1, "volta ao chao")


def u_ursula(rep):
    t = "Ursula: mapa (15, 16, 17)"
    # The map shows while Y is held, the game stopped behind it.
    pad = Pad()
    pad.hold(40, 60, "y")
    pad.hold(160, 40, "y")
    a = go("up_ursula", ROOM, items_save(up={15: 1, 16: 1, 17: 1}), 240, (), pad, shots=(70, 230))
    b = go("up_ursula_off", ROOM, items_save(), 120, (), pad, shots=(70,))
    no_errors(rep, t, a, b)
    rep.check(t, a.at(70).get("ts") == 0 and b.at(70).get("ts") == 0, "segurar Y abre o mapa (o jogo para)")
    rep.check(t, a.at(115).get("ts") == 1, "soltar Y fecha o mapa")
    rep.check(t, a.at(180).get("ts") == 0 and a.at(230).get("ts") == 1, "abre e fecha de novo")
    rep.check(t, a.at(230).get("cu") == 1, "o Mombo continua jogavel")


TESTS = [t00_escudo, t01_abundancia, t02_maniac, t03_clock, t04_evil, t05_magnet, t06_coracao, t07_amuleto,
         t08_platina, t09_short, t10_turtle, t11_extracoin, t12_feather, t13_vamp, t14_mshield, t15_moeda, t_three_slots,
         u00_extra_life, u02_hunger, u11_iron, u12_triple, u_ursula]


def main(rep, only=None):
    tests = [f for f in TESTS if not only or any(o in f.__name__ for o in only)]

    def one(f):
        try:
            f(rep)
        except Exception as e:  # a test that broke is a failure, not the end of the run
            rep.check(f.__name__, False, f"o teste quebrou: {type(e).__name__}: {e}")

    with ThreadPoolExecutor(4) as ex:
        list(ex.map(one, tests))


if __name__ == "__main__":
    rep = Report()
    main(rep, sys.argv[1:])
    print("\n".join(sorted(rep.lines, key=lambda l: l[6:])))
    print(f"\n{rep.failed} falha(s)")
    sys.exit(1 if rep.failed else 0)
