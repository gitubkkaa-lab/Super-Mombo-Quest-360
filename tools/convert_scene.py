"""Converts a Unity scene (or prefab) of the exported Mombo Quest project into the port's JSON scene format.

    python convert_scene.py <scene path relative to Assets> [...]
    python convert_scene.py --all            every scene in the build settings

Writes port/data/scenes/<SceneName>.json and copies the textures it uses to port/data/tex/<guid>.png. The format
is read by game/src/scene_load.cpp; docs/FORMAT.md describes it.
"""

import json
import math
import re
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import assetdb
import unityyaml as u
from assetdb import ASSETS, PORT
from tiles import TilemapBaker

DATA = os.path.join(PORT, "data")

# Unity class IDs this converter understands.
GAMEOBJECT, TRANSFORM, CAMERA, MESHRENDERER, MESHFILTER = 1, 4, 20, 23, 33
RIGIDBODY2D, CIRCLE2D, POLYGON2D, BOX2D, EDGE2D, CAPSULE2D = 50, 58, 60, 61, 68, 70
ANIMATOR, TRAIL, MONOBEHAVIOUR, PARTICLES, PARTICLES_R = 95, 96, 114, 198, 199
SPRITERENDERER, CANVASRENDERER, CANVAS, RECTTRANSFORM, AUDIOSOURCE = 212, 222, 223, 224, 82
PLATFORMEFFECTOR, AREAEFFECTOR, SPRITEMASK = 251, 252, 331

# uGUI and TextMeshPro scripts live in package DLLs: one guid for many classes, told apart by their fileID.
UGUI_CLASSES = {
    -765806418: "Image", 1392445389: "Button", 708705254: "Text", -98529514: "RawImage",
    1980459831: "CanvasScaler", 1301386320: "GraphicRaycaster", -1200242548: "Mask",
    -619905303: "EventSystem", 1077351063: "StandaloneInputModule", -405508275: "HorizontalLayoutGroup",
    1297475563: "VerticalLayoutGroup", -2095666955: "GridLayoutGroup", 1741964061: "ContentSizeFitter",
    2109663825: "Toggle", -113659843: "Slider", 1367256648: "ScrollRect", -2061169968: "Scrollbar",
    -1862395651: "EventTrigger", 1573420865: "Outline", -900027084: "Shadow", 1679637790: "LayoutElement",
    -146154839: "RectMask2D", 853051423: "Dropdown", 575553740: "InputField",
}
TMP_CLASSES = {
    -1488469148: "TextMeshPro", 11500000: "TextMeshProUGUI", -1050493318: "TextMeshProUGUI",
    -1385168320: "TextMeshPro",
}


def fnum(x, d=0.0):
    return round(u.num(x, d), 5)


def color(c, default=(1, 1, 1, 1)):
    if not isinstance(c, dict):
        return list(default)
    return [fnum(c.get(k), dv) for k, dv in zip("rgba", default)]


def v2(v, d=0.0):
    return [fnum(x) for x in u.vec(v, "xy", d)]


def v3(v, d=0.0):
    return [fnum(x) for x in u.vec(v, "xyz", d)]


def quat_to_z_degrees(q):
    x, y, z, w = (u.num(q.get(k), 1.0 if k == "w" else 0.0) for k in "xyzw") if isinstance(q, dict) else (0, 0, 0, 1)
    # Rotation about z only matters in 2D; y rotation of 180 shows the sprite mirrored.
    siny = 2 * (w * z + x * y)
    cosy = 1 - 2 * (y * y + z * z)
    zdeg = math.degrees(math.atan2(siny, cosy))
    sinp = 2 * (w * y - z * x)
    ydeg = math.degrees(math.asin(max(-1.0, min(1.0, sinp))))
    xr = math.degrees(math.atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y)))
    return round(zdeg, 4), round(ydeg, 4), round(xr, 4)


BUILTIN_GUID = "0000000000000000f000000000000000"
# Assets the port replaces: Rewired's controller database (input comes from XInput) and the PC debug consoles.
SKIP_ASSET_SCRIPTS = {"Rewired_Core"}
SKIP_PREFABS = {"IngameDebugConsole", "DebugPanel", "DebugLogItem"}
SKIP_SCRIPT_FIELDS = {"Rewired_Core", "InputManager", "NintendoSwitchInputManager"}
SKIP_FIELDS = ("m_ObjectHideFlags", "m_CorrespondingSourceObject", "m_PrefabInstance", "m_PrefabAsset",
               "m_GameObject", "m_Enabled", "m_EditorHideFlags", "m_Script", "m_Name", "m_EditorClassIdentifier")


def flat(value, conv=None, tables=None):
    """A script field as plain JSON. References become {"ref": id}: local ones renumbered by the converter, ones
    to other assets resolved by the tables (prefabs, sprites, clips, scriptable objects)."""
    if isinstance(value, dict):
        if "fileID" in value and len(value) <= 3 and set(value) <= {"fileID", "guid", "type"}:
            fid, guid = u.ref(value)
            if guid and guid != BUILTIN_GUID:
                t = tables or (conv.tables if conv else None)
                return t.asset_ref(fid, guid) if t else {"ref": fid, "guid": guid}
            return {"ref": conv.rid(fid) if conv else fid}
        return {k: flat(v, conv, tables) for k, v in value.items()}
    if isinstance(value, list):
        return [flat(v, conv, tables) for v in value]
    if isinstance(value, str):
        try:
            if value.lstrip("-").isdigit():
                return int(value)
            f = float(value)
            if math.isfinite(f):
                return f
        except ValueError:
            pass
        return value
    return value


