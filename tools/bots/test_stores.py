"""Store bots: walk to each shopkeeper, open the store, move the selector all around, buy, equip, cancel, leave,
then check the Mombo moves again and the store opens a second time."""
import sys

from botlib import Pad, Report, run, save_with

RICH = dict(rescued={"Alfredo": True, "Filomena": True, "Ursula": True}, totalCrystals=60000)


def store_name(s):
    return str(s.get("store", "none")).split(",")[0]


def probe(s, key):
    for part in str(s.get("store", "")).split(",")[1:]:
        k, _, v = part.partition("=")
        if k == key:
            return int(v)
    return None


def leave_and_walk(rep, test, r, closed_at, walk_from, walk_to):
    s = r.at(closed_at)
    rep.check(test, s.get("stores") == 0 and store_name(s) == "none", f"saiu da loja (stores={s.get('stores')})")
    rep.check(test, s.get("cu") == 1, "o controle voltou para o Mombo")
    rep.check(test, s.get("map") in (0, 1), f"mapa de botoes do jogo (map={s.get('map')})")
    if walk_from == walk_to:
        return
    a, b = r.at(walk_from), r.at(walk_to)
    rep.check(test, abs(b.get("x", 0) - a.get("x", 0)) > 0.3, f"anda depois de sair ({a.get('x')} -> {b.get('x')})")
    rep.check(test, r.at(walk_to).get("ts") == 1, "o tempo do jogo corre normal")


def test_alfredo(rep):
    t = "Alfredo"
    pad, f = Pad(), 60
    marks = {}
    f = pad.press(f, "x"); marks["open"] = f + 30
    f = marks["open"]
    seq = [("right", 1), ("right", 2), ("down", 8), ("up", 2), ("left", 1), ("left", 0), ("left", 5), ("right", 0)]
    for i, (b, want) in enumerate(seq):
        f = pad.press(f, b) + 6
        marks[f"nav{i}"] = (f - 2, want, b)
    f = pad.press(f, "a") + 6; marks["confirm1"] = f - 2          # Buy? -> asks to confirm
    f = pad.press(f, "b") + 6; marks["cancel"] = f - 2            # cancel the purchase
    f = pad.press(f, "a") + 6
    f = pad.press(f, "a") + 6; marks["bought"] = f - 2            # bought and equipped (id 0)
    f = pad.press(f, "a") + 6; marks["unequip"] = f - 2           # unequip
    f = pad.press(f, "a") + 6; marks["reequip"] = f - 2           # equip again
    f = pad.press(f, "b") + 10; marks["closed"] = f
    walk = f + 5
    pad.hold(walk, 12, "left")
    pad.hold(walk + 14, 12, "right")  # and back, to stay by the shopkeeper
    f = walk + 45
    f = pad.press(f, "x") + 30; marks["reopen"] = f
    f = pad.press(f, "b") + 10; marks["reclosed"] = f
    frames = f + 30
    r = run("store_alfredo", "OPouso", save_with(**RICH, upgradeLevels=[0, 2] + [0] * 16), frames, pad,
            ["20 tp 62.0 1.2"], shots=(marks["open"], marks["bought"], marks["closed"]))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    s = r.at(marks["open"])
    if not rep.check(t, store_name(s) == "alfredo" and s.get("stores") == 1, f"abriu a loja ({s.get('store')})"):
        return r
    rep.check(t, s.get("cu") == 0 and s.get("map") == 2, "Mombo parado e botoes da interface enquanto a loja esta aberta")
    for i in range(len(seq)):
        fr, want, b = marks[f"nav{i}"]
        got = probe(r.at(fr), "sel")
        rep.check(t, got == want, f"{b}: selecao {got}, esperado {want}")
    s = r.at(marks["confirm1"])
    rep.check(t, probe(s, "buying") == 1, "pede confirmacao da compra")
    s = r.at(marks["cancel"])
    rep.check(t, probe(s, "buying") == 0 and str(s.get("bought", "")).count("1") == 0 and store_name(s) == "alfredo",
              "B cancela a compra sem fechar a loja")
    before, s = r.at(marks["open"]), r.at(marks["bought"])
    item = probe(s, "id")
    rep.check(t, str(s.get("bought", ""))[item] == "1", f"comprou o item {item}")
    rep.check(t, before.get("total", 0) > s.get("total", 0), f"cristais descontados ({before.get('total')} -> {s.get('total')})")
    rep.check(t, str(s.get("equip")) == str(item), f"equipou ao comprar (equip={s.get('equip')})")
    rep.check(t, str(r.at(marks["unequip"]).get("equip")) in ("", "None"), "desequipa")
    rep.check(t, str(r.at(marks["reequip"]).get("equip")) == str(item), "equipa de novo")
    leave_and_walk(rep, t, r, marks["closed"], walk, walk + 12)
    rep.check(t, store_name(r.at(marks["reopen"])) == "alfredo", "abre a loja uma segunda vez")
    leave_and_walk(rep, t, r, marks["reclosed"], marks["reclosed"], marks["reclosed"])
    return r


