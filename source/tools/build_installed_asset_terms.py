"""Create reviewed-scope dictionaries from locally installed DAZ asset labels.

This reads only the asset library. File stems are what Content Library cards
usually display; DSF channel labels are what modifier/property panes display.
Internal underscore-based modifier IDs are deliberately left unchanged.
"""

from __future__ import annotations

import argparse
import collections
import gzip
import json
import os
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_LIBRARY = Path(r"C:\Users\Public\Documents\My DAZ 3D Library")
GLOSSARY = ROOT / "source/translations/installed_asset_glossary.json"
TRANSLATIONS = ROOT / "source/translations"
ASSET_OUTPUT = ROOT / "source/translations/supplement_installed_content.json"
PROPERTY_OUTPUT = ROOT / "source/translations/supplement_installed_properties.json"
REPORT_OUTPUT = ROOT / "source/review/installed_asset_coverage.json"
IDENTITIES = ROOT / "source/review/installed_asset_identities.json"
LABEL = re.compile(rb'"label"\s*:\s*"((?:\\.|[^"\\])*)"')
TOKEN = re.compile(r"[A-Za-z][A-Za-z0-9]*|[0-9]+[A-Za-z]+|[0-9]+|[\u3400-\u9fff]+|[^\w\s]", re.UNICODE)
CONTENT_EXTENSIONS = {".duf", ".dsa", ".dse", ".dsx", ".dsb", ".ds"}
SIDE = {"Left": "（左）", "Right": "（右）"}


