// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_erase_host.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/browser/website_settings_info.h"
#include "components/content_settings/core/browser/website_settings_registry.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/aerie_workspace_permission_key.h"
#include "content/public/browser/browsing_data_filter_builder.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"

namespace aerie_tab_model {

namespace {

using aerie_workspaces::AerieWorkspacePartition;

// Every kind of data a partition holds: cookies, every storage type (local
// storage, IndexedDB, service workers, Cache Storage, file systems, ...), the
// HTTP cache and the code cache.
constexpr uint64_t kWipeMask =
    content::BrowsingDataRemover::DATA_TYPE_ON_STORAGE_PARTITION;
constexpr uint64_t kWipeOrigins =
    content::BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB |
    content::BrowsingDataRemover::ORIGIN_TYPE_PROTECTED_WEB;

// Runs `done` when the removal it was given to ends, and deletes itself.
class RemovalDone : public content::BrowsingDataRemover::Observer {
 public:
  RemovalDone(content::BrowsingDataRemover* remover, base::OnceClosure done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);
  }

  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    remover_->RemoveObserver(this);
    std::move(done_).Run();
    delete this;
  }

 private:
  ~RemovalDone() override = default;

  raw_ptr<content::BrowsingDataRemover> remover_;
  base::OnceClosure done_;
};

// Deletes a directory and everything in it, on the thread pool.
void DeleteDirectory(const base::FilePath& path, base::OnceClosure done) {
  if (path.empty()) {
    std::move(done).Run();
    return;
  }
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(
          [](const base::FilePath& dir) { base::DeletePathRecursively(dir); },
          path),
      std::move(done));
}

std::string PartitionWorkspaceId(content::WebContents* contents) {
  return AerieWorkspacePartition::WorkspaceIdOf(
             contents->GetSiteInstance()
                 ->GetSecurityPrincipal()
                 .GetStoragePartitionConfig())
      .value_or(std::string());
}

}  // namespace

WorkspaceEraseHost::WorkspaceEraseHost(Profile* profile,
                                       TabModelService* service)
    : profile_(profile), service_(service) {}

WorkspaceEraseHost::~WorkspaceEraseHost() = default;

void WorkspaceEraseHost::CloseTabs(const std::string& workspace_id) {
  // A tab is of the Workspace whose partition it was made in; a tab never
  // changes Workspace (ADR 0006, constraint 2).
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != profile_) {
          return true;
        }
        TabStripModel* strip = browser->GetTabStripModel();
        std::vector<int> indices;
        for (int i = 0; i < strip->count(); ++i) {
          if (PartitionWorkspaceId(strip->GetWebContentsAt(i)) ==
              workspace_id) {
            indices.push_back(i);
          }
        }
        // From the last, so the indices of the others stay right.
        for (auto it = indices.rbegin(); it != indices.rend(); ++it) {
          strip->CloseWebContentsAt(*it, TabCloseTypes::CLOSE_NONE);
        }
        return true;
      });
}

void WorkspaceEraseHost::DropRecords(const std::string& workspace_id) {
  TabModel* model = service_->model();
  // Archive records are tab records that no row shows: every record of the
  // Workspace goes, live, sleeping or archived. Folders go after their tabs.
  std::vector<std::string> tabs;
  for (const auto& [id, tab] : model->tabs()) {
    if (tab.workspace_id == workspace_id) {
      tabs.push_back(id);
    }
  }
  for (const std::string& id : tabs) {
    model->RemoveTab(id);
  }
  std::vector<std::string> folders;
  for (const auto& [id, folder] : model->folders()) {
    if (folder.workspace_id == workspace_id) {
      folders.push_back(id);
    }
  }
  for (const std::string& id : folders) {
    model->RemoveFolder(id);
  }
}

