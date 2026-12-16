"""Runs the PC build (mombo_pc, built in WSL) with a test bot and reads back what happened.

A test gives a scene, changes to a base save (base_save.json: the village, tutorial done), the pad presses and the bot
commands (see src/testbot_pc.cpp), and gets the game's state frame by frame. Each run uses its own save slot
(save/slot<N>.json, N >= 11), so the player's saves are never touched; the slot is deleted afterwards."""
import copy
import json
import os
import subprocess
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(os.path.dirname(HERE))
DATA = os.path.join(PORT, "data")
OUT = os.path.join(HERE, "out")


def wsl_path(p):
    """C:\\x\\y as WSL sees it: /mnt/c/x/y (on Linux the path stays as it is)."""
    p = os.path.abspath(p)
    if len(p) > 1 and p[1] == ":":
        return "/mnt/" + p[0].lower() + p[2:].replace("\\", "/")
    return p


WSL_DATA = wsl_path(DATA)
WSL_OUT = wsl_path(OUT)
BUILD = os.environ.get("MQ_BUILD", "~/mombo-asan")  # the ASAN build: memory errors show up as test failures

_slot_lock = threading.Lock()
_next_slot = [11]

with open(os.path.join(HERE, "base_save.json"), encoding="utf-8") as f:
    BASE = json.load(f)


def save_with(**changes):
    s = copy.deepcopy(BASE)
    for k, v in changes.items():
        s[k] = v
    return s


class Pad:
    """Pad presses: press(frame, "a") holds a button for a few frames; hold(frame, frames, "right") longer."""

    def __init__(self):
        self.events = []  # (start, end, buttons)

    def press(self, frame, buttons, frames=3):
        self.events.append((frame, frame + frames, buttons))
        return frame + frames + 4  # a frame by which the next press is a new press

    def hold(self, frame, frames, buttons):
        self.events.append((frame, frame + frames, buttons))
        return frame + frames + 1

    def spec(self):
        marks = {}
        for s, e, b in self.events:
            marks[s] = b
            marks.setdefault(e, "")
        for s, e, b in self.events:
            for f in list(marks):
                if s < f < e and marks[f] == "":
                    marks[f] = b
        return ";".join(f"{f}:{marks[f]}" for f in sorted(marks)) or "0:"


def parse(line):
    d = {}
    for tok in line.split()[1:]:
        if "=" in tok:
            k, v = tok.split("=", 1)
            d[k] = v
    for k in list(d):
        if k in ("bought", "equip", "up", "store", "anim", "scene", "npcs"):
            continue
        try:
            d[k] = float(d[k]) if any(c in d[k] for c in ".e") else int(d[k])
        except ValueError:
            pass
    return d


class Run:
    def __init__(self, name, log, states, events, errors):
        self.name, self.log, self.states, self.events, self.errors = name, log, states, events, errors

    def at(self, frame):
        best = None
        for s in self.states:
            if s.get("f", 0) <= frame:
                best = s
        return best or {}

    def last(self):
        return self.states[-1] if self.states else {}

    def between(self, a, b):
        return [s for s in self.states if a <= s.get("f", 0) <= b]


def run(name, scene, save, frames, pad=None, script=(), shots=(), log_every=1, nodraw=False, stay=False, prefs="", env=""):
    """prefs: the player prefs the game starts with (its own file, the player's save/prefs.txt is left alone);
    what the game left in it comes back in Run.prefs."""
    os.makedirs(OUT, exist_ok=True)
    with _slot_lock:
        slot = _next_slot[0]
        _next_slot[0] += 1
    slot_file = os.path.join(DATA, "save", f"slot{slot}.json")
    with open(slot_file, "w", encoding="utf-8") as f:
        json.dump(save, f)
    prefs_file = os.path.join(DATA, "save", f"prefs_bot{slot}.txt")
    with open(prefs_file, "w", encoding="utf-8") as f:
        f.write(prefs)
    script_file = os.path.join(OUT, name + ".script")
    with open(script_file, "w", encoding="utf-8") as f:
        f.write("\n".join(script) + "\n")
    shot_arg = ",".join(str(s) for s in shots) if shots else str(frames)
    inp = (pad.spec() if pad else "0:").replace("'", "")
    cmd = (f"cd {BUILD} && {env + " " if env else ""}MQ_BOT_SLOT={slot} MQ_BOT_PREFS=save/prefs_bot{slot}.txt MQ_BOT='{WSL_OUT}/{name}.script' MQ_BOT_LOG={log_every} " + ("MQ_BOT_NODRAW=1 " if nodraw else "") + ("MQ_BOT_STAY=1 " if stay else "") +
           f"ASAN_OPTIONS=detect_leaks=0 timeout 3000 ./mombo_pc --data '{WSL_DATA}' --scene {scene} --frames {frames} "
           f"--shot {shot_arg} --out '{WSL_OUT}/{name}' --input '{inp}'")
    try:
        p = subprocess.run(["wsl", "-d", "Debian", "--", "bash", "-c", cmd], capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
        log = p.stdout + p.stderr
    finally:
        try:
            os.remove(slot_file)
        except OSError:
            pass
        try:
            with open(prefs_file, encoding="utf-8") as f:
                prefs_out = f.read()
            os.remove(prefs_file)
        except OSError:
            prefs_out = ""
    with open(os.path.join(OUT, name + ".log"), "w", encoding="utf-8") as f:
        f.write(log)
    states, events, errors = [], [], []
    for line in log.splitlines():
        if line.startswith("BOT f="):
            states.append(parse(line))
        elif line.startswith("BOT "):
            events.append(line)
            if line.startswith("BOT error"):
                errors.append(line)
        elif "AddressSanitizer" in line or "runtime error" in line or "SUMMARY:" in line:
            errors.append(line.strip())
    if p.returncode != 0:
        errors.append(f"o jogo terminou com o codigo {p.returncode}" + (" (queda; com varios jogos ASAN juntos pode ser falta de memoria)" if p.returncode in (134, 137, 139) else ""))
    r = Run(name, log, states, events, errors)
    r.prefs = prefs_out
    return r


class Report:
    def __init__(self):
        self.lines = []
        self.failed = 0
        self.lock = threading.Lock()

    def check(self, test, ok, what):
        with self.lock:
            self.lines.append(("OK   " if ok else "FALHA") + f" [{test}] {what}")
            if not ok:
                self.failed += 1
        return ok
