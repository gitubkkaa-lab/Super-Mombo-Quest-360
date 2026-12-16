#!/usr/bin/env python3
"""Turns the game's FMOD banks into the port's audio: data/audio/<event>.mqa clips and data/audio/events.json.

    python3 tools/build_audio.py <vgmstream-cli> <audio_pack>

FMOD Studio events mix and randomize the samples of General.bank (one FSB5 of 284 Vorbis streams). The port
plays each event as one of its samples at random, or a music event as its intro followed by its loop; the
table below names each event's samples by their subsong number in the bank (vgmstream -s N, 1-based), picked
from the sample names (pulo01..06 for the jump, mundo_de_mombo_intro + mundo_mombo_loop for the Mombo world...)."""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

PORT = Path(__file__).resolve().parent.parent
BANK = PORT.parent / "Mombo Open Source/Assets Mombo Quest/ExportedProject/Assets/StreamingAssets/General.bank"
OUT = PORT / "data" / "audio"

# event: (subsongs, kind, volume). kind: "sfx" one of the subsongs at random; "music" plays them in order and loops
# the last one; "once" music that doesn't loop; "loop" a looping sfx; "mix" the subsongs together (an event's layers).
# The subsongs of each event are the ones its FMOD timeline uses (read from the bank, its names from Master.strings).
EVENTS = {
	# Music
	"event:/Music/MomboWorld": ([56, 6], "music", 0.8),
	"event:/Music/IntroMomboWorld": ([5], "once", 0.8),
	"event:/Music/IntroNightmare": ([169], "once", 0.8),
	"event:/Music/MomboThemeTest": ([68], "music", 0.8),
	"event:/Music/LandingArea": ([140], "music", 0.8),
	"event:/Music/NightmareKingTheme": ([66], "music", 0.8),
	"event:/Music/MonstersTrail": ([25, 130], "music", 0.8),
	"event:/Music/InfestedForest": ([110, 186], "music", 0.8),
	"event:/Music/Desert": ([143, 160], "music", 0.8),
	"event:/Music/BossBattle": ([162, 55], "music", 0.8),
	"event:/Music/MiniBossBattle": ([126], "music", 0.8),
	# UI
	"event:/SFX/UI/Cursor": ([211], "sfx", 0.8),
	"event:/SFX/UI/Confirm": ([165], "sfx", 0.8),
	"event:/SFX/UI/Cancel": ([122], "sfx", 0.8),
	"event:/SFX/UI/Pause": ([121], "sfx", 0.8),
	"event:/SFX/UI/ItemUpgrade": ([12], "sfx", 0.9),
	# Mombo
	"event:/SFX/Mombo/MomboBasic/Jump": ([38, 32, 260, 246, 237, 27], "sfx", 0.7),
	"event:/SFX/Mombo/MomboBasic/DoubleJump": ([102], "sfx", 0.7),
	"event:/SFX/Mombo/MomboBasic/Stick": ([226, 150], "sfx", 0.7),
	"event:/SFX/Mombo/MomboBasic/StickRelease": ([163], "sfx", 0.5),
	"event:/SFX/Mombo/MomboBasic/WallJump": ([49], "sfx", 0.7),
	"event:/SFX/Mombo/MomboBasic/WallStomp": ([144], "sfx", 0.8),
	"event:/SFX/Mombo/MomboBasic/Stomp": ([37], "sfx", 0.8),
	"event:/SFX/Mombo/MomboBasic/StompJump": ([44], "sfx", 0.8),
	"event:/SFX/Mombo/MomboBasic/StompLanding": ([170], "sfx", 0.8),
	"event:/SFX/Mombo/MomboBasic/NormalLanding": ([109], "sfx", 0.5),
	"event:/SFX/Mombo/MomboBasic/Break": ([216, 171], "sfx", 0.8),
	"event:/SFX/Mombo/MomboVoice/BarkDamage": ([33, 84, 24], "sfx", 0.9),
	"event:/SFX/Mombo/MomboFire/FireDash": ([283], "sfx", 0.8),
	"event:/SFX/Mombo/MomboRock/RockUppercut": ([161], "sfx", 0.8),
	"event:/SFX/Mombo/MomboEvents/GetCrystal": ([245, 73, 250, 176], "sfx", 0.6),
	"event:/SFX/Mombo/MomboEvents/CrystalCollectionComplete": ([46, 93, 256], "sfx", 0.9),
	"event:/SFX/Mombo/MomboEvents/MomboComboComplete": ([64], "sfx", 0.9),
	"event:/SFX/Mombo/MomboEvents/MomboCombo": ([195], "sfx", 1.0),
	"event:/SFX/Mombo/MomboEvents/GetTreasure": ([248, 259], "mix", 0.9),
	"event:/SFX/Mombo/MomboEvents/Death": ([71], "sfx", 0.9),
	"event:/SFX/Mombo/MomboEvents/NewMomboUnlocked": ([86], "sfx", 1.0),
	"event:/SFX/Mombo/MomboEvents/FountainRecover": ([173], "sfx", 0.9),
	"event:/SFX/Mombo/MomboEvents/EnergyRecover": ([187], "sfx", 0.9),
	"event:/SFX/Mombo/MomboEvents/CreatureRescueCue": ([97], "sfx", 0.9),
	# World
	"event:/SFX/Enemies/EnemyHit": ([282], "sfx", 0.8),
	"event:/SFX/Bosses/NoDamageHit": ([114], "sfx", 0.8),
	"event:/SFX/Bosses/BossDeath": ([116], "sfx", 0.9),
	"event:/SFX/SurfacesProps/CrystalSpawn": ([154, 249, 51, 39], "sfx", 0.6),
	"event:/SFX/SurfacesProps/JelloDestroy": ([269, 85, 61], "sfx", 0.8),
	"event:/SFX/SurfacesProps/JelloBounce": ([196], "sfx", 0.8),
	"event:/SFX/SurfacesProps/CageDestroy": ([15], "sfx", 0.8),
	"event:/SFX/SurfacesProps/MovingPillar": ([214], "sfx", 0.7),
	"event:/SFX/SurfacesProps/ScreenFlash": ([278], "sfx", 0.8),
	"event:/SFX/SurfacesProps/Mushroom": ([191], "sfx", 0.8),
	"event:/SFX/Arena/TotemClearThud": ([23], "sfx", 0.9),
	"event:/SFX/Arena/TotemClearDrag": ([266], "sfx", 0.8),
	"event:/SFX/Arena/ArenaPortalsOpen": ([128], "sfx", 0.8),
	"event:/SFX/Arena/ArenaTotemOn": ([2], "sfx", 0.8),
	"event:/SFX/Bosses/MiniBoss/MiniBossCutscene": ([169], "sfx", 0.8),
	"event:/SFX/Bosses/MiniBoss/MiniBossAppear": ([284], "sfx", 0.8),
	"event:/SFX/Bosses/MiniBoss/MiniBossGrowl": ([243], "sfx", 0.9),
	"event:/SFX/Bosses/MiniBoss/MiniBossJump": ([201], "sfx", 0.8),
	"event:/SFX/Bosses/MiniBoss/MiniBossSpikes": ([267], "sfx", 0.8),
	"event:/SFX/Bosses/NightmareKing/TeleportVanish": ([77], "sfx", 0.8),
	"event:/SFX/Enemies/MonstersTrail/HornBeetle": ([132], "sfx", 0.7),
	"event:/SFX/Enemies/MonstersTrail/GuilhoFly": ([74], "sfx", 0.7),
	"event:/SFX/Enemies/MonstersTrail/Spitter": ([254], "sfx", 0.7),
	"event:/SFX/Cutscenes/StormAmbience": ([62], "loop", 0.7),
	"event:/SFX/Cutscenes/Intro01": ([58], "sfx", 0.8),
	"event:/SFX/Cutscenes/Intro02": ([131, 138], "mix", 0.8),
	"event:/SFX/Cutscenes/Intro03": ([278], "sfx", 0.8),
	"event:/SFX/Cutscenes/Intro04": ([108], "sfx", 0.9),
	"event:/SFX/Cutscenes/Intro05": ([9], "sfx", 0.9),
	"event:/SFX/Cutscenes/Intro06": ([217, 231], "mix", 0.9),
}