void WorkspaceEraseHost::ErasePartition(const std::string& workspace_id,
                                        base::OnceClosure done) {
  // The persistent partition and the in-memory one (the Private Workspace,
  // issue #259, is the same call with the same id). A partition that was never
  // loaded in this run has nothing in memory to clear.
  std::vector<content::StoragePartitionConfig> loaded;
  for (bool in_memory : {false, true}) {
    auto config =
        AerieWorkspacePartition::ConfigFor(profile_, workspace_id, in_memory);
    if (config &&
        profile_->GetStoragePartition(*config, /*can_create=*/false)) {
      loaded.push_back(*config);
    }
  }
  const bool persistent_loaded = std::ranges::any_of(
      loaded, [](const auto& config) { return !config.in_memory(); });

  // The directory goes after the wipes: a wipe can touch the partition's
  // directory, and the delete must come last.
  base::OnceClosure after_wipes;
  if (persistent_loaded) {
    // A loaded partition keeps its files open, and Chromium cannot unload it.
    // Its data is wiped below; the directory is removed at the next start,
    // before any tab uses it.
    ScopedListPrefUpdate update(profile_->GetPrefs(), kPendingWorkspaceErase);
    const bool listed =
        std::ranges::any_of(*update, [&](const base::Value& value) {
          return value.is_string() && value.GetString() == workspace_id;
        });
    if (!listed) {
      update->Append(workspace_id);
    }
    after_wipes = std::move(done);
  } else {
    after_wipes = base::BindOnce(
        &DeleteDirectory,
        AerieWorkspacePartition::DirectoryFor(profile_->GetPath(),
                                              workspace_id),
        std::move(done));
  }

  if (loaded.empty()) {
    std::move(after_wipes).Run();
    return;
  }
  base::RepeatingClosure barrier =
      base::BarrierClosure(loaded.size(), std::move(after_wipes));
  content::BrowsingDataRemover* remover = profile_->GetBrowsingDataRemover();
  for (const content::StoragePartitionConfig& config : loaded) {
    auto filter = content::BrowsingDataFilterBuilder::Create(
        content::BrowsingDataFilterBuilder::Mode::kPreserve);
    filter->SetStoragePartitionConfig(config);
    remover->RemoveWithFilterAndReply(
        base::Time(), base::Time::Max(), kWipeMask, kWipeOrigins,
        std::move(filter), new RemovalDone(remover, barrier));
  }
}

void WorkspaceEraseHost::EraseGrants(const std::string& workspace_id,
                                     base::OnceClosure done) {
  const aerie_workspaces::WorkspacePermissionKey key(workspace_id);
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile_);
  if (map && key.is_workspace()) {
    for (const auto* info :
         *content_settings::WebsiteSettingsRegistry::GetInstance()) {
      map->ClearSettingsForOneTypeWithPredicate(
          info->type(), base::Time(), base::Time::Max(),
          base::BindRepeating(
              [](const aerie_workspaces::WorkspacePermissionKey& key,
                 const ContentSettingsPattern& primary,
                 const ContentSettingsPattern&) {
                return key.OwnsPattern(primary.ToString());
              },
              key));
    }
  }
  std::move(done).Run();
}

void WorkspaceEraseHost::RemovePendingDirectories() {
  PrefService* prefs = profile_->GetPrefs();
  std::vector<std::string> ids;
  for (const base::Value& value : prefs->GetList(kPendingWorkspaceErase)) {
    // Read from disk: the id check comes before the name is used.
    if (value.is_string() &&
        aerie_workspaces::IsValidWorkspaceId(value.GetString())) {
      ids.push_back(value.GetString());
    }
  }
  if (ids.empty()) {
    return;
  }
  prefs->SetList(kPendingWorkspaceErase, base::ListValue());
  for (const std::string& id : ids) {
    DeleteDirectory(
        AerieWorkspacePartition::DirectoryFor(profile_->GetPath(), id),
        base::DoNothing());
  }
}

void WorkspaceEraseHost::ForgetPending(const std::string& workspace_id) {
  ScopedListPrefUpdate update(profile_->GetPrefs(), kPendingWorkspaceErase);
  update->EraseIf([&](const base::Value& value) {
    return value.is_string() && value.GetString() == workspace_id;
  });
}

}  // namespace aerie_tab_model
