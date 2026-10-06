"""Regression checks for the two DAZ asset panes reported untranslated."""

from __future__ import annotations

import json
import gzip
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "source/tools"))
from build_installed_asset_terms import content_names, dsf_labels, make_phrases, translate


def read(relative: str):
    return json.loads((ROOT / relative).read_text(encoding="utf-8"))


class InstalledAssetTermsTests(unittest.TestCase):
    def test_asset_scan_skips_internal_data_and_support(self):
        with tempfile.TemporaryDirectory() as folder:
            library = Path(folder)
            for relative in ("data/internal.duf", "Runtime/Support/metadata.duf",
                             "People/Character.DUF", "Runtime/Libraries/Pose.dsa"):
                path = library / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            self.assertEqual(content_names(library), {"Character", "Pose"})

    def test_multiline_dsf_labels_and_existing_chinese_are_preserved(self):
        with tempfile.TemporaryDirectory() as folder:
            library = Path(folder)
            data = library / "data"
            data.mkdir()
            (data / "plain.dsf").write_bytes(b'{"label"\n :\n "Mouth Angle Left"}')
            (data / "packed.dsf").write_bytes(gzip.compress(b'{"label": "Upper Lip"}'))
            (data / "boundary.dsf").write_bytes(
                b'{"padding":"' + b'x' * (64 * 1024 - 15) + b'", "label": "Lower Lip"}')
            self.assertEqual(dsf_labels(library), {"Mouth Angle Left", "Upper Lip", "Lower Lip"})
        phrases = make_phrases({"Mouth": "口部", "Angle": "角度"})
        self.assertEqual(translate("嘴部 Mouth Angle", phrases, {}), "嘴部口部角度")

    def test_observed_content_and_morphs(self):
        terms = read("source/translations/dictionary_ui_zh.json")["translations"]
        expected = {
            "Basic Foundation Makeup Weight 09": "基础粉底妆权重 09",
            "Basic Foundation Remove Foundation": "清除基础粉底",
            "Fabrice G9 All MAT": "Fabrice G9 全身材质预设",
            "G9 Anime All Face 01": "G9 动漫全脸 01",
            "G9 Anime Blush 00": "G9 动漫腮红 00",
            "G9 Anime Eye Shadow - Intensity 1": "G9 动漫眼影—强度 1",
            "G9 Anime Eyebrow Color Black": "G9 动漫眉毛（黑色）",
            "Asymmetry Mouth Angle Left": "口部角度不对称（左）",
            "Asymmetry Mouth Mid Curve Right": "口部中段弧度不对称（右）",
            "Mouth Cavity Fit Back": "口腔后部适配",
            "Mouth Realism": "口部写实度",
            "Toon Teeth Canines Lower": "卡通下犬齿",
            "Asymmetry Lip Upper Thickness Right": "上唇厚度不对称（右）",
        }
        for source, target in expected.items():
            with self.subTest(source=source):
                self.assertEqual(terms.get(source), target)

    def test_installed_library_audit_has_no_natural_english_gaps(self):
        report = read("source/review/installed_asset_coverage.json")
        self.assertEqual(report["asset_names_still_english"], [])
        self.assertEqual(report["natural_properties_still_english"], [])
        self.assertEqual(report["ordinary_english_words_remaining"], {})
        self.assertGreaterEqual(report["asset_names"], 1000)
        self.assertGreaterEqual(report["dsf_labels"], 3000)

    def test_cms_titles_cover_scripts_and_versioned_assets(self):
        terms = read("source/translations/dictionary_ui_zh.json")["translations"]
        self.assertEqual(terms["Adjust Eye Rigging"], "调整眼部绑定")
        self.assertEqual(terms["Export Base Resolution OBJ"], "导出基础分辨率 OBJ")
        self.assertEqual(terms["Rocker Armbands"], "摇滚风臂环")
        self.assertNotIn("8. 1", terms["Genesis 8.1 Female Base MAT All Maps D"])
        for source, target in read("source/translations/supplement_cms_products.json").items():
            self.assertEqual(terms[source], target)
        self.assertEqual(read("source/review/cms_title_audit.json")["product_missing_exact"], [])


if __name__ == "__main__":
    unittest.main()
