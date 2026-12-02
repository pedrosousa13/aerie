// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HOOK_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HOOK_H_

#include <optional>

#include "content/public/browser/storage_partition_config.h"

struct NavigateParams;

namespace aerie_tab_model {

// The one call that chrome::Navigate makes when it creates the contents of a
// new tab that has no opener (patches/workspaces/0001, issue #343, ADR 0006).
// Returns the Workspace partition the tab must be created in, or nullopt when
// the tab is not for a Workspace: an off-the-record window, a window that is
// not a normal browser window (popup, app), or no Tab Model.
//
// The Workspace is: `params.storage_partition_config` when the caller asked for
// one that is a Workspace that exists; else, when a page asked for the tab, the
// Workspace of that page's tab (from its Tab Model record, or from the partition
// of `params.source_site_instance` when no tab is known); else the active
// Workspace of the window (the new tab command, a link from another app). A Workspace that does not exist counts as none, so a
// tab of a window with Workspaces is never created in the default partition.
//
// This header has no dependencies of its own, so that
// //chrome/browser/ui/navigator can include it without a cycle; the definition
// is in workspace_hook.cc.
std::optional<content::StoragePartitionConfig> PartitionForNewTab(
    const NavigateParams& params);

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HOOK_H_
