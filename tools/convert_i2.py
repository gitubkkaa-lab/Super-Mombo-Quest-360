"""Converts the game's I2 Localization source (Resources/I2Languages.asset) to port/data/i2.json:

    {"languages": [{"name": ..., "code": ...}], "terms": {"term": {"type": n, "v": [one per language]}}}
"""

import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import unityyaml as u
from assetdb import ASSETS, PORT


def main():
    docs = u.parse_file(os.path.join(ASSETS, "Resources", "I2Languages.asset"))
    src = None
    for d in docs:
        s = d.data.get("mSource")
        if isinstance(s, dict):
            src = s
            break
    if src is None:
        raise SystemExit("no mSource in I2Languages.asset")
    langs = [{"name": l.get("Name"), "code": l.get("Code")} for l in src.get("mLanguages") or []]
    terms = {}
    for t in src.get("mTerms") or []:
        name = t.get("Term")
        if not name:
            continue
        values = [v if isinstance(v, str) else ("" if v is None else str(v)) for v in (t.get("Languages") or [])]
        terms[name] = {"type": int(u.num(t.get("TermType"))), "v": values}
    out = os.path.join(PORT, "data", "i2.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump({"languages": langs, "terms": terms}, f, ensure_ascii=False, separators=(",", ":"))
    print("%s: %d languages, %d terms" % (os.path.relpath(out, PORT), len(langs), len(terms)))


if __name__ == "__main__":
    main()
