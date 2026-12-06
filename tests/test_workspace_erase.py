"""Permission grants split by Workspace and the erase of a Workspace (issue #344, ADR 0006 G2, D2, G3).

Source checks only; the behaviour is in the unit tests (components/aerie_workspaces) and the browser tests
(overlay/chrome/browser/aerie_tab_model/workspace_erase_browsertest.cc).
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OVERLAY = ROOT / "overlay"
PATCHES = ROOT / "patches"
TAB_MODEL = OVERLAY / "chrome/browser/aerie_tab_model"

# The one definition and the files that may mention EraseWorkspaceData. Browser UI and the editor's handler are
# added to this list by their own issues, and by nothing else.
ERASE_ALLOWED = {
    "overlay/chrome/browser/aerie_tab_model/tab_model_service.h",
    "overlay/chrome/browser/aerie_tab_model/tab_model_service.cc",
    "overlay/chrome/browser/aerie_tab_model/workspace_erase_browsertest.cc",
    "overlay/chrome/browser/aerie_tab_model/workspace_permission_uitest.cc",
    "overlay/chrome/browser/aerie_tab_model/workspace_history_browsertest.cc",
    "overlay/chrome/browser/aerie_tab_model/workspace_erase_host.h",
    "overlay/chrome/browser/aerie_tab_model/workspace_erase_host.cc",
    "overlay/components/aerie_tab_model/tab_model_prefs.h",  # a comment
    "overlay/components/aerie_tab_model/tab_model.h",  # a comment (issue #349, RemoveWorkspace)
    # Issue #349: TabModelService::RemoveWorkspace, the browser UI's way in, is tested here.
    "overlay/chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_workspaces_browsertest.cc",
    "overlay/components/aerie_workspaces/workspace_eraser.h",
    "overlay/components/aerie_workspaces/workspace_eraser.cc",
    "overlay/components/aerie_workspaces/workspace_eraser_unittest.cc",
}


def sources():
    for base in (OVERLAY, PATCHES):
        for path in base.rglob("*"):
            if path.is_file() and path.suffix in {".cc", ".h", ".patch", ".js", ".ts", ".mm"}:
                yield path


class EraseReachabilityTest(unittest.TestCase):
    def test_erase_is_called_from_no_extension_api_webui_handler_or_switch_path(self):
        found = {str(p.relative_to(ROOT)) for p in sources() if "EraseWorkspaceData" in p.read_text(errors="replace")}
        self.assertLessEqual(found, ERASE_ALLOWED)
        self.assertIn("overlay/chrome/browser/aerie_tab_model/tab_model_service.cc", found)

    def test_the_test_page_does_not_register_an_erase_message(self):
        text = (OVERLAY / "chrome/browser/ui/webui/aerie_workspace_test/aerie_workspace_test_ui.cc").read_text()
        for name in re.findall(r'Register(?:Message)?[A-Za-z]*\(\s*"workspaceTest\.([A-Za-z]+)"', text):
            self.assertNotRegex(name, r"(?i)erase|delete|clear|wipe")
        # If a later change lets the page erase, it must do so only in a test build and only with the switch.
        if "EraseWorkspaceData" in text:
            self.assertIn("AERIE_TEST_WORKSPACES", text)
            self.assertIn("kTestWorkspacesSwitch", text)

    def test_no_command_line_switch_or_extension_function_names_the_erase(self):
        for path in sources():
            text = path.read_text(errors="replace")
            self.assertNotRegex(text, r'AppendSwitch[A-Za-z]*\(\s*"[a-z-]*erase', str(path))
            self.assertNotRegex(text, r'kSwitch[A-Za-z]*\[\]\s*=\s*"[a-z-]*erase', str(path))
        ext = [p for p in sources() if "extensions/api" in str(p) and "aerie" in str(p).lower()]
        for path in ext:
            self.assertNotIn("EraseWorkspace", path.read_text(errors="replace"))

    def test_the_service_documents_that_it_is_the_only_path(self):
        header = (TAB_MODEL / "tab_model_service.h").read_text()
        self.assertIn("bool EraseWorkspaceData(const aerie_workspaces::WorkspaceId& workspace_id,", header)
        self.assertIn("not\n  // reachable from a web page, an extension or a command-line switch", header)


class EraseOrderTest(unittest.TestCase):
    def test_the_eraser_closes_tabs_then_drops_records_then_starts_the_rest(self):
        text = (OVERLAY / "components/aerie_workspaces/workspace_eraser.cc").read_text()
        body = text[text.index("bool WorkspaceEraser::Erase"):]
        order = [body.index(x) for x in ("CanErase(", "CloseTabs(", "DropRecords(", "ErasePartition(", "EraseGrants(",
                                         "EraseAll(")]
        self.assertEqual(order, sorted(order))
        # The wipe starts from the callback of the tab close, not right after the call that asks for it.
        self.assertIn("EraseAfterTabs", body[:body.index("DropRecords(")])

    def test_the_tabs_are_deleted_without_unload_handlers_and_the_trash_has_one_name(self):
        host = (TAB_MODEL / "workspace_erase_host.cc").read_text()
        # No beforeunload can veto or hang the erase, and no "Reopen closed tab" entry is made.
        self.assertIn("DetachAndDeleteWebContentsAt(index)", host)
        self.assertNotIn("CloseWebContentsAt(", host)
        # The trash suffix is written once, in OrphanClaims.
        for path in list((OVERLAY / "components/aerie_workspaces").glob("*.cc")) + list(TAB_MODEL.glob("*.cc")):
            if path.name == "workspace_orphans.h":
                continue
            self.assertNotIn(".aerie-trash", path.read_text(), path.name)
        self.assertIn('kTrashSuffix[] = ".aerie-trash"',
                      (OVERLAY / "components/aerie_workspaces/workspace_orphans.h").read_text())
        # The wipe is physical: no logical clear of the HTTP cache.
        self.assertIn("~content::BrowsingDataRemover::DATA_TYPE_LOGICAL_CLEAR", host)

    def test_a_directory_name_is_checked_before_it_is_used(self):
        host = (TAB_MODEL / "workspace_erase_host.cc").read_text()
        # The ids that come back from the profile prefs become WorkspaceIds, which only a validating factory makes.
        self.assertIn("WorkspaceId::FromString(value.GetString())", host)
        part = (OVERLAY / "components/aerie_workspaces/workspace_partition.h").read_text()
        self.assertRegex(part, r"DirectoryFor\(const base::FilePath& profile_path,\s*const WorkspaceId& workspace_id\)")
        wid = (OVERLAY / "components/aerie_workspaces/workspace_id.h").read_text()
        self.assertIn("static std::optional<WorkspaceId> FromString(std::string_view id)", wid)
        self.assertIn("explicit WorkspaceId(std::string value)", wid)  # private: the factory is the only way in
        self.assertLess(wid.index("private:"), wid.index("explicit WorkspaceId(std::string value)"))

    def test_the_partitions_to_clear_all_go_through_the_id_check(self):
        hook = (TAB_MODEL / "workspace_partitions_hook.cc").read_text()
        self.assertIn("ConfigFor(profile,", hook)
        self.assertIn("IsWorkspacePartition(", hook)


class GrantSplitTest(unittest.TestCase):
    def patch(self, name):
        return (PATCHES / "workspaces" / name).read_text()

    def test_the_read_and_the_write_fold_the_same_key(self):
        patch = self.patch("0017-split-permission-grants-by-workspace.patch")
        self.assertIn("+      ->GetPermissionSetting(workspace_key.Fold(requesting_origin),", patch)
        self.assertIn("+          workspace_key.Fold(request_data.requesting_origin),", patch)
        self.assertIn("+      ->GetContentSetting(workspace_key.Fold(requesting_origin),", patch)
        # A write from a frame that is gone reads the partition of its process; when neither is left it is dropped
        # and never goes to the plain origin. A default-partition request keeps the plain write.
        self.assertIn("+  content::RenderProcessHost* aerie_process =", patch)
        self.assertIn("ForProcess(aerie_process);\n+  if (workspace_key.is_denied()) {\n+    return;", patch)
        self.assertNotIn("+  if (!aerie_frame) {", patch)

    def test_the_notifications_patch_is_the_prototype_one(self):
        patch = self.patch("0016-allow-permission-requests-in-a-workspace-partition.patch")
        self.assertIn("kAerieWorkspacePartitionDomain", patch)
        self.assertIn("IsPermissionBlockedInPartition", patch)

    def test_clear_browsing_data_visits_the_workspace_partitions(self):
        patch = self.patch("0018-clear-browsing-data-in-every-workspace-partition.patch")
        self.assertIn("UsedWorkspacePartitions(profile_)", patch)
        self.assertIn("SetStoragePartitionConfig(partition)", patch)
        self.assertIn("!filter_builder->GetStoragePartitionConfig().has_value()", patch)

    def test_the_new_patches_are_in_the_series(self):
        series = (PATCHES / "series").read_text()
        for name in ("0016-allow-permission-requests-in-a-workspace-partition.patch",
                     "0017-split-permission-grants-by-workspace.patch",
                     "0018-clear-browsing-data-in-every-workspace-partition.patch",
                     "0019-fold-the-workspace-key-in-page-info.patch"):
            self.assertIn(f"workspaces/{name}\n", series)

    def test_page_info_reads_and_writes_the_key_of_the_workspace_of_its_tab(self):
        patch = self.patch("0019-fold-the-workspace-key-in-page-info.patch")
        # The write that Reset and Block make, the read that shows the state, and the embargo calls.
        self.assertIn("+  map->SetNarrowestContentSetting(aerie_primary_url, aerie_site_url, type,", patch)
        self.assertIn("-  map->SetNarrowestContentSetting(primary_url, site_url_, type, setting,", patch)
        self.assertIn("+      map->GetPermissionSetting(aerie_primary_url, aerie_site_url, type);", patch)
        self.assertIn("+        aerie_site_url, type);", patch)
        self.assertIn("+        AerieWorkspaceKey(web_contents_, site_url_),\n"
                      "+        AerieWorkspaceKey(web_contents_, site_url_), permission_info.type,", patch)
        self.assertIn("+            AerieWorkspaceKey(web_contents_, site_url_), permission_info.type)) {", patch)
        # A tab that cannot be placed fails closed: the denied key, and no write.
        self.assertIn(": aerie_workspaces::WorkspacePermissionKey::Denied();", patch)
        self.assertIn("+  if (AerieKeyOf(web_contents_).is_denied()) {\n+    return;", patch)
        self.assertNotIn("ForFrame(\n+             web_contents ?", patch)
        # The embargo text and the permission result of the UI delegate read the same key.
        self.assertIn("+          url::Origin::Create(aerie_key.Fold(site_url_)));", patch)
        self.assertIn("+      ->GetEmbargoResult(aerie_key.Fold(site_url_), type);", patch)
        # The same key the prompt folds, and the default partition keeps the plain origin.
        self.assertIn("WorkspacePermissionKey::ForFrame(", patch)
        # No plain-origin write is left in the function.
        self.assertNotIn("+  map->SetNarrowestContentSetting(primary_url", patch)

    def test_a_worker_reads_the_grants_of_the_workspace_of_its_partition(self):
        patch = self.patch("0017-split-permission-grants-by-workspace.patch")
        self.assertIn("WorkspacePermissionKey::ForProcess(rph)", patch)
        self.assertIn("worker_key.Fold(", patch)
        # Fail closed: a worker that cannot be placed is denied, never read at the plain origin.
        self.assertIn("if (worker_key.is_denied()) {", patch)
        self.assertIn("if (!render_process_host) {", patch)

    def test_the_embargo_counts_are_kept_per_workspace(self):
        patch = self.patch("0017-split-permission-grants-by-workspace.patch")
        self.assertIn("+            embargo_origin, request->GetContentSettingsType(),", patch)
        self.assertIn("autoblocker->RemoveEmbargoAndResetCounts(embargo_origin,", patch)
        self.assertIn(".Fold(requesting_origin),\n+                content_settings_type_);", patch)
        # The old answer, "a worker of a Workspace always asks", is gone.
        self.assertNotIn("a worker of a Workspace never reads it, and asks", patch)

    def test_clear_browsing_data_also_removes_orphan_partition_directories(self):
        patch = self.patch("0018-clear-browsing-data-in-every-workspace-partition.patch")
        self.assertIn("aerie_tab_model::RemoveOrphanWorkspaceDirectories(", patch)
        # Only a clear of all time, for every site, may delete a whole directory.
        self.assertIn("!filter_builder->MatchesAllOriginsAndDomains()", patch)
        self.assertIn("delete_begin, delete_end", patch)
        host = (TAB_MODEL / "workspace_erase_host.cc").read_text()
        # Only a real directory with the name of a partition hash, and not a link, is deleted.
        self.assertIn("IsPartitionDirectoryName(name)", host)
        self.assertIn("!base::IsLink(dir)", host)
        # Which directories are orphans is decided from the Workspace list, on the UI thread.
        self.assertIn("service_->UsedWorkspaceIds()", host)
        self.assertNotIn("known", host)

    def test_the_folded_host_is_one_no_page_can_load(self):
        key = (OVERLAY / "content/public/browser/aerie_workspace_permission_key.h").read_text()
        self.assertIn('".grants.aerie.invalid"', key)


class DeleteTextTest(unittest.TestCase):
    def test_the_confirmation_is_in_a_grdp_and_says_everything_is_erased(self):
        grdp = (OVERLAY / "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_strings.grdp").read_text()
        message = re.search(r'<message name="IDS_AERIE_WORKSPACE_DELETE_CONFIRM".*?</message>', grdp, re.S).group(0)
        self.assertIn("erases everything it holds", message)
        self.assertIn("cannot be undone", message)

    def test_the_network_endpoints_are_unchanged_by_this_issue(self):
        # No new request: nothing of this issue names a host a browser would connect to.
        for path in (TAB_MODEL / "workspace_erase_host.cc", TAB_MODEL / "workspace_partitions_hook.cc"):
            self.assertNotRegex(path.read_text(), r"https?://(?!\[)")


if __name__ == "__main__":
    unittest.main()
