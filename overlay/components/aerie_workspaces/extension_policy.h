// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_EXTENSION_POLICY_H_
#define COMPONENTS_AERIE_WORKSPACES_EXTENSION_POLICY_H_

#include <string>
#include <utility>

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
  // The id of the Tab Model's home Workspace (TabModel::workspace().id, the
  // model's one Workspace; "Personal" by default). Any extension runs there
  // with no setting. Empty when the Tab Model cannot be reached (no service):
  // then no Workspace is home, and the policy fails closed.
  std::string home_workspace_id;
};

// Where a tab, a request or a renderer process lives, as far as the policy is
// concerned. Three answers, not two: a lookup that fails (no tab, no frame, no
// process) must not read as "no Workspace", because that answer allows every
// extension.
class WorkspaceScope {
 public:
  // The default partition: a popup, app or incognito window.
  static WorkspaceScope NoWorkspace() {
    return WorkspaceScope(Kind::kNone, "");
  }
  // The partition of Workspace `id`. `id` is kept as it is, even when it is not
  // a valid id, so that the policy can deny it.
  static WorkspaceScope InWorkspace(std::string id) {
    return WorkspaceScope(Kind::kWorkspace, std::move(id));
  }
  // The place could not be found out. Treated like a Workspace that no setting
  // can allow.
  static WorkspaceScope Unknown() { return WorkspaceScope(Kind::kUnknown, ""); }

  bool is_no_workspace() const { return kind_ == Kind::kNone; }
  bool is_unknown() const { return kind_ == Kind::kUnknown; }
  // Only meaningful for a Workspace scope.
  const std::string& workspace_id() const { return id_; }

  friend bool operator==(const WorkspaceScope&,
                         const WorkspaceScope&) = default;

 private:
  enum class Kind { kNone, kWorkspace, kUnknown };
  WorkspaceScope(Kind kind, std::string id)
      : kind_(kind), id_(std::move(id)) {}

  Kind kind_;
  std::string id_;
};

// ADR 0006, decision D3 (threat model M-D1): may the extension run in a tab, a
// request or a renderer process of `scope`? This is the one place that decides.
// A component extension may always run. Any other extension may run with no
// Workspace, and in the home Workspace. In any other Workspace it may run only
// when the user allowed it in all Workspaces. In every Workspace the id must be
// valid, and it may never run in an unknown scope: fail closed. To change the
// default, change this function and the policy table of its unit test.
bool ExtensionMayRunInWorkspace(const ExtensionWorkspaceFacts& extension,
                                const WorkspaceScope& scope);

// The scope of a storage partition. The default partition is no Workspace. A
// partition in the Workspace domain is that Workspace, even when its name is
// not a valid id (WorkspaceIdOf would say "no Workspace" and allow it). Any
// other partition (a guest's, an app's) is Unknown.
WorkspaceScope WorkspaceScopeOfPartition(
    const content::StoragePartitionConfig& config);

// The scope of something that was looked up through a process or a tab.
// `partition` is its storage partition, or null when the lookup found nothing.
// `browser_initiated` is true for a request that the browser itself made with
// no renderer behind it (the browser's own requests): it is no Workspace unless
// the partition says otherwise. A failed lookup of anything else (a frame tree
// node that is gone, a process that exited) is Unknown.
WorkspaceScope WorkspaceScopeOfSource(
    bool browser_initiated,
    const content::StoragePartitionConfig* partition);

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_EXTENSION_POLICY_H_
