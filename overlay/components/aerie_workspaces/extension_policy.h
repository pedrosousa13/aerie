// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_EXTENSION_POLICY_H_
#define COMPONENTS_AERIE_WORKSPACES_EXTENSION_POLICY_H_

#include <optional>
#include <string>

#include "content/public/browser/storage_partition_config.h"

namespace aerie_workspaces {

// What the policy needs to know about an extension. The extensions code fills
// it in (extensions/browser/aerie_workspace_extensions.h); this component does
// not depend on extensions.
struct ExtensionWorkspaceFacts {
  // A built-in part of the browser (the PDF viewer, for one), not an extension
  // the user installed.
  bool is_component = false;
  // The user turned on "Allow in all Workspaces" for this extension (issue
  // #347). Off for every extension that has no explicit allow.
  bool allowed_in_all_workspaces = false;
};

// ADR 0006, decision D3 (threat model M-D1): may the extension run in a tab, a
// request or a renderer process of `workspace`? `workspace` is nullopt for the
// default partition (no Workspace); then the answer is always yes. A component
// extension may always run. Any other extension may run in a Workspace only
// when the user allowed it. A Workspace whose id is not a valid id is denied,
// whatever the setting says: fail closed.
bool ExtensionMayRunInWorkspace(const ExtensionWorkspaceFacts& extension,
                                const std::optional<std::string>& workspace);

// The Workspace a storage partition belongs to: nullopt for the default
// partition and for any partition that is not a Workspace's. A partition in the
// Workspace domain gives its name even when that name is not a valid id, so the
// policy can deny it (WorkspaceIdOf would say "no Workspace" and allow it).
std::optional<std::string> WorkspaceOfPartition(
    const content::StoragePartitionConfig& config);

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_EXTENSION_POLICY_H_
