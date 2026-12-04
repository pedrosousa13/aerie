"""The consumers of history per Workspace (issue #346, ADR 0006 gap G8, decision D1).

Source checks only; the behaviour is in the unit tests (components/aerie_workspaces/workspace_history_consumers_unittest.cc)
and the browser tests (overlay/chrome/browser/aerie_tab_model/workspace_history_consumers_browsertest.cc).
"""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PATCHES = ROOT / "patches" / "workspaces"
TAB_MODEL = ROOT / "overlay/chrome/browser/aerie_tab_model"
COMPONENT = ROOT / "overlay/components/aerie_workspaces"

NAMES = (
    "0025-read-the-omnibox-history-of-the-tab-workspace.patch",
    "0026-ask-for-the-omnibox-index-and-shortcuts-at-each-query.patch",
    "0027-record-omnibox-shortcuts-in-the-tab-workspace.patch",
    "0028-list-the-history-of-the-tab-workspace-on-the-history-page.patch",
    "0029-answer-chrome-history-with-the-history-of-the-calling-tab-workspace.patch",
    "0030-save-the-favicons-of-a-workspace-tab-in-its-workspace.patch",
    "0031-serve-favicon-requests-from-the-workspace-of-the-asking-page.patch",
)


def patch(name):
    return (PATCHES / name).read_text()


class ConsumerPatchesTest(unittest.TestCase):
    def test_the_patches_are_in_the_series_in_order(self):
        series = (ROOT / "patches/series").read_text().splitlines()
        entries = [line for line in series if line.startswith("workspaces/00") and line[11:15] >= "0025"]
        self.assertEqual(entries, ["workspaces/" + n for n in NAMES])

    def test_every_patch_has_the_aerie_header(self):
        for name in NAMES:
            text = patch(name)
            self.assertTrue(text.startswith("Aerie-Purpose: "), name)
            self.assertIn("\nAerie-Upstream-Area: ", text, name)
            self.assertIn("#346", text, name)

    def test_the_omnibox_client_asks_the_tab_for_all_five_accessors(self):
        text = patch(NAMES[0])
        for call in ("GetExistingHistoryForWebContents(", "GetTopSitesForWebContents(", "GetInMemoryURLIndexForWebContents(",
                     "GetShortcutsBackendForWebContents("):
            self.assertIn("aerie_tab_model::" + call, text)
        self.assertEqual(text.count("GetShortcutsBackendForWebContents("), 2)

    def test_the_providers_do_not_keep_the_index_or_backend_of_the_first_tab(self):
        text = patch(NAMES[1])
        self.assertIn("+  in_memory_url_index_ = client()->GetInMemoryURLIndex();", text)
        self.assertIn("+  RefreshBackend();", text)
        self.assertIn("+    backend_->RemoveObserver(this);", text)
        self.assertIn("+    backend_->AddObserver(this);", text)

    def test_the_history_page_and_chrome_history_take_the_service_of_the_tab(self):
        self.assertIn("+      web_contents ? aerie_tab_model::GetExistingHistoryForWebContents(", patch(NAMES[3]))
        api = patch(NAMES[4])
        self.assertIn("+history::HistoryService* HistoryFunction::GetHistoryService() {", api)
        self.assertIn("GetSenderWebContents()", api)
        # Every function of the API takes the service from the one method.
        self.assertEqual(api.count("-  history::HistoryService* hs = HistoryServiceFactory::GetForProfile("), 6)
        self.assertEqual(api.count("+  history::HistoryService* hs = GetHistoryService();"), 6)

    def test_the_favicon_driver_of_a_workspace_tab_keeps_a_service_of_the_tab(self):
        driver = patch(NAMES[5])
        self.assertIn("aerie_tab_model::GetFaviconServiceForTab(web_contents)", driver)
        # A tab with no Workspace keeps the profile's service.
        self.assertIn("FaviconServiceFactory::GetForProfile(", driver)
        source = patch(NAMES[6])
        self.assertIn("aerie_tab_model::GetFaviconServiceForWebContents(asking_page)", source)

    def test_no_patch_adds_a_request_or_a_string(self):
        for name in NAMES:
            added = [l for l in patch(name).splitlines() if l.startswith("+") and not l.startswith("+++")]
            for line in added:
                for word in ("URLLoader", "http://", "https://", "IDS_", "l10n_util"):
                    self.assertNotIn(word, line, name)


class ConsumerSourceTest(unittest.TestCase):
    def test_nothing_in_the_hook_makes_a_service(self):
        text = (TAB_MODEL / "workspace_history_hook.cc").read_text()
        # Only the recorder's call (may_create) makes the history service, and the consumers follow it.
        self.assertEqual(text.count("GetForWorkspace("), 1)
        self.assertEqual(text.count("GetForWorkspaceIfExists("), 1)
        # The consumers are only ever asked for once the Workspace has a service (the factory checks).
        self.assertNotIn("GetOrCreate", text)

    def test_the_consumers_end_before_their_history_service(self):
        text = (COMPONENT / "workspace_history.cc").read_text()
        erase = text[text.index("void Erase("):text.index("void ShutdownAll()")]
        self.assertLess(erase.index("EndConsumers(id);"), erase.index("services_.find(id)"))
        start = text.index("void ShutdownAll()")
        shutdown = text[start:text.index("private:", start)]
        self.assertLess(shutdown.index("EndConsumers("), shutdown.index("service->Shutdown()"))

    def test_the_workspace_databases_of_the_consumers_are_erased_with_the_workspace(self):
        text = (COMPONENT / "workspace_history.cc").read_text()
        for name in ('"Top Sites"', '"Shortcuts"'):
            self.assertIn(name, text)
        consumers = (TAB_MODEL / "workspace_history_consumers.cc").read_text()
        self.assertIn("directory.Append(kShortcutsDatabaseName)", consumers)
        self.assertIn("directory.Append(history::kTopSitesFilename)", consumers)

    def test_a_workspace_tab_is_never_given_the_profiles_consumers_in_place_of_its_own(self):
        text = (TAB_MODEL / "workspace_history_hook.cc").read_text()
        for fn in ("GetInMemoryURLIndexForWebContents", "GetShortcutsBackendForWebContents",
                   "GetTopSitesForWebContents", "GetFaviconServiceForWebContents"):
            body = text[text.index(fn + "(\n"):]
            body = body[:body.index("\n}\n")]
            # The profile's own only for kind == kProfile; the Workspace branch asks the consumers.
            self.assertIn("resolved.kind == Resolved::Kind::kProfile", body, fn)
            self.assertIn("ConsumersOf(resolved)", body, fn)

    def test_the_test_page_answers_the_omnibox_call(self):
        text = (ROOT / "overlay/chrome/browser/ui/webui/aerie_workspace_test/aerie_workspace_test_ui.cc").read_text()
        self.assertIn('Register("workspaceTest.omnibox", &WorkspaceTestHandler::HandleOmnibox);', text)
        self.assertNotIn('"workspaceTest.omnibox", &WorkspaceTestHandler::HandleNotYet', text)

    def test_the_omnibox_probe_is_no_longer_expected_to_fail(self):
        from tools.aerie_bench.checks import workspace_isolation as wi
        self.assertNotIn("omnibox", wi.EXPECTED_TO_FAIL)


if __name__ == "__main__":
    unittest.main()