def widen_short_last_frames(sprites, textures):
    """The last frame of a sheet row can come out narrower than its cell (Darkness_Tile_5: 139 px in a row of
    342 px cells, its flames cut short). A tiled renderer then repeats it at that width; give it the cell back, up
    to the texture's edge (the rest is transparent)."""
    rows = {}
    for sp in sprites:
        if sp["o"] == [0.0, 0.0] and sp["s"] == sp["r"][2:]:
            rows.setdefault((sp["t"], sp["r"][1], sp["r"][3]), []).append(sp)
    for (t, _, _), group in rows.items():
        if len(group) < 3:
            continue
        widths = sorted(g["r"][2] for g in group)
        cell = widths[len(widths) // 2]
        last = max(group, key=lambda g: g["r"][0])
        room = textures[t]["w"] - last["r"][0]
        if last["r"][2] < cell * 0.9 and room >= cell - 2:
            w = round(min(cell, room), 3)
            last["r"][2] = w
            last["s"][0] = w


class Tables:
    """The scene's shared tables: textures, sprites, animation clips and animator controllers."""

    def __init__(self, db):
        self.db = db
        self.textures = []
        self._tex_index = {}
        self.sprites = []
        self._sprite_index = {}
        self.clips = []
        self._clip_index = {}
        self.controllers = []
        self._controller_index = {}
        self.fonts = []
        self._font_index = {}
        self.materials = {}
        self.scriptables = {}

    def prefab(self, guid):
        """A prefab's file, converted once per run into data/prefabs/<guid>.json: (its id map, its root id)."""
        return convert_prefab(self.db, guid)

    def scriptable(self, guid):
        """A ScriptableObject asset's fields, kept once per scene file under "assets"."""
        if guid in self.scriptables:
            return
        self.scriptables[guid] = None
        mb = next((d for d in self.db.docs(guid).values() if d.type == "MonoBehaviour"), None)
        if mb is None:
            return
        sguid = u.ref(mb.data.get("m_Script"))[1]
        if sguid and self.db.script_name(sguid) in SKIP_ASSET_SCRIPTS:
            return
        fields = {k: flat(v, None, self) for k, v in mb.data.items() if k not in SKIP_FIELDS}
        self.scriptables[guid] = {"type": self.db.script_name(sguid) if sguid else None,
                                  "name": mb.data.get("m_Name"), "f": fields}

    def asset_ref(self, fid, guid):
        """A script field's reference to another asset."""
        out = {"ref": 0, "guid": guid}
        rel = (self.db.rel(guid) or "").lower()
        if rel.endswith(".prefab"):
            info = self.prefab(guid)
            if info is not None:
                idmap, root = info
                out["prefab"] = guid
                out["ref"] = idmap.get(fid) or root
        elif rel.endswith((".png", ".jpg", ".tga", ".psd")):
            if fid == 2800000:
                out["tex"] = self.texture(guid)
            else:
                out["sprite"] = self.sprite_ref({"fileID": fid, "guid": guid})
        elif rel.endswith(".asset"):
            doc = self.db.docs(guid).get(fid)
            if doc is not None and doc.type == "Sprite":
                out["sprite"] = self.sprite_ref({"fileID": fid, "guid": guid})
            elif doc is not None and doc.type == "Font":
                out["font"] = self.legacy_font(guid)
            elif doc is not None and doc.type == "MonoBehaviour" and ("m_GlyphTable" in doc.data or "m_glyphInfoList" in doc.data):
                out["font"] = self.font({"fileID": fid, "guid": guid})
            else:
                self.scriptable(guid)
        elif rel.endswith(".anim"):
            out["clip"] = self.clip(guid, fid)
        elif rel.endswith((".controller", ".overridecontroller")):
            out["ctrl"] = self.controller(guid)
        return out

    def texture(self, guid):
        if not guid:
            return -1
        if guid in self._tex_index:
            return self._tex_index[guid]
        src = self.db.path(guid)
        if not src or not os.path.exists(src) or not src.lower().endswith(".png"):
            return -1
        os.makedirs(os.path.join(DATA, "tex"), exist_ok=True)
        dst = os.path.join(DATA, "tex", guid + ".png")
        if not os.path.exists(dst) or os.path.getmtime(dst) < os.path.getmtime(src):
            shutil.copyfile(src, dst)
        w, h = png_size(src)
        meta = read_texture_meta(src + ".meta")
        idx = len(self.textures)
        self.textures.append({"file": "tex/" + guid + ".png", "w": w, "h": h, "filter": meta["filter"],
                              "wrap": meta["wrap"], "name": os.path.basename(src)})
        self._tex_index[guid] = idx
        return idx

    def sprite_ref(self, value):
        """Index of the sprite a {fileID, guid} reference names, or -1."""
        fid, guid = u.ref(value)
        if not guid or fid == 0:
            return -1
        key = (guid, fid)
        if key in self._sprite_index:
            return self._sprite_index[key]
        docs = self.db.docs(guid)
        doc = docs.get(fid)
        if doc is None:
            # A texture imported as a single sprite: fileID 21300000 inside the texture's own .meta.
            doc = next((d for d in docs.values() if d.type == "Sprite"), None)
        if doc is None or doc.type != "Sprite":
            self._sprite_index[key] = -1
            return -1
        d = doc.data
        rd = d.get("m_RD") or {}
        tex = self.texture(u.ref(rd.get("texture"))[1])
        if tex < 0:
            self._sprite_index[key] = -1
            return -1
        th = self.textures[tex]["h"]
        rect = d.get("m_Rect") or {}
        rx, ry, rw, rh = (u.num(rect.get(k)) for k in ("x", "y", "width", "height"))
        # The texture rect may differ from m_Rect when the sprite was packed tight (textureRect, textureRectOffset).
        trect = rd.get("textureRect") or rect
        tx, ty, tw, tht = (u.num(trect.get(k)) for k in ("x", "y", "width", "height"))
        off = u.vec(rd.get("textureRectOffset"), "xy")
        pivot = u.vec(d.get("m_Pivot"), "xy", 0.5)
        ppu = u.num(d.get("m_PixelsToUnits"), 100.0)
        border = u.vec(d.get("m_Border"), "xyzw")
        idx = len(self.sprites)
        self.sprites.append({
            "name": d.get("m_Name"),
            "t": tex,
            # Texture pixels, top-left origin, as the texture is stored.
            "r": [round(tx, 3), round(th - (ty + tht), 3), round(tw, 3), round(tht, 3)],
            # Where the drawn rect sits inside the full sprite rect, and the pivot, both in pixels from the
            # full rect's bottom-left, Unity's convention.
            "o": [round(off[0], 3), round(off[1], 3)],
            "s": [round(rw, 3), round(rh, 3)],
            "p": [round(pivot[0] * rw, 3), round(pivot[1] * rh, 3)],
            "ppu": round(ppu, 4),
            "b": [round(x, 3) for x in border],
        })
        self._sprite_index[key] = idx
        return idx

    def clip(self, guid, fid=7400000):
        if not guid:
            return -1
        key = (guid, fid)
        if key in self._clip_index:
            return self._clip_index[key]
        docs = self.db.docs(guid)
        doc = docs.get(fid) or next((d for d in docs.values() if d.type == "AnimationClip"), None)
        if doc is None or doc.type != "AnimationClip":
            self._clip_index[key] = -1
            return -1
        self._clip_index[key] = len(self.clips)
        self.clips.append(None)
        idx = self._clip_index[key]
        self.clips[idx] = convert_clip(doc.data, self)
        return idx

    def controller(self, guid):
        if not guid:
            return -1
        if guid in self._controller_index:
            return self._controller_index[guid]
        docs = self.db.docs(guid)
        root = next((d for d in docs.values() if d.type in ("AnimatorController", "AnimatorOverrideController")), None)
        if root is None:
            self._controller_index[guid] = -1
            return -1
        self._controller_index[guid] = len(self.controllers)
        self.controllers.append(None)
        idx = self._controller_index[guid]
        if root.type == "AnimatorOverrideController":
            self.controllers[idx] = convert_override_controller(root.data, self)
        else:
            self.controllers[idx] = convert_controller(docs, root.data, self)
            self.controllers[idx]["name"] = root.data.get("m_Name")
        return idx

    def font_for_ttf(self, ttf_guid):
        """The TextMeshPro font asset made from a TTF (same source guid, else same file name)."""
        if not ttf_guid:
            return -1
        legacy = self.legacy_font(ttf_guid)
        if legacy is not None:
            return legacy
        if not hasattr(self, "_tmp_by_source"):
            self._tmp_by_source = {}
            for guid, rel in self.db.guid_to_path.items():
                if not rel.endswith(".asset") or "font" not in rel.lower():
                    continue
                p = self.db.path(guid)
                try:
                    with open(p, encoding="utf-8", errors="replace") as f:
                        head = f.read(4096)
                except OSError:
                    continue
                m = re.search(r"m_SourceFontFileGUID: ([0-9a-f]{32})", head)
                if m:
                    self._tmp_by_source.setdefault(m.group(1), guid)
                stem = os.path.splitext(os.path.basename(rel))[0]
                self._tmp_by_source.setdefault("name:" + stem, guid)
        guid = self._tmp_by_source.get(ttf_guid)
        if guid is None:
            rel = self.db.rel(ttf_guid) or ""
            guid = self._tmp_by_source.get("name:" + os.path.splitext(os.path.basename(rel))[0])
        if guid is None:
            return -1
        return self.font({"fileID": 11400000, "guid": guid, "type": 2})

    def legacy_font(self, guid):
        """A custom (bitmap) Font asset, like the combo counter's digits: its character rects become glyphs.
        None when the guid isn't one."""
        key = "legacy:" + guid
        if key in self._font_index:
            return self._font_index[key]
        try:
            docs = self.db.docs(guid)
        except Exception:
            return None
        fd = next((d.data for d in docs.values() if d.type == "Font" and d.data.get("m_CharacterRects")), None)
        if fd is None:
            return None
        self._font_index[key] = -1
        tex = -1
        mat_guid = u.ref(fd.get("m_DefaultMaterial"))[1]
        if mat_guid:
            try:
                with open(self.db.path(mat_guid), encoding="utf-8", errors="replace") as f:
                    for m in re.finditer(r"m_Texture: \{fileID: \d+, guid: ([0-9a-f]{32})", f.read()):
                        tex = self.texture(m.group(1))
                        if tex >= 0:
                            break
            except (OSError, TypeError):
                pass
        if tex < 0:
            return -1
        tw, th = self.textures[tex].get("w", 1), self.textures[tex].get("h", 1)
        chars = {}
        size = 0.0
        for cr in fd.get("m_CharacterRects") or []:
            uv, vert = cr.get("uv") or {}, cr.get("vert") or {}
            w, h = abs(fnum(vert.get("width"))), abs(fnum(vert.get("height")))
            size = max(size, h)
            x, y = fnum(uv.get("x")) * tw, fnum(uv.get("y")) * th
            chars[str(int(u.num(cr.get("index"))))] = [x, y, abs(fnum(uv.get("width"))) * tw,
                                                       abs(fnum(uv.get("height"))) * th, fnum(vert.get("x")), h,
                                                       fnum(cr.get("advance"))]
        # The glyph quads are drawn at their atlas size scaled by size / font size, so a vert that differs from the
        # atlas rect is fitted through each glyph's own w, h: the engine takes w, h for both.
        for g in chars.values():
            g[2], g[3] = g[2] or 1, g[3] or 1
        size = size or 1
        font = {"name": fd.get("m_Name"), "t": tex, "size": size, "scale": 1, "line": size, "ascent": size,
                "descent": 0, "base": 0, "pad": 0, "sdf": 0, "chars": chars}
        self._font_index[key] = len(self.fonts)
        self.fonts.append(font)
        return self._font_index[key]

    def font(self, value):
        """A TextMeshPro font asset: its atlas and glyphs."""
        fid, guid = u.ref(value)
        if not guid:
            return -1
        if guid in self._font_index:
            return self._font_index[guid]
        self._font_index[guid] = -1
        docs = self.db.docs(guid)
        fa = next((d for d in docs.values() if d.type == "MonoBehaviour" and
                   ("m_GlyphTable" in d.data or "m_glyphInfoList" in d.data)), None)
        if fa is None:
            return -1
        font = convert_tmp_font(fa.data, docs, self)
        if font is None:
            return -1
        self._font_index[guid] = len(self.fonts)
        self.fonts.append(font)
        return self._font_index[guid]


def png_size(path):
    with open(path, "rb") as f:
        head = f.read(24)
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        return (0, 0)
    return struct.unpack(">II", head[16:24])


def read_texture_meta(meta_path):
    out = {"filter": 0, "wrap": 1}
    try:
        data = u.parse_file(meta_path)[0].data.get("TextureImporter") or {}
    except (OSError, ValueError):
        return out
    ts = data.get("textureSettings") or {}
    out["filter"] = int(u.num(ts.get("filterMode"), 1))
    out["wrap"] = int(u.num(ts.get("wrapU"), 1))
    return out


# ----------------------------------------------------------------------------------------------- animation

def convert_curve(curve):
    keys = []
    for k in (curve or {}).get("m_Curve") or []:
        keys.append([fnum(k.get("time")), fnum(k.get("value")), fnum(k.get("inSlope")), fnum(k.get("outSlope"))])
    return keys


def convert_clip(c, tables):
    clip = {"name": c.get("m_Name"), "rate": fnum(c.get("m_SampleRate"), 60)}
    settings = c.get("m_AnimationClipSettings") or {}
    clip["start"] = fnum(settings.get("m_StartTime"))
    clip["stop"] = fnum(settings.get("m_StopTime"))
    clip["loop"] = int(u.num(settings.get("m_LoopTime")))
    curves = []
    for pc in c.get("m_PPtrCurves") or []:
        attr = pc.get("attribute")
        cls = int(u.num(pc.get("classID")))
        keys = []
        for k in pc.get("curve") or []:
            keys.append([fnum(k.get("time")), tables.sprite_ref(k.get("value"))])
        curves.append({"path": pc.get("path") or "", "type": "pptr", "attr": attr, "class": cls, "keys": keys})
    for kind, field in (("pos", "m_PositionCurves"), ("scale", "m_ScaleCurves"), ("euler", "m_EulerCurves")):
        for vc in c.get(field) or []:
            keys = []
            for k in (vc.get("curve") or {}).get("m_Curve") or []:
                keys.append([fnum(k.get("time"))] + v3(k.get("value")) + v3(k.get("inSlope")) + v3(k.get("outSlope")))
            curves.append({"path": vc.get("path") or "", "type": kind, "keys": keys})
    for fc in c.get("m_FloatCurves") or []:
        sfid, script = u.ref(fc.get("script"))
        sname = tables.db.script_name(script) if script else None
        # uGUI and TextMeshPro classes share their DLL's guid: the fileID tells them apart.
        if sname == "UnityEngine.UI":
            sname = UGUI_CLASSES.get(sfid, sname)
        elif sname == "Unity.TextMeshPro":
            sname = TMP_CLASSES.get(sfid, "TextMeshProUGUI")
        curves.append({"path": fc.get("path") or "", "type": "float", "attr": fc.get("attribute"),
                       "class": int(u.num(fc.get("classID"))),
                       "script": sname,
                       "keys": convert_curve(fc.get("curve"))})
    events = []
    for e in c.get("m_Events") or []:
        events.append({"time": fnum(e.get("time")), "fn": e.get("functionName"), "s": e.get("data"),
                       "f": fnum(e.get("floatParameter")), "i": int(u.num(e.get("intParameter")))})
    clip["curves"] = curves
    clip["events"] = events
    if not clip["stop"]:
        end = 0.0
        for cv in curves:
            if cv["keys"]:
                end = max(end, cv["keys"][-1][0])
        clip["stop"] = end
    return clip


def convert_conditions(conds):
    out = []
    for c in conds or []:
        out.append([int(u.num(c.get("m_ConditionMode"))), c.get("m_ConditionEvent"), fnum(c.get("m_EventTreshold"))])
    return out


def convert_controller(docs, root, tables):
    params = []
    for p in root.get("m_AnimatorParameters") or []:
        params.append({"name": p.get("m_Name"), "type": int(u.num(p.get("m_Type"))),
                       "f": fnum(p.get("m_DefaultFloat")), "i": int(u.num(p.get("m_DefaultInt"))),
                       "b": int(u.num(p.get("m_DefaultBool")))})
    layers = []
    for layer in root.get("m_AnimatorLayers") or []:
        sm_id = u.ref(layer.get("m_StateMachine"))[0]
        states, default, any_transitions = [], -1, []
        state_index = {}

        def walk(sm_fid, prefix):
            nonlocal default
            sm = docs.get(sm_fid)
            if sm is None:
                return
            for cs in sm.data.get("m_ChildStates") or []:
                fid = u.ref(cs.get("m_State"))[0]
                if fid in docs:
                    state_index[fid] = len(states)
                    states.append(fid)
            for csm in sm.data.get("m_ChildStateMachines") or []:
                walk(u.ref(csm.get("m_StateMachine"))[0], prefix)
            for t in sm.data.get("m_AnyStateTransitions") or []:
                any_transitions.append(u.ref(t)[0])
            if default < 0:
                default = u.ref(sm.data.get("m_DefaultState"))[0]

        walk(sm_id, "")
        out_states = []
        for fid in states:
            s = docs[fid].data
            motion = u.ref(s.get("m_Motion"))
            clip = -1
            blend = None
            if motion[1]:
                clip = tables.clip(motion[1], motion[0])
            elif motion[0] and motion[0] in docs and docs[motion[0]].type == "BlendTree":
                bt = docs[motion[0]].data
                blend = {"param": bt.get("m_BlendParameter"), "children": []}
                for ch in bt.get("m_Childs") or []:
                    m = u.ref(ch.get("m_Motion"))
                    blend["children"].append([fnum(ch.get("m_Threshold")), tables.clip(m[1], m[0]) if m[1] else -1])
                    if clip < 0 and m[1]:
                        clip = blend["children"][-1][1]
            trans = [convert_transition(docs, t, state_index) for t in s.get("m_Transitions") or []]
            out_states.append({"name": s.get("m_Name"), "clip": clip, "speed": fnum(s.get("m_Speed"), 1),
                               "speedParam": s.get("m_SpeedParameter") if int(u.num(s.get("m_SpeedParameterActive"))) else None,
                               "blend": blend, "tag": s.get("m_Tag"),
                               "trans": [t for t in trans if t]})
        layers.append({"name": layer.get("m_Name"), "default": state_index.get(default, 0),
                       "weight": fnum(layer.get("m_DefaultWeight"), 1), "states": out_states,
                       "any": [t for t in (convert_transition(docs, {"fileID": f}, state_index)
                                           for f in any_transitions) if t]})
    return {"params": params, "layers": layers}


def convert_transition(docs, ref_value, state_index):
    fid = u.ref(ref_value)[0]
    t = docs.get(fid)
    if t is None:
        return None
    d = t.data
    dst = u.ref(d.get("m_DstState"))[0]
    return {"to": state_index.get(dst, -1), "exit": int(u.num(d.get("m_IsExit"))),
            "hasExit": int(u.num(d.get("m_HasExitTime"))), "exitTime": fnum(d.get("m_ExitTime")),
            "dur": fnum(d.get("m_TransitionDuration")), "fixed": int(u.num(d.get("m_HasFixedDuration"))),
            "offset": fnum(d.get("m_TransitionOffset")), "self": int(u.num(d.get("m_CanTransitionToSelf"), 1)),
            "conds": convert_conditions(d.get("m_Conditions"))}


def convert_override_controller(d, tables):
    base = tables.controller(u.ref(d.get("m_Controller"))[1])
    overrides = []
    for c in d.get("m_Clips") or []:
        o = u.ref(c.get("m_OriginalClip"))
        r = u.ref(c.get("m_OverrideClip"))
        overrides.append([tables.clip(o[1], o[0]) if o[1] else -1, tables.clip(r[1], r[0]) if r[1] else -1])
    return {"base": base, "overrides": overrides, "name": d.get("m_Name")}


# ----------------------------------------------------------------------------------------------- text

def convert_tmp_font(fd, docs, tables):
    atlas = None
    for key in ("m_AtlasTextures", "atlas"):
        v = fd.get(key)
        if isinstance(v, list) and v:
            v = v[0]
        fid, guid = u.ref(v)
        if fid:
            tex_doc = docs.get(fid)
            if tex_doc is not None and tex_doc.type == "Texture2D":
                atlas = ("embedded", tex_doc)
            elif guid:
                atlas = ("guid", guid)
            break
    tex = -1
    if atlas and atlas[0] == "guid":
        tex = tables.texture(atlas[1])
    elif atlas:
        name = atlas[1].data.get("m_Name")
        # AssetRipper writes a font's atlas beside the font as <name>.png.
        guid = find_texture_by_name(tables.db, name)
        tex = tables.texture(guid)
    face = fd.get("m_FaceInfo") or {}
    glyphs = {}
    for g in fd.get("m_GlyphTable") or []:
        r = g.get("m_GlyphRect") or {}
        m = g.get("m_Metrics") or {}
        glyphs[int(u.num(g.get("m_Index")))] = [int(u.num(r.get("m_X"))), int(u.num(r.get("m_Y"))),
                                               int(u.num(r.get("m_Width"))), int(u.num(r.get("m_Height"))),
                                               fnum(m.get("m_HorizontalBearingX")), fnum(m.get("m_HorizontalBearingY")),
                                               fnum(m.get("m_HorizontalAdvance"))]
    chars = {}
    for c in fd.get("m_CharacterTable") or []:
        gi = int(u.num(c.get("m_GlyphIndex")))
        if gi in glyphs:
            chars[str(int(u.num(c.get("m_Unicode"))))] = glyphs[gi]
    if tex < 0 or not chars:
        return None
    creation = fd.get("m_CreationSettings") or fd.get("fontAssetCreationSettings") or {}
    return {"name": fd.get("m_Name"), "t": tex, "size": fnum(face.get("m_PointSize"), 1),
            "scale": fnum(face.get("m_Scale"), 1), "line": fnum(face.get("m_LineHeight")),
            "ascent": fnum(face.get("m_AscentLine")), "descent": fnum(face.get("m_DescentLine")),
            "base": fnum(face.get("m_Baseline")), "pad": fnum(fd.get("m_AtlasPadding"), 5),
            "sdf": 1 if int(u.num(fd.get("m_AtlasRenderMode"), 4118)) >= 4096 else 0, "chars": chars}


_tex_by_name = None


def find_texture_by_name(db, name):
    global _tex_by_name
    if _tex_by_name is None:
        _tex_by_name = {}
        for guid, rel in db.guid_to_path.items():
            if rel.lower().endswith(".png"):
                _tex_by_name.setdefault(os.path.splitext(os.path.basename(rel))[0], guid)
    return _tex_by_name.get(name)


# ----------------------------------------------------------------------------------------------- scene

class SceneConverter:
    def __init__(self, db, docs, name, tables=None, id_base=0):
        self.db = db
        self.docs = docs
        self.name = name
        self.tables = tables or Tables(db)
        self.objects = []
        self.index = {}
        self.component_index = {}
        # File ids renumbered small: prefabs' are random 64-bit numbers, and the runtime keeps 32.
        self.idmap = {}
        for fid in sorted(docs):
            self.idmap[fid] = id_base + len(self.idmap) + 1
        # A Transform field names its GameObject: the runtime keeps transforms inside their objects.
        for fid, d in docs.items():
            if d.type in ("Transform", "RectTransform"):
                go_fid = u.ref(d.data.get("m_GameObject"))[0]
                if go_fid in self.idmap:
                    self.idmap[fid] = self.idmap[go_fid]

    def rid(self, fid):
        return self.idmap.get(fid, 0) if fid else 0

    def run(self):
        objects = self.convert_objects()
        widen_short_last_frames(self.tables.sprites, self.tables.textures)
        return {"name": self.name, "textures": self.tables.textures, "sprites": self.tables.sprites,
                "clips": self.tables.clips, "controllers": self.tables.controllers, "fonts": self.tables.fonts,
                "objects": objects, "assets": {k: v for k, v in self.tables.scriptables.items() if v is not None}}

    def convert_objects(self):
        roots = []
        for fid, d in self.docs.items():
            if d.type in ("Transform", "RectTransform") and u.ref(d.data.get("m_Father"))[0] == 0:
                roots.append(d)
        roots.sort(key=lambda d: int(u.num(d.data.get("m_RootOrder"))))
        for t in roots:
            self.add_tree(t, -1)
        for i, obj in enumerate(self.objects):
            self.convert_components(i, obj)
        return [o["out"] for o in self.objects]

    def add_tree(self, transform, parent):
        go_fid = u.ref(transform.data.get("m_GameObject"))[0]
        go = self.docs.get(go_fid)
        if go is None:
            return
        g = go.data
        t = transform.data
        zdeg, ydeg, xdeg = quat_to_z_degrees(t.get("m_LocalRotation"))
        scale = v3(t.get("m_LocalScale"), 1.0)
        out = {"id": self.rid(go_fid), "name": g.get("m_Name") or "", "parent": parent,
               "active": int(u.num(g.get("m_IsActive"), 1)), "layer": int(u.num(g.get("m_Layer"))),
               "tag": g.get("m_TagString") or "Untagged", "pos": v3(t.get("m_LocalPosition")),
               "rot": zdeg, "scale": scale, "c": []}
        if abs(abs(ydeg) - 180) < 1 or abs(abs(xdeg) - 180) < 1:
            out["roty"] = 180 if abs(abs(ydeg) - 180) < 1 else 0
            out["rotx"] = 180 if abs(abs(xdeg) - 180) < 1 else 0
        if transform.type == "RectTransform":
            out["rect"] = {"amin": v2(t.get("m_AnchorMin")), "amax": v2(t.get("m_AnchorMax")),
                           "pos": v2(t.get("m_AnchoredPosition")), "size": v2(t.get("m_SizeDelta")),
                           "pivot": v2(t.get("m_Pivot"), 0.5)}
        idx = len(self.objects)
        self.objects.append({"go": go, "transform": transform, "out": out})
        self.index[go_fid] = idx
        self.index[transform.file_id] = idx
        for child in t.get("m_Children") or []:
            cd = self.docs.get(u.ref(child)[0])
            if cd is not None:
                self.add_tree(cd, idx)

    def obj_ref(self, value):
        """Object index of the GameObject or component a reference names, or -1."""
        fid = u.ref(value)[0]
        if fid in self.index:
            return self.index[fid]
        d = self.docs.get(fid)
        if d is not None:
            return self.index.get(u.ref(d.data.get("m_GameObject"))[0], -1)
        return -1

    def convert_components(self, idx, obj):
        out = obj["out"]
        for c in obj["go"].data.get("m_Component") or []:
            fid = u.ref(c.get("component"))[0]
            d = self.docs.get(fid)
            if d is None or d.class_id in (TRANSFORM, RECTTRANSFORM):
                continue
            comp = self.convert_component(d, idx)
            if comp is not None:
                comp["fid"] = self.rid(fid)
                out["c"].append(comp)

    def renderer_common(self, d, comp):
        comp["enabled"] = int(u.num(d.get("m_Enabled"), 1))
        comp["order"] = int(u.num(d.get("m_SortingOrder")))
        comp["slayer"] = int(u.num(d.get("m_SortingLayerID")))
        mats = d.get("m_Materials") or []
        comp["mat"] = self.material(mats[0]) if mats else None
        return comp

    def material(self, ref_value):
        fid, guid = u.ref(ref_value)
        if not guid or guid == "0000000000000000f000000000000000":
            return None
        if guid in self.tables.materials:
            return self.tables.materials[guid]
        info = None
        docs = self.db.docs(guid)
        m = next((x for x in docs.values() if x.type == "Material"), None)
        if m is not None:
            shader = u.ref(m.data.get("m_Shader"))
            sname = self.db.rel(shader[1]) if shader[1] else str(shader[0])
            info = {"name": m.data.get("m_Name"), "shader": sname}
            props = (m.data.get("m_SavedProperties") or {})
            for entry in props.get("m_TexEnvs") or []:
                for k, v in (entry.items() if isinstance(entry, dict) else []):
                    if k == "_MainTex":
                        t = self.tables.texture(u.ref((v or {}).get("m_Texture"))[1])
                        if t >= 0:
                            info["tex"] = t
            for entry in props.get("m_Colors") or []:
                for k, v in (entry.items() if isinstance(entry, dict) else []):
                    if k in ("_Color", "_TintColor"):
                        info["color"] = color(v)
            for entry in props.get("m_Floats") or []:
                for k, v in (entry.items() if isinstance(entry, dict) else []):
                    if k in ("_DstBlend", "_SrcBlend", "_Mode"):
                        info[k] = fnum(v)
            low = (sname or "").lower() + " " + (info["name"] or "").lower()
            info["additive"] = 1 if ("additive" in low or info.get("_DstBlend") == 1) else 0
        self.tables.materials[guid] = info
        return info

    def collider_common(self, d, comp):
        comp["enabled"] = int(u.num(d.get("m_Enabled"), 1))
        comp["trigger"] = int(u.num(d.get("m_IsTrigger")))
        comp["offset"] = v2(d.get("m_Offset"))
        comp["effector"] = int(u.num(d.get("m_UsedByEffector")))
        comp["mat"] = self.db.rel(u.ref(d.get("m_Material"))[1]) if u.ref(d.get("m_Material"))[1] else None
        return comp

    def convert_component(self, doc, idx):
        d = doc.data
        cid = doc.class_id
        if cid == SPRITERENDERER:
            comp = self.renderer_common(d, {"type": "SpriteRenderer"})
            comp["sprite"] = self.tables.sprite_ref(d.get("m_Sprite"))
            comp["color"] = color(d.get("m_Color"))
            comp["flipX"] = int(u.num(d.get("m_FlipX")))
            comp["flipY"] = int(u.num(d.get("m_FlipY")))
            comp["draw"] = int(u.num(d.get("m_DrawMode")))
            comp["size"] = v2(d.get("m_Size"), 1)
            comp["tile"] = int(u.num(d.get("m_SpriteTileMode")))
            comp["thr"] = fnum(d.get("m_AdaptiveModeThreshold"), 0.5)
            comp["mask"] = int(u.num(d.get("m_MaskInteraction")))
            return comp
        if cid == BOX2D:
            comp = self.collider_common(d, {"type": "BoxCollider2D"})
            comp["size"] = v2(d.get("m_Size"), 1)
            comp["radius"] = fnum(d.get("m_EdgeRadius"))
            return comp
        if cid == CIRCLE2D:
            comp = self.collider_common(d, {"type": "CircleCollider2D"})
            comp["radius"] = fnum(d.get("m_Radius"), 0.5)
            return comp
        if cid == CAPSULE2D:
            comp = self.collider_common(d, {"type": "CapsuleCollider2D"})
            comp["size"] = v2(d.get("m_Size"), 1)
            comp["dir"] = int(u.num(d.get("m_Direction")))
            return comp
        if cid == POLYGON2D:
            comp = self.collider_common(d, {"type": "PolygonCollider2D"})
            paths = []
            pts = d.get("m_Points") or {}
            for p in pts.get("m_Paths") or []:
                if isinstance(p, list):
                    paths.append([v2(q) for q in p])
            comp["paths"] = [p for p in paths if p]
            return comp
        if cid == EDGE2D:
            comp = self.collider_common(d, {"type": "EdgeCollider2D"})
            comp["points"] = [v2(q) for q in d.get("m_Points") or []]
            comp["radius"] = fnum(d.get("m_EdgeRadius"))
            return comp
        if cid == RIGIDBODY2D:
            return {"type": "Rigidbody2D", "body": int(u.num(d.get("m_BodyType"))),
                    "sim": int(u.num(d.get("m_Simulated"), 1)), "mass": fnum(d.get("m_Mass"), 1),
                    "drag": fnum(d.get("m_LinearDrag")), "gravity": fnum(d.get("m_GravityScale"), 1),
                    "constraints": int(u.num(d.get("m_Constraints"))),
                    "mat": self.db.rel(u.ref(d.get("m_Material"))[1]) if u.ref(d.get("m_Material"))[1] else None}
        if cid == CAMERA:
            return {"type": "Camera", "enabled": int(u.num(d.get("m_Enabled"), 1)),
                    "ortho": int(u.num(d.get("orthographic"))), "size": fnum(d.get("orthographic size"), 5),
                    "bg": color(d.get("m_BackGroundColor")), "clear": int(u.num(d.get("m_ClearFlags"))),
                    "depth": fnum(d.get("m_Depth"))}
        if cid == ANIMATOR:
            fid, guid = u.ref(d.get("m_Controller"))
            return {"type": "Animator", "enabled": int(u.num(d.get("m_Enabled"), 1)),
                    "ctrl": self.tables.controller(guid), "update": int(u.num(d.get("m_UpdateMode")))}
        if cid == MESHRENDERER:
            return self.renderer_common(d, {"type": "MeshRenderer"})
        if cid == TRAIL:
            comp = self.renderer_common(d, {"type": "TrailRenderer"})
            comp["time"] = fnum(d.get("m_Time"))
            params = d.get("m_Parameters") or {}
            comp["width"] = fnum(params.get("widthMultiplier"), 1)
            grad = params.get("colorGradient") or {}
            comp["c0"] = color(grad.get("key0"))
            comp["c1"] = color(grad.get("key1"))
            return comp
        if cid == PARTICLES:
            return {"type": "ParticleSystem", "raw": convert_particles(d, self)}
        if cid == PARTICLES_R:
            comp = self.renderer_common(d, {"type": "ParticleSystemRenderer"})
            comp["mode"] = int(u.num(d.get("m_RenderMode")))
            return comp
        if cid == CANVAS:
            return {"type": "Canvas", "enabled": int(u.num(d.get("m_Enabled"), 1)),
                    "mode": int(u.num(d.get("m_RenderMode"))), "order": int(u.num(d.get("m_SortingOrder"))),
                    "override": int(u.num(d.get("m_OverrideSorting"))), "camera": self.obj_ref(d.get("m_Camera"))}
        if cid == PLATFORMEFFECTOR:
            return {"type": "PlatformEffector2D", "oneWay": int(u.num(d.get("m_UseOneWay"))),
                    "arc": fnum(d.get("m_SurfaceArc"), 180), "rot": fnum(d.get("m_RotationalOffset"))}
        if cid == AREAEFFECTOR:
            return {"type": "AreaEffector2D", "angle": fnum(d.get("m_ForceAngle")),
                    "mag": fnum(d.get("m_ForceMagnitude"))}
        if cid == SPRITEMASK:
            comp = self.renderer_common(d, {"type": "SpriteMask"})
            comp["sprite"] = self.tables.sprite_ref(d.get("m_Sprite"))
            return comp
        if cid == MONOBEHAVIOUR:
            return self.convert_script(doc, idx)
        if cid in (CANVASRENDERER, MESHFILTER, GAMEOBJECT):
            return None
        return {"type": "Unknown", "class": cid, "unity": doc.type}

    def convert_script(self, doc, idx):
        d = doc.data
        fid, guid = u.ref(d.get("m_Script"))
        name = self.db.script_name(guid) if guid else None
        if name == "UnityEngine.UI":
            name = UGUI_CLASSES.get(fid, "UI_%d" % fid)
        elif name == "Unity.TextMeshPro":
            name = TMP_CLASSES.get(fid, "TMP_%d" % fid)
            if name.startswith("TMP_") and "m_text" in d:
                name = "TextMeshProUGUI"
        elif name is None:
            name = "Missing"
        comp = {"type": name, "enabled": int(u.num(d.get("m_Enabled"), 1))}
        if name == "STETilemap":
            return self.convert_tilemap(doc, idx, comp)
        if name == "TilemapChunk":
            return None
        if name in ("Image", "RawImage"):
            comp["sprite"] = self.tables.sprite_ref(d.get("m_Sprite"))
            comp["color"] = color(d.get("m_Color"))
            comp["imgType"] = int(u.num(d.get("m_Type")))
            comp["fill"] = [int(u.num(d.get("m_FillMethod"))), fnum(d.get("m_FillAmount"), 1),
                            int(u.num(d.get("m_FillOrigin"))), int(u.num(d.get("m_FillClockwise"), 1))]
            comp["aspect"] = int(u.num(d.get("m_PreserveAspect")))
            comp["ppum"] = fnum(d.get("m_PixelsPerUnitMultiplier"), 1)
            comp["raycast"] = int(u.num(d.get("m_RaycastTarget"), 1))
            comp["mat"] = self.material(d.get("m_Material"))
            if name == "RawImage":
                comp["tex"] = self.tables.texture(u.ref(d.get("m_Texture"))[1])
            return comp
        if name in ("TextMeshProUGUI", "TextMeshPro", "Text"):
            comp["text"] = d.get("m_text") if "m_text" in d else d.get("m_Text") or ""
            comp["color"] = color(d.get("m_fontColor") or d.get("m_Color"))
            comp["size"] = fnum(d.get("m_fontSize") or (d.get("m_FontData") or {}).get("m_FontSize"), 36)
            comp["align"] = int(u.num(d.get("m_HorizontalAlignment"), 2))
            comp["valign"] = int(u.num(d.get("m_VerticalAlignment"), 512))
            # A legacy m_textAlignment (not 65535, "Converted") wins: TMP converts it over the split fields on load.
            legacy = int(u.num(d.get("m_textAlignment"), 65535))
            if legacy != 65535 and legacy & 0xFF and legacy & 0xFF00:
                comp["align"], comp["valign"] = legacy & 0xFF, legacy & 0xFF00
            comp["font"] = self.tables.font(d.get("m_fontAsset"))
            comp["auto"] = int(u.num(d.get("m_enableAutoSizing")))
            comp["minSize"] = fnum(d.get("m_fontSizeMin"), 18)
            comp["maxSize"] = fnum(d.get("m_fontSizeMax"), 72)
            comp["wrap"] = int(u.num(d.get("m_enableWordWrapping"), 1))
            fd = d.get("m_FontData")
            if name == "Text" and isinstance(fd, dict):
                comp["font"] = self.tables.font_for_ttf(u.ref(fd.get("m_Font"))[1])
                if comp["size"] <= 0:
                    # Size 0 draws a custom font at its own size.
                    fi = comp["font"]
                    comp["size"] = self.tables.fonts[fi]["size"] if 0 <= fi < len(self.tables.fonts) else 36.0
                anchor = int(u.num(fd.get("m_Alignment")))
                comp["align"] = (1, 2, 4)[anchor % 3]
                comp["valign"] = (256, 512, 1024)[min(anchor // 3, 2)]
                comp["auto"] = int(u.num(fd.get("m_BestFit")))
                comp["minSize"] = fnum(fd.get("m_MinSize"), 0)
                comp["maxSize"] = fnum(fd.get("m_MaxSize"), comp["size"])
                comp["wrap"] = 0 if int(u.num(fd.get("m_HorizontalOverflow"))) else 1
                comp["spacing"] = [0.0, 0.0]
                comp["style"] = int(u.num(fd.get("m_FontStyle")))
            comp["spacing"] = [fnum(d.get("m_characterSpacing")), fnum(d.get("m_lineSpacing"))]
            comp["order"] = int(u.num((d.get("_SortingOrder") or 0)))
            comp["style"] = int(u.num(d.get("m_fontStyle")))
            mat = u.ref(d.get("m_sharedMaterial"))
            comp["outline"] = 0
            return comp
        if name in SKIP_SCRIPT_FIELDS:
            comp["f"] = {}
            return comp
        comp["f"] = {k: flat(v, self) for k, v in d.items() if k not in SKIP_FIELDS}
        return comp

    def convert_tilemap(self, doc, idx, comp):
        d = doc.data
        chunks = []
        for fid, c in self.docs.items():
            if c.type == "MonoBehaviour" and u.ref(c.data.get("ParentTilemap"))[0] == doc.file_id:
                chunks.append(c.data)
        baker = TilemapBaker(self.db, self.tables, d, chunks)
        baked = baker.bake()
        comp.update(baked)
        comp["order"] = int(u.num(d.get("m_orderInLayer")))
        comp["slayer"] = int(u.num(d.get("m_sortingLayer")))
        comp["tint"] = color(d.get("m_tintColor"))
        comp["trigger"] = int(u.num(d.get("m_isTrigger")))
        comp["colliderType"] = int(u.num(d.get("ColliderType")))
        comp["parallax"] = v2(d.get("m_parallaxFactor"), 1)
        comp["visible"] = int(u.num(d.get("m_isVisible"), 1))
        comp["mat"] = self.material(d.get("m_material"))
        pm = u.ref(d.get("m_physicMaterial2D"))[1]
        comp["pmat"] = self.db.rel(pm) if pm else None
        return comp


def convert_particles(d, conv):
    """The particle settings the port's particle system reads: start values, emission, shape, colour and size."""

    def mm(v, default=0.0):
        if not isinstance(v, dict):
            return [default, default]
        state = int(u.num(v.get("minMaxState")))
        scalar = u.num(v.get("scalar"), default)
        if state == 3:
            return [round(u.num(v.get("minScalar"), scalar), 4), round(scalar, 4)]
        return [round(scalar, 4), round(scalar, 4)]

    init = d.get("InitialModule") or {}
    emission = d.get("EmissionModule") or {}
    shape = d.get("ShapeModule") or {}
    uvm = d.get("UVModule") or {}
    col = d.get("ColorModule") or {}
    size = d.get("SizeModule") or {}
    vel = d.get("VelocityModule") or {}
    bursts = []
    for b in emission.get("m_Bursts") or []:
        bursts.append([fnum(b.get("time")), mm(b.get("countCurve"))[1]])
    grad = (col.get("gradient") or {}).get("maxGradient") or {}
    keys = []
    for i in range(8):
        c = grad.get("key%d" % i)
        if c is None:
            break
        keys.append(color(c))
    sprites = []
    for s in uvm.get("sprites") or []:
        sprites.append(conv.tables.sprite_ref(s.get("sprite")))
    return {
        "duration": fnum(d.get("lengthInSec"), 5), "loop": int(u.num(d.get("looping"), 1)),
        "prewarm": int(u.num(d.get("prewarm"))), "play": int(u.num(d.get("playOnAwake"), 1)),
        "local": int(u.num(d.get("moveWithTransform"), 1)) == 0,
        "life": mm(init.get("startLifetime"), 5), "speed": mm(init.get("startSpeed"), 5),
        "size": mm(init.get("startSize"), 1), "rot": mm(init.get("startRotation")),
        "color": color(((init.get("startColor") or {}).get("maxColor"))),
        "gravity": mm(init.get("gravityModifier")), "max": int(u.num(init.get("maxNumParticles"), 1000)),
        "rate": mm(emission.get("rateOverTime"), 10) if int(u.num(emission.get("enabled"), 1)) else [0, 0],
        "bursts": bursts, "shape": int(u.num(shape.get("type"))) if int(u.num(shape.get("enabled"), 1)) else -1,
        "radius": fnum(shape.get("radius"), 1), "angle": fnum(shape.get("angle"), 25),
        "box": v3(shape.get("m_Scale"), 1), "fade": keys if int(u.num(col.get("enabled"))) else [],
        "sizeOverLife": int(u.num(size.get("enabled"))), "sprites": sprites,
        "vel": [mm(vel.get("x")), mm(vel.get("y"))] if int(u.num(vel.get("enabled"))) else None,
    }


_prefab_cache = {}
_prefab_order = None


def prefab_base(db, guid):
    """Prefab ids are (n + 1) << 20 + k, n the prefab's place among all prefabs: the same in every file."""
    global _prefab_order
    if _prefab_order is None:
        _prefab_order = {g: i for i, g in enumerate(sorted(g for g, r in db.guid_to_path.items()
                                                            if r.lower().endswith(".prefab")))}
    return (_prefab_order[guid] + 1) << 20


def convert_prefab(db, guid):
    if guid in _prefab_cache:
        return _prefab_cache[guid]
    path = db.path(guid)
    name = os.path.splitext(os.path.basename(path or ""))[0]
    if not path or not os.path.exists(path) or name in SKIP_PREFABS:
        _prefab_cache[guid] = None
        return None
    conv = SceneConverter(db, db.docs(guid), name, Tables(db), id_base=prefab_base(db, guid))
    # Recorded before converting, so prefabs that refer to each other find each other.
    roots = [d for d in conv.docs.values() if d.type in ("Transform", "RectTransform") and
             u.ref(d.data.get("m_Father"))[0] == 0]
    root = conv.rid(u.ref(roots[0].data.get("m_GameObject"))[0]) if roots else 0
    _prefab_cache[guid] = (conv.idmap, root)
    result = conv.run()
    os.makedirs(os.path.join(DATA, "prefabs"), exist_ok=True)
    with open(os.path.join(DATA, "prefabs", guid + ".json"), "w", encoding="utf-8") as f:
        json.dump(result, f, ensure_ascii=False, separators=(",", ":"))
    return _prefab_cache[guid]


def scene_name(rel):
    return os.path.splitext(os.path.basename(rel))[0]


def convert(db, rel):
    path = os.path.join(ASSETS, rel)
    docs = u.load_docs(path)
    name = scene_name(rel)
    result = SceneConverter(db, docs, name).run()
    os.makedirs(os.path.join(DATA, "scenes"), exist_ok=True)
    out = os.path.join(DATA, "scenes", name + ".json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump(result, f, ensure_ascii=False, separators=(",", ":"))
    return out, result


def build_scenes():
    scenes = []
    for doc in u.parse_file(assetdb.project_path("ProjectSettings", "EditorBuildSettings.asset")):
        for s in doc.data.get("m_Scenes") or []:
            if int(u.num(s.get("enabled"), 1)):
                p = s.get("path")
                if p and p.startswith("Assets/"):
                    scenes.append(p[len("Assets/"):])
    return scenes


def write_execution_order():
    """data/exec_order.json: the Script Execution Order settings ({class: order}) from the scripts' .meta files."""
    order = {}
    scripts = os.path.join(ASSETS, "Scripts")
    for root, _, files in os.walk(scripts):
        for fn in files:
            if not fn.endswith(".cs.meta"):
                continue
            with open(os.path.join(root, fn), encoding="utf-8", errors="replace") as f:
                m = re.search(r"executionOrder:\s*(-?\d+)", f.read())
            if m and int(m.group(1)) != 0:
                order[fn[:-len(".cs.meta")]] = int(m.group(1))
    with open(os.path.join(DATA, "exec_order.json"), "w", encoding="utf-8") as f:
        json.dump(order, f, sort_keys=True)
    return order


def main(argv):
    if argv == ["--exec-order"]:
        print("%d scripts with an execution order" % len(write_execution_order()))
        return
    db = assetdb.AssetDB()
    write_execution_order()
    targets = build_scenes() if argv == ["--all"] else argv
    index = []
    for rel in targets:
        out, result = convert(db, rel)
        print("%s: %d objects, %d sprites, %d textures, %d clips" % (
            os.path.relpath(out, PORT), len(result["objects"]), len(result["sprites"]), len(result["textures"]),
            len(result["clips"])))
        index.append(scene_name(rel))
    if argv == ["--all"]:
        with open(os.path.join(DATA, "scenes", "index.json"), "w", encoding="utf-8") as f:
            json.dump(index, f)


if __name__ == "__main__":
    main(sys.argv[1:])
