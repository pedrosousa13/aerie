// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_erase_host.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/memory/ref_counted.h"
#include "base/synchronization/lock.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_paths_internal.h"
#include "chrome/common/pref_names.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_list.h"
#include "components/aerie_workspaces/workspace_orphans.h"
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

constexpr char kTrashSuffix[] = ".aerie-trash";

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

// Deletes directories and everything in them, on the thread pool. An empty
// path never reaches the delete.
void DeleteDirectories(std::vector<base::FilePath> paths,
                       base::OnceClosure done) {
  std::erase_if(paths, [](const base::FilePath& path) { return path.empty(); });
  if (paths.empty()) {
    std::move(done).Run();
    return;
  }
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(
          [](const std::vector<base::FilePath>& dirs) {
            for (const base::FilePath& dir : dirs) {
              base::DeletePathRecursively(dir);
            }
          },
          std::move(paths)),
      std::move(done));
}

// The directory name that a partition directory has, for `id`.
std::string DirectoryNameOf(const base::FilePath& profile_path,
                            const WorkspaceId& id) {
  return AerieWorkspacePartition::DirectoryFor(profile_path, id)
      .BaseName()
      .AsUTF8Unsafe();
}

// Same as chrome_browser_net::GetDiskCacheDir: the cache directory that policy
// or the command line chose, or empty.
base::FilePath ConfiguredDiskCacheDir() {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state) {
    return base::FilePath();
  }
  const PrefService::Preference* pref =
      local_state->FindPreference(prefs::kDiskCacheDir);
  if (!pref || pref->IsUserControlled()) {
    return base::FilePath();
  }
  const base::FilePath dir = local_state->GetFilePath(prefs::kDiskCacheDir);
  if (dir.empty() || !dir.IsAbsolute() || dir.ReferencesParent()) {
    return base::FilePath();
  }
  return dir.StripTrailingSeparators();
}

// Every directory that holds data of the partition whose directory is named
// `name`: the partition directory in the profile, and the places where
// Chromium keeps the HTTP cache and the code cache of a non-default partition
// outside the profile. On Linux, when the profile is under ~/.config, that is
// the same path under ~/.cache (chrome::GetUserCacheDirectory); with a
// configured disk cache directory it is <dir>/<name> for the HTTP cache and
// <dir>/<profile name>/Storage/ext/aerieworkspace/<name> for the code cache
// (profile_network_context_service.cc, chrome_content_browser_client.cc). Any
// of them can exist while the partition directory is gone, so erase deletes
// them all.
std::vector<base::FilePath> DataDirectoriesOf(
    const base::FilePath& profile_path,
    const std::string& name) {
  const base::FilePath partition_dir =
      AerieWorkspacePartition::RootDirectory(profile_path).AppendASCII(name);
  std::vector<base::FilePath> dirs = {partition_dir};
  base::FilePath cache_of_partition;
  chrome::GetUserCacheDirectory(partition_dir, &cache_of_partition);
  if (cache_of_partition != partition_dir) {
    dirs.push_back(cache_of_partition);
  }
  const base::FilePath disk_cache_dir = ConfiguredDiskCacheDir();
  if (!disk_cache_dir.empty()) {
    base::FilePath cache_of_profile;
    chrome::GetUserCacheDirectory(profile_path, &cache_of_profile);
    dirs.push_back(disk_cache_dir.AppendASCII(name));
    dirs.push_back(
        AerieWorkspacePartition::RootDirectory(
            disk_cache_dir.Append(cache_of_profile.BaseName()))
            .AppendASCII(name));
  }
  return dirs;
}

// The names of the real directories under `root` that can be partition
// directories. A link or a file is left out.
std::vector<std::string> ListPartitionDirectories(
    const base::FilePath& root) {
  std::vector<std::string> names;
  base::FileEnumerator entries(root, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES);
  for (base::FilePath dir = entries.Next(); !dir.empty();
       dir = entries.Next()) {
    const std::string name = dir.BaseName().AsUTF8Unsafe();
    if (AerieWorkspacePartition::IsPartitionDirectoryName(name) &&
        !base::IsLink(dir)) {
      names.push_back(name);
    }
  }
  return names;
}

}  // namespace

// The orphan directories of one "Clear browsing data" that were claimed for
// deletion. A Workspace that is created after the claim is made cancels its
// directory's name; the thread pool checks the cancellation, under the lock,
// at the moment it moves a directory out of the way. After that move the
// directory is gone from its name, so a Workspace that is created later makes
// a fresh one, and the delete of the moved directory cannot touch it.
class OrphanClaims : public base::RefCountedThreadSafe<OrphanClaims> {
 public:
  // The UI thread: a Workspace whose directory is `name` was created.
  void Cancel(const std::string& name) {
    base::AutoLock lock(lock_);
    cancelled_.insert(name);
  }

  // The pool: moves each of `dirs` to a name that is no partition's, unless
  // `name` was cancelled. Returns the moved directories.
  std::vector<base::FilePath> Claim(const std::string& name,
                                    const std::vector<base::FilePath>& dirs) {
    std::vector<base::FilePath> moved;
    base::AutoLock lock(lock_);
    if (cancelled_.contains(name)) {
      return moved;
    }
    for (const base::FilePath& dir : dirs) {
      if (!base::PathExists(dir) || base::IsLink(dir)) {
        continue;
      }
      const base::FilePath trash =
          dir.DirName().Append(dir.BaseName().value() + kTrashSuffix);
      base::DeletePathRecursively(trash);
      if (base::Move(dir, trash)) {
        moved.push_back(trash);
      }
    }
    return moved;
  }

