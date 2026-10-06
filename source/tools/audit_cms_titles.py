"""Read DAZ CMS content titles without changing its database or asset files.

The CMS filename column is the source of many Content Library card titles,
including .djl shortcuts and cards outside My DAZ 3D Library. This audit is
kept separate from file-stem scanning so coverage reports reflect both paths.
"""

from __future__ import annotations

import csv
import io
import json
import re
import subprocess
import argparse
from collections import Counter
from pathlib import Path

from build_installed_asset_terms import GLOSSARY, IDENTITIES, make_phrases, translate, has_chinese, write

ROOT = Path(__file__).resolve().parents[2]
PSQL = Path(r"C:\Program Files\DAZ 3D\PostgreSQL CMS\bin\psql.exe")
DICTIONARY = ROOT / "source/translations/dictionary_ui_zh.json"
OUTPUT = ROOT / "source/review/cms_title_audit.json"
GENERATED = ROOT / "source/translations/supplement_cms_content.json"
EXTENSIONS = {".duf", ".dsa", ".dse", ".dsx", ".dsb", ".ds", ".djl", ".pz2", ".cr2", ".pp2", ".mc6", ".fc2", ".lt2", ".cm2", ".hd2"}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate", action="store_true", help="write Chinese proposals for CMS card titles")
    args = parser.parse_args()
    if not PSQL.is_file():
        raise SystemExit("DAZ PostgreSQL CMS psql.exe is unavailable")
    # DAZ marks some visible .djl shortcuts and bundled .dse scripts as not
    # installed/user-facing, so those flags are not reliable display filters.
    sql = ("COPY (SELECT DISTINCT filename::text, path::text FROM dzcontent.content) "
           "TO STDOUT WITH (FORMAT CSV)")
    result = subprocess.run([str(PSQL), "-h", "localhost", "-p", "17237", "-U", "dzcms",
                             "-d", "Content", "-c", sql], capture_output=True, text=True,
                            encoding="utf-8", check=True)
    names: dict[str, list[str]] = {}
    for filename, path in csv.reader(io.StringIO(result.stdout)):
        stem, ext = Path(filename).stem, Path(filename).suffix.lower()
        if ext in EXTENSIONS and stem and re.search(r"[A-Za-z]", stem):
            names.setdefault(stem, []).append(path)
    translations = json.loads(DICTIONARY.read_text(encoding="utf-8"))["translations"]
    previous = json.loads(GENERATED.read_text(encoding="utf-8")) if GENERATED.exists() else {}
    if args.generate:
        # The generated file must not suppress itself on the second run.
        for key, value in previous.items():
            if translations.get(key) == value:
                translations.pop(key)
    glossary = json.loads(GLOSSARY.read_text(encoding="utf-8"))
    identities = {word.casefold() for word in json.loads(IDENTITIES.read_text(encoding="utf-8"))}
    phrases = make_phrases(glossary)
    unknown: Counter[str] = Counter()
    missing = {}
    for name, paths in sorted(names.items()):
        if name in translations or has_chinese(name):
            continue
        proposal = translate(name, phrases, unknown)
        missing[name] = {"proposal": proposal, "paths": sorted(set(paths))[:3],
                         "has_chinese": has_chinese(proposal)}
    report = {"cms_titles": len(names), "missing_exact": len(missing),
              "candidates_with_chinese": sum(v["has_chinese"] for v in missing.values()),
              "unknown_words": {k: v for k, v in unknown.most_common() if k.casefold() not in identities},
              "missing": missing}
    products = subprocess.run(
        [str(PSQL), "-h", "localhost", "-p", "17237", "-U", "dzcms", "-d", "Content",
         "-Atc", "SELECT DISTINCT name::text FROM dzcontent.product ORDER BY 1"],
        capture_output=True, text=True, encoding="utf-8", check=True).stdout.splitlines()
    report["product_titles"] = len(products)
    report["product_missing_exact"] = [name for name in products
                                       if name not in translations and name != "Level 19"]
    write(OUTPUT, report)
    if args.generate:
        generated = {name: item["proposal"] for name, item in missing.items()
                     if item["has_chinese"] and not name.lower().endswith(".duf")}
        # Specific UI-facing titles beat mechanical word composition.
        generated.update({
            "Adjust Eye Rigging": "调整眼部绑定",
            "Export Base Resolution OBJ": "导出基础分辨率 OBJ",
            "RENDER SETTINGS Dragon Slayer": "渲染设置：屠龙者",
            "Rocker Armbands": "摇滚风臂环",
            "Shaded Haven": "荫蔽居所",
        })
        write(GENERATED, generated)
        print(json.dumps({"generated": len(generated)}, ensure_ascii=False))
    print(json.dumps({k: report[k] for k in ("cms_titles", "missing_exact", "candidates_with_chinese",
                                               "product_titles", "product_missing_exact")},
                     ensure_ascii=False))


if __name__ == "__main__":
    main()