def write(path: Path, entries: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(entries, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def has_chinese(text: str) -> bool:
    return bool(re.search(r"[\u3400-\u9fff]", text))


def words(text: str) -> list[str]:
    return TOKEN.findall(text)


def make_phrases(glossary: dict[str, str]) -> dict[str, list[tuple[tuple[str, ...], str]]]:
    phrases: dict[str, list[tuple[tuple[str, ...], str]]] = collections.defaultdict(list)
    for source, target in glossary.items():
        parts = tuple(part.casefold() for part in words(source))
        if not parts:
            continue
        phrases[parts[0]].append((parts, target))
    for group in phrases.values():
        group.sort(key=lambda item: len(item[0]), reverse=True)
    return phrases


def compound(token: str, phrases: dict) -> str | None:
    pose = re.fullmatch(r"(Crouch|Flight|Jump|Kneel|Lean|Run|Sit|Stand|Walk)([A-D])", token)
    if pose:
        action = {"Crouch": "蹲姿", "Flight": "飞行", "Jump": "跳跃", "Kneel": "跪姿",
                  "Lean": "倚靠", "Run": "跑步", "Sit": "坐姿", "Stand": "站姿", "Walk": "步行"}
        return action[pose[1]] + " " + pose[2]
    prefix = "DAZ " if token.startswith("dz") else ""
    text = token[2:] if prefix else token
    parts = re.sub(r"(?<=[a-z])(?=[A-Z])", " ", text).split()
    if len(parts) < 2 and not prefix:
        return None
    translated = []
    for part in parts:
        options = phrases.get(part.casefold(), ())
        single = next((target for keys, target in options if keys == (part.casefold(),)), None)
        if single is None:
            return None
        translated.append(single)
    return prefix + "".join(translated)


def translate(source: str, phrases: dict, unknown: collections.Counter) -> str:
    side = ""
    asymmetry = False
    original = source
    if source.startswith("Asymmetry "):
        source = source[len("Asymmetry "):]
        asymmetry = True
    if source.endswith((" Left", " Right")):
        source, direction = source.rsplit(" ", 1)
        side = SIDE[direction]
    parts = words(source)
    output: list[str] = []
    index = 0
    while index < len(parts):
        token = parts[index]
        candidates = phrases.get(token.casefold(), ())
        matched = next(((keys, target) for keys, target in candidates
                        if tuple(part.casefold() for part in parts[index:index + len(keys)]) == keys), None)
        if matched:
            keys, target = matched
            output.append(target)
            index += len(keys)
        else:
            converted = compound(token, phrases)
            output.append(converted or token)
            if (not converted and re.fullmatch(r"[A-Za-z][A-Za-z0-9]*", token)
                    and not re.fullmatch(r"(?:G[0-9]+[A-Z]?|HD[0-9]*|[A-Z]{1,5}|[A-Z][a-z]+[0-9]+)", token)):
                unknown[token] += 1
            index += 1
    result = " ".join(output)
    result = re.sub(r"(?<=[\u3400-\u9fff]) (?=[\u3400-\u9fff])", "", result)
    result = re.sub(r"\s+([,.!?:;])", r"\1", result)
    result = re.sub(r"(?<=\d)\.\s+(?=\d)", ".", result)
    result = re.sub(r"([(/])\s+", r"\1", result)
    result = re.sub(r"\s+([)/])", r"\1", result)
    if original.startswith("Proportion ") and result.startswith("比例"):
        result = result[len("比例"):] + "比例"
    if asymmetry:
        result += "不对称"
    return result + side if result else original


def dsf_labels(library: Path) -> set[str]:
    labels: set[str] = set()
    data = library / "data"
    if not data.is_dir():
        return labels
    for path in data.rglob("*.dsf"):
        try:
            with path.open("rb") as input_file:
                compressed = input_file.read(2) == b"\x1f\x8b"
            opener = gzip.open if compressed else open
            with opener(path, "rb") as input_file:
                tail = b""
                while True:
                    block = input_file.read(64 * 1024)
                    if not block:
                        break
                    # A DSF can be one huge JSON line. Fixed-size reads bound
                    # memory and also handle a label split across read blocks.
                    chunk = tail + block
                    for match in LABEL.finditer(chunk):
                        try:
                            value = json.loads(b'"' + match.group(1) + b'"')
                        except (UnicodeDecodeError, json.JSONDecodeError):
                            continue
                        if value and re.search(r"[A-Za-z]", value):
                            labels.add(value)
                    tail = chunk[-4096:]
        except (OSError, EOFError):
            continue
    return labels


def content_names(library: Path) -> set[str]:
    names: set[str] = set()
    for directory, subdirs, files in os.walk(library):
        parts = Path(directory).relative_to(library).parts
        if not parts:
            subdirs[:] = [name for name in subdirs if name.casefold() != "data"]
        elif len(parts) == 1 and parts[0].casefold() == "runtime":
            subdirs[:] = [name for name in subdirs if name.casefold() != "support"]
        for filename in files:
            if Path(filename).suffix.casefold() in CONTENT_EXTENSIONS:
                names.add(Path(filename).stem)
    return names


def untranslated_words(entries: dict[str, str], identities: set[str]) -> dict[str, list[str]]:
    """Find ordinary English words surviving in the finished displayed text."""
    pending: dict[str, list[str]] = collections.defaultdict(list)
    for source, target in entries.items():
        source_words = {part.casefold() for part in words(source)}
        for token in words(target):
            if (not re.fullmatch(r"[A-Za-z][A-Za-z0-9]*", token)
                    or token.casefold() not in source_words
                    or token.casefold() in identities
                    or re.fullmatch(r"(?:G[0-9]+[A-Z]?|HD[0-9]*|[A-Z0-9]{1,5})", token)):
                continue
            if source not in pending[token]:
                pending[token].append(source)
    return {token: sources[:5] for token, sources in sorted(pending.items())}


def previously_reviewed_keys() -> set[str]:
    """Use source dictionaries, never the generated aggregate, to avoid a loop.

    Re-reading dictionary_ui_zh.json here would cause the second generation to
    omit every term generated on the first run.
    """
    keys = set(json.loads((TRANSLATIONS / "daz_terms.json").read_text(encoding="utf-8")))
    for path in TRANSLATIONS.glob("supplement_*.json"):
        if path in {ASSET_OUTPUT, PROPERTY_OUTPUT}:
            continue
        keys.update(json.loads(path.read_text(encoding="utf-8")))
    for line in (TRANSLATIONS / "panel_terms.txt").read_text(encoding="utf-8").splitlines():
        if " = " in line and not line.startswith("#"):
            keys.add(line.split(" = ", 1)[0])
    return keys


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", type=Path, default=DEFAULT_LIBRARY)
    args = parser.parse_args()
    if not args.library.is_dir():
        parser.error(f"DAZ asset library not found: {args.library}")
    glossary = json.loads(GLOSSARY.read_text(encoding="utf-8"))
    identities = {word.casefold() for word in json.loads(IDENTITIES.read_text(encoding="utf-8"))}
    phrases = make_phrases(glossary)
    reviewed = previously_reviewed_keys()
    unknown: collections.Counter = collections.Counter()
    names = content_names(args.library)
    labels = dsf_labels(args.library)
    content_candidates = {name: translate(name, phrases, unknown) for name in sorted(names)
                          if name not in reviewed}
    property_candidates = {label: translate(label, phrases, unknown) for label in sorted(labels)
                           if label not in reviewed and "_" not in label and " " in label}
    content = {key: value for key, value in content_candidates.items() if has_chinese(value)}
    properties = {key: value for key, value in property_candidates.items() if has_chinese(value)}
    # These are appearance controls; keep natural Chinese rather than a bare
    # concatenation of translated glossary words.
    properties.update({
        "Asymmetry Mouth Angle Left": "口部角度不对称（左）",
        "Asymmetry Mouth Angle Right": "口部角度不对称（右）",
        "Asymmetry Mouth Mid Curve Left": "口部中段弧度不对称（左）",
        "Asymmetry Mouth Mid Curve Right": "口部中段弧度不对称（右）",
        "Mouth Cavity Fit Back": "口腔后部适配",
        "Mouth Cavity Fit Front": "口腔前部适配",
        "Mouth Realism": "口部写实度",
        "Toon Teeth Canines Lower": "卡通下犬齿",
        "Toon Teeth Canines Upper": "卡通上犬齿",
        "Asymmetry Lip Lower Thickness Left": "下唇厚度不对称（左）",
        "Asymmetry Lip Lower Thickness Right": "下唇厚度不对称（右）",
        "Asymmetry Lip Upper Thickness Left": "上唇厚度不对称（左）",
        "Asymmetry Lip Upper Thickness Right": "上唇厚度不对称（右）",
    })
    content.update({
        "Basic Foundation Makeup Weight 09": "基础粉底妆权重 09",
        "Basic Foundation Makeup Weight 10 Heavy": "基础粉底妆权重 10：浓重",
        "Basic Foundation Remove Foundation": "清除基础粉底",
        "G9 Anime All Face 01": "G9 动漫全脸 01",
        "G9 Anime Blush 00": "G9 动漫腮红 00",
        "G9 Anime Eye Shadow - Intensity 1": "G9 动漫眼影—强度 1",
        "G9 Anime Eye Socket !Default": "G9 动漫眼窝：默认",
        "Choose an Environment": "选择环境",
        "DHDRI Streets of the Med": "DHDRI 地中海街道",
        "G9 Anime Base 05 Wassup": "G9 动漫基础姿势 05：打招呼",
        "G9 Anime Base 10 C'mon Man": "G9 动漫基础姿势 10：加油，兄弟",
    })
    for name in names:
        eyebrow = re.fullmatch(r"(G9 Anime) Eyebrow Color ([A-Za-z]+)", name)
        if eyebrow and name in content:
            color = translate(eyebrow[2], phrases, unknown)
            content[name] = f"G9 动漫眉毛（{color}）"
        eye_shadow = re.fullmatch(r"G9 Anime Eye Shadow - Intensity ([1-9][0-9]*)", name)
        if eye_shadow and name in content:
            content[name] = f"G9 动漫眼影—强度 {eye_shadow[1]}"
        all_mat = re.fullmatch(r"G9 Anime All MAT (Feminine|Masculine)", name)
        if all_mat and name in content:
            gender = "女性" if all_mat[1] == "Feminine" else "男性"
            content[name] = f"G9 动漫{gender}全身材质预设"
    properties["Is Normal Texture"] = "是否为法线纹理"
    write(ASSET_OUTPUT, content)
    write(PROPERTY_OUTPUT, properties)
    write(REPORT_OUTPUT, {
        "scope": "Installed asset file stems and natural DSF property labels; internal modifier IDs excluded.",
        "asset_names": len(names),
        "asset_names_added": len(content),
        "dsf_labels": len(labels),
        "natural_property_labels_added": len(properties),
        "internal_property_ids_excluded": sum("_" in label for label in labels),
        "asset_names_still_english": sorted(set(content_candidates) - set(content)),
        "natural_properties_still_english": sorted(set(property_candidates) - set(properties)),
        "ordinary_english_words_remaining": untranslated_words({**content, **properties}, identities),
        "unknown_words_for_review": dict(unknown.most_common()),
    })
    print(f"content={len(content)} properties={len(properties)} unknown_words={len(unknown)}")


if __name__ == "__main__":
    main()
