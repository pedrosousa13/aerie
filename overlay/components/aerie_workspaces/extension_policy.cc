// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/extension_policy.h"

#include "components/aerie_workspaces/workspace_partition.h"
#include "content/public/browser/aerie_workspace_partition.h"

namespace aerie_workspaces {

bool ExtensionMayRunInWorkspace(const ExtensionWorkspaceFacts& extension,
                                const std::optional<std::string>& workspace) {
  if (!workspace) {
    return true;
  }
  if (extension.is_component) {
    return true;
  }
  return extension.allowed_in_all_workspaces && IsValidWorkspaceId(*workspace);
}

std::optional<std::string> WorkspaceOfPartition(
    const content::StoragePartitionConfig& config) {
  if (config.partition_domain() != content::kAerieWorkspacePartitionDomain) {
    return std::nullopt;
  }
  return config.partition_name();
}

}  // namespace aerie_workspaces
