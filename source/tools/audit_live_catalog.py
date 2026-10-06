"""Compare read-only DAZ view-model text with the reviewed display dictionary.

The input is emitted by the optional catalog probe in build/extraction. Asset
and product names are reported separately from built-in interface strings;
untranslated metadata is not proof that a Qt painting entry was missed.
"""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_CATALOG = ROOT / "build/extraction/catalog_probe.json"
DEFAULT_OUTPUT = ROOT / "source/review/live_catalog_audit.json"
DICTIONARY = ROOT / "source/translations/dictionary_ui_zh.json"
IDENTITIES = ROOT / "source/review/identity_terms.json"
TAXONOMY_ROOTS = {"Follower", "Preset", "Prop", "Modifier", "Script", "Actor"}


def has_cjk(value: str) -> bool:
    return any("\u3400" <= char <= "\u9fff" for char in value)


def taxonomy_covered(value: str, translations: dict[str, str]) -> bool:
    parts = value.split("/")
    return 2 <= len(parts) <= 8 and parts[0] in TAXONOMY_ROOTS and all(
        part in translations for part in parts
    )


def dynamic_action_covered(value: str) -> bool:
    return (value.startswith("Undo Load: ") and len(value) <= 267) or bool(
        re.fullmatch(r"(?:\d+|.+\.duf)", value, flags=re.IGNORECASE)
    )


def audit(catalog_path: Path, output_path: Path) -> dict:
    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
    translations = json.loads(DICTIONARY.read_text(encoding="utf-8"))["translations"]
    identities = set(json.loads(IDENTITIES.read_text(encoding="utf-8")))
    views = []
    for view in catalog.get("views", []):
        values = sorted(set(view.get("values", [])))
        missing = [value for value in values
                   if value not in translations and value not in identities
                   and not taxonomy_covered(value, translations) and not has_cjk(value)]
        if not missing:
            continue
        views.append({
            "class": view["class"],
            "object": view["object"],
            "model": view["model"],
            "visible_when_captured": view["visible"],
            "scanned": len(values),
            "missing_exact": missing,
        })
    actions = sorted(set(value for value in catalog.get("actions", [])
                         if value not in translations and value not in identities
                         and not dynamic_action_covered(value) and not has_cjk(value)))
    result = {
        "scope": "Read-only live Qt model snapshot; includes third-party asset/product names. Exact dictionary coverage only.",
        "source": str(catalog_path),
        "views": views,
        "actions_missing_exact": actions,
    }
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, default=DEFAULT_CATALOG)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    result = audit(args.catalog, args.output)
    print(json.dumps({
        "views_with_missing": len(result["views"]),
        "missing_by_view": {v["object"]: len(v["missing_exact"]) for v in result["views"]},
        "actions_missing_exact": len(result["actions_missing_exact"]),
        "report": str(args.output),
    }, ensure_ascii=False))


if __name__ == "__main__":
    main()
