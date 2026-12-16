"""A small reader for the YAML Unity writes (scenes, prefabs, .asset, .meta, .anim, .controller).

Unity's YAML is a narrow subset: two-space indentation, block mappings, block sequences whose '-' may sit at the
parent key's indentation, flow mappings and sequences on one line, plain or quoted scalars that may run on over
following lines, and documents headed '--- !u!<classID> &<fileID>'. This reads exactly that, with the standard
library only, and much faster than a general YAML parser on multi-megabyte scenes.
"""

import re

_HEADER = re.compile(r"^--- !u!(\d+) &(-?\d+)(.*)$")


class Doc:
    __slots__ = ("class_id", "file_id", "type", "data", "stripped")

    def __init__(self, class_id, file_id, type_name, data, stripped):
        self.class_id = class_id
        self.file_id = file_id
        self.type = type_name
        self.data = data
        self.stripped = stripped

    def __repr__(self):
        return f"Doc({self.type} &{self.file_id})"


def _scalar(text):
    text = text.strip()
    if not text:
        return None
    if text[0] == "'" and text[-1] == "'" and len(text) >= 2:
        return text[1:-1].replace("''", "'")
    if text[0] == '"' and text[-1] == '"' and len(text) >= 2:
        return _unescape(text[1:-1])
    return text


def _unescape(s):
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            i += 2
            if n == "n":
                out.append("\n")
            elif n == "t":
                out.append("\t")
            elif n == "r":
                out.append("\r")
            elif n == "0":
                out.append("\0")
            elif n == "u":
                out.append(chr(int(s[i:i + 4], 16)))
                i += 4
            elif n == "x":
                out.append(chr(int(s[i:i + 2], 16)))
                i += 2
            elif n == "U":
                out.append(chr(int(s[i:i + 8], 16)))
                i += 8
            elif n == "\n":
                pass
            else:
                out.append(n)
            continue
        out.append(c)
        i += 1
    return "".join(out)


def _parse_flow(text, pos=0):
    """Parses a flow value starting at text[pos]; returns (value, next_pos)."""
    n = len(text)
    while pos < n and text[pos] == " ":
        pos += 1
    if pos >= n:
        return None, pos
    c = text[pos]
    if c == "{":
        result = {}
        pos += 1
        while True:
            while pos < n and text[pos] in " ,":
                pos += 1
            if pos >= n or text[pos] == "}":
                return result, pos + 1
            colon = text.index(":", pos)
            key = text[pos:colon].strip()
            value, pos = _parse_flow(text, colon + 1)
            result[key] = value
    if c == "[":
        result = []
        pos += 1
        while True:
            while pos < n and text[pos] in " ,":
                pos += 1
            if pos >= n or text[pos] == "]":
                return result, pos + 1
            value, pos = _parse_flow(text, pos)
            result.append(value)
    if c in "'\"":
        end = pos + 1
        while end < n:
            if text[end] == c:
                if c == "'" and end + 1 < n and text[end + 1] == "'":
                    end += 2
                    continue
                break
            if c == '"' and text[end] == "\\":
                end += 2
                continue
            end += 1
        return _scalar(text[pos:end + 1]), end + 1
    end = pos
    depth = 0
    while end < n:
        ch = text[end]
        if ch in ",}]" and depth == 0:
            break
        end += 1
    return _scalar(text[pos:end]), end


def _value(text):
    text = text.strip()
    if text.startswith("{") or text.startswith("["):
        return _parse_flow(text)[0]
    return _scalar(text)


class _Lines:
    def __init__(self, lines):
        self.lines = lines
        self.i = 0


def _indent(line):
    return len(line) - len(line.lstrip(" "))


def _key_split(content):
    """'key: value' -> (key, value) or None. Keys never hold ': ' in Unity's files except quoted."""
    if content.startswith("'") or content.startswith('"'):
        q = content[0]
        end = content.index(q, 1)
        while q == "'" and end + 1 < len(content) and content[end + 1] == "'":
            end = content.index(q, end + 2)
        rest = content[end + 1:]
        if rest.startswith(":"):
            return _scalar(content[:end + 1]), rest[1:]
        return None
    idx = content.find(": ")
    if content.endswith(":") and (idx < 0 or idx > len(content) - 2):
        idx = len(content) - 1
    if idx < 0:
        return None
    if content[:idx].startswith("{") or content[:idx].startswith("["):
        return None
    return content[:idx], content[idx + 1:]


def _continuation(src, base_indent, first):
    """Joins a scalar that runs on over more-indented lines (plain or quoted)."""
    text = first.strip()
    quoted = text[:1] in ("'", '"')
    if quoted:
        q = text[0]

        def closed(t):
            if len(t) < 2:
                return False
            if q == "'":
                body = t[1:]
                body = body.replace("''", "")
                return body.endswith("'")
            j = len(t) - 1
            if t[j] != '"':
                return False
            k = j - 1
            bs = 0
            while k >= 1 and t[k] == "\\":
                bs += 1
                k -= 1
            return bs % 2 == 0

        parts = [text]
        while not closed(" ".join(parts) if q == "'" else "".join(parts)) and src.i < len(src.lines):
            nxt = src.lines[src.i]
            src.i += 1
            stripped = nxt.strip()
            if q == '"':
                prev = parts[-1]
                if prev.endswith("\\"):
                    parts[-1] = prev[:-1]
                    parts.append(stripped)
                elif not stripped:
                    parts.append("\\n")
                else:
                    parts.append(" " + stripped)
            else:
                parts.append(stripped if stripped else "\n")
        joined = "".join(parts) if q == '"' else _join_single(parts)
        return _scalar(joined)
    parts = [text]
    while src.i < len(src.lines):
        nxt = src.lines[src.i]
        if not nxt.strip():
            src.i += 1
            parts.append("\n")
            continue
        if _indent(nxt) <= base_indent:
            break
        src.i += 1
        parts.append(nxt.strip())
    out = parts[0]
    for p in parts[1:]:
        out += p if p == "\n" else ((" " if not out.endswith("\n") else "") + p)
    return _value(out) if len(parts) == 1 else out.strip()


