// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_TAB_MODEL_SERVICE_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_TAB_MODEL_SERVICE_H_

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "chrome/browser/aerie_tab_model/buildflags.h"
#include "components/aerie_workspaces/workspace_eraser.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_tabs.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_persistence.h"
#include "components/keyed_service/core/keyed_service.h"

class BrowserWindowInterface;
class Profile;

namespace tabs {
class TabInterface;
}

namespace aerie_tab_model {

class AutoFileController;
class PinnedTabsController;
class RestorePass;
class TabStripAdapter;
class WorkspaceEraseHost;

// The Tab Model of one profile (issue #176). The sidebar observes `model()`;
// the settings it reads (archive and sleep delays) are the aerie.tabs.* prefs.
//
// The service starts the read of AerieTabModel/state.json and binds the model to
// the profile's tab strips. The constructor only posts the read to the thread
// pool, so profile creation does not wait for the disk, and the model works
// (empty) until the read is merged. An off-the-record profile gets a model that
// stays in memory.
class TabModelService : public KeyedService, public TabModelObserver {
 public:
  explicit TabModelService(Profile* profile);
  TabModelService(const TabModelService&) = delete;
  TabModelService& operator=(const TabModelService&) = delete;
  ~TabModelService() override;

  TabModel* model() { return &model_; }
  bool loaded() const { return persistence_.loaded(); }
  // True once the Tab Model was read from a file that was there and clean. A
  // missing, corrupt or newer file is not: it says nothing about which
  // Workspaces exist, so nothing that decides by the Workspace list (orphan
  // deletion) may rely on it.
  bool tab_model_read_ok() const {
    return load_status_ == LoadStatus::kOk;
  }
  // False for an off-the-record profile: its model stays in memory.
  bool persists_to_disk() const { return persistence_.persists_to_disk(); }
  TabStripAdapter* adapter() { return adapter_.get(); }
  // Restores Pinned and Favorites tabs and runs their close and section
  // commands (issue #180). Null after Shutdown().
  PinnedTabsController* pinned_tabs() { return pinned_tabs_.get(); }
  // Files new tabs into auto-filing folders (issue #139). It only watches tabs
  // created in the last few seconds. Null after Shutdown().
  AutoFileController* auto_file() { return auto_file_.get(); }
  // Null after Shutdown().
  RestorePass* restore_pass() { return restore_pass_.get(); }

  // nullopt means never.
  std::optional<base::TimeDelta> archive_after() const;
  std::optional<base::TimeDelta> sleep_after() const;

  // Workspaces (issues #343 and #349, ADR 0006).
  //
  // The Workspace of what has no window to ask: a tab with no source tab and
  // no window, and the checks that must not erase or unlist it. The home
  // Workspace (or the test override), never a window's active one: that is
  // active_workspace_id(browser). Always a valid id.
  std::string windowless_workspace_id() const;
  // The active Workspace of `browser` (issue #349): what its sidebar shows and
  // what a new tab of the window opens in. Always a valid id; the home
  // Workspace for a null browser.
  std::string active_workspace_id(const BrowserWindowInterface* browser) const;

  // Switches `browser` to Workspace `id` (issue #349): the sidebar shows its
  // lists, and the tab of that Workspace the window used last is selected. A
  // Workspace with no tab in the window gets a New Tab page, made in its
  // partition. False, and nothing happens, for an unknown id or the Workspace
  // that is active already.
  bool SwitchWorkspace(BrowserWindowInterface* browser, const std::string& id);
  // "Move to workspace" from the sidebar's menus (issue #351, ADR 0006
  // constraint 2): each Today tab of `record_ids`, in that order, becomes a new
  // tab at the end of Today of Workspace `workspace_id`, made in its partition,
  // and the old tab closes; nothing of the page is carried over. The window
  // does not switch: when its selected tab leaves, another tab of the
  // Workspace it shows is selected first (or a New Tab page opens there).
  // Returns the new record ids; a tab that cannot move (unknown, not in
  // Today, already there) is skipped. Nothing moves in a window with no
  // Workspaces or to a Workspace that does not exist.
  std::vector<std::string> MoveTabsToWorkspace(
      BrowserWindowInterface* browser,
      const std::vector<std::string>& record_ids,
      const std::string& workspace_id);
  // The Workspace of `tab`: its record's, else its partition's. Empty for a
  // tab in no Workspace.
  std::string WorkspaceOfTab(tabs::TabInterface* tab) const;
  // Adds a Workspace with the defaults of "New workspace" until the editor
  // lands (issue #349): `name` and the preset `colour`. Lists it. Returns its
  // id, or an empty string at the cap (kMaxWorkspaces).
  std::string AddWorkspace(const std::string& name, const std::string& colour);
  // Removes Workspace `id` (issue #349): every window that shows it switches to
  // its neighbour first, then EraseWorkspaceData closes its tabs and erases
  // its records, partition, history and grants. `done` runs after the erase.
  // False, with nothing touched and `done` never run, for the home Workspace
  // or an unknown one.
  bool RemoveWorkspace(const std::string& id, base::OnceClosure done);
  // The service for a window that has Workspaces, or null: an off-the-record
  // window, a window that is not a normal browser window (popup, app) and a
  // profile with no Tab Model have none. Every Workspace hook starts here.
  static TabModelService* ForWorkspaceWindow(BrowserWindowInterface* browser);
  // The injected "exists" check of WorkspaceTabs and the navigator hook.
  bool WorkspaceExists(std::string_view id) const;
  aerie_workspaces::WorkspaceExistsFn workspace_exists_fn();
  // Every Workspace that exists, read from the Workspace list pref (ADR 0006
  // constraint 7): the one source of truth that "Clear browsing data", erase
  // and orphan detection enumerate. A Workspace with no tab and no folder is
  // in it. A profile from before the list is seeded from the Tab Model when it
  // has loaded. Empty for an off-the-record profile.
  std::vector<aerie_workspaces::WorkspaceId> UsedWorkspaceIds() const;
  // Removes `workspace_id` from the Workspace list. Only the erase calls it,
  // after it dropped the records. The home and the active Workspace stay
  // listed: they exist whatever they hold.
  void UnlistWorkspace(const aerie_workspaces::WorkspaceId& workspace_id);
  // Removes the partition directories that belong to no listed Workspace:
  // "Clear browsing data" calls it (patch 0018) with its range and whether it
  // is narrowed to some sites, and only a clear of all time for every site
  // deletes anything.
  void RemoveOrphanWorkspaceDirectories(base::Time delete_begin,
                                        base::Time delete_end,
                                        bool narrowed_to_sites);

