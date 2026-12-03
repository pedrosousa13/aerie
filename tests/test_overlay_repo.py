"""The overlay in this repo: what it holds, and that its GN files name files that exist."""

import unittest
from pathlib import Path

from aerie_build import overlay

REPO = Path(__file__).resolve().parents[1]


class RepoOverlayTest(unittest.TestCase):
    def test_repo_overlay_has_no_build_artifacts_and_only_adds_aerie_paths(self):
        files = overlay.collect(overlay.overlay_root(REPO))
        self.assertTrue(files, "the repo overlay is empty")
        for rel in files:
            self.assertTrue(rel.startswith(("components/aerie_adblock/", "third_party/filter_lists/",
                                            "chrome/browser/aerie_adblock/", "chrome/browser/aerie_download/",
                                            "chrome/app/aerie_services_strings.grdp", "chrome/app/aerie_workspace_extensions_strings.grdp",
                                            "extensions/browser/aerie_workspace_extensions.",
                                            "chrome/browser/ui/views/aerie_adblock/",
                                            "chrome/browser/ui/webui/aerie_guard_settings/", "chrome/browser/ui/webui/aerie_guard/",
                                            "chrome/browser/resources/settings/aerie_guard_page/",
                                            "chrome/browser/resources/settings/aerie_crash_reports_page/",
                                            "chrome/browser/ui/webui/aerie_crash_reports/", "components/aerie_crash_reports/",
                                            "chrome/browser/resources/aerie_guard/",
                                            "chrome/browser/ui/webui/aerie_onboarding/", "components/aerie_onboarding/", "components/aerie_import_sources/",
                                            "components/aerie_widevine/", "chrome/browser/aerie_widevine/",
                                            "chrome/test/aerie/", "components/aerie_fingerprint/", "components/aerie_gpu_info/", "components/aerie_screen/", "components/aerie_media_devices/", "components/aerie_keyboard_layout/", "components/aerie_text_metrics/", "components/aerie_webgl_readback/", "components/aerie_fonts/", "components/aerie_design_tokens/",
                                            "chrome/browser/resources/settings/appearance_page/aerie_motion_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_sleep_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_pinned_close_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_folder_rules_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_density_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_side_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_title_rules_",
                                            "chrome/browser/resources/settings/appearance_page/aerie_appearance_row.",
                                            "chrome/browser/ui/views/aerie_look/", "chrome/browser/ui/color/aerie/",
                                            "chrome/browser/ui/webui/aerie_appearance_settings/", "chrome/browser/ui/webui/aerie_title_rules/", "chrome/browser/ui/webui/aerie_arc_import/", "chrome/browser/resources/settings/people_page/aerie_arc_import_", "components/aerie_design_tokens/",
                                            "chrome/browser/resources/settings/appearance_page/aerie_archive_after_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_archive_keep_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_links_open_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_recent_tabs_row.",
                                            "chrome/browser/resources/settings/appearance_page/aerie_preview_card_row.",
                                            "content/public/browser/aerie_created_window_info.h",
                                            "components/aerie_tab_model/", "chrome/browser/aerie_tab_model/", "components/aerie_workspaces/", "chrome/browser/ui/webui/aerie_workspace_test/", "content/public/browser/aerie_workspace_partition.h", "content/public/browser/aerie_workspace_permission_key.h", "chrome/browser/aerie_network/", "chrome/browser/aerie_picture_in_picture/", "services/network/aerie/", "components/aerie_alpha_notice/",
                                            "components/aerie_sidebar/", "chrome/browser/ui/views/aerie_sidebar/",
                                            "components/aerie_frame/", "chrome/browser/ui/views/aerie_frame/",
                                            "tools/metrics/histograms/metadata/aerie/",
                                            "third_party/rust/chromium_crates_io/patches/")), rel)
            self.assertNotIn("/target/", rel)

    def test_every_gn_source_in_the_component_exists_in_the_overlay(self):
        import re
        files = overlay.collect(overlay.overlay_root(REPO))
        for gn in ("components/aerie_adblock/BUILD.gn", "components/aerie_adblock/browser/BUILD.gn",
                   "chrome/browser/aerie_adblock/BUILD.gn", "chrome/browser/ui/views/aerie_adblock/BUILD.gn",
                   "chrome/browser/ui/webui/aerie_guard_settings/BUILD.gn",
                   "components/aerie_widevine/BUILD.gn", "chrome/browser/aerie_widevine/BUILD.gn",
                   "components/aerie_design_tokens/BUILD.gn",
                   "components/aerie_tab_model/BUILD.gn", "chrome/browser/aerie_tab_model/BUILD.gn",
                   "components/aerie_workspaces/BUILD.gn", "chrome/browser/ui/webui/aerie_workspace_test/BUILD.gn",
                   "components/aerie_sidebar/BUILD.gn", "chrome/browser/aerie_network/BUILD.gn",
                   "chrome/browser/aerie_download/BUILD.gn",
                   "services/network/aerie/BUILD.gn"):
            base = gn.rsplit("/", 1)[0]
            text = (overlay.overlay_root(REPO) / gn).read_text()
            for name in re.findall(r'"([A-Za-z0-9_./-]+\.(?:cc|h|rs|py|json|grd))"', text):
                if name.startswith(("//", "grit/")):  # labels, and files grit generates
                    continue
                if name == "buildflags.h":  # generated by buildflag_header
                    continue
                self.assertIn(f"{base}/{name}", files, f"{gn} lists {name}, which is not in the overlay")


