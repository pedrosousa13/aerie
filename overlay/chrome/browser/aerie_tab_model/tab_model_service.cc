// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/tab_model_service.h"

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/strings/string_split.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/default_clock.h"
#include "base/time/default_tick_clock.h"
#include "chrome/browser/aerie_tab_model/pinned_tabs_controller.h"
#include "chrome/browser/aerie_tab_model/restore_pass.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/aerie_tab_model/workspace_erase_host.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_tab_model/auto_file_controller.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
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
  // The read runs on the pool; only the merge comes back to this sequence.
  persistence_.Load();
  erase_host_ = std::make_unique<WorkspaceEraseHost>(profile_, this);
  eraser_ = std::make_unique<aerie_workspaces::WorkspaceEraser>(
      erase_host_.get(), &eraser_registry_);
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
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

TabModelService::~TabModelService() = default;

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

std::string TabModelService::active_workspace_id() const {
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  if (!test_active_workspace_.empty()) {
    return test_active_workspace_;
  }
#endif
  // The id came from disk: a damaged one must not name a partition.
  const std::string& id = model_.workspace().id;
  return aerie_workspaces::IsValidWorkspaceId(id) ? id : kDefaultWorkspaceId;
}

bool TabModelService::WorkspaceExists(std::string_view id) const {
  if (!aerie_workspaces::IsValidWorkspaceId(id)) {
    return false;
  }
  if (id == active_workspace_id() || id == model_.workspace().id) {
    return true;
  }
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  return test_workspaces_.contains(std::string(id));
#else
  return false;
#endif
}

void TabModelService::OnWorkspaceAdded(const WorkspaceId& workspace_id) {
  // The Workspace is back: a directory that waited to be removed holds its new
  // files now, and the next start must not remove them. Every way to add a
  // Workspace goes through here.
  if (erase_host_) {
    erase_host_->ForgetPending(workspace_id);
  }
}

std::vector<WorkspaceId> TabModelService::UsedWorkspaceIds() const {
  std::set<WorkspaceId> ids;
  // The strings of the Tab Model came from disk or from a test: each is
  // validated here, once, and a damaged one is dropped.
  auto add = [&ids](const std::string& id) {
    if (std::optional<WorkspaceId> valid = WorkspaceId::FromString(id)) {
      ids.insert(*valid);
    }
  };
  add(model_.workspace().id);
  add(active_workspace_id());
  for (const auto& [record_id, tab] : model_.tabs()) {
    add(tab.workspace_id);
  }
  for (const auto& [record_id, folder] : model_.folders()) {
    add(folder.workspace_id);
  }
#if BUILDFLAG(AERIE_TEST_WORKSPACES)
  for (const std::string& id : test_workspaces_) {
    add(id);
  }
#endif
  return std::vector<WorkspaceId>(ids.begin(), ids.end());
}

void TabModelService::EraseWorkspaceData(const WorkspaceId& workspace_id,
                                         base::OnceClosure done) {
  if (!eraser_) {
    std::move(done).Run();
    return;
  }
  eraser_->Erase(workspace_id, std::move(done));
}

void TabModelService::RemoveOrphanWorkspaceDirectories() {
  if (erase_host_ && !profile_->IsOffTheRecord()) {
    erase_host_->RemoveOrphanDirectories();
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
  test_workspaces_.insert(id);
  OnWorkspaceAdded(*workspace);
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