def file_name(event):
	return event[len("event:/"):].replace("/", "_") + ".mqa"


def main():
	if len(sys.argv) != 3:
		sys.exit(__doc__)
	vgm, pack = sys.argv[1], sys.argv[2]
	OUT.mkdir(parents=True, exist_ok=True)
	table = {}
	with tempfile.TemporaryDirectory() as tmp:
		wavs = {}

		def wav(n):
			if n not in wavs:
				p = os.path.join(tmp, f"{n}.wav")
				subprocess.run([vgm, "-i", "-s", str(n), "-o", p, str(BANK)], check=True, stdout=subprocess.DEVNULL)
				wavs[n] = p
			return wavs[n]

		for event, (subsongs, kind, volume) in EVENTS.items():
			files = []
			if kind == "mix":
				name = file_name(event)
				subprocess.run([pack, str(OUT / name), "mix"] + [wav(n) for n in subsongs], check=True)
				files.append(name)
			elif kind in ("music", "once"):
				name = file_name(event)
				subprocess.run([pack, str(OUT / name), "1" if kind == "music" else "0"] + [wav(n) for n in subsongs],
					check=True)
				files.append(name)
			else:
				for i, n in enumerate(subsongs):
					name = file_name(event)[:-4] + (f"_{i}" if len(subsongs) > 1 else "") + ".mqa"
					subprocess.run([pack, str(OUT / name), "1" if kind == "loop" else "0", wav(n)], check=True)
					files.append(name)
			table[event] = {"files": files, "music": kind in ("music", "once"), "volume": volume}
	(OUT / "events.json").write_text(json.dumps(table, indent=1), encoding="utf-8")
	size = sum(f.stat().st_size for f in OUT.iterdir())
	print(f"{len(table)} events, {size / 1048576:.1f} MB in {OUT}")


if __name__ == "__main__":
	main()
