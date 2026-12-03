// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ORPHANS_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ORPHANS_H_

#include <stddef.h>

#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/ref_counted.h"
#include "base/synchronization/lock.h"
#include "base/time/time.h"
#include "components/aerie_workspaces/workspace_id.h"

namespace aerie_workspaces {

// Which of the partition directories in `directory_names` (the names found
// under AerieWorkspacePartition::RootDirectory) belong to no Workspace in
// `listed` (issue #344, ADR 0006 constraint 7). A directory is named by a hash
// of the id, which cannot be turned back into an id, so each listed id is
// hashed instead. A name that is not a partition hash is never returned: it is
// not Aerie's to remove. A Workspace in the list is never an orphan, whether
// it has a tab or not.
std::vector<std::string> FindOrphanDirectoryNames(
    const base::FilePath& profile_path,
    const std::vector<std::string>& directory_names,
    const std::set<WorkspaceId>& listed);

// What decides whether a "Clear browsing data" may delete whole orphan
// directories. Named fields, so that the two flags cannot be swapped.
struct OrphanClearRequest {
  base::Time delete_begin;
  base::Time delete_end;
  // The clear is narrowed to some sites.
  bool narrowed_to_sites = false;
  // The Tab Model read cleanly (no file, a corrupt one or a newer one did not):
  // the list of Workspaces could be missing real ones otherwise.
  bool tab_model_read_ok = false;
};

// Whether a "Clear browsing data" may delete whole orphan directories. Only a
// clear of all time that is not narrowed to some sites may: "last hour" or
// "these sites" must leave data the user did not ask to clear. Never when the
// Tab Model did not read cleanly.
bool OrphanDeletionAllowed(const OrphanClearRequest& request);

// The orphan directories of one "Clear browsing data" that were claimed for
// deletion. A Workspace that is created after the claim is made cancels its
// directory's name; the thread pool checks the cancellation, under the lock, at
// the moment it moves a directory out of the way. After that move the directory
// is gone from its name, so a Workspace that is created later makes a fresh
// one, and the delete of the moved directory cannot touch it.
class OrphanClaims : public base::RefCountedThreadSafe<OrphanClaims> {
 public:
  // The suffix of a directory that was moved out of the way to be deleted.
  static constexpr char kTrashSuffix[] = ".aerie-trash";

  // The UI thread: a Workspace whose directory is `name` was created.
  void Cancel(const std::string& name);

  // The pool: moves each of `dirs` to a name that is no partition's, unless
  // `name` was cancelled. Returns the moved directories.
  std::vector<base::FilePath> Claim(const std::string& name,
                                    const std::vector<base::FilePath>& dirs);

 private:
  friend class base::RefCountedThreadSafe<OrphanClaims>;
  ~OrphanClaims();

  base::Lock lock_;
  std::set<std::string> cancelled_;
};

// Deletes what a run that crashed between the move and the delete left: the
// directories under each of `roots` that end in OrphanClaims::kTrashSuffix.
// Runs on the thread pool. Directories of another name are never touched.
void SweepOrphanTrash(const std::vector<base::FilePath>& roots);

// Every claim set that is in flight. Clears can overlap: a second "Clear
// browsing data" starts while the first one's deletion still runs, and a
// Workspace that is created in between must cancel both, not only the latest.
class OrphanClaimSet {
 public:
  OrphanClaimSet();
  ~OrphanClaimSet();

  // A new claim set, kept until Release.
  scoped_refptr<OrphanClaims> Start();
  // The deletion that used `claims` is over.
  void Release(const scoped_refptr<OrphanClaims>& claims);
  // Cancels `name` in every claim set in flight.
  void CancelAll(const std::string& name);

  size_t size() const { return in_flight_.size(); }

 private:
  std::vector<scoped_refptr<OrphanClaims>> in_flight_;
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ORPHANS_H_