class GnLabelPatternTest(unittest.TestCase):
    def test_no_double_star_in_any_label_pattern(self):
        # In GN, "//dir/*" already means dir and every subdirectory. "**" is an
        # error ("'*' must match full directories") that stops gn gen.
        import re
        for gn in overlay.overlay_root(REPO).rglob("BUILD.gn"):
            for number, line in enumerate(gn.read_text().splitlines(), 1):
                code = line.split("#", 1)[0]
                for label in re.findall(r'"([^"]*\*\*[^"]*)"', code):
                    self.fail(f"{gn}:{number}: label pattern {label!r} uses '**'; use '/*'")

    def test_the_check_would_catch_it(self):
        import re
        self.assertTrue(re.findall(r'"([^"]*\*\*[^"]*)"', '"//components/aerie_adblock/**",'))

    def test_visibility_patterns_cover_the_subdirectories_that_use_them(self):
        text = (overlay.overlay_root(REPO) / "components/aerie_adblock/BUILD.gn").read_text()
        self.assertIn('"//components/aerie_adblock/*",', text)


class BrowserTargetDepsTest(unittest.TestCase):
    def test_headers_the_hook_exposes_come_from_public_deps(self):
        import re
        root = overlay.overlay_root(REPO) / "components/aerie_adblock/browser"
        gn = (root / "BUILD.gn").read_text()
        block = gn[gn.index('source_set("browser")'):gn.index('source_set("classified_request")')]
        public = re.search(r"public_deps = \[(.*?)\]", block, re.S).group(1)
        for needed in (":service", "//content/public/browser", "//services/network/public/cpp"):
            self.assertIn(f'"{needed}"', public)
        # What the public header includes, and the part's .cc (in another target) includes.
        hook_h = (root / "aerie_adblock_hook.h").read_text()
        self.assertIn("filter_engine_service.h", hook_h)
        self.assertIn("content/public/browser/content_browser_client.h", hook_h)
        self.assertIn("services/network/public/cpp/url_loader_factory_builder.h", hook_h)


class HistogramsTest(unittest.TestCase):
    def test_every_aerie_histogram_in_the_code_has_an_xml_entry_and_the_bench_names_match(self):
        import re
        root = overlay.overlay_root(REPO)
        used = set()
        for path in root.rglob("*.cc"):
            used |= set(re.findall(r'"(Aerie\.[A-Za-z.]+)"', path.read_text()))
        xml = (root / "tools/metrics/histograms/metadata/aerie/histograms.xml").read_text()
        declared = set(re.findall(r'<histogram name="([^"]+)"', xml))
        self.assertEqual(used, declared)
        self.assertEqual(sorted(declared), re.findall(r'<histogram name="([^"]+)"', xml), "keep histograms.xml sorted")
        gni = (REPO / "patches/adblock/0005-list-aerie-histograms.patch").read_text()
        self.assertIn("histograms/metadata/aerie/histograms.xml", gni)
        bench = "".join(p.read_text() for p in sorted((REPO / "tools/aerie_bench/checks").glob("*.py")))
        for name in used:
            self.assertIn(name, bench, f"the Bench check does not know {name}")


if __name__ == "__main__":
    unittest.main()
