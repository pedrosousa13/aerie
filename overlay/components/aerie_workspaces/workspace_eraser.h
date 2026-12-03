// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ERASER_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ERASER_H_

#include <list>
#include <string>

#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/aerie_workspaces/workspace_id.h"

namespace aerie_workspaces {

// The erasers that other issues add to the removal of a Workspace (issue #344,
// ADR 0006, gap G3). The history issue (#345) registers the files of the
// Workspace's history here. Each eraser gets the id of the Workspace and a
// closure to run when it is done. It must be done once the data is gone.
class WorkspaceEraserRegistry {
 public:
  using Eraser =
      base::RepeatingCallback<void(const WorkspaceId& workspace_id,
                                   base::OnceClosure done)>;

  WorkspaceEraserRegistry();
  WorkspaceEraserRegistry(const WorkspaceEraserRegistry&) = delete;
  WorkspaceEraserRegistry& operator=(const WorkspaceEraserRegistry&) = delete;
  ~WorkspaceEraserRegistry();

  // Adds `eraser`. It stays registered until the returned closure runs or is
  // destroyed.
  [[nodiscard]] base::ScopedClosureRunner Register(Eraser eraser);

  // Starts every registered eraser for `workspace_id`, in the order they were
  // registered, and runs `all_done` when each has run its closure. With none
  // registered, `all_done` runs at once.
  void EraseAll(const WorkspaceId& workspace_id, base::OnceClosure all_done);

  size_t size() const { return erasers_.size(); }

 private:
  struct Entry {
    int id;
    Eraser eraser;
  };
  void Unregister(int id);

  std::list<Entry> erasers_;
  int next_id_ = 1;
  base::WeakPtrFactory<WorkspaceEraserRegistry> weak_factory_{this};
};

// Erases everything a Workspace holds (issue #344). The only way to remove a
// Workspace's data: browser UI and the editor's handler call it through
// TabModelService::EraseWorkspaceData. The steps run in this order, and the
// order is part of the contract:
//
//   0. ask the host whether the Workspace may be erased at all (the home and
//      the active Workspace may not); if not, nothing at all is done,
//   1. close the tabs of the Workspace (they hold its partition open) and wait
//      until they are gone: a tab closes after the call that closes it, and a
//      live renderer or worker can write while it is still there,
//   1b. ask the host again, because the wait took time and the Workspace may
//      have become the active one: if it may not be erased now, stop and touch
//      nothing more,
//   2. drop its records from the Tab Model, the Archive records among them (a
//      record left behind would reopen the Workspace's pages),
//   3. then, started in this order and finished in any order: erase the
//      partition (cookies, logins, every storage type, caches), erase its
//      permission grants, and run every registered eraser.
//
// `done` runs once, after the last one is done. The id is a WorkspaceId, so an
// id that is not valid (workspace_id.h) cannot reach any step.
class WorkspaceEraser {
 public:
  // What the browser does. In tests it is a fake that records the calls.
  class Host {
   public:
    virtual ~Host() = default;
    // Whether `workspace_id` may be erased. Nothing is touched before it says
    // yes.
    virtual bool CanErase(const WorkspaceId& workspace_id) = 0;
    // Closes the Workspace's tabs and runs `done` once each of them is gone
    // (at once when there is none).
    virtual void CloseTabs(const WorkspaceId& workspace_id,
                           base::OnceClosure done) = 0;
    virtual void DropRecords(const WorkspaceId& workspace_id) = 0;
    virtual void ErasePartition(const WorkspaceId& workspace_id,
                                base::OnceClosure done) = 0;
    virtual void EraseGrants(const WorkspaceId& workspace_id,
                             base::OnceClosure done) = 0;
  };

  // `host` and `registry` must outlive this object.
  WorkspaceEraser(Host* host, WorkspaceEraserRegistry* registry);
  WorkspaceEraser(const WorkspaceEraser&) = delete;
  WorkspaceEraser& operator=(const WorkspaceEraser&) = delete;
  ~WorkspaceEraser();

  // Returns false, with nothing done and `done` never run, when the host
  // refuses the Workspace. Otherwise the erase runs and `done` follows.
  bool Erase(const WorkspaceId& workspace_id, base::OnceClosure done);

 private:
  // The steps after the tabs are gone.
  void EraseAfterTabs(const WorkspaceId& workspace_id, base::OnceClosure done);

  const raw_ptr<Host> host_;
  const raw_ptr<WorkspaceEraserRegistry> registry_;
  base::WeakPtrFactory<WorkspaceEraser> weak_factory_{this};
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ERASER_H_
