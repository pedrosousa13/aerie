// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_MODEL_H_
#define COMPONENTS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_MODEL_H_

#include <optional>
#include <string>
#include <vector>

#include "base/functional/function_ref.h"

// What the Workspace switcher decides without a view (issue #349,
// docs/sidebar-design.md, "Switcher" and "Switching"): which Workspace the
// next, previous and numbered shortcuts go to, with no wrap-around, the
// single-Workspace rule and the cap. A value made from the Workspace ids in
// order and the window's active one; make a new one after either changes.
namespace aerie_sidebar {

// What "New workspace" makes until the editor lands: "Workspace N" (the string
// is IDS_AERIE_WORKSPACE_DEFAULT_NAME, `number` fills it) in a preset.
struct NewWorkspaceDefaults {
  int number = 0;
  std::string colour;
};

// The defaults of the next "New workspace", from the names and colours of the
// Workspaces that exist. `number` is the count after the add (the second
// Workspace is "Workspace 2"), or the next number after it that no Workspace
// is named `default_name(N)` with, so a name in use never repeats after a
// Workspace in the middle is removed. `colour` is the preset at the count in
// the design's order, or the next one after it that no Workspace has; with
// every preset in use, the one at the count.
NewWorkspaceDefaults PickNewWorkspaceDefaults(
    const std::vector<std::string>& names,
    const std::vector<std::string>& colours,
    base::FunctionRef<std::string(int)> default_name);

class WorkspaceSwitcherModel {
 public:
  // An `active_id` that is not in `ids` counts as the first Workspace.
  WorkspaceSwitcherModel(std::vector<std::string> ids, std::string active_id);
  WorkspaceSwitcherModel(const WorkspaceSwitcherModel&);
  WorkspaceSwitcherModel& operator=(const WorkspaceSwitcherModel&);
  ~WorkspaceSwitcherModel();

  int active_index() const { return active_index_; }
  const std::vector<std::string>& ids() const { return ids_; }
  // -1 for an unknown id.
  int IndexOf(const std::string& id) const;

  // Ctrl+Shift+] and Ctrl+Shift+[: the Workspace after or before the active
  // one, or nullopt at the end of the list. They never wrap.
  std::optional<std::string> Next() const;
  std::optional<std::string> Previous() const;
  // Ctrl+Shift+1 to 9: the Workspace at `number` (1 is the first), or nullopt
  // when there is none or it is the active one.
  std::optional<std::string> AtNumber(int number) const;

  // The single-Workspace rule: with one Workspace the switcher icons are
  // hidden, only "New workspace" shows, and "Move to workspace" is hidden from
  // the tab menus.
  bool ShowsIcons() const;
  bool ShowsMoveToWorkspace() const;
  // False at kMaxWorkspaces (9): "New workspace" refuses. The Tab Model
  // enforces the same cap.
  bool CanCreate() const;

 private:
  std::vector<std::string> ids_;
  int active_index_ = 0;
};

}  // namespace aerie_sidebar

#endif  // COMPONENTS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_MODEL_H_
