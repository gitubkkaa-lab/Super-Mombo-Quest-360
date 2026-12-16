"""Corner bots: in every room of the port's scope, the game lists the ledges (floors that end in a drop) and the Mombo
lands, stomps, walks, dashes and jumps right at each one. The Mombo is stuck when he stays still off the ground (no
floor under him, no speed) for 20 frames or more: what the corner bug looked like.

    python test_ledges.py [room name filters]"""
import json
import os
import sys
from concurrent.futures import ThreadPoolExecutor

from botlib import DATA, Pad, Report, run, save_with

skipped = {}
STILL = 20  # frames off the ground without moving: stuck
LAND = (-0.35, -0.25, -0.15, -0.05, 0.05, 0.2)  # how far in from the corner the Mombo falls (negative: over the drop)
STOMP = (-0.2, 0.0, 0.15)
WALK = (16, 20, 24)  # frames held walking from 1.2 in towards the edge


def scope_rooms():
    names = sorted(f[:-5] for f in os.listdir(os.path.join(DATA, "scenes")) if f.endswith(".json"))
    return [n for n in names if n.startswith(("Lair_Tuto", "OPouso", "tdm_"))]


def room(scene):
    """The room's extent and its exits' positions."""
    with open(os.path.join(DATA, "scenes", scene + ".json"), encoding="utf-8") as f:
        o = json.load(f)["objects"]
    pts, exits = [], []
    for i in range(len(o)):
        x = y = 0.0
        sx = sy = 1.0
        chain = []
        k = i
        while k is not None and k >= 0:
            chain.append(k)
            k = o[k].get("parent")
        for k in reversed(chain):
            p, s = o[k]["pos"], o[k].get("scale", [1, 1, 1])
            x += p[0] * sx
            y += p[1] * sy
            sx *= s[0]
            sy *= s[1]
        if abs(x) < 1000 and abs(y) < 1000:
            pts.append((x, y))
        if any(c["type"] == "Exit" for c in o[i]["c"]):
            exits.append((x, y))
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return (min(xs) - 5, min(ys) - 5, max(xs) + 5, max(ys) + 5), exits


def find_ledges(scene):
    (x0, y0, x1, y1), exits = room(scene)
    r = run("ledges_" + scene, scene, save_with(), 12, None, [f"5 ledges {x0:.1f} {y0:.1f} {x1:.1f} {y1:.1f}"], nodraw=True,
            log_every=1000)
    out = []
    for e in r.events:
        if e.startswith("BOT ledge "):
            _, _, x, y, d = e.split()
            x, y = float(x), float(y)
            # by an exit the Mombo would leave the room
            if not any(abs(x - ex) < 3 and -4 < y - ey < 6 for ex, ey in exits):
                out.append((x, y, int(d)))
    return out, r.errors


def trials(ledges):
    """(ledge, kind, script lines, pad presses, length) per trial, the frames relative to its start."""
    t = []
    for L in ledges:
        x, y, d = L
        side = "right" if d > 0 else "left"
        for off in LAND:
            t.append((L, f"cai {off:+.2f}", [f"0 tp {x - d * off:.3f} {y + 1.2:.3f}"], [], 55))
        for off in STOMP:
            t.append((L, f"pisao {off:+.2f}", [f"0 tp {x - d * off:.3f} {y + 2.0:.3f}"], [(6, "x", 3)], 70))
        for n in WALK:
            t.append((L, f"anda {n}q", [f"0 tp {x - d * 1.2:.3f} {y + 0.1:.3f}"], [(8, side, n)], 75))
        t.append((L, "dash", [f"0 tp {x - d * 1.2:.3f} {y + 0.1:.3f}"], [(8, side, 2), (10, side + "+rb", 3)], 75))
        t.append((L, "pulo na beirada", [f"0 tp {x - d * 0.1:.3f} {y + 0.1:.3f}"], [(8, "a", 6)], 80))
    return t


def stuck_in(states):
    run_len, worst = 0, None
    for s in states:
        still = s.get("g") == 0 and abs(s.get("vx", 0)) < 0.05 and abs(s.get("vy", 0)) < 0.05 and s.get("cu") == 1
        run_len = run_len + 1 if still else 0
        if run_len >= STILL:
            worst = s
    return worst


def check_room(rep, scene):
    ledges, errs = find_ledges(scene)
    for e in errs:
        rep.check(scene, False, "erro: " + e[:160])
    if not ledges:
        rep.check(scene, True, "sem quinas")
        return 0
    todo = trials(ledges)
    done = 0
    frozen = [0]
    part = 0
    while todo:
        batch, f, script, pad, spans = todo[:120], 20, ["5 lives 9"], Pad(), []
        for (L, kind, lines, presses, length) in batch:
            script.append(f"{f - 1} hp 2")
            for ln in lines:
                at, rest = ln.split(" ", 1)
                script.append(f"{f + int(at)} {rest}")
            for (at, b, n) in presses:
                pad.hold(f + at, n, b)
            spans.append((f, f + length))
            f += length
        r = run(f"ledge_{scene}_{part}", scene, save_with(), f + 5, pad, script, nodraw=True, stay=True)
        part += 1
        for e in r.errors:
            rep.check(scene, False, "erro: " + e[:160])
        stop = len(batch)
        for i, ((L, kind, _, _, _), (a, b)) in enumerate(zip(batch, spans)):
            st = r.between(a + 1, b)
            if not st or any(s.get("scene") != scene for s in st):
                stop = i + 1  # left the room (an exit or a death): the rest again in a new run
                break
            if any(s.get("hp") != 2 for s in st):
                continue  # hurt by something there: not this test's business
            if any(s.get("ts") == 0 for s in st):
                frozen[0] += 1  # a tutorial prompt stopped the game (Lair_Tuto2): not a test
                continue
            s = stuck_in(st)
            rep.check(scene, s is None, f"quina ({L[0]:.2f}, {L[1]:.2f}) {kind}" +
                      ("" if s is None else f": PRESO em ({s['x']:.2f}, {s['y']:.2f}) anim {s.get('anim')} no quadro {s['f']}"))
            done += 1
        todo = todo[stop:]
    if frozen[0]:
        rep.check(scene, True, f"{frozen[0]} tentativas com o jogo parado por um aviso do tutorial (nao contam)")
        skipped[scene] = frozen[0]
    return done


def main(rep, only):
    rooms = [r for r in scope_rooms() if not only or any(o in r for o in only)]
    counts = {}

    def one(room):
        try:
            counts[room] = check_room(rep, room)
        except Exception as e:
            rep.check(room, False, f"o teste quebrou: {type(e).__name__}: {e}")

    with ThreadPoolExecutor(2) as ex:  # 4 ASAN games at once ran WSL out of memory
        list(ex.map(one, rooms))
    return counts


if __name__ == "__main__":
    rep = Report()
    counts = main(rep, sys.argv[1:])
    fails = [l for l in rep.lines if l.startswith("FALHA")]
    print("\n".join(sorted(fails)))
    for k, v in sorted(skipped.items()):
        print(f"{k}: {v} tentativas com o jogo parado por um aviso do tutorial (nao contam)")
    print(f"\n{len(counts)} salas, {sum(counts.values())} tentativas em quinas, {rep.failed} falha(s)")
    sys.exit(1 if rep.failed else 0)
