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
    "0032-tell-the-top-sites-of-the-tab-workspace-about-its-commits.patch",
    "0033-make-the-new-tab-page-tiles-of-a-workspace-tab-from-its-top-sites.patch",
    "0034-answer-chrome-topsites-with-the-top-sites-of-the-calling-tab-workspace.patch",
    "0035-write-the-search-terms-of-a-workspace-visit-in-its-history.patch",
)


def patch(name):
    return (PATCHES / name).read_text()


class ConsumerPatchesTest(unittest.TestCase):
    def test_the_patches_are_in_the_series_in_order(self):
        series = (ROOT / "patches/series").read_text().splitlines()
        entries = [line for line in series if line.startswith("workspaces/00") and "0025" <= line[11:15] <= "0035"]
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
        # An extension that may not run in the Workspace of the tab reads nothing of it (#347); a call with no tab
        # takes the history from the one place that names it.
        self.assertIn("aerie_workspaces_access::ExtensionMayRunInWorkspace(", api)
        self.assertIn("aerie_workspaces_access::WorkspaceOfWebContents(tab)", api)
        self.assertEqual(api.count("aerie_tab_model::GetHistoryForCallWithoutTab("), 1)
        self.assertNotIn("+  return HistoryServiceFactory::GetForProfile(", api)

    def test_a_delete_goes_to_the_history_and_backend_that_offered_the_match(self):
        text = patch(NAMES[1])
        shortcuts = text[text.index("+++ b/components/omnibox/browser/shortcuts_provider.cc"):]
        delete = shortcuts[shortcuts.index("void ShortcutsProvider::DeleteMatch"):] if "void ShortcutsProvider::DeleteMatch" in shortcuts else shortcuts
        # The delete no longer asks the client for a backend or a history service again.
        self.assertNotIn("+  RefreshBackend();\n   if (backend_) {", text)
        self.assertNotIn("+  history::HistoryService* const history_service = client_->GetHistoryService();", delete)
        self.assertIn("+  if (history_service_) {", text)
        self.assertIn("+    history_service_->DeleteURLs({url});", text)
        # The history providers keep the service of their query.
        self.assertEqual(text.count("RememberHistoryService();"), 3)
        self.assertIn("history_remembered_ ? history_.get() : client_->GetHistoryService()", text)

    def test_the_top_sites_observer_of_a_tab_and_the_chrome_top_sites_api_follow_the_tab(self):
        tabs = patch(NAMES[7])
        self.assertEqual(tabs.count("+      aerie_tab_model::MakeTopSitesObserver("), 2)
        self.assertEqual(tabs.count("-      std::make_unique<history::WebContentsTopSitesObserver>("), 2)
        api = patch(NAMES[9])
        self.assertIn("aerie_tab_model::GetTopSitesForWebContents(tab)", api)
        self.assertIn("aerie_workspaces_access::ExtensionMayRunInWorkspace(", api)
        self.assertEqual(api.count("aerie_tab_model::GetTopSitesForCallWithoutTab("), 1)
        hook = (TAB_MODEL / "workspace_history_hook.cc").read_text()
        observer = hook[hook.index("class WorkspaceTopSitesObserver"):hook.index("}  // namespace\n\nInMemoryURLIndex*")]
        # It asks for the Top Sites when it tells, and never holds the profile's.
        self.assertIn("GetTopSitesForWebContents(web_contents())", observer)
        self.assertNotIn("TopSitesFactory", observer)

    def test_the_new_tab_page_of_a_tab_takes_the_top_sites_of_its_workspace(self):
        text = patch(NAMES[8])
        self.assertIn("+          ChromeMostVisitedSitesFactory::NewForWebContents(profile,", text)
        self.assertIn("aerie_tab_model::GetTopSitesForWebContents(tab)", text)
        self.assertIn("+      std::move(top_sites),", text)

    def test_a_workspace_visit_writes_its_search_terms_into_its_own_history(self):
        text = patch(NAMES[10])
        self.assertIn("history::HistoryService* g_history_target", text)
        self.assertEqual(text.count("WriteTarget()"), 4)  # the declaration, the definition, two writes
        self.assertNotIn("+    history_service_->", text)
        consumers = (TAB_MODEL / "workspace_history_consumers.cc").read_text()
        self.assertIn("ChromeTemplateURLServiceClient::ScopedHistoryTarget target(history_);", consumers)
        # With the engines not loaded the service would keep the visit for the profile's history.
        self.assertIn("pending_.push_back(details);", consumers)

    def test_each_workspace_service_has_an_event_router_that_asks_the_extension_policy(self):
        text = (TAB_MODEL / "workspace_history_event_router.cc").read_text()
        self.assertIn("ExtensionMayRunInWorkspace(", text)
        self.assertIn("DispatchEventToExtension(", text)
        self.assertNotIn("BroadcastEvent(", text)
        consumers = (TAB_MODEL / "workspace_history_consumers.cc").read_text()
        self.assertIn("std::make_unique<WorkspaceHistoryEventRouter>(", consumers)
        self.assertLess(consumers.index("events_->Shutdown();"), consumers.index("top_sites_->ShutdownOnUIThread();") + 10_000)

    def test_history_clusters_are_off_in_helium_and_no_aerie_patch_turns_them_on(self):
        helium = (ROOT / "helium-chromium/patches/helium/core/disable-history-clusters.patch").read_text()
        self.assertIn("+  bool is_journeys_enabled_no_locale_check = false;", helium)
        for path in (ROOT / "patches").rglob("*.patch"):
            self.assertNotIn("is_journeys_enabled_no_locale_check", path.read_text(), path.name)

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
        # The read-only lookup is a tab's, and the home Workspace's for a call with no tab (#346).
        self.assertEqual(text.count("GetForWorkspaceIfExists("), 2)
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
            # One helper: the profile's own only for kind == kProfile; the Workspace branch asks the consumers.
            self.assertIn("ConsumerFor(", body, fn)
        helper = text[text.index("auto ConsumerFor("):]
        helper = helper[:helper.index("\n}\n")]
        self.assertIn("resolved.kind == Resolved::Kind::kProfile", helper)
        self.assertIn("ConsumersOf(resolved)", helper)

    def test_the_test_page_answers_the_omnibox_call(self):
        text = (ROOT / "overlay/chrome/browser/ui/webui/aerie_workspace_test/aerie_workspace_test_ui.cc").read_text()
        self.assertIn('Register("workspaceTest.omnibox", &WorkspaceTestHandler::HandleOmnibox);', text)
        self.assertNotIn('"workspaceTest.omnibox", &WorkspaceTestHandler::HandleNotYet', text)

    def test_the_omnibox_probe_is_no_longer_expected_to_fail(self):
        from tools.aerie_bench.checks import workspace_isolation as wi
        self.assertNotIn("omnibox", wi.EXPECTED_TO_FAIL)


if __name__ == "__main__":
    unittest.main()
