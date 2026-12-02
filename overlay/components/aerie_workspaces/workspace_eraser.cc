// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_eraser.h"

#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "components/aerie_workspaces/workspace_partition.h"

namespace aerie_workspaces {

WorkspaceEraserRegistry::WorkspaceEraserRegistry() = default;
WorkspaceEraserRegistry::~WorkspaceEraserRegistry() = default;

base::ScopedClosureRunner WorkspaceEraserRegistry::Register(Eraser eraser) {
  const int id = next_id_++;
  erasers_.push_back({id, std::move(eraser)});
  return base::ScopedClosureRunner(base::BindOnce(
      &WorkspaceEraserRegistry::Unregister, weak_factory_.GetWeakPtr(), id));
}

void WorkspaceEraserRegistry::Unregister(int id) {
  erasers_.remove_if([id](const Entry& entry) { return entry.id == id; });
}

void WorkspaceEraserRegistry::EraseAll(const std::string& workspace_id,
                                       base::OnceClosure all_done) {
  // Copy first: an eraser may register or unregister another one.
  std::vector<Eraser> erasers;
  for (const Entry& entry : erasers_) {
    erasers.push_back(entry.eraser);
  }
  if (erasers.empty()) {
    std::move(all_done).Run();
    return;
  }
  base::RepeatingClosure barrier =
      base::BarrierClosure(erasers.size(), std::move(all_done));
  for (const Eraser& eraser : erasers) {
    eraser.Run(workspace_id, barrier);
  }
}

WorkspaceEraser::WorkspaceEraser(Host* host, WorkspaceEraserRegistry* registry)
    : host_(host), registry_(registry) {}

WorkspaceEraser::~WorkspaceEraser() = default;

void WorkspaceEraser::Erase(const std::string& workspace_id,
                            base::OnceClosure done) {
  if (!IsValidWorkspaceId(workspace_id)) {
    std::move(done).Run();
    return;
  }
  host_->CloseTabs(workspace_id);
  host_->DropRecords(workspace_id);
  // The partition, the grants and the registered erasers.
  base::RepeatingClosure barrier = base::BarrierClosure(3, std::move(done));
  host_->ErasePartition(workspace_id, barrier);
  host_->EraseGrants(workspace_id, barrier);
  registry_->EraseAll(workspace_id, barrier);
}

}  // namespace aerie_workspaces
