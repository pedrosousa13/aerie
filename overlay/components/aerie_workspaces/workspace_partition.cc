// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_partition.h"

#include <algorithm>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "content/public/browser/aerie_workspace_partition.h"
#include "content/public/browser/browser_context.h"
#include "crypto/hash.h"

namespace aerie_workspaces {

namespace {
// The first bytes of the SHA-256 of the partition name that Chromium puts in
// the directory name.
constexpr size_t kPartitionNameHashBytes = 6;
}  // namespace

// static
std::optional<content::StoragePartitionConfig>
AerieWorkspacePartition::ConfigFor(content::BrowserContext* context,
                                   const WorkspaceId& workspace_id,
                                   bool in_memory) {
  if (!context || context->IsOffTheRecord()) {
    return std::nullopt;
  }
  return content::StoragePartitionConfig::Create(
      context, content::kAerieWorkspacePartitionDomain, workspace_id.value(),
      in_memory);
}

// static
std::optional<content::StoragePartitionConfig>
AerieWorkspacePartition::ConfigFor(content::BrowserContext* context,
                                   std::string_view workspace_id,
                                   bool in_memory) {
  std::optional<WorkspaceId> id = WorkspaceId::FromString(workspace_id);
  if (!id) {
    return std::nullopt;
  }
  return ConfigFor(context, *id, in_memory);
}

// static
base::FilePath AerieWorkspacePartition::DirectoryFor(
    const base::FilePath& profile_path,
    const WorkspaceId& workspace_id) {
  // The same size as kPartitionNameHashBytes in
  // content/browser/storage_partition_impl_map.cc.
  const auto hash = crypto::hash::Sha256(workspace_id.value());
  return RootDirectory(profile_path)
      .AppendASCII(base::HexEncode(
          base::span(hash).first<kPartitionNameHashBytes>()));
}

// static
base::FilePath AerieWorkspacePartition::RootDirectory(
    const base::FilePath& profile_path) {
  return profile_path.AppendASCII("Storage")
      .AppendASCII("ext")
      .AppendASCII(content::kAerieWorkspacePartitionDomain);
}

// static
bool AerieWorkspacePartition::IsPartitionDirectoryName(std::string_view name) {
  return name.size() == kPartitionNameHashBytes * 2 &&
         std::ranges::all_of(name, [](char c) {
           return base::IsAsciiDigit(c) || (c >= 'A' && c <= 'F');
         });
}

// static
bool AerieWorkspacePartition::IsWorkspacePartition(
    const content::StoragePartitionConfig& config) {
  return WorkspaceOf(config).has_value();
}

// static
std::optional<WorkspaceId> AerieWorkspacePartition::WorkspaceOf(
    const content::StoragePartitionConfig& config) {
  if (config.partition_domain() != content::kAerieWorkspacePartitionDomain) {
    return std::nullopt;
  }
  return WorkspaceId::FromString(config.partition_name());
}

// static
std::optional<std::string> AerieWorkspacePartition::WorkspaceIdOf(
    const content::StoragePartitionConfig& config) {
  std::optional<WorkspaceId> id = WorkspaceOf(config);
  if (!id) {
    return std::nullopt;
  }
  return id->value();
}

}  // namespace aerie_workspaces
