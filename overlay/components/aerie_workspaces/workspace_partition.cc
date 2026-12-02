// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_partition.h"

#include <algorithm>

#include "base/strings/string_util.h"
#include "content/public/browser/aerie_workspace_partition.h"
#include "content/public/browser/browser_context.h"

namespace aerie_workspaces {

bool IsValidWorkspaceId(std::string_view id) {
  return !id.empty() && id.size() <= kMaxWorkspaceIdLength &&
         std::ranges::all_of(id, [](char c) {
           return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-';
         });
}

// static
std::optional<content::StoragePartitionConfig>
AerieWorkspacePartition::ConfigFor(content::BrowserContext* context,
                                   std::string_view workspace_id,
                                   bool in_memory) {
  if (!IsValidWorkspaceId(workspace_id) || !context ||
      context->IsOffTheRecord()) {
    return std::nullopt;
  }
  return content::StoragePartitionConfig::Create(
      context, content::kAerieWorkspacePartitionDomain, workspace_id,
      in_memory);
}

// static
bool AerieWorkspacePartition::IsWorkspacePartition(
    const content::StoragePartitionConfig& config) {
  return config.partition_domain() == content::kAerieWorkspacePartitionDomain &&
         IsValidWorkspaceId(config.partition_name());
}

// static
std::optional<std::string> AerieWorkspacePartition::WorkspaceIdOf(
    const content::StoragePartitionConfig& config) {
  if (!IsWorkspacePartition(config)) {
    return std::nullopt;
  }
  return config.partition_name();
}

}  // namespace aerie_workspaces