 private:
  friend class base::RefCountedThreadSafe<OrphanClaims>;
  ~OrphanClaims() = default;

  base::Lock lock_;
  std::set<std::string> cancelled_;
};

// An orphan to delete: the name of its partition directory and every
// directory that holds its data.
struct OrphanTarget {
  std::string name;
  std::vector<base::FilePath> dirs;
};

// The pool: first removes what an earlier run left half-deleted, then claims
// and deletes each orphan.
void ClaimAndDeleteOrphans(const base::FilePath& root,
                           std::vector<OrphanTarget> targets,
                           scoped_refptr<OrphanClaims> claims) {
  base::FileEnumerator leftovers(root, /*recursive=*/false,
                                 base::FileEnumerator::DIRECTORIES,
                                 FILE_PATH_LITERAL("*.aerie-trash"));
  for (base::FilePath dir = leftovers.Next(); !dir.empty();
       dir = leftovers.Next()) {
    base::DeletePathRecursively(dir);
  }
  for (const OrphanTarget& target : targets) {
    for (const base::FilePath& trash :
         claims->Claim(target.name, target.dirs)) {
      base::DeletePathRecursively(trash);
    }
  }
}

namespace {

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
  // The Workspace is gone from the list too, so nothing enumerates it again
  // (ADR 0006 constraint 7).
  service_->UnlistWorkspace(workspace_id);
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
    // Not loaded: nothing holds the files open. The partition directory and
    // the HTTP and code cache outside the profile go together.
    after_wipes = base::BindOnce(
        &DeleteDirectories,
        DataDirectoriesOf(profile_->GetPath(),
                          DirectoryNameOf(profile_->GetPath(), workspace_id)),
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
    DeleteDirectories(
        DataDirectoriesOf(profile_->GetPath(),
                          DirectoryNameOf(profile_->GetPath(), id)),
        base::DoNothing());
  }
}

void WorkspaceEraseHost::ForgetPending(const WorkspaceId& workspace_id) {
  ScopedListPrefUpdate update(profile_->GetPrefs(), kPendingWorkspaceErase);
  update->EraseIf([&](const base::Value& value) {
    return value.is_string() && value.GetString() == workspace_id.value();
  });
}

void WorkspaceEraseHost::CancelOrphanDeletion(
    const WorkspaceId& workspace_id) {
  if (claims_) {
    claims_->Cancel(DirectoryNameOf(profile_->GetPath(), workspace_id));
  }
}

void WorkspaceEraseHost::RemoveOrphanDirectories(base::Time delete_begin,
                                                 base::Time delete_end,
                                                 bool filtered) {
  // "Last hour" and a clear of some sites leave the directories alone.
  if (!aerie_workspaces::OrphanDeletionAllowed(delete_begin, delete_end,
                                               filtered)) {
    return;
  }
  // The Workspace list of a profile from before the list existed is filled
  // from the Tab Model when it has loaded; until then it can be incomplete,
  // and a Workspace missing from it would look like an orphan.
  if (!service_->loaded()) {
    return;
  }
  // The directories are listed on the pool; which of them are orphans is
  // decided on the UI thread afterwards, against the list as it is then, so a
  // Workspace that was created in between is never taken for an orphan.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&ListPartitionDirectories,
                     AerieWorkspacePartition::RootDirectory(
                         profile_->GetPath())),
      base::BindOnce(&WorkspaceEraseHost::DeleteOrphans,
                     weak_factory_.GetWeakPtr()));
}

void WorkspaceEraseHost::DeleteOrphans(
    std::vector<std::string> directory_names) {
  const std::vector<WorkspaceId> used = service_->UsedWorkspaceIds();
  const std::set<WorkspaceId> listed(used.begin(), used.end());
  const std::vector<std::string> orphans =
      aerie_workspaces::FindOrphanDirectoryNames(
          profile_->GetPath(), directory_names, listed);
  std::set<std::string> remaining(orphans.begin(), orphans.end());
  // A loaded partition of an unlisted Workspace has its files open: queue it
  // for the next start, like an erase of a loaded partition.
  profile_->ForEachLoadedStoragePartition(
      [&](content::StoragePartition* partition) {
        const content::StoragePartitionConfig& config = partition->GetConfig();
        std::optional<WorkspaceId> id =
            AerieWorkspacePartition::WorkspaceOf(config);
        if (!id || config.in_memory()) {
          return;
        }
        const std::string name = DirectoryNameOf(profile_->GetPath(), *id);
        if (remaining.erase(name) > 0) {
          QueuePending(*id);
        }
      });
  std::vector<OrphanTarget> targets;
  for (const std::string& name : remaining) {
    targets.push_back({name, DataDirectoriesOf(profile_->GetPath(), name)});
  }
  if (targets.empty()) {
    return;
  }
  claims_ = base::MakeRefCounted<OrphanClaims>();
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&ClaimAndDeleteOrphans,
                     AerieWorkspacePartition::RootDirectory(
                         profile_->GetPath()),
                     std::move(targets), claims_));
}

}  // namespace aerie_tab_model
