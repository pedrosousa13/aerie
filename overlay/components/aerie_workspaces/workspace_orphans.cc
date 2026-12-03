// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_orphans.h"

#include "components/aerie_workspaces/workspace_partition.h"

namespace aerie_workspaces {

std::vector<std::string> FindOrphanDirectoryNames(
    const base::FilePath& profile_path,
    const std::vector<std::string>& directory_names,
    const std::set<WorkspaceId>& listed) {
  std::set<std::string> known;
  for (const WorkspaceId& id : listed) {
    known.insert(AerieWorkspacePartition::DirectoryFor(profile_path, id)
                     .BaseName()
                     .AsUTF8Unsafe());
  }
  std::vector<std::string> orphans;
  for (const std::string& name : directory_names) {
    if (AerieWorkspacePartition::IsPartitionDirectoryName(name) &&
        !known.contains(name)) {
      orphans.push_back(name);
    }
  }
  return orphans;
}

bool OrphanDeletionAllowed(base::Time delete_begin,
                           base::Time delete_end,
                           bool filtered) {
  return !filtered && delete_begin.is_null() && delete_end.is_max();
}

}  // namespace aerie_workspaces
