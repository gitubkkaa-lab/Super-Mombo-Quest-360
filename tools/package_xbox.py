#!/usr/bin/env python3
"""Puts the Xbox build in one folder to copy to the console: the .xex and, beside it, data/ with what the port plays
(the menu, the tutorial rooms and the village) and every texture and prefab.

    python3 tools/package_xbox.py <mombo.xex> <output folder>

The title reads game:/data/..., game: being the .xex's own folder."""
import json
import shutil
import struct
import sys
from pathlib import Path

PORT = Path(__file__).resolve().parent.parent
DATA = PORT / "data"

# Textures wider or taller than this are halved until they fit: the menu's logo sheets are 4684x5632 and 5855x3520,
# 178 MB between them once decoded, of the console's 512 MB. Sprites' uvs are fractions of the size the scene files
# give, so a smaller file draws the same frames.
MAX_SIDE = 4096


def png_size(path):
	with open(path, "rb") as f:
		head = f.read(24)
	return struct.unpack(">II", head[16:24])


def shrink_big_textures(folder):
	big = [p for p in sorted(folder.glob("*.png")) if max(png_size(p)) > MAX_SIDE]
	if not big:
		return
	from PIL import Image  # only needed when a texture is too big
	for p in big:
		im = Image.open(p).convert("RGBA")
		w, h = im.size
		while max(w, h) > MAX_SIDE:
			w, h = (w + 1) // 2, (h + 1) // 2
		im.resize((w, h), Image.BOX).save(p, optimize=True)
		print(f"halved {p.name}: {im.size[0]}x{im.size[1]} -> {w}x{h}")


# The scenes in the port's scope; scenes/index.json keeps naming every scene, so build indices stay right.
SCENES = ["LogoScene", "CheckVersion", "XboxControllerScene", "TitleScreen", "NewGame", "NickName", "ResetScene",
	"Intro", "OPouso", "Lair_final_chase_2"] + [f"Lair_Tuto{i}" for i in range(1, 10)] + [
	# The Monsters' Trail, up to its miniboss (tdm_to_flin).
	"OPouso_to_tdm"] + sorted(p.stem for p in (DATA / "scenes").glob("tdm_*.json"))


def main():
	if len(sys.argv) != 3:
		sys.exit(__doc__)
	xex, out = Path(sys.argv[1]), Path(sys.argv[2])
	if out.exists():
		shutil.rmtree(out)
	data = out / "data"
	(data / "scenes").mkdir(parents=True)
	shutil.copy2(xex, out / xex.name)
	for name in ("exec_order.json", "i2.json"):
		shutil.copy2(DATA / name, data / name)
	for folder in ("tex", "prefabs", "mapdata", "audio"):
		shutil.copytree(DATA / folder, data / folder)
	shrink_big_textures(data / "tex")
	shutil.copy2(DATA / "scenes" / "index.json", data / "scenes" / "index.json")
	# The rooms in the build: an exit to any other is a wall (level.cpp, scene_available).
	(data / "scenes" / "available.json").write_text(json.dumps(SCENES), encoding="utf-8")
	missing = []
	for s in SCENES:
		src = DATA / "scenes" / f"{s}.json"
		if src.exists():
			shutil.copy2(src, data / "scenes" / src.name)
		else:
			missing.append(s)
	known = set(json.loads((DATA / "scenes" / "index.json").read_text(encoding="utf-8")))
	missing += [s for s in SCENES if s not in known and s not in missing]
	size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
	print(f"{out}: {size / 1048576:.1f} MB")
	if missing:
		print("not in data/scenes or its index:", ", ".join(missing))


if __name__ == "__main__":
	main()
