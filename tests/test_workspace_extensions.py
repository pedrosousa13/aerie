"""Allow in all Workspaces (issue #347, ADR 0006 decision D3, threat model M-D1): source facts the C++ tests cannot see.

The behaviour is in the unit tests (policy table) and the browser test (content script, webRequest and
injection, in two Workspaces). These tests pin what they cannot: who may write the setting, where the
policy is applied, and that the strings are grd messages.
"""

import re
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
PATCHES = REPO / "patches" / "workspaces"
OVERLAY = REPO / "overlay"
GRDP = OVERLAY / "chrome/app/aerie_workspace_extensions_strings.grdp"
SERIES = (REPO / "patches/series").read_text(encoding="utf-8").splitlines()

PROCESS_PATCH = PATCHES / "0009-keep-an-extension-out-of-a-workspace-process.patch"
REQUESTS_PATCH = PATCHES / "0010-hide-workspace-requests-from-extensions-not-allowed.patch"
API_PATCH = PATCHES / "0011-add-the-allow-in-all-workspaces-setting-to-developer-private.patch"
UI_PATCH = PATCHES / "0012-add-the-allow-in-all-workspaces-toggle-to-extension-details.patch"
ALL_PATCHES = (PROCESS_PATCH, REQUESTS_PATCH, API_PATCH, UI_PATCH)

HELPER = OVERLAY / "extensions/browser/aerie_workspace_extensions.cc"
POLICY = OVERLAY / "components/aerie_workspaces/extension_policy.cc"


def added_lines(path: Path) -> str:
    return "\n".join(
        line[1:] for line in path.read_text(encoding="utf-8").splitlines() if line.startswith("+") and not line.startswith("+++")
    )


def hunk_for(path: Path, filename: str) -> str:
    """The added lines of the one file `filename` in a patch."""
    text = path.read_text(encoding="utf-8")
    parts = re.split(r"^--- a/", text, flags=re.M)[1:]
    for part in parts:
        if part.startswith(filename + "\n"):
            return "\n".join(l[1:] for l in part.splitlines() if l.startswith("+") and not l.startswith("+++"))
    raise AssertionError(f"{filename} is not in {path.name}")


class SeriesTest(unittest.TestCase):
    def test_the_patches_are_in_the_series_in_order_after_the_workspace_patches(self):
        names = [f"workspaces/{p.name}" for p in ALL_PATCHES]
        for name in names:
            self.assertIn(name, SERIES)
        indexes = [SERIES.index(name) for name in names]
        self.assertEqual(indexes, sorted(indexes))
        self.assertGreater(indexes[0], SERIES.index("workspaces/0008-keep-a-blank-workspace-tab-in-its-partition.patch"))


class DefaultOffTest(unittest.TestCase):
    def test_an_extension_with_no_key_is_not_allowed(self):
        text = HELPER.read_text(encoding="utf-8")
        body = re.search(r"bool IsAllowedInAllWorkspaces\(.*?\n\}", text, re.S).group(0)
        # false unless the key is there and true
        self.assertIn("bool allowed = false;", body)
        self.assertRegex(body, r"ReadPrefAsBoolean\([^;]*&allowed\)\s*&&\s*allowed;")

    def test_turning_it_off_removes_the_key(self):
        text = HELPER.read_text(encoding="utf-8")
        body = re.search(r"void SetAllowedInAllWorkspaces\(.*?\n\}", text, re.S).group(0)
        self.assertIn("std::nullopt", body)

    def test_the_policy_denies_a_workspace_unless_allowed_and_valid(self):
        text = POLICY.read_text(encoding="utf-8")
        body = re.search(r"bool ExtensionMayRunInWorkspace\(.*?\n\}", text, re.S).group(0)
        self.assertIn("if (!workspace)", body)
        self.assertIn("is_component", body)
        self.assertIn("allowed_in_all_workspaces && IsValidWorkspaceId(*workspace)", body)

    def test_a_workspace_partition_with_a_bad_name_is_still_a_workspace(self):
        text = POLICY.read_text(encoding="utf-8")
        body = re.search(r"WorkspaceOfPartition\(.*?\n\}", text, re.S).group(0)
        self.assertNotIn("IsValidWorkspaceId", body)
        self.assertNotIn("WorkspaceIdOf", body)


