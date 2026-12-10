// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/tab_model_service.h"

#include <algorithm>
#include <iterator>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/strings/string_split.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/default_clock.h"
#include "base/time/default_tick_clock.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/pinned_tabs_controller.h"
#include "chrome/browser/aerie_tab_model/restore_pass.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/aerie_tab_model/workspace_erase_host.h"
#include "chrome/browser/aerie_tab_model/workspace_history_consumers.h"
#include "chrome/browser/history/history_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_tab_model/auto_file_controller.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_list.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"

namespace aerie_tab_model {

using aerie_workspaces::WorkspaceId;

namespace {

base::FilePath StatePath(Profile* profile) {
  // Off the record: nothing is written, the model lives in memory.
  if (profile->IsOffTheRecord()) {
    return base::FilePath();
  }
  return profile->GetPath()
      .AppendASCII(kStateDirectory)
      .AppendASCII(kStateFile);
}

}  // namespace

TabModelService::TabModelService(Profile* profile)
    : profile_(profile),
      model_(base::DefaultClock::GetInstance()),
      persistence_(&model_,
                   StatePath(profile),
                   base::ThreadPool::CreateSequencedTaskRunner(
                       {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
                        base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  // Lists every Workspace the model adds (issue #349, ADR 0006 constraint 7).
  model_.AddObserver(this);
  // The read runs on the pool; only the merge comes back to this sequence.
  persistence_.Load(base::BindOnce(&TabModelService::OnModelLoaded,
                                   base::Unretained(this)));
  // History per Workspace (issue #345): which URLs a Workspace records is
  // Chrome's rule, and erasing a Workspace removes its history files.
  aerie_workspaces::WorkspaceHistoryServiceFactory::SetCanAddUrlCallback(
      base::BindRepeating(&CanAddURLToHistory));
  // The omnibox index, shortcuts, favicons and Top Sites of a Workspace are
  // made next to its history service (issue #346).
  ChromeWorkspaceHistoryConsumers::Register();
  history_eraser_registration_ =
      aerie_workspaces::WorkspaceHistoryServiceFactory::RegisterEraser(
          profile_, &eraser_registry_);
  erase_host_ = std::make_unique<WorkspaceEraseHost>(profile_, this);
  eraser_ = std::make_unique<aerie_workspaces::WorkspaceEraser>(
      erase_host_.get(), &eraser_registry_);
  // The home Workspace exists from the start, before the Tab Model is read.
  if (!profile_->IsOffTheRecord()) {
    if (std::optional<WorkspaceId> home =
            WorkspaceId::FromString(windowless_workspace_id())) {
      aerie_workspaces::WorkspaceList(profile_->GetPrefs()).Add(*home);
    }
  }
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  // A test run declares its Workspaces with the switch: the ones an earlier
  // run of the same profile listed are not carried over, so that a Workspace
  // that the switch no longer names is gone, as before the list existed.
  if (!profile_->IsOffTheRecord() &&
      base::CommandLine::ForCurrentProcess()->HasSwitch(
          kTestWorkspacesSwitch)) {
    aerie_workspaces::WorkspaceList list(profile_->GetPrefs());
    for (const WorkspaceId& id : list.All()) {
      if (id.value() != home_workspace_id()) {
        list.Remove(id);
      }
    }
  }
  for (const std::string& id : base::SplitString(
           base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
               kTestWorkspacesSwitch),
           ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    AddTestWorkspace(id);
  }
#endif
  // A Workspace that was erased while its partition was loaded has a directory
  // to remove. Before any tab can use a partition, and after the test
  // Workspaces above, which are back and keep their directory.
  if (!profile_->IsOffTheRecord()) {
    erase_host_->RemovePendingDirectories();
  }
  adapter_ = std::make_unique<TabStripAdapter>(
      profile_, &model_, base::DefaultClock::GetInstance());
  pinned_tabs_ = std::make_unique<PinnedTabsController>(profile_, &model_,
                                                        adapter_.get());
  // Auto-filing (issue #139). Nothing runs here: the controller listens for
  // new tabs and keeps the few seconds of state each one needs.
  auto_file_ = std::make_unique<AutoFileController>(
      &model_, base::DefaultTickClock::GetInstance(),
      base::BindRepeating(
          [](Profile* profile) {
            return AreFolderRulesEnabled(*profile->GetPrefs());
          },
          base::Unretained(profile_.get())),
      base::BindRepeating(
          [](Profile* profile) {
            return AutoFileDelay(
                aerie::motion::ShouldReduceMotion(profile->GetPrefs()));
          },
          base::Unretained(profile_.get())));
  restore_pass_ = std::make_unique<RestorePass>(profile_, &model_);
  adapter_->SetRecordKeptCallback(base::BindRepeating(
      &RestorePass::Rearm, base::Unretained(restore_pass_.get())));
  adapter_->SetTabInsertedCallback(base::BindRepeating(
      &TabModelService::OnTabInserted, base::Unretained(this)));
  adapter_->SetTabChangedCallback(base::BindRepeating(
      &TabModelService::OnTabChanged, base::Unretained(this)));
}

void TabModelService::OnTabInserted(const std::string& record_id,
                                    tabs::TabInterface* tab) {
  if (!auto_file_) {
    return;
  }
  // Nothing is watched while session restore runs: those tabs are not new, and
  // no auto-file work should run at startup.
  if (SessionRestore::IsRestoring(profile_)) {
    return;
  }
  // A tab that Reopen closed tab or Duplicate made has history already. Only a
  // tab that has not committed a page of its own yet is new.
  content::WebContents* contents = tab->GetContents();
  if (!contents || !contents->GetController().IsInitialBlankNavigation()) {
    return;
  }
  auto_file_->Watch(record_id);
}

void TabModelService::OnTabChanged(const std::string& record_id,
                                   tabs::TabInterface* tab) {
  if (!auto_file_ || !auto_file_->IsWatching(record_id)) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return;
  }
  auto_file_->OnTabPage(record_id, contents->GetLastCommittedURL(),
                        base::UTF16ToUTF8(tab->GetTitle()));
}

TabModelService::~TabModelService() {
  model_.RemoveObserver(this);
}

std::optional<base::TimeDelta> TabModelService::archive_after() const {
  return GetArchiveAfter(*profile_->GetPrefs());
}

std::optional<base::TimeDelta> TabModelService::sleep_after() const {
  return GetSleepAfter(*profile_->GetPrefs());
}

// static
TabModelService* TabModelService::ForWorkspaceWindow(
    BrowserWindowInterface* browser) {
  if (!browser) {
    return nullptr;
  }
  Profile* profile = browser->GetProfile();
  if (profile->IsOffTheRecord() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return nullptr;
  }
  return TabModelServiceFactory::GetForProfile(profile);
}

std::string TabModelService::windowless_workspace_id() const {
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  if (!test_active_workspace_.empty()) {
    return test_active_workspace_;
  }
#endif
  return home_workspace_id();
}

std::string TabModelService::active_workspace_id(
    const BrowserWindowInterface* browser) const {
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  if (!test_active_workspace_.empty()) {
    return test_active_workspace_;
  }
#endif
  if (!browser) {
    return home_workspace_id();
  }
  // The id came from disk: a damaged one must not name a partition.
  const std::string& id =
      model_.active_workspace_id(browser->GetSessionID().id());
  return aerie_workspaces::IsValidWorkspaceId(id) ? id : home_workspace_id();
}

std::string TabModelService::WorkspaceOfTab(tabs::TabInterface* tab) const {
  if (!tab) {
    return std::string();
  }
  if (adapter_) {
    if (const TabRecord* record =
            model_.GetTab(adapter_->RecordIdForTab(tab))) {
      return record->workspace_id;
    }
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return std::string();
  }
  return aerie_workspaces::AerieWorkspacePartition::WorkspaceIdOf(
             contents->GetSiteInstance()
                 ->GetSecurityPrincipal()
                 .GetStoragePartitionConfig())
      .value_or(std::string());
}

bool TabModelService::SwitchWorkspace(BrowserWindowInterface* browser,
                                      const std::string& id) {
  if (!browser || !model_.GetWorkspace(id) ||
      !aerie_workspaces::IsValidWorkspaceId(id) ||
      !model_.SetActiveWorkspace(browser->GetSessionID().id(), id)) {
    return false;
  }
  SelectInWorkspace(browser, id, /*leaving=*/{});
  return true;
}

void TabModelService::SelectInWorkspace(BrowserWindowInterface* browser,
                                        const std::string& id,
                                        const std::set<std::string>& leaving) {
  // The tab of the Workspace that the window used last.
  TabStripModel* strip = browser->GetTabStripModel();
  int best = TabStripModel::kNoTab;
  base::TimeTicks best_time;
  for (int i = 0; i < strip->count(); ++i) {
    tabs::TabInterface* tab = strip->GetTabAtIndex(i);
    if (WorkspaceOfTab(tab) != id ||
        leaving.contains(adapter_->RecordIdForTab(tab))) {
      continue;
    }
    const base::TimeTicks used =
        tab->GetContents() ? tab->GetContents()->GetLastActiveTimeTicks()
                           : base::TimeTicks();
    if (best == TabStripModel::kNoTab || used > best_time) {
      best = i;
      best_time = used;
    }
  }
  if (best != TabStripModel::kNoTab) {
    strip->ActivateTabAt(best);
    return;
  }
  // No tab of the Workspace in this window: a New Tab page in its partition,
  // as chrome::NewTab makes one (no opener, no referrer).
  NavigateParams params(browser, GURL(chrome::kChromeUINewTabURL),
                        ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config =
      aerie_workspaces::AerieWorkspacePartition::ConfigFor(profile_, id);
  Navigate(&params);
}

std::vector<std::string> TabModelService::MoveTabsToWorkspace(
    BrowserWindowInterface* browser,
    const std::vector<std::string>& record_ids,
    const std::string& workspace_id) {
  std::vector<std::string> moved;
  if (!browser || ForWorkspaceWindow(browser) != this ||
      !WorkspaceExists(workspace_id)) {
    return moved;
  }
  // The window stays on the Workspace it shows. When the selected tab is one
  // that leaves, another tab of that Workspace is selected first (or a New
  // Tab page made there), so the new tab is made in the background and the
  // window never selects a tab of another Workspace.
  const std::set<std::string> leaving(record_ids.begin(), record_ids.end());
  tabs::TabInterface* active = browser->GetTabStripModel()->GetActiveTab();
  if (active && leaving.contains(adapter_->RecordIdForTab(active))) {
    SelectInWorkspace(browser, active_workspace_id(browser), leaving);
  }
  // Each tab in turn, so they land at the end of the target's Today in the
  // order they had: a new tab in the target partition, then the old one
  // closes (WorkspaceTabs::MoveToWorkspace).
  BrowserWorkspaceTabs tabs(this, browser);
  for (const std::string& id : record_ids) {
    const std::string new_id = tabs.tabs().MoveToWorkspace(id, workspace_id);
    if (!new_id.empty()) {
      moved.push_back(new_id);
    }
  }
  return moved;
}

std::string TabModelService::AddWorkspace(const std::string& name,
                                          const std::string& colour) {
  // The model enforces the cap and the name length; OnWorkspaceAdded lists it.
  return model_.AddWorkspace(NewWorkspace(name, colour));
}

bool TabModelService::RemoveWorkspace(const std::string& id,
                                      base::OnceClosure done) {
  std::optional<WorkspaceId> workspace = WorkspaceId::FromString(id);
  if (!workspace || id == home_workspace_id() || !model_.GetWorkspace(id)) {
    return false;
  }
  // No window may show the Workspace while it is erased: each one switches to
  // its neighbour, which selects one of that Workspace's tabs.
  const std::string neighbour = model_.NeighbourOf(id);
  for (BrowserWindowInterface* browser : GetAllBrowserWindowInterfaces()) {
    if (browser->GetProfile() == profile_ &&
        model_.active_workspace_id(browser->GetSessionID().id()) == id) {
      SwitchWorkspace(browser, neighbour);
    }
  }
  return EraseWorkspaceData(*workspace, std::move(done));
}

void TabModelService::OnWorkspaceAdded(const Workspace& workspace) {
  if (std::optional<WorkspaceId> id = WorkspaceId::FromString(workspace.id)) {
    ListWorkspace(*id);
  }
}

std::string TabModelService::home_workspace_id() const {
  // The id came from disk: a damaged one must not name a partition.
  const std::string& id = model_.home_workspace().id;
  return aerie_workspaces::IsValidWorkspaceId(id) ? id : kDefaultWorkspaceId;
}

bool TabModelService::WorkspaceExists(std::string_view id) const {
  // The id is checked here, where it enters.
  std::optional<WorkspaceId> workspace = WorkspaceId::FromString(id);
  if (!workspace) {
    return false;
  }
  if (workspace->value() == windowless_workspace_id() ||
      workspace->value() == home_workspace_id()) {
    return true;
  }
  return !profile_->IsOffTheRecord() &&
         aerie_workspaces::WorkspaceList(profile_->GetPrefs())
             .Contains(*workspace);
}

void TabModelService::ListWorkspace(const WorkspaceId& workspace_id) {
  // The Workspace is back: a directory that waited to be removed holds its new
  // files now, and the next start must not remove them. Every way to add a
  // Workspace goes through here.
  if (profile_->IsOffTheRecord()) {
    return;
  }
  aerie_workspaces::WorkspaceList(profile_->GetPrefs()).Add(workspace_id);
  if (erase_host_) {
    erase_host_->ForgetPending(workspace_id);
    erase_host_->CancelOrphanDeletion(workspace_id);
  }
}

void TabModelService::OnModelLoaded(LoadStatus status) {
  load_status_ = status;
  // A profile from before the Workspace list has no list: list every
  // Workspace the Tab Model names, so that none is taken for an orphan. Only a
  // clean read seeds it: a missing, corrupt or newer file would seed home only.
  if (!profile_->IsOffTheRecord()) {
    aerie_workspaces::WorkspaceList(profile_->GetPrefs()).Seed(model_, status);
    // Every Workspace of the Tab Model is listed (issue #349): a Workspace that
    // has no tab yet still owns its partition.
    for (const Workspace& workspace : model_.workspaces()) {
      if (std::optional<WorkspaceId> id =
              WorkspaceId::FromString(workspace.id)) {
        ListWorkspace(*id);
      }
    }
  }
}

void TabModelService::UnlistWorkspace(const WorkspaceId& workspace_id) {
  if (profile_->IsOffTheRecord() ||
      workspace_id.value() == windowless_workspace_id() ||
      workspace_id.value() == home_workspace_id()) {
    return;
  }
  aerie_workspaces::WorkspaceList(profile_->GetPrefs()).Remove(workspace_id);
}

std::vector<WorkspaceId> TabModelService::UsedWorkspaceIds() const {
  if (profile_->IsOffTheRecord()) {
    return {};
  }
  const std::set<WorkspaceId> listed =
      aerie_workspaces::WorkspaceList(profile_->GetPrefs()).All();
  return std::vector<WorkspaceId>(listed.begin(), listed.end());
}

bool TabModelService::IsHomeOrActiveWorkspace(
    const WorkspaceId& workspace_id) const {
  return workspace_id.value() == home_workspace_id() ||
         workspace_id.value() == windowless_workspace_id() ||
         model_.IsActiveInAnyWindow(workspace_id.value());
}

bool TabModelService::EraseWorkspaceData(const WorkspaceId& workspace_id,
                                         base::OnceClosure done) {
  if (!eraser_) {
    std::move(done).Run();
    return true;
  }
  return eraser_->Erase(workspace_id, std::move(done));
}

void TabModelService::RemoveOrphanWorkspaceDirectories(
    base::Time delete_begin,
    base::Time delete_end,
    bool narrowed_to_sites) {
  if (erase_host_ && !profile_->IsOffTheRecord()) {
    erase_host_->RemoveOrphanDirectories(delete_begin, delete_end,
                                         narrowed_to_sites);
  }
}

aerie_workspaces::WorkspaceExistsFn TabModelService::workspace_exists_fn() {
  return base::BindRepeating(
      [](TabModelService* service, std::string_view id) {
        return service->WorkspaceExists(id);
      },
      base::Unretained(this));
}

#if BUILDFLAG(AERIE_TEST_WORKSPACES)
bool TabModelService::AddTestWorkspace(const std::string& id) {
  std::optional<WorkspaceId> workspace = WorkspaceId::FromString(id);
  if (!workspace) {
    return false;
  }
  ListWorkspace(*workspace);
  return true;
}

bool TabModelService::ActivateTestWorkspace(const std::string& id) {
  if (!WorkspaceExists(id)) {
    return false;
  }
  test_active_workspace_ = id;
  return true;
}
#endif

void TabModelService::Shutdown() {
  history_eraser_registration_.RunAndReset();
  aerie_workspaces::WorkspaceHistoryServiceFactory::ShutdownForContext(
      profile_);
  adapter_->SetRecordKeptCallback(base::RepeatingClosure());
  restore_pass_.reset();
  auto_file_.reset();
  pinned_tabs_.reset();
  eraser_.reset();
  erase_host_.reset();
  adapter_.reset();
  persistence_.FlushPendingWrite();
}

}  // namespace aerie_tab_model
