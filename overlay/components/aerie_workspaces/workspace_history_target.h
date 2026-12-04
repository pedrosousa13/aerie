// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_HISTORY_TARGET_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_HISTORY_TARGET_H_

#include <optional>

#include "components/aerie_workspaces/workspace_id.h"
#include "content/public/browser/storage_partition_config.h"

namespace aerie_workspaces {

// Which history a tab records into (issue #345, ADR 0006 gap G8). Decided from
// the storage partition of the tab, which is fixed for the life of the tab and
// is the one place the tab's Workspace and its renderer's partition agree.
struct HistoryTarget {
  enum class Kind {
    // The profile's own HistoryService: a tab with no Workspace, and a tab
    // whose Workspace cannot be told. A call site that cannot tell may only mix
    // into this history, never into another Workspace's.
    kProfile,
    // The HistoryService of `workspace`.
    kWorkspace,
    // No history at all: a Workspace that keeps nothing on disk (the Private
    // Workspace, issue #259).
    kNone,
  };
  Kind kind = Kind::kProfile;
  std::optional<WorkspaceId> workspace;
};

HistoryTarget HistoryTargetFor(const content::StoragePartitionConfig& config);

// Whether the visited-link table of the history of `table_workspace` (nullopt:
// the profile's history) may be sent to a renderer of `renderer_partition`. A
// Workspace's table goes to the renderers of that Workspace's persistent
// partition and to no other. The profile's table goes to every renderer that is
// in no Workspace partition at all, an in-memory or malformed one included.
bool VisitedTableReaches(
    const std::optional<WorkspaceId>& table_workspace,
    const content::StoragePartitionConfig& renderer_partition);

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_HISTORY_TARGET_H_
