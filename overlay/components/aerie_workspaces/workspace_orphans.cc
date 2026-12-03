// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_orphans.h"

#include <algorithm>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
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

bool OrphanDeletionAllowed(const OrphanClearRequest& request) {
  return request.tab_model_read_ok && !request.narrowed_to_sites &&
         request.delete_begin.is_null() && request.delete_end.is_max();
}

OrphanClaims::~OrphanClaims() = default;

void OrphanClaims::Cancel(const std::string& name) {
  base::AutoLock lock(lock_);
  cancelled_.insert(name);
}

std::vector<base::FilePath> OrphanClaims::Claim(
    const std::string& name,
    const std::vector<base::FilePath>& dirs) {
  std::vector<base::FilePath> moved;
  base::AutoLock lock(lock_);
  if (cancelled_.contains(name)) {
    return moved;
  }
  for (const base::FilePath& dir : dirs) {
    if (!base::PathExists(dir) || base::IsLink(dir)) {
      continue;
    }
    const base::FilePath trash =
        dir.DirName().Append(dir.BaseName().value() + kTrashSuffix);
    base::DeletePathRecursively(trash);
    if (base::Move(dir, trash)) {
      moved.push_back(trash);
    }
  }
  return moved;
}

void SweepOrphanTrash(const std::vector<base::FilePath>& roots) {
  const base::FilePath::StringType pattern =
      base::FilePath::FromUTF8Unsafe(std::string("*") +
                                     OrphanClaims::kTrashSuffix)
          .value();
  for (const base::FilePath& root : roots) {
    if (root.empty()) {
      continue;
    }
    base::FileEnumerator leftovers(root, /*recursive=*/false,
                                   base::FileEnumerator::DIRECTORIES, pattern);
    for (base::FilePath dir = leftovers.Next(); !dir.empty();
         dir = leftovers.Next()) {
      base::DeletePathRecursively(dir);
    }
  }
}

OrphanClaimSet::OrphanClaimSet() = default;
OrphanClaimSet::~OrphanClaimSet() = default;

scoped_refptr<OrphanClaims> OrphanClaimSet::Start() {
  auto claims = base::MakeRefCounted<OrphanClaims>();
  in_flight_.push_back(claims);
  return claims;
}

void OrphanClaimSet::Release(const scoped_refptr<OrphanClaims>& claims) {
  std::erase(in_flight_, claims);
}

void OrphanClaimSet::CancelAll(const std::string& name) {
  for (const scoped_refptr<OrphanClaims>& claims : in_flight_) {
    claims->Cancel(name);
  }
}

}  // namespace aerie_workspaces
