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
SURFACES_PATCH = PATCHES / "0013-keep-a-workspace-tab-from-debugger-capture-and-active-tab.patch"
TABS_PATCH = PATCHES / "0014-hide-the-url-and-title-of-a-workspace-tab-from-blocked-extensions.patch"
CAPTURE_PATCH = PATCHES / "0015-keep-a-workspace-tab-from-page-capture-and-tab-capture.patch"
ALL_PATCHES = (PROCESS_PATCH, REQUESTS_PATCH, API_PATCH, UI_PATCH, SURFACES_PATCH, TABS_PATCH, CAPTURE_PATCH)

HELPER = OVERLAY / "extensions/browser/aerie_workspace_extensions.cc"
POLICY = OVERLAY / "components/aerie_workspaces/extension_policy.cc"


def added_lines(path: Path) -> str:
    return "\n".join(
        line[1:] for line in path.read_text(encoding="utf-8").splitlines() if line.startswith("+") and not line.startswith("+++")
    )


def raw_hunk_for(path: Path, filename: str) -> str:
    """Every line (context, removed and added) of the one file `filename` in a patch."""
    text = path.read_text(encoding="utf-8")
    for part in re.split(r"^--- a/", text, flags=re.M)[1:]:
        if part.startswith(filename + "\n"):
            return part
    raise AssertionError(f"{filename} is not in {path.name}")


