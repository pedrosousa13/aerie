// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_ERASE_HOST_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_ERASE_HOST_H_


#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "components/aerie_workspaces/workspace_eraser.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_orphans.h"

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

  // Removes the partition directories that no Workspace of the Workspace list
  // owns (see TabModelService::UsedWorkspaceIds): a directory that is not
  // loaded is deleted, a loaded one waits in the pending list. Called by "Clear
  // browsing data" with its range and whether it is narrowed to some sites; it
  // does nothing unless the clear is for all time and for every site
  // (aerie_workspaces::OrphanDeletionAllowed). Which directories are orphans is
  // decided on the UI thread against the list as it is then, and a Workspace
  // created after that cancels the deletion of its directory's name
  // (CancelOrphanDeletion).
  void RemoveOrphanDirectories(base::Time delete_begin,
                               base::Time delete_end,
                               bool narrowed_to_sites);

  // `workspace_id` was created: an orphan deletion in flight must not touch
  // the directory it names.
  void CancelOrphanDeletion(const aerie_workspaces::WorkspaceId& workspace_id);

  // WorkspaceEraser::Host:
  bool CanErase(const aerie_workspaces::WorkspaceId& workspace_id) override;
  void CloseTabs(const aerie_workspaces::WorkspaceId& workspace_id,
                 base::OnceClosure done) override;
  void DropRecords(const aerie_workspaces::WorkspaceId& workspace_id) override;
  void ErasePartition(const aerie_workspaces::WorkspaceId& workspace_id,
                      base::OnceClosure done) override;
  void EraseGrants(const aerie_workspaces::WorkspaceId& workspace_id,
                   base::OnceClosure done) override;

 private:
  // Adds `workspace_id` to the list of directories to remove at the next start.
  void QueuePending(const aerie_workspaces::WorkspaceId& workspace_id);
  // The UI-thread half of RemoveOrphanDirectories: `directory_names` are the
  // partition directories that were found on disk.
  void DeleteOrphans(std::vector<std::string> directory_names);
  // The pool is done with `claims`.
  void OnOrphanDeletionDone(
      scoped_refptr<aerie_workspaces::OrphanClaims> claims);

  const raw_ptr<Profile> profile_;
  const raw_ptr<TabModelService> service_;
  // Every orphan deletion in flight: a Workspace that is created cancels the
  // name in all of them.
  aerie_workspaces::OrphanClaimSet claims_;
  base::WeakPtrFactory<WorkspaceEraseHost> weak_factory_{this};
};

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_ERASE_HOST_H_