def test_upgrades(rep, who):
    t = who
    pad, f = Pad(), 60
    marks = {}
    f = pad.press(f, "x"); marks["open"] = f + 30
    f = marks["open"]
    if who == "Filomena":
        seq = [("right", 1), ("right", 2), ("down", 8), ("up", 2), ("left", 1), ("left", 0), ("left", 5), ("right", 0)]
        pos, name = (51.2, 0.3), "filomena"
    else:
        seq = [("down", 1), ("down", 2), ("up", 1), ("up", 0)]
        pos, name = (28.2, 0.3), "ursula"
    for i, (b, want) in enumerate(seq):
        f = pad.press(f, b) + 6
        marks[f"nav{i}"] = (f - 2, want, b)
    f = pad.press(f, "a") + 6; marks["confirm1"] = f - 2
    f = pad.press(f, "b") + 6; marks["cancel"] = f - 2
    f = pad.press(f, "a") + 6
    f = pad.press(f, "a") + 6; marks["bought"] = f - 2
    if who == "Ursula":
        f = pad.press(f, "right") + 6; marks["maptab"] = f - 2
        f = pad.press(f, "a") + 6; marks["mapA"] = f - 2
        f = pad.press(f, "left") + 6; marks["uptab"] = f - 2
    f = pad.press(f, "b") + 10; marks["closed"] = f
    walk = f + 5
    pad.hold(walk, 12, "left")
    pad.hold(walk + 14, 12, "right")  # and back, to stay by the shopkeeper
    f = walk + 45
    f = pad.press(f, "x") + 30; marks["reopen"] = f
    f = pad.press(f, "b") + 10; marks["reclosed"] = f
    frames = f + 30
    r = run("store_" + name, "OPouso", save_with(**RICH), frames, pad, [f"20 tp {pos[0]} {pos[1]}"],
            shots=(marks["open"], marks["bought"], marks["closed"]))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    s = r.at(marks["open"])
    if not rep.check(t, store_name(s) == name and s.get("stores") == 1, f"abriu a loja ({s.get('store')})"):
        return r
    rep.check(t, s.get("cu") == 0 and s.get("map") == 2, "Mombo parado e botoes da interface enquanto a loja esta aberta")
    for i in range(len(seq)):
        fr, want, b = marks[f"nav{i}"]
        got = probe(r.at(fr), "sel")
        rep.check(t, got == want, f"{b}: selecao {got}, esperado {want}")
    rep.check(t, probe(r.at(marks["confirm1"]), "buying") == 1, "pede confirmacao da compra")
    s = r.at(marks["cancel"])
    rep.check(t, probe(s, "buying") == 0 and store_name(s) == name, "B cancela a compra sem fechar a loja")
    before, s = r.at(marks["open"]), r.at(marks["bought"])
    typ = probe(s, "type")
    up_b = [int(v) for v in str(before.get("up", "")).split(",") if v != ""]
    up_a = [int(v) for v in str(s.get("up", "")).split(",") if v != ""]
    rep.check(t, len(up_a) > typ and up_a[typ] == up_b[typ] + 1, f"upgrade {typ} subiu de nivel ({up_b[typ] if up_b else '?'} -> {up_a[typ] if up_a else '?'})")
    rep.check(t, before.get("total", 0) > s.get("total", 0), f"cristais descontados ({before.get('total')} -> {s.get('total')})")
    if who == "Ursula":
        rep.check(t, probe(r.at(marks["maptab"]), "map") == 1, "direita troca para a aba do mapa")
        rep.check(t, r.at(marks["mapA"]).get("up") == s.get("up"), "A na aba do mapa nao compra nada")
        rep.check(t, probe(r.at(marks["uptab"]), "map") == 0, "esquerda volta para os upgrades")
    leave_and_walk(rep, t, r, marks["closed"], walk, walk + 12)
    rep.check(t, store_name(r.at(marks["reopen"])) == name, "abre a loja uma segunda vez")
    leave_and_walk(rep, t, r, marks["reclosed"], marks["reclosed"], marks["reclosed"])
    return r


NPC_POS = {"Alfredo": (62.0, 1.2), "Filomena": (51.2, 0.3), "Ursula": (28.2, 0.3)}


def npcs(s):
    out = {}
    for part in str(s.get("npcs", "")).split(","):
        k, _, v = part.partition(":")
        if v:
            out[k] = v == "1"
    return out


def test_rescue(rep, rescued):
    """Shopkeepers show only once rescued, and X by a hidden one opens nothing."""
    t = "Resgate (" + (",".join(rescued) or "ninguem") + ")"
    pad, script, checks, f = Pad(), [], [], 30
    for who, (x, y) in NPC_POS.items():
        script.append(f"{f} tp {x} {y}")
        pad.press(f + 30, "x")
        checks.append((who, f + 70))
        pad.press(f + 75, "b")  # closes the store if it opened
        f += 90
    r = run("rescue_" + ("_".join(rescued) or "none"), "OPouso",
            save_with(rescued={n: True for n in rescued}, totalCrystals=60000), f + 10, pad, script,
            shots=tuple(c[1] for c in checks))
    for e in r.errors:
        rep.check(t, False, "erro: " + e)
    shown = npcs(r.at(25))
    for who in NPC_POS:
        want = who in rescued
        rep.check(t, shown.get(who) == want, f"{who} {'aparece' if want else 'escondido'} ({shown.get(who)})")
    for who, fr in checks:
        s = r.at(fr)
        opened = s.get("stores") == 1 and store_name(s) != "none"
        rep.check(t, opened == (who in rescued), f"X perto de {who}: loja {'abre' if opened else 'nao abre'}")
        if not opened:
            rep.check(t, s.get("cu") == 1, f"perto de {who} o Mombo continua jogavel")
    return r


def main(rep):
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(3) as ex:
        list(ex.map(lambda fn: fn(), [lambda: test_alfredo(rep), lambda: test_upgrades(rep, "Filomena"),
                                       lambda: test_upgrades(rep, "Ursula"),
                                       lambda: test_rescue(rep, []), lambda: test_rescue(rep, ["Alfredo"])]))


if __name__ == "__main__":
    rep = Report()
    main(rep)
    print("\n".join(sorted(rep.lines, key=lambda l: l[7:])))
    print(f"\n{rep.failed} falha(s)")
    sys.exit(1 if rep.failed else 0)