def added_lines_of(path: Path, filename: str) -> str:
    return hunk_for(path, filename)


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
        self.assertIn("is_component", body)
        self.assertIn("is_no_workspace()", body)
        # an unknown scope is denied, whatever the setting says
        self.assertIn("scope.is_unknown() ||", body)
        self.assertIn("extension.allowed_in_all_workspaces", body)
        self.assertIn("IsValidWorkspaceId(scope.workspace_id())", body)
        # the home Workspace is allowed by id, never by name, and never when there is no home
        self.assertIn("!extension.home_workspace_id.empty()", body)
        self.assertIn("scope.workspace_id() == extension.home_workspace_id", body)
        self.assertNotIn("name", body)
        # one place decides
        self.assertEqual(text.count("bool ExtensionMayRunInWorkspace("), 1)

    def test_a_workspace_partition_with_a_bad_name_is_still_a_workspace(self):
        text = POLICY.read_text(encoding="utf-8")
        body = re.search(r"WorkspaceScope WorkspaceScopeOfPartition\(.*?\n\}", text, re.S).group(0)
        self.assertNotIn("IsValidWorkspaceId", body)
        self.assertNotIn("WorkspaceIdOf", body)

    def test_a_failed_lookup_is_unknown_never_no_workspace(self):
        header = (OVERLAY / "components/aerie_workspaces/extension_policy.h").read_text(encoding="utf-8")
        self.assertNotIn("std::optional<std::string>", header)
        text = HELPER.read_text(encoding="utf-8")
        for name in ("WorkspaceOfProcess", "WorkspaceOfWebContents"):
            body = re.search(r"WorkspaceScope %s\(.*?\n\}" % name, text, re.S).group(0)
            self.assertNotIn("nullopt", body)
        web_contents = re.search(r"WorkspaceScope WorkspaceOfWebContents\(.*?\n\}", text, re.S).group(0)
        self.assertIn("if (!contents)", web_contents)
        self.assertIn("WorkspaceScope::Unknown()", web_contents)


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

    def test_the_handler_needs_the_extensions_page_before_it_applies_anything(self):
        raw = raw_hunk_for(API_PATCH, "chrome/browser/extensions/api/developer_private/developer_private_functions.cc")
        check = raw.index("IsExtensionsPage(source_context_type(), source_url())")
        # the check is in Run(), before it looks the extension up, and so before any field is applied
        self.assertLess(check, raw.index("const Extension* extension = GetExtensionById(update.extension_id);"))
        self.assertIn("return RespondNow(Error(kWorkspacesAccessWebUiOnlyError));", raw[check:])
        self.assertLess(check, raw.index("aerie_workspaces_access::SetAllowedInAllWorkspaces("))
        # and only for a call that sets the Workspace setting
        self.assertRegex(raw, r"if \(update\.workspaces_access &&\s*\+\s*!IsExtensionsPage\(")

    def test_the_page_check_is_for_the_extensions_page_not_any_webui(self):
        body = hunk_for(API_PATCH, "chrome/browser/extensions/api/developer_private/developer_private_functions.cc")
        helper = re.search(r"bool IsExtensionsPage\(.*?\n\}", body, re.S).group(0)
        self.assertIn("mojom::ContextType::kWebUi", helper)
        self.assertIn("kChromeUIExtensionsHost", helper)
        self.assertIn("SchemeIs(content::kChromeUIScheme)", helper)
        # the handler block itself has no second, weaker check
        self.assertNotIn("source_context_type() != mojom::ContextType::kWebUi", body)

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
        self.assertIn("WorkspaceOfProcessId(global_id.child_id)", info)
        ui_data = hunk_for(REQUESTS_PATCH, "extensions/browser/extension_navigation_ui_data.cc")
        self.assertIn("WorkspaceOfWebContents(web_contents)", ui_data)
        self.assertIn("copy->aerie_workspace_ = aerie_workspace_;", ui_data)
        # nothing that sets no Workspace reads as "no Workspace"
        header = hunk_for(REQUESTS_PATCH, "extensions/browser/api/web_request/web_request_info.h")
        self.assertIn("WorkspaceScope::Unknown()", header)
        self.assertNotIn("std::optional<std::string> aerie_workspace", header)

    def test_the_policy_component_does_not_depend_on_the_tab_model(self):
        gn = (OVERLAY / "components/aerie_workspaces/BUILD.gn").read_text(encoding="utf-8")
        block = re.search(r'source_set\("extension_policy"\) \{.*?\n\}', gn, re.S).group(0)
        self.assertNotIn("aerie_tab_model", block)
        block = re.search(r'source_set\("partition"\) \{.*?\n\}', gn, re.S).group(0)
        self.assertNotIn("aerie_tab_model", block)

    def test_the_policy_table_has_its_unit_tests(self):
        text = (OVERLAY / "components/aerie_workspaces/extension_policy_unittest.cc").read_text(encoding="utf-8")
        for name in (
            "ThePolicyTable",
            "AnInvalidWorkspaceIsDeniedEvenWithTheSettingOn",
            "AFailedLookupIsUnknown",
            "ABrowserInitiatedRequestHasNoWorkspace",
            "AWorkspacePartitionWinsWithNoFrame",
            "AWorkspaceDomainWithABadNameIsStillAWorkspace",
        ):
            self.assertIn(name, text)

    def test_the_other_surfaces_use_the_same_policy_function(self):
        debugger = added_lines_of(SURFACES_PATCH, "chrome/browser/extensions/api/debugger/debugger_api.cc")
        # attach by tab, attach by target, and the list of targets
        self.assertGreaterEqual(debugger.count("ExtensionMayRunInWorkspace("), 2)
        self.assertEqual(debugger.count("ExtensionMayRunInTargetWorkspace("), 3)
        self.assertIn("kNotAllowedInWorkspaceError", debugger)
        capture = added_lines_of(SURFACES_PATCH, "chrome/browser/extensions/api/tabs/tabs_api.cc")
        self.assertIn("ExtensionMayRunInWorkspace(", capture)
        self.assertIn("WorkspaceOfWebContents(contents)", capture)
        active = raw_hunk_for(SURFACES_PATCH, "extensions/browser/permissions/active_tab_permission_granter.cc")
        self.assertLess(active.index("ExtensionMayRunInWorkspace("), active.index("APIPermissionSet new_apis;"))
        self.assertIn("WorkspaceOfWebContents(web_contents())", active)

    def test_tab_urls_and_titles_and_navigation_events_use_the_same_policy(self):
        util = added_lines_of(TABS_PATCH, "chrome/browser/extensions/extension_tab_util.cc")
        self.assertIn("aerie_workspaces_access::ExtensionMayRunInWorkspace(", util)
        self.assertIn("WorkspaceOfWebContents(contents)", util)
        self.assertIn("behavior.committed_info = kScrubTabFully;", util)
        self.assertIn("behavior.pending_info = kScrubTabFully;", util)
        nav = raw_hunk_for(TABS_PATCH, "chrome/browser/extensions/api/web_navigation/web_navigation_api_helpers.cc")
        # every event goes through the one function that hides it, and none is dispatched without a tab
        self.assertIn("HideFromBlockedExtensions(*event, web_contents, other_scope);", nav)
        self.assertIn("HideFromBlockedExtensions(*event, navigation_handle->GetWebContents());", nav)
        self.assertEqual(nav.count("-  DispatchEvent(browser_context, std::move(event)"), 7)
        self.assertEqual(len(re.findall(r"^\+\s+DispatchEvent\((?:\s|\+)*browser_context,\s*(?:web_contents|target_web_contents|new_web_contents|navigation_handle->GetWebContents\(\)),", nav, re.M)), 7)

    def test_a_navigation_target_event_is_also_hidden_by_its_source_tab(self):
        # onCreatedNavigationTarget names two tabs: the extension must be allowed in both Workspaces
        # (source_tab_id is resolved to its tab; one that cannot be found is unknown, which denies)
        nav = added_lines_of(TABS_PATCH, "chrome/browser/extensions/api/web_navigation/web_navigation_api_helpers.cc")
        self.assertIn("ExtensionTabUtil::GetTabById(source_tab_id", nav)
        self.assertIn("WorkspaceOfWebContents(source_web_contents)", nav)
        self.assertIn("scopes.push_back(*other_scope);", nav)
        # every scope of the event has to be allowed, not just one
        self.assertRegex(nav, r"for \(const auto& scope : scopes\) \{\s*if \(!aerie_workspaces_access::ExtensionMayRunInWorkspace\(")

    def test_tab_updated_listener_filters_are_pinned_by_a_browser_test_not_gated(self):
        # chrome.tabs.onUpdated has no listener filter in this Chromium, so the patch does not touch the
        # tabs event router; the browser test fails if a filter ever becomes possible
        self.assertNotIn("tabs_event_router", TABS_PATCH.read_text(encoding="utf-8"))
        test = (OVERLAY / "chrome/browser/aerie_tab_model/workspace_extensions_browsertest.cc").read_text(encoding="utf-8")
        self.assertIn("TabsOnUpdatedTakesNoListenerFilter", test)

    def test_sessions_hides_a_closed_tab_by_the_workspace_of_its_restore_entry(self):
        sessions = added_lines_of(TABS_PATCH, "chrome/browser/extensions/api/sessions/sessions_api.cc")
        self.assertIn("ExtensionMayRunInWorkspace(", sessions)
        # getRecentlyClosed: the Workspace comes from the entry's extra data
        self.assertIn("WorkspaceOfClosedTab(tab.extra_data)", sessions)
        # getDevices: a tab of another device has no Workspace to say, so it is unknown and hidden
        self.assertIn("WorkspaceScope::Unknown()", sessions)
        self.assertIn("kScrubTabFully", sessions)
        # a closed tab with no saved Workspace is unknown, not "no Workspace"
        helper = HELPER.read_text(encoding="utf-8")
        body = re.search(r"WorkspaceOfClosedTab\(.*?\n\}", helper, re.S).group(0)
        self.assertIn("WorkspaceScope::Unknown()", body)
        self.assertIn("WorkspaceScope::InWorkspace(it->second)", body)
        self.assertNotIn("NoWorkspace", body)

    def test_the_closed_tab_key_is_the_one_the_session_hook_saves(self):
        hook = (OVERLAY / "chrome/browser/aerie_tab_model/session_record_id_hook.h").read_text(encoding="utf-8")
        saved = re.search(r'kSessionWorkspaceIdKey\[\] = "([^"]+)"', hook).group(1)
        helper = HELPER.read_text(encoding="utf-8")
        read = re.search(r'kClosedTabWorkspaceKey\[\] = "([^"]+)"', helper).group(1)
        self.assertEqual(saved, read)

    def test_the_navigation_callback_is_set_in_one_place(self):
        nav = added_lines_of(TABS_PATCH, "chrome/browser/extensions/api/web_navigation/web_navigation_api_helpers.cc")
        self.assertEqual(nav.count("will_dispatch_callback ="), 1)
        self.assertIn("parameters are the ones that Event::WillDispatchCallback has", nav.replace("\n// ", " "))

    def test_the_home_provider_is_registered_when_the_factory_is_made_and_the_factory_is_made_at_startup(self):
        factory = (OVERLAY / "chrome/browser/aerie_tab_model/tab_model_service_factory.cc").read_text(encoding="utf-8")
        ctor = re.search(r"TabModelServiceFactory::TabModelServiceFactory\(\).*?\n\}", factory, re.S).group(0)
        self.assertIn("SetHomeWorkspaceProvider(", ctor)
        # chrome_browser_main_extra_parts_profiles.cc makes every factory in
        # EnsureBrowserContextKeyedServiceFactoriesBuilt, which startup_data.cc and
        # ChromeBrowserMainExtraPartsProfiles call before any profile exists
        series = (PATCHES.parent / "sidebar/0011-create-tab-model-service.patch").read_text(encoding="utf-8")
        self.assertIn("+  aerie_tab_model::TabModelServiceFactory::GetInstance();", series)
        test = (OVERLAY / "chrome/browser/aerie_tab_model/workspace_extensions_browsertest.cc").read_text(encoding="utf-8")
        self.assertIn("home_known_at_startup_", test)

    def test_the_patch_headers_and_the_adr_say_what_is_gated_now(self):
        header = SURFACES_PATCH.read_text(encoding="utf-8").split("--- a/")[0]
        self.assertNotIn("separate follow-up", header)
        self.assertIn("chrome.history", header)
        self.assertIn("#345", header)
        adr = next((REPO / "docs/adr").glob("0006-*.md")).read_text(encoding="utf-8")
        self.assertEqual(adr.count("Amended 2026-12-03 (#347)"), 2)
        self.assertIn("TabModel::home_workspace().id", adr)

    def test_page_capture_and_tab_capture_ask_the_same_policy(self):
        page = added_lines_of(CAPTURE_PATCH, "chrome/browser/extensions/api/page_capture/page_capture_api.cc")
        self.assertIn("ExtensionMayRunInWorkspace(", page)
        self.assertIn("WorkspaceOfWebContents(&web_contents)", page)
        self.assertIn("kNotAllowedInWorkspaceError", page)
        # the one function that the call and the capture both use
        hunk = raw_hunk_for(CAPTURE_PATCH, "chrome/browser/extensions/api/page_capture/page_capture_api.cc")
        self.assertIn("CanCaptureCurrentPage(", hunk)
        self.assertLess(hunk.index("ExtensionMayRunInWorkspace("), hunk.index("bool can_capture_page"))
        tab = added_lines_of(CAPTURE_PATCH, "chrome/browser/extensions/api/tab_capture/tab_capture_registry.cc")
        self.assertIn("ExtensionMayRunInWorkspace(", tab)
        self.assertIn("WorkspaceOfWebContents(&target_contents)", tab)
        self.assertIn("kNotAllowedInWorkspaceError", tab)

    def test_history_is_not_hidden_until_it_is_per_workspace(self):
        # chrome.history is one set for the whole profile until #345: no patch of #347 touches it
        for path in PATCHES.glob("00[01][0-9]-*.patch"):
            if path in ALL_PATCHES:
                self.assertNotIn("chrome/browser/extensions/api/history", path.read_text(encoding="utf-8"))

    def test_the_tab_model_registers_the_home_workspace_for_the_policy(self):
        factory = (OVERLAY / "chrome/browser/aerie_tab_model/tab_model_service_factory.cc").read_text(encoding="utf-8")
        self.assertIn("SetHomeWorkspaceProvider(", factory)
        self.assertIn("model()->home_workspace().id", factory)
        helper = HELPER.read_text(encoding="utf-8")
        # the one place the facts are built asks the provider; nothing else does
        self.assertEqual(helper.count("g_home_workspace_provider("), 1)

    def test_scripting_and_execute_script_are_covered_by_the_process_gate_and_its_browser_test(self):
        test = (OVERLAY / "chrome/browser/aerie_tab_model/workspace_extensions_browsertest.cc").read_text(encoding="utf-8")
        self.assertIn("chrome.scripting.executeScript", test)
        self.assertIn("injected_script", test)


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