class WriterTest(unittest.TestCase):
    """A web page or another extension cannot write the setting."""

    def test_the_prefs_helper_is_called_from_one_place(self):
        callers = []
        for path in OVERLAY.rglob("*"):
            if path.suffix in (".cc", ".h") and "test" not in path.name:
                if "SetAllowedInAllWorkspaces(" in path.read_text(encoding="utf-8"):
                    callers.append(path.name)
        for path in (REPO / "patches").rglob("*.patch"):
            if "SetAllowedInAllWorkspaces(" in added_lines(path):
                callers.append(path.name)
        self.assertCountEqual(
            callers, ["aerie_workspace_extensions.h", "aerie_workspace_extensions.cc", API_PATCH.name]
        )

    def test_the_pref_key_is_written_in_one_function(self):
        text = HELPER.read_text(encoding="utf-8")
        self.assertEqual(text.count("UpdateExtensionPref("), 1)

    def test_the_handler_needs_the_extensions_page(self):
        body = hunk_for(API_PATCH, "chrome/browser/extensions/api/developer_private/developer_private_functions.cc")
        webui_check = body.index("source_context_type() != mojom::ContextType::kWebUi")
        error = body.index("kWorkspacesAccessWebUiOnlyError", webui_check)
        write = body.index("aerie_workspaces_access::SetAllowedInAllWorkspaces(")
        # the page check, and its refusal, come before the write
        self.assertLess(webui_check, write)
        self.assertLess(error, write)
        self.assertIn("return RespondNow(Error(kWorkspacesAccessWebUiOnlyError))", body)

    def test_the_handler_does_not_accept_a_user_gesture_in_place_of_the_page(self):
        body = hunk_for(API_PATCH, "chrome/browser/extensions/api/developer_private/developer_private_functions.cc")
        self.assertNotIn("user_gesture()", body)

    def test_a_change_reloads_the_extension_so_every_process_learns_it(self):
        body = hunk_for(API_PATCH, "chrome/browser/extensions/api/developer_private/developer_private_functions.cc")
        self.assertIn("ReloadExtension(update.extension_id)", body)


class WhereThePolicyAppliesTest(unittest.TestCase):
    def test_every_process_decision_of_the_startup_helper_uses_the_process_check(self):
        patch = PROCESS_PATCH.read_text(encoding="utf-8")
        # no site of the helper is left with the context-only check
        removed = [l for l in patch.splitlines() if l.startswith("-") and "IsExtensionVisibleToContext" in l]
        added = [l for l in patch.splitlines() if l.startswith("+") and "IsExtensionVisibleToProcess(" in l]
        self.assertEqual(len(removed), 5)
        self.assertGreaterEqual(len(added), 6)
        self.assertIn("ExtensionMayRunInProcess(extension, process)", added_lines(PROCESS_PATCH))

    def test_webrequest_and_declarative_net_request_use_the_request_workspace(self):
        router = hunk_for(REQUESTS_PATCH, "extensions/browser/api/web_request/extension_web_request_event_router.cc")
        self.assertIn("ExtensionMayRunInWorkspace(", router)
        self.assertIn("request.aerie_workspace", router)
        self.assertIn("return false;", router)
        dnr = hunk_for(REQUESTS_PATCH, "extensions/browser/api/declarative_net_request/ruleset_manager.cc")
        self.assertIn("request.aerie_workspace", dnr)

    def test_a_request_gets_its_workspace_from_its_navigation_or_its_process(self):
        info = hunk_for(REQUESTS_PATCH, "extensions/browser/api/web_request/web_request_info.cc")
        self.assertIn("navigation_ui_data->aerie_workspace()", info)
        self.assertIn("WorkspaceOfProcess(process)", info)
        ui_data = hunk_for(REQUESTS_PATCH, "extensions/browser/extension_navigation_ui_data.cc")
        self.assertIn("WorkspaceOfWebContents(web_contents)", ui_data)
        self.assertIn("copy->aerie_workspace_ = aerie_workspace_;", ui_data)

    def test_the_policy_component_does_not_depend_on_the_tab_model(self):
        gn = (OVERLAY / "components/aerie_workspaces/BUILD.gn").read_text(encoding="utf-8")
        block = re.search(r'source_set\("extension_policy"\) \{.*?\n\}', gn, re.S).group(0)
        self.assertNotIn("aerie_tab_model", block)
        block = re.search(r'source_set\("partition"\) \{.*?\n\}', gn, re.S).group(0)
        self.assertNotIn("aerie_tab_model", block)

    def test_the_policy_table_has_its_unit_tests(self):
        text = (OVERLAY / "components/aerie_workspaces/extension_policy_unittest.cc").read_text(encoding="utf-8")
        for name in (
            "ATabWithNoWorkspaceIsAlwaysAllowed",
            "AWorkspaceWithTheSettingOffIsDenied",
            "AWorkspaceWithTheSettingOnIsAllowed",
            "AComponentExtensionIsAlwaysAllowed",
            "AnInvalidWorkspaceIsDeniedEvenWithTheSettingOn",
        ):
            self.assertIn(name, text)


