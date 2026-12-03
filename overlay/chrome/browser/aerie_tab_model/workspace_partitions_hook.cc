// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_partitions_hook.h"

#include <set>
#include <string>

#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "content/public/browser/storage_partition.h"

namespace aerie_tab_model {

std::vector<content::StoragePartitionConfig> UsedWorkspacePartitions(
    Profile* profile) {
  std::set<content::StoragePartitionConfig> partitions;
  if (!profile || profile->IsOffTheRecord()) {
    return {};
  }
  if (TabModelService* service =
          TabModelServiceFactory::GetForProfile(profile)) {
    for (const auto& id : service->UsedWorkspaceIds()) {
      if (auto config =
              aerie_workspaces::AerieWorkspacePartition::ConfigFor(profile,
                                                                   id)) {
        partitions.insert(*config);
      }
    }
  }
  profile->ForEachLoadedStoragePartition(
      [&partitions](content::StoragePartition* partition) {
        if (aerie_workspaces::AerieWorkspacePartition::IsWorkspacePartition(
                partition->GetConfig())) {
          partitions.insert(partition->GetConfig());
        }
      });
  return std::vector<content::StoragePartitionConfig>(partitions.begin(),
                                                      partitions.end());
}

void RemoveOrphanWorkspaceDirectories(Profile* profile,
                                      base::Time delete_begin,
                                      base::Time delete_end,
                                      bool narrowed_to_sites) {
  if (!profile || profile->IsOffTheRecord()) {
    return;
  }
  if (TabModelService* service =
          TabModelServiceFactory::GetForProfile(profile)) {
    service->RemoveOrphanWorkspaceDirectories(delete_begin, delete_end,
                                              narrowed_to_sites);
  }
}

}  // namespace aerie_tab_model
