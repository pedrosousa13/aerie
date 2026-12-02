// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_PARTITION_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_PARTITION_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "content/public/browser/storage_partition_config.h"

namespace content {
class BrowserContext;
}

namespace aerie_workspaces {

// The longest Workspace id that names a partition.
inline constexpr size_t kMaxWorkspaceIdLength = 64;

// A Workspace id is 1 to kMaxWorkspaceIdLength lowercase ASCII letters,
// digits and '-' (ids are random UUIDs, ADR 0006; Chromium wants a lowercase
// partition name).
// The id becomes the partition name, so nothing else may reach it (ADR 0006,
// issue #343): no '/', no "..", no empty id.
bool IsValidWorkspaceId(std::string_view id);

// The storage partition of a Workspace (ADR 0006, option 2). One profile, one
// non-default StoragePartition for each Workspace: domain `aerieworkspace`,
// name the Workspace id.
class AerieWorkspacePartition {
 public:
  // The config of `workspace_id`, persistent on disk, or `in_memory` for the
  // Private Workspace (issue #259). No config for an id that fails
  // IsValidWorkspaceId, and none for an off-the-record `context`: Workspaces
  // are off in incognito windows. The name is never logged or sent.
  static std::optional<content::StoragePartitionConfig> ConfigFor(
      content::BrowserContext* context,
      std::string_view workspace_id,
      bool in_memory = false);

  // Where a persistent Workspace partition keeps its files:
  // <profile>/Storage/ext/aerieworkspace/<hash of the id>. Chromium makes the
  // same name (StoragePartitionImplMap::GetStoragePartitionPath: the first 6
  // bytes of the SHA-256 of the name, in hex), and the browser test compares the
  // two. The directory name is a hash, so it cannot be turned back into an id.
  // Empty for an id that fails IsValidWorkspaceId.
  static base::FilePath DirectoryFor(const base::FilePath& profile_path,
                                     std::string_view workspace_id);

  // True when `config` is a Workspace partition: the Workspace domain and a
  // valid id as the name.
  static bool IsWorkspacePartition(const content::StoragePartitionConfig& config);

  // The Workspace id of `config`, or nullopt for the default partition and for
  // any partition that is not a Workspace's.
  static std::optional<std::string> WorkspaceIdOf(
      const content::StoragePartitionConfig& config);
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_PARTITION_H_
