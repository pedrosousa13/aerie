// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_ERASE_HOST_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_ERASE_HOST_H_


#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "components/aerie_workspaces/workspace_eraser.h"
#include "components/aerie_workspaces/workspace_id.h"

class Profile;

namespace aerie_tab_model {

class TabModelService;

// The browser side of WorkspaceEraser (issue #344, ADR 0006 gap G3): what each
// step does in a running browser. TabModelService owns one and is the only
// caller of EraseWorkspaceData.
class WorkspaceEraseHost : public aerie_workspaces::WorkspaceEraser::Host {
 public:
  // `profile` and `service` must outlive this object.
  WorkspaceEraseHost(Profile* profile, TabModelService* service);
  WorkspaceEraseHost(const WorkspaceEraseHost&) = delete;
  WorkspaceEraseHost& operator=(const WorkspaceEraseHost&) = delete;
  ~WorkspaceEraseHost() override;

  // Removes the directories of Workspaces that were erased while their
  // partition was loaded (kPendingWorkspaceErase). Called once, when the
  // service starts, before any tab uses a partition. The id check applies to
  // every id read from the pref.
  void RemovePendingDirectories();

  // Forgets that `workspace_id` has a directory waiting to be removed: the
  // Workspace came back, and the next start must not remove its new files.
  void ForgetPending(const aerie_workspaces::WorkspaceId& workspace_id);

  // Removes the partition directories that no Workspace of the Tab Model owns
  // (see UsedWorkspaceIds): a directory that is not loaded is deleted at once,
  // a loaded one waits in the pending list. Called by "Clear browsing data".
  void RemoveOrphanDirectories();

  // WorkspaceEraser::Host:
  void CloseTabs(const aerie_workspaces::WorkspaceId& workspace_id) override;
  void DropRecords(const aerie_workspaces::WorkspaceId& workspace_id) override;
  void ErasePartition(const aerie_workspaces::WorkspaceId& workspace_id,
                      base::OnceClosure done) override;
  void EraseGrants(const aerie_workspaces::WorkspaceId& workspace_id,
                   base::OnceClosure done) override;

 private:
  // Adds `workspace_id` to the list of directories to remove at the next start.
  void QueuePending(const aerie_workspaces::WorkspaceId& workspace_id);

  const raw_ptr<Profile> profile_;
  const raw_ptr<TabModelService> service_;
};

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_ERASE_HOST_H_
