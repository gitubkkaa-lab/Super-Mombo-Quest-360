"""The exported Unity project's GUID index: guid -> asset path, cached in port/build/guids.json."""

import json
import os
import re

import unityyaml

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(HERE)
ROOT = os.path.dirname(PORT)
ASSETS = os.path.join(ROOT, "Mombo Open Source", "Assets Mombo Quest", "ExportedProject", "Assets")
PROJECT = os.path.dirname(ASSETS)
BUILD = os.path.join(PORT, "build")

_GUID = re.compile(r"^guid: ([0-9a-f]{32})", re.M)


class AssetDB:
    def __init__(self):
        os.makedirs(BUILD, exist_ok=True)
        cache = os.path.join(BUILD, "guids.json")
        if os.path.exists(cache):
            with open(cache, encoding="utf-8") as f:
                self.guid_to_path = json.load(f)
        else:
            self.guid_to_path = {}
            for dirpath, _, files in os.walk(ASSETS):
                for name in files:
                    if not name.endswith(".meta"):
                        continue
                    meta = os.path.join(dirpath, name)
                    with open(meta, encoding="utf-8", errors="replace") as f:
                        m = _GUID.search(f.read(4096))
                    if m:
                        rel = os.path.relpath(meta[:-5], ASSETS).replace("\\", "/")
                        self.guid_to_path[m.group(1)] = rel
            with open(cache, "w", encoding="utf-8") as f:
                json.dump(self.guid_to_path, f)
        self._docs = {}
        self._script_names = {}

    def path(self, guid):
        p = self.guid_to_path.get(guid)
        return os.path.join(ASSETS, p) if p else None

    def rel(self, guid):
        return self.guid_to_path.get(guid)

    def docs(self, guid):
        """{fileID: Doc} of the asset holding guid, parsed once."""
        if guid not in self._docs:
            p = self.path(guid)
            self._docs[guid] = unityyaml.load_docs(p) if p and os.path.exists(p) else {}
        return self._docs[guid]

    def script_name(self, guid):
        """The MonoBehaviour class behind a script guid: its file name, as Unity requires."""
        if guid not in self._script_names:
            p = self.rel(guid)
            self._script_names[guid] = os.path.splitext(os.path.basename(p))[0] if p else None
        return self._script_names[guid]


def project_path(*parts):
    return os.path.join(PROJECT, *parts)
