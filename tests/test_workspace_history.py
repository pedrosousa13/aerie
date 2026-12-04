"""History per Workspace (issue #345, ADR 0006 gap G8, decision D1).

Source checks only; the behaviour is in the unit tests (components/aerie_workspaces) and the browser tests
(overlay/chrome/browser/aerie_tab_model/workspace_history_browsertest.cc).
"""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OVERLAY = ROOT / "overlay"
PATCHES = ROOT / "patches" / "workspaces"
COMPONENT = OVERLAY / "components/aerie_workspaces"
TAB_MODEL = OVERLAY / "chrome/browser/aerie_tab_model"

PATCH_NAMES = (
    "0020-record-a-tab-visit-in-the-history-of-its-workspace.patch",
    "0021-take-the-visited-link-salt-from-the-history-of-the-tab-workspace.patch",
    "0022-let-a-history-visit-delegate-serve-one-workspace.patch",
    "0023-send-a-visited-link-table-only-to-its-own-workspace-partition.patch",
    "0024-delete-the-visited-link-file-after-its-last-write-on-erase.patch",
)


class HistoryPatchesTest(unittest.TestCase):
    def patch(self, name):
        return (PATCHES / name).read_text()

    def test_the_patches_are_in_the_series_in_order(self):
        series = (ROOT / "patches/series").read_text().splitlines()
        entries = [line for line in series if line.startswith(("workspaces/0020", "workspaces/0021", "workspaces/0022", "workspaces/0023", "workspaces/0024"))]
        self.assertEqual(entries, ["workspaces/" + name for name in PATCH_NAMES])

    def test_the_recorder_and_the_salt_use_the_history_of_the_tab(self):
        recorder = self.patch(PATCH_NAMES[0])
        self.assertIn("-  return HistoryServiceFactory::GetForProfile(\n-      profile, ServiceAccessType::IMPLICIT_ACCESS);",
                      recorder)
        self.assertIn("+  return aerie_tab_model::GetHistoryForWebContents(", recorder)
        salt = self.patch(PATCH_NAMES[1])
        self.assertIn("+      aerie_tab_model::GetHistoryForNavigation(", salt)
        # The throttle no longer asks the profile for the history of a Workspace tab.
        self.assertIn("-      HistoryServiceFactory::GetForProfile(profile,", salt)

    def test_the_erase_deletes_the_table_file_after_the_writer_last_write(self):
        patch = self.patch(PATCH_NAMES[4])
        self.assertIn("file_task_runner_->PostTaskAndReply(", patch)
        self.assertIn("base::GetDeleteFileCallback(filename)", patch)
        service = (COMPONENT / "workspace_history.cc").read_text()
        self.assertIn("DeleteTableFileOnDestruction(", service)
        self.assertIn("base::BarrierClosure(2,", service)

    def test_the_navigation_throttle_never_makes_a_service(self):
        hook = (TAB_MODEL / "workspace_history_hook.cc").read_text()
        self.assertIn("/*may_create=*/false", hook)
        self.assertIn("/*may_create=*/true", hook)

    def test_the_listener_asks_the_partition_check_for_every_renderer(self):
        patch = self.patch(PATCH_NAMES[3])
        self.assertIn("aerie_workspaces::VisitedTableReaches(", patch)
        # Both ways in: a new renderer, and a renderer that was there before the table.
        self.assertIn("+  if (!ServesProcess(rph))", patch)
        self.assertIn("+      if (ServesProcess(rph) && !updaters_.contains(rph->GetID())) {", patch)
        # The old browser-context-only test is gone.
        self.assertIn("-  if (browser_context_ != rph->GetBrowserContext())", patch)


class HistorySourceTest(unittest.TestCase):
    def test_the_partition_check_is_a_pure_function_of_the_ids(self):
        text = (COMPONENT / "workspace_history_target.cc").read_text()
        body = text[text.index("bool VisitedTableReaches"):]
        # A Workspace table needs the Workspace domain, a persistent partition and the same name.
        self.assertIn("renderer_partition.in_memory()", body)
        self.assertIn("renderer_partition.partition_name() == table_workspace->value()", body)
        # The profile table reaches nothing in the Workspace domain.
        self.assertIn("return !IsWorkspaceDomain(renderer_partition);", body)

    def test_a_workspace_that_cannot_be_told_falls_back_to_the_profile_never_to_another_workspace(self):
        text = (COMPONENT / "workspace_history_target.cc").read_text()
        self.assertIn("WorkspaceId::FromString(config.partition_name())", text)
        hook = (TAB_MODEL / "workspace_history_hook.cc").read_text()
        self.assertIn("WorkspaceExists(", hook)
        # The only service a Workspace tab gets is the one named by its own partition.
        self.assertEqual(hook.count("GetForWorkspace("), 1)
        # (and the read-only lookup, in a tab's path and in a call with no tab, which reads the home Workspace)
        self.assertEqual(hook.count("GetForWorkspaceIfExists("), 2)
        self.assertIn("*resolved.workspace", hook)

    def test_each_service_is_made_in_the_directory_of_its_partition(self):
        text = (COMPONENT / "workspace_history.cc").read_text()
        self.assertIn("AerieWorkspacePartition::DirectoryFor(context_->GetPath(), id)", text)
        self.assertIn("std::make_unique<history::ContentVisitDelegate>(context_, id)", text)
        # Nothing makes a service at start: the only creation is GetOrCreate.
        self.assertEqual(text.count("std::make_unique<history::HistoryService>"), 1)

    def test_the_history_files_are_erased_through_the_registry(self):
        service = (TAB_MODEL / "tab_model_service.cc").read_text()
        self.assertIn("WorkspaceHistoryServiceFactory::RegisterEraser(", service)
        text = (COMPONENT / "workspace_history.cc").read_text()
        for name in ('"History"', '"Favicons"', '"Top Sites"'):
            self.assertIn(name, text)

    def test_no_history_code_is_changed_and_no_network_is_added(self):
        for path in list(COMPONENT.glob("workspace_history*")) + list(TAB_MODEL.glob("workspace_history*")):
            text = path.read_text()
            for word in ("URLLoader", "SimpleURLLoader", "https://"):
                self.assertNotIn(word, text.replace("https://example.test", ""), path.name)

    def test_the_only_change_to_the_history_core_is_the_content_visit_delegate(self):
        for name in PATCH_NAMES:
            text = (PATCHES / name).read_text()
            self.assertNotIn("components/history/core/browser/history_service", text)
            self.assertNotIn("components/history/core/browser/history_backend", text)


if __name__ == "__main__":
    unittest.main()