class StringsTest(unittest.TestCase):
    def messages(self):
        return {m.get("name"): m for m in ET.parse(GRDP).getroot().iter("message")}

    def test_every_message_has_a_description_and_text(self):
        for name, msg in self.messages().items():
            with self.subTest(name=name):
                self.assertTrue((msg.get("desc") or "").strip())
                self.assertTrue("".join(msg.itertext()).strip())

    def test_the_toggle_is_worded_allow_in_all_workspaces(self):
        msg = self.messages()["IDS_AERIE_EXTENSIONS_ITEM_ALLOW_IN_ALL_WORKSPACES"]
        self.assertEqual("".join(msg.itertext()).strip(), "Allow in all Workspaces")

    def test_no_upstream_product_name(self):
        text = GRDP.read_text(encoding="utf-8")
        for word in ("Chrome", "Chromium", "Helium"):
            self.assertNotRegex(text, rf"\b{word}\b")
        for path in ALL_PATCHES:
            for word in ("Chrome", "Chromium", "Helium"):
                # only the "chrome://extensions" scheme and chrome/ paths may appear, in lowercase
                self.assertNotRegex(added_lines(path), rf"\b{word}\b", path.name)

    def test_every_message_is_used_by_the_page_and_the_page_has_no_other_text(self):
        used = added_lines(UI_PATCH)
        for name in self.messages():
            self.assertIn(name, used)
        html = hunk_for(UI_PATCH, "chrome/browser/resources/extensions/detail_view.html.ts")
        self.assertIn("$i18n{itemAllowInAllWorkspaces}", html)
        self.assertIn("$i18n{workspacesInfoWarning}", html)

    def test_the_part_is_included_and_listed_in_the_gritdeps(self):
        text = UI_PATCH.read_text(encoding="utf-8")
        self.assertIn('<part file="aerie_workspace_extensions_strings.grdp" />', text)
        self.assertIn("chrome/app/aerie_workspace_extensions_strings.grdp", text)


class NoNewRequestTest(unittest.TestCase):
    def test_nothing_new_talks_to_a_server(self):
        files = [HELPER, POLICY, OVERLAY / "extensions/browser/aerie_workspace_extensions.h", GRDP]
        for path in files:
            self.assertNotRegex(path.read_text(encoding="utf-8"), r"https?://(?!www\.gnu|github\.com)", path.name)
        for path in ALL_PATCHES:
            urls = re.findall(r"https?://[^\s\"')]+", added_lines(path))
            self.assertEqual(urls, [], path.name)


if __name__ == "__main__":
    unittest.main()
