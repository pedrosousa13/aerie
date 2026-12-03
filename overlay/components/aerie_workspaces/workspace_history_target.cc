// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_history_target.h"

#include "content/public/browser/aerie_workspace_partition.h"

namespace aerie_workspaces {

namespace {

bool IsWorkspaceDomain(const content::StoragePartitionConfig& config) {
  return config.partition_domain() == content::kAerieWorkspacePartitionDomain;
}

}  // namespace

HistoryTarget HistoryTargetFor(const content::StoragePartitionConfig& config) {
  HistoryTarget target;
  if (!IsWorkspaceDomain(config)) {
    return target;
  }
  if (config.in_memory()) {
    target.kind = HistoryTarget::Kind::kNone;
    return target;
  }
  std::optional<WorkspaceId> id = WorkspaceId::FromString(config.partition_name());
  if (id) {
    target.kind = HistoryTarget::Kind::kWorkspace;
    target.workspace = std::move(id);
  }
  return target;
}

bool VisitedTableReaches(
    const std::optional<WorkspaceId>& table_workspace,
    const content::StoragePartitionConfig& renderer_partition) {
  if (!table_workspace) {
    return !IsWorkspaceDomain(renderer_partition);
  }
  if (!IsWorkspaceDomain(renderer_partition) || renderer_partition.in_memory()) {
    return false;
  }
  return renderer_partition.partition_name() == table_workspace->value();
}

}  // namespace aerie_workspaces