  // Whether `workspace_id` is the home Workspace or the active one. Neither
  // can be erased: they exist whatever they hold.
  bool IsHomeOrActiveWorkspace(
      const aerie_workspaces::WorkspaceId& workspace_id) const;

  // Erases everything a Workspace holds (issue #344, ADR 0006 gap G3): closes
  // its tabs, drops its records (the Archive's among them), then erases its
  // partition (cookies, logins, every storage type, caches), its permission
  // grants and whatever other issues registered with eraser_registry(). `done`
  // runs after the last of them. Works for the Private Workspace (issue #259),
  // whose partition is in memory, in the same call.
  //
  // This is the only way to remove the data of a Workspace, and only browser
  // UI calls it: the sidebar's delete flow and the editor's handler. It is not
  // reachable from a web page, an extension or a command-line switch.
  //
  // Returns false, with nothing touched and `done` never run, for the home and
  // the active Workspace.
  bool EraseWorkspaceData(const aerie_workspaces::WorkspaceId& workspace_id,
                          base::OnceClosure done);
  // The hook other issues add to the erase (history, issue #345).
  aerie_workspaces::WorkspaceEraserRegistry* eraser_registry() {
    return &eraser_registry_;
  }

#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  // The switch that turns chrome://workspace-test on. Its value may list ids,
  // separated by commas, that exist from the start: a browser test that
  // restarts needs them before the first window.
  static constexpr char kTestWorkspacesSwitch[] = "aerie-test-workspaces";
  // chrome://workspace-test only (test builds): more Workspaces than the one,
  // and a chosen active one, so the Bench can open tabs in two Workspaces.
  bool AddTestWorkspace(const std::string& id);
  bool ActivateTestWorkspace(const std::string& id);
  // A fresh test profile reads as "missing"; a test says how the Tab Model was
  // read.
  void SetLoadStatusForTesting(LoadStatus status) { load_status_ = status; }
#endif

  // KeyedService:
  void Shutdown() override;

  // TabModelObserver:
  void OnWorkspaceAdded(const Workspace& workspace) override;

  // The Workspace of the Tab Model; the default id when its own is damaged. What a
  // call with no tab reads (issue #346).
  std::string home_workspace_id() const;

 private:
  // A tab got a Today record. A tab that is not a brand-new, blank one (session
  // restore, Reopen closed tab, a duplicate) is not a candidate for filing.
  void OnTabInserted(const std::string& record_id, tabs::TabInterface* tab);
  // A tab with a record changed (its address, title, loading state...): hands a
  // watched new tab's page to the auto-filing controller.
  void OnTabChanged(const std::string& record_id, tabs::TabInterface* tab);

  // Selects the tab of Workspace `id` that `browser` used last, leaving out
  // the records of `leaving`, or opens a New Tab page in its partition when
  // the window has none.
  void SelectInWorkspace(BrowserWindowInterface* browser,
                         const std::string& id,
                         const std::set<std::string>& leaving);
  // The one place a Workspace is added through: lists it, and the next start
  // must not remove the directory of a Workspace that is back.
  void ListWorkspace(const aerie_workspaces::WorkspaceId& workspace_id);
  // Runs once when the Tab Model has been read: lists the Workspaces of a
  // profile that has none listed yet.
  void OnModelLoaded(LoadStatus status);

  const raw_ptr<Profile> profile_;
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  std::string test_active_workspace_;
#endif
  // The members below are destroyed in reverse order: the adapter first, then
  // the persistence (which writes what is pending), then the model.
  TabModel model_;
  TabModelPersistence persistence_;
  // How the Tab Model was read; empty until then.
  std::optional<LoadStatus> load_status_;
  std::unique_ptr<TabStripAdapter> adapter_;
  std::unique_ptr<PinnedTabsController> pinned_tabs_;
  std::unique_ptr<AutoFileController> auto_file_;
  aerie_workspaces::WorkspaceEraserRegistry eraser_registry_;
  // The erase of a Workspace's history files (issue #345). Declared after the
  // registry, so it is unregistered first.
  base::ScopedClosureRunner history_eraser_registration_;
  std::unique_ptr<WorkspaceEraseHost> erase_host_;
  std::unique_ptr<aerie_workspaces::WorkspaceEraser> eraser_;
  // Ends the restore pass (issue #223). Declared after the adapter, so it is
  // destroyed first.
  std::unique_ptr<RestorePass> restore_pass_;
};

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_TAB_MODEL_SERVICE_H_
