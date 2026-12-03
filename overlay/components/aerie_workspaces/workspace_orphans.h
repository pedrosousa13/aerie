// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ORPHANS_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ORPHANS_H_

#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"
#include "components/aerie_workspaces/workspace_id.h"

namespace aerie_workspaces {

// Which of the partition directories in `directory_names` (the names found
// under AerieWorkspacePartition::RootDirectory) belong to no Workspace in
// `listed` (issue #344, ADR 0006 constraint 7). A directory is named by a hash
// of the id, which cannot be turned back into an id, so each listed id is
// hashed instead. A name that is not a partition hash is never returned: it is
// not Aerie's to remove. A Workspace in the list is never an orphan, whether
// it has a tab or not.
std::vector<std::string> FindOrphanDirectoryNames(
    const base::FilePath& profile_path,
    const std::vector<std::string>& directory_names,
    const std::set<WorkspaceId>& listed);

// Whether a "Clear browsing data" with this range and filter may delete whole
// orphan directories. Only a clear of all time that is not narrowed to some
// sites may: "last hour" or "these sites" must leave data the user did not
// ask to clear.
bool OrphanDeletionAllowed(base::Time delete_begin,
                           base::Time delete_end,
                           bool filtered);

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ORPHANS_H_