def _join_single(parts):
    out = parts[0]
    for p in parts[1:]:
        if p == "\n":
            out += "\n"
        else:
            out += ("" if out.endswith("\n") else " ") + p
    return out


def _parse_block(src, indent):
    """Parses the mapping or sequence whose items sit at exactly `indent`."""
    if src.i >= len(src.lines):
        return None
    line = src.lines[src.i]
    content = line[indent:]
    if content.startswith("- ") or content == "-":
        return _parse_seq(src, indent)
    return _parse_map(src, indent)


def _parse_map(src, indent):
    result = {}
    while src.i < len(src.lines):
        line = src.lines[src.i]
        if not line.strip():
            src.i += 1
            continue
        ind = _indent(line)
        if ind != indent:
            break
        content = line[ind:]
        if content.startswith("- "):
            break
        kv = _key_split(content)
        if kv is None:
            src.i += 1
            continue
        key, rest = kv
        src.i += 1
        rest_s = rest.strip()
        if rest_s:
            result[key] = _continuation(src, indent, rest_s) if not rest_s.startswith(("{", "[")) else _value(rest_s)
            continue
        # Nested block: a sequence may sit at the same indentation, a mapping deeper.
        if src.i < len(src.lines):
            nxt = src.lines[src.i]
            nind = _indent(nxt)
            ncontent = nxt[nind:]
            if nind == indent and (ncontent.startswith("- ") or ncontent == "-"):
                result[key] = _parse_seq(src, indent)
                continue
            if nind > indent:
                result[key] = _parse_block(src, nind)
                continue
        result[key] = None
    return result


def _parse_seq(src, indent):
    result = []
    while src.i < len(src.lines):
        line = src.lines[src.i]
        if not line.strip():
            src.i += 1
            continue
        ind = _indent(line)
        if ind != indent:
            break
        content = line[ind:]
        if not (content.startswith("- ") or content == "-"):
            break
        item = content[2:] if content != "-" else ""
        item_indent = indent + 2
        if item.startswith("- ") or item == "-":
            # A sequence inside a sequence ("- - {x: 1}"): rewrite the line as its inner sequence's first item.
            src.lines[src.i] = " " * item_indent + item
            result.append(_parse_seq(src, item_indent))
            continue
        if not item.strip():
            src.i += 1
            if src.i < len(src.lines) and _indent(src.lines[src.i]) > indent:
                result.append(_parse_block(src, _indent(src.lines[src.i])))
            else:
                result.append(None)
            continue
        kv = None if item.startswith(("{", "[", "'", '"')) and not _is_quoted_key(item) else _key_split(item)
        if kv is None:
            src.i += 1
            result.append(_continuation(src, indent, item) if not item.startswith(("{", "[")) else _value(item))
            continue
        # A mapping item: rewrite the line as if the '- ' were spaces and parse the mapping.
        src.lines[src.i] = " " * item_indent + item
        result.append(_parse_map(src, item_indent))
    return result


def _is_quoted_key(item):
    try:
        kv = _key_split(item)
    except ValueError:
        return False
    return kv is not None


def parse_text(text):
    """Returns the documents of a Unity YAML file, in order."""
    docs = []
    lines = text.replace("\r\n", "\n").split("\n")
    starts = []
    for i, line in enumerate(lines):
        if line.startswith("--- "):
            starts.append(i)
    if not starts:
        # A plain YAML file (.meta): one mapping.
        body = [l for l in lines if not l.startswith("%")]
        src = _Lines(body)
        while src.i < len(body) and not body[src.i].strip():
            src.i += 1
        return [Doc(0, 0, None, _parse_map(src, 0), False)]
    starts.append(len(lines))
    for a, b in zip(starts, starts[1:]):
        m = _HEADER.match(lines[a])
        if not m:
            continue
        body = lines[a + 1:b]
        src = _Lines(body)
        data = _parse_map(src, 0)
        type_name = next(iter(data), None)
        docs.append(Doc(int(m.group(1)), int(m.group(2)), type_name, data.get(type_name) or {}, "stripped" in m.group(3)))
    return docs


def parse_file(path):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        return parse_text(f.read())


def load_docs(path):
    """{fileID: Doc} for a scene, prefab or asset."""
    return {d.file_id: d for d in parse_file(path)}


def ref(value):
    """(fileID, guid or None) from a reference such as {fileID: 123, guid: ..., type: 3}."""
    if not isinstance(value, dict):
        return (0, None)
    try:
        fid = int(value.get("fileID", 0) or 0)
    except ValueError:
        fid = 0
    return (fid, value.get("guid"))


def num(value, default=0.0):
    if value is None:
        return default
    try:
        return float(value)
    except (TypeError, ValueError):
        return default


def vec(value, keys="xyz", default=0.0):
    if not isinstance(value, dict):
        return tuple(default for _ in keys)
    return tuple(num(value.get(k), default) for k in keys)
