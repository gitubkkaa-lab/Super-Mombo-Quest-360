"""Bakes a SuperTilemapEditor tilemap into quads and collision shapes, as STE builds its chunk meshes at run time.

The stored tile data already holds each brush's refreshed tile (STE writes Refresh's result when painting), so a
tile draws its stored tile id unless its brush splits it into four subtiles (CarpetBrush, as TilemapChunk asks
GetSubtiles) or animates it (AnimBrush, whose frames the game steps at run time).
"""

import struct

import unityyaml as u

EMPTY = 0xFFFFFFFF
MASK_TILE = 0xFFFF
MASK_BRUSH = 0x0FFF0000
FLIP_V = 0x80000000
FLIP_H = 0x40000000
ROT90 = 0x20000000

SELF, OTHER, GROUP, EMPTY_CELLS, BOUNDS, SKIP_OTHER = 1, 2, 4, 8, 16, 32


def u32_list(value):
    """Unity writes uint arrays as little-endian hex; some exports write a YAML list."""
    if isinstance(value, str):
        raw = bytes.fromhex(value)
        return [x[0] for x in struct.iter_unpack("<I", raw[: len(raw) // 4 * 4])]
    if isinstance(value, list):
        return [int(u.num(x)) & 0xFFFFFFFF for x in value]
    return []


class Brush:
    def __init__(self, kind, data, tileset):
        self.kind = kind
        self.tileset = tileset
        self.group = int(u.num(data.get("m_group")))
        self.mode = int(u.num(data.get("m_autotilingMode"), 1))
        self.tile_ids = u32_list(data.get("TileIds"))
        self.corners = u32_list(data.get("InteriorCornerTileIds"))
        self.fps = u.num(data.get("AnimFPS"), 4)
        self.delay = u.num(data.get("AnimDelay"))
        self.loop_delay = int(u.num(data.get("LoopFrameDelay")))
        self.frames = []
        for f in data.get("AnimFrames") or []:
            self.frames.append((int(u.num(f.get("tileId"))) & 0xFFFFFFFF, u.vec(f.get("UVOffset"), "xy")))

    def animated(self):
        return self.kind == "AnimBrush" and bool(self.frames)

    def autotile_ids(self, self_id, other_id):
        if (self.mode & SELF and self_id == other_id) or (self.mode & OTHER and other_id != self_id and other_id != 4095):
            return True
        if self.mode & GROUP:
            other = self.tileset.brushes.get(other_id)
            if other is not None:
                return self.tileset.group_autotiling(self.group, other.group)
            if other_id == 0:
                return self.tileset.group_autotiling(self.group, 0)
        return False

    def autotile_with(self, tm, self_id, gx, gy):
        out = gx > tm.max_x or gx < tm.min_x or gy > tm.max_y or gy < tm.min_y
        if self.mode & BOUNDS and out:
            return True
        other = tm.tile(gx, gy)
        other_brush = (other & MASK_BRUSH) >> 16
        if other_brush != 0 and other_brush != self_id and self.mode & SKIP_OTHER:
            return False
        if self.mode & EMPTY_CELLS and other == EMPTY:
            return True
        if self.mode & GROUP and other != EMPTY:
            t = self.tileset.tile(other & MASK_TILE)
            if t is not None and self.tileset.group_autotiling(self.group, t["group"]):
                return True
        return self.autotile_ids(self_id, other_brush)

    def subtiles(self, tm, gx, gy, data):
        """CarpetBrush.GetSubtiles: four subtile datas (bottom-left, bottom-right, top-left, top-right) or None."""
        if self.kind != "CarpetBrush" or len(self.tile_ids) < 16:
            return None
        bid = (data & MASK_BRUSH) >> 16
        n = self.autotile_with(tm, bid, gx, gy + 1)
        e = self.autotile_with(tm, bid, gx + 1, gy)
        s = self.autotile_with(tm, bid, gx, gy - 1)
        w = self.autotile_with(tm, bid, gx - 1, gy)
        idx = (1 if n else 0) | (2 if e else 0) | (4 if s else 0) | (8 if w else 0)
        needs = idx in (0, 1, 2, 4, 5, 8, 10)
        ne = self.autotile_with(tm, bid, gx + 1, gy + 1)
        se = self.autotile_with(tm, bid, gx + 1, gy - 1)
        sw = self.autotile_with(tm, bid, gx - 1, gy - 1)
        nw = self.autotile_with(tm, bid, gx - 1, gy + 1)
        diag = [not sw and s and w, not se and s and e, not nw and n and w, not ne and n and e]
        seen = False
        for i in range(4):
            if needs:
                break
            if diag[i]:
                needs = seen or idx != 15
                seen = True
        if not needs:
            return None
        T = self.tile_ids
        if idx == 0:
            arr = [T[3], T[9], T[6], T[12]]
        elif idx == 4:
            arr = [T[6], T[12], T[6], T[12]]
        elif idx == 5:
            arr = [T[7], T[13], T[7], T[13]]
        elif idx == 1:
            arr = [T[3], T[9], T[3], T[9]]
        elif idx == 2:
            arr = [T[3], T[3], T[6], T[6]]
        elif idx == 10:
            arr = [T[11], T[11], T[14], T[14]]
        elif idx == 8:
            arr = [T[9], T[9], T[12], T[12]]
        elif idx == 7:
            arr = [T[idx], T[6], T[idx], T[3]]
        elif idx == 13:
            arr = [T[12], T[idx], T[9], T[idx]]
        elif idx == 11:
            arr = [T[idx], T[idx], T[9], T[3]]
        elif idx == 14:
            arr = [T[12], T[6], T[idx], T[idx]]
        elif idx == 15:
            m = (1 if diag[0] else 0) | (2 if diag[1] else 0) | (4 if diag[2] else 0) | (8 if diag[3] else 0)
            arr = {3: [T[12], T[6], T[11], T[11]], 12: [T[14], T[14], T[9], T[3]],
                   5: [T[12], T[7], T[9], T[7]], 10: [T[13], T[6], T[13], T[3]]}.get(m, [T[12], T[6], T[9], T[3]])
        else:
            arr = [T[idx]] * 4
        arr = list(arr)
        for i in range(4):
            if diag[i] and len(self.corners) == 4:
                arr[i] = self.corners[3 - i]
        return arr


class Tileset:
    def __init__(self, db, guid):
        docs = db.docs(guid)
        d = next((x.data for x in docs.values() if "m_tiles" in x.data), {})
        self.atlas_guid = u.ref(d.get("AtlasTexture"))[1]
        self.tile_px = u.vec(d.get("TilePxSize"), "xy", 32)
        self.ppu = u.num(d.get("m_pixelsPerUnit"), 100)
        self.tiles = []
        for t in d.get("m_tiles") or []:
            uv = t.get("uv") or {}
            coll = t.get("collData") or {}
            verts = [u.vec(v, "xy") for v in coll.get("vertices") or []]
            prefab = (t.get("prefabData") or {})
            self.tiles.append({
                "uv": tuple(u.num(uv.get(k)) for k in ("x", "y", "width", "height")),
                "coll": int(u.num(coll.get("type"))), "verts": verts,
                "group": int(u.num(t.get("autilingGroup"))),
                "params": t.get("paramContainer"),
                "prefab": u.ref(prefab.get("prefab")),
                "showWithPrefab": int(u.num(prefab.get("showTileWithPrefab"))),
            })
        self.group_matrix = u32_list(d.get("m_brushGroupAutotilingMatrix"))
        self.brushes = {}
        for b in d.get("m_brushes") or []:
            bid = int(u.num(b.get("Id")))
            bguid = u.ref(b.get("BrushAsset"))[1]
            if not bguid:
                continue
            bdocs = db.docs(bguid)
            bd = next((x.data for x in bdocs.values() if x.type == "MonoBehaviour"), None)
            if bd is None:
                continue
            kind = db.script_name(u.ref(bd.get("m_Script"))[1])
            self.brushes[bid] = Brush(kind, bd, self)

    def tile(self, tid):
        if 0 <= tid < len(self.tiles):
            return self.tiles[tid]
        return None

    def group_autotiling(self, a, b):
        if a >= len(self.group_matrix):
            return False
        return bool(self.group_matrix[a] & (1 << b))


class _Map:
    def __init__(self, chunks, d):
        self.cells = {}
        for c in chunks:
            gx0 = int(u.num(c.get("GridPosX")))
            gy0 = int(u.num(c.get("GridPosY")))
            w = int(u.num(c.get("m_width")))
            data = u32_list(c.get("m_tileDataList"))
            for i, t in enumerate(data):
                if t != EMPTY:
                    self.cells[(gx0 + i % w, gy0 + i // w)] = t
        self.min_x = int(u.num(d.get("m_minGridX")))
        self.min_y = int(u.num(d.get("m_minGridY")))
        self.max_x = int(u.num(d.get("m_maxGridX")))
        self.max_y = int(u.num(d.get("m_maxGridY")))

    def tile(self, gx, gy):
        return self.cells.get((gx, gy), EMPTY)


def _corner_uvs(rect, data, sub=-1):
    """STE's _AddTileToMesh UVs for corners (x0,y0), (x1,y0), (x0,y1), (x1,y1), Unity's v-up convention."""
    x0, y0 = rect[0], rect[1]
    x1, y1 = rect[0] + rect[2], rect[1] + rect[3]
    if data & FLIP_V:
        y0, y1 = y1, y0
    if data & FLIP_H:
        x0, x1 = x1, x0
    if data & ROT90:
        uv = [(x1, y0), (x1, y1), (x0, y0), (x0, y1)]
    else:
        uv = [(x0, y0), (x1, y0), (x0, y1), (x1, y1)]
    if sub >= 0:
        c = uv[sub]
        uv = [uv[i] if i == sub else ((uv[i][0] + c[0]) / 2, (uv[i][1] + c[1]) / 2) for i in range(4)]
    return uv


def _flip_verts(verts, data):
    v = [list(p) for p in verts]
    if data & FLIP_H:
        v = [[1 - x, y] for x, y in v][::-1]
    if data & FLIP_V:
        v = [[x, 1 - y] for x, y in v][::-1]
    if data & ROT90:
        v = [[y, 1 - x] for x, y in v]
    return v


class TilemapBaker:
    def __init__(self, db, tables, tm, chunks):
        self.db = db
        self.tables = tables
        self.tm = tm
        self.map = _Map(chunks, tm)
        guid = u.ref(tm.get("m_tileset"))[1]
        self.tileset = Tileset(db, guid) if guid else None
        self.cell = u.vec(tm.get("m_cellSize"), "xy", 1)

    def bake(self):
        if self.tileset is None or not self.tileset.atlas_guid:
            return {"tex": -1, "quads": [], "anims": [], "solids": [], "polys": []}
        ts = self.tileset
        tex = self.tables.texture(ts.atlas_guid)
        aw, ah = (self.tables.textures[tex]["w"], self.tables.textures[tex]["h"]) if tex >= 0 else (1, 1)
        quads = []
        anims = []
        anim_index = {}
        full = set()
        polys = []
        cw, ch = self.cell
        for (gx, gy), data in sorted(self.map.cells.items(), key=lambda kv: (kv[0][1], kv[0][0])):
            bid = (data & MASK_BRUSH) >> 16
            brush = ts.brushes.get(bid)
            subs = brush.subtiles(self.map, gx, gy, data) if brush is not None else None
            tile = ts.tile(data & MASK_TILE)
            # Collision: the stored tile's shape, flipped as the tile is.
            if tile is not None and tile["coll"] == 1:
                full.add((gx, gy))
            elif tile is not None and tile["coll"] == 2 and tile["verts"]:
                verts = _flip_verts(tile["verts"], data)
                polys.append([[round((gx + x) * cw, 4), round((gy + y) * ch, 4)] for x, y in verts])
            if subs is None:
                if tile is None:
                    continue
                if tile["prefab"][0] and not tile["showWithPrefab"] and not (brush and brush.animated()):
                    continue
                anim = -1
                if brush is not None and brush.animated():
                    anim = self.anim_index(brush, anims, anim_index, aw, ah)
                quads.append(self.quad(gx * cw, gy * ch, cw, ch, tile, data, aw, ah, -1, anim))
            else:
                half_w, half_h = cw / 2, ch / 2
                offsets = [(0, 0), (half_w, 0), (0, half_h), (half_w, half_h)]
                for j, sd in enumerate(subs):
                    if sd == EMPTY:
                        continue
                    st = ts.tile(sd & MASK_TILE)
                    if st is None:
                        continue
                    sb = ts.brushes.get((sd & MASK_BRUSH) >> 16)
                    anim = self.anim_index(sb, anims, anim_index, aw, ah) if sb is not None and sb.animated() else -1
                    ox, oy = offsets[j]
                    quads.append(self.quad(gx * cw + ox, gy * ch + oy, half_w, half_h, st, sd, aw, ah, j, anim))
        return {"tex": tex, "cell": [cw, ch], "quads": quads, "anims": anims,
                "solids": self.merge_full(full), "polys": polys}

    def quad(self, x, y, w, h, tile, data, aw, ah, sub, anim):
        rect = tile["uv"]
        pw = round(rect[2] * aw)
        ph = round(rect[3] * ah)
        tpx, tpy = self.tileset.tile_px
        if pw and pw != tpx:
            w = w * pw / tpx
        if ph and ph != tpy:
            h = h * ph / tpy
        uv = _corner_uvs(rect, data, sub)
        out = [round(x, 4), round(y, 4), round(x + w, 4), round(y + h, 4)]
        for uu, vv in uv:
            out += [round(uu, 6), round(1 - vv, 6)]
        if anim >= 0:
            out.append(anim)
            out.append(data & (FLIP_H | FLIP_V | ROT90))
            out.append(sub)
        return out

    def anim_index(self, brush, anims, index, aw, ah):
        key = id(brush)
        if key in index:
            return index[key]
        frames = []
        for tid, off in brush.frames:
            t = self.tileset.tile(tid & MASK_TILE)
            if t is None:
                continue
            r = t["uv"]
            frames.append([round(r[0] + off[0], 6), round(r[1] + off[1], 6), round(r[2], 6), round(r[3], 6)])
        index[key] = len(anims)
        anims.append({"fps": brush.fps, "delay": brush.delay, "loopDelay": brush.loop_delay, "frames": frames})
        return index[key]

    def merge_full(self, cells):
        """Full tiles merged into rectangles, row runs first, then runs stacked when they match."""
        cw, ch = self.cell
        rows = {}
        for gx, gy in cells:
            rows.setdefault(gy, []).append(gx)
        runs = []
        for gy, xs in rows.items():
            xs.sort()
            start = prev = xs[0]
            for x in xs[1:]:
                if x == prev + 1:
                    prev = x
                    continue
                runs.append((start, prev, gy))
                start = prev = x
            runs.append((start, prev, gy))
        open_runs = {}
        rects = []
        for x0, x1, gy in sorted(runs, key=lambda r: (r[2], r[0])):
            key = (x0, x1)
            if key in open_runs and open_runs[key][1] == gy - 1:
                open_runs[key][1] = gy
            else:
                if key in open_runs:
                    rects.append((x0, x1) + tuple(open_runs[key]))
                open_runs[key] = [gy, gy]
        for (x0, x1), (y0, y1) in open_runs.items():
            rects.append((x0, x1, y0, y1))
        return [[round(x0 * cw, 4), round(y0 * ch, 4), round((x1 + 1) * cw, 4), round((y1 + 1) * ch, 4)]
                for x0, x1, y0, y1 in rects]
