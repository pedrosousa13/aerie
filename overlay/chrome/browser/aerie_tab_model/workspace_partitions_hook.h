// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_PARTITIONS_HOOK_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_PARTITIONS_HOOK_H_

#include <vector>

#include "base/time/time.h"
#include "content/public/browser/storage_partition_config.h"

class Profile;

namespace aerie_tab_model {

// The one call that "Clear browsing data" makes to learn which Workspace
// partitions to visit (patches/workspaces/0018, issue #344, ADR 0006 gap G3).
// The partitions of the Workspaces the Tab Model knows, and every Workspace
// partition that is loaded in this run (in memory ones too, the Private
// Workspace's among them). The partition directories on disk cannot be turned
// back into ids (a directory is named by a hash of the id), so the disk is
// handled by RemoveOrphanWorkspaceDirectories below. Empty for an
// off-the-record profile.
//
// This header has no dependencies of its own, so that
// //chrome/browser/browsing_data can include it without a cycle; the definition
// is in workspace_partitions_hook.cc.
std::vector<content::StoragePartitionConfig> UsedWorkspacePartitions(
    Profile* profile);

// Also made by "Clear browsing data": removes the partition directories on
// disk that match no Workspace of the Workspace list (a Workspace removed
// without an erase, a crash leftover). A directory whose partition is loaded
// waits for the next start. `narrowed_to_sites` is true when the clear is
// narrowed to some sites. Only a clear of all time (`delete_begin` null,
// `delete_end` max) that is not narrowed to sites removes anything, and only
// when the Tab Model was read cleanly. Does nothing for an off-the-record
// profile.
void RemoveOrphanWorkspaceDirectories(Profile* profile,
                                      base::Time delete_begin,
                                      base::Time delete_end,
                                      bool narrowed_to_sites);

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_PARTITIONS_HOOK_H_
