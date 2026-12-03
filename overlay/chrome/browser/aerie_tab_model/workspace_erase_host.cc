// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_erase_host.h"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/files/file_enumerator.h"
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
#include "components/aerie_workspaces/workspace_id.h"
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
using aerie_workspaces::WorkspaceId;

// Every kind of data a partition holds: cookies, every storage type (local
// storage, IndexedDB, service workers, Cache Storage, file systems, ...), the
// HTTP cache and the code cache.
constexpr uint64_t kWipeMask =
    content::BrowsingDataRemover::DATA_TYPE_ON_STORAGE_PARTITION;
constexpr uint64_t kWipeOrigins =
    content::BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB |
    content::BrowsingDataRemover::ORIGIN_TYPE_PROTECTED_WEB;

// Waits for one removal of the BrowsingDataRemover, runs `done` when it ends,
// and deletes itself. The remover does not own its observers, so whoever
// creates one hands it over.
class SelfDeletingRemovalObserver
    : public content::BrowsingDataRemover::Observer {
 public:
  SelfDeletingRemovalObserver(content::BrowsingDataRemover* remover,
                              base::OnceClosure done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);
  }

  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    remover_->RemoveObserver(this);
    std::move(done_).Run();
    delete this;
  }

 private:
  ~SelfDeletingRemovalObserver() override = default;

  raw_ptr<content::BrowsingDataRemover> remover_;
  base::OnceClosure done_;
};

// Deletes a directory and everything in it, on the thread pool. An empty path
// never reaches the delete.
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

// Deletes the partition directories under `root` whose names are not in
// `known`. Only a real directory with the name of a partition hash is touched:
// a link, a file or any other name stays.
void DeleteOrphanDirectories(const base::FilePath& root,
                             const std::set<std::string>& known) {
  base::FileEnumerator entries(root, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES);
  for (base::FilePath dir = entries.Next(); !dir.empty();
       dir = entries.Next()) {
    const std::string name = dir.BaseName().AsUTF8Unsafe();
    if (AerieWorkspacePartition::IsPartitionDirectoryName(name) &&
        !known.contains(name) && !base::IsLink(dir)) {
      base::DeletePathRecursively(dir);
    }
  }
}

// The Workspace of a tab: the one whose partition the tab was made in.
std::optional<WorkspaceId> PartitionWorkspace(content::WebContents* contents) {
  return AerieWorkspacePartition::WorkspaceOf(
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig());
}

// Whether the pending-erase list names `workspace_id`.
bool IsListed(const base::ListValue& list, const WorkspaceId& workspace_id) {
  return std::ranges::any_of(list, [&](const base::Value& value) {
    return value.is_string() && value.GetString() == workspace_id.value();
  });
}

}  // namespace

WorkspaceEraseHost::WorkspaceEraseHost(Profile* profile,
                                       TabModelService* service)
    : profile_(profile), service_(service) {}

WorkspaceEraseHost::~WorkspaceEraseHost() = default;

void WorkspaceEraseHost::CloseTabs(const WorkspaceId& workspace_id) {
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
          if (PartitionWorkspace(strip->GetWebContentsAt(i)) == workspace_id) {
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

void WorkspaceEraseHost::DropRecords(const WorkspaceId& workspace_id) {
  service_->model()->RemoveWorkspace(workspace_id.value());
}

void WorkspaceEraseHost::QueuePending(const WorkspaceId& workspace_id) {
  ScopedListPrefUpdate update(profile_->GetPrefs(), kPendingWorkspaceErase);
  if (!IsListed(*update, workspace_id)) {
    update->Append(workspace_id.value());
  }
}

void WorkspaceEraseHost::ErasePartition(const WorkspaceId& workspace_id,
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
    // A live partition's files cannot be removed: Chromium keeps them open and
    // has no way to unload a StoragePartition (its own AsyncObliterate also
    // leaves the directory of a loaded partition for the next start). The
    // data is already gone, because the wipes below clear every storage type
    // through the BrowsingDataRemover, which is what ClearData does for a
    // partition. Only the empty directory waits: the next start removes it
    // before any tab uses a partition (RemovePendingDirectories).
    QueuePending(workspace_id);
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
        std::move(filter), new SelfDeletingRemovalObserver(remover, barrier));
  }
}

void WorkspaceEraseHost::EraseGrants(const WorkspaceId& workspace_id,
                                     base::OnceClosure done) {
  const aerie_workspaces::WorkspacePermissionKey key(workspace_id);
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile_);
  if (map) {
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
  std::vector<WorkspaceId> ids;
  for (const base::Value& value : prefs->GetList(kPendingWorkspaceErase)) {
    // Read from disk: the string is validated here, once.
    if (!value.is_string()) {
      continue;
    }
    if (std::optional<WorkspaceId> id =
            WorkspaceId::FromString(value.GetString())) {
      ids.push_back(*id);
    }
  }
  if (ids.empty()) {
    return;
  }
  prefs->SetList(kPendingWorkspaceErase, base::ListValue());
  for (const WorkspaceId& id : ids) {
    DeleteDirectory(
        AerieWorkspacePartition::DirectoryFor(profile_->GetPath(), id),
        base::DoNothing());
  }
}

void WorkspaceEraseHost::ForgetPending(const WorkspaceId& workspace_id) {
  ScopedListPrefUpdate update(profile_->GetPrefs(), kPendingWorkspaceErase);
  update->EraseIf([&](const base::Value& value) {
    return value.is_string() && value.GetString() == workspace_id.value();
  });
}

void WorkspaceEraseHost::RemoveOrphanDirectories() {
  // A directory is named by a hash, which cannot be turned back into an id, so
  // the known Workspaces are hashed instead: any directory that matches the
  // hash of no Workspace of the Tab Model is an orphan (a Workspace removed
  // without an erase, a crash leftover). This is the same idea as Chromium's
  // own garbage collection of partitions.
  std::set<std::string> known;
  auto keep = [&](const WorkspaceId& id) {
    known.insert(
        AerieWorkspacePartition::DirectoryFor(profile_->GetPath(), id)
            .BaseName()
            .AsUTF8Unsafe());
  };
  for (const WorkspaceId& id : service_->UsedWorkspaceIds()) {
    keep(id);
  }
  // A loaded partition of an unknown Workspace has its files open: queue it
  // for the next start, like an erase of a loaded partition.
  profile_->ForEachLoadedStoragePartition(
      [&](content::StoragePartition* partition) {
        const content::StoragePartitionConfig& config = partition->GetConfig();
        std::optional<WorkspaceId> id =
            AerieWorkspacePartition::WorkspaceOf(config);
        if (id && !config.in_memory()) {
          const std::string name =
              AerieWorkspacePartition::DirectoryFor(profile_->GetPath(), *id)
                  .BaseName()
                  .AsUTF8Unsafe();
          if (!known.contains(name)) {
            QueuePending(*id);
            known.insert(name);
          }
        }
      });
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&DeleteOrphanDirectories,
                     AerieWorkspacePartition::RootDirectory(
                         profile_->GetPath()),
                     std::move(known)));
}

}  // namespace aerie_tab_model
