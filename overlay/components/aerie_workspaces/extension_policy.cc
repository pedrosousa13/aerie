// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/extension_policy.h"

#include "components/aerie_workspaces/workspace_partition.h"
#include "content/public/browser/aerie_workspace_partition.h"

namespace aerie_workspaces {

bool ExtensionMayRunInWorkspace(const ExtensionWorkspaceFacts& extension,
                                const WorkspaceScope& scope) {
  if (extension.is_component || scope.is_no_workspace()) {
    return true;
  }
  if (scope.is_unknown() || !IsValidWorkspaceId(scope.workspace_id())) {
    return false;
  }
  const bool is_home = !extension.home_workspace_id.empty() &&
                       scope.workspace_id() == extension.home_workspace_id;
  return is_home || extension.allowed_in_all_workspaces;
}

WorkspaceScope WorkspaceScopeOfPartition(
    const content::StoragePartitionConfig& config) {
  if (config.partition_domain() == content::kAerieWorkspacePartitionDomain) {
    return WorkspaceScope::InWorkspace(config.partition_name());
  }
  if (config.partition_domain().empty()) {
    return WorkspaceScope::NoWorkspace();
  }
  return WorkspaceScope::Unknown();
}

WorkspaceScope WorkspaceScopeOfSource(
    bool browser_initiated,
    const content::StoragePartitionConfig* partition) {
  if (partition) {
    return WorkspaceScopeOfPartition(*partition);
  }
  return browser_initiated ? WorkspaceScope::NoWorkspace()
                           : WorkspaceScope::Unknown();
}

}  // namespace aerie_workspaces
