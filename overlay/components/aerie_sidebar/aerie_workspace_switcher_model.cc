// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_sidebar/aerie_workspace_switcher_model.h"

#include <algorithm>
#include <utility>

#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_tab_model/tab_model_types.h"

namespace aerie_sidebar {

std::vector<WorkspaceEntry> MoveToWorkspaceTargets(
    const std::vector<WorkspaceEntry>& workspaces,
    aerie_tab_model::Section section,
    const std::vector<std::string>& tab_workspaces) {
  std::vector<WorkspaceEntry> targets;
  if (workspaces.size() < 2 || tab_workspaces.empty() ||
      section != aerie_tab_model::Section::kToday) {
    return targets;
  }
  for (const WorkspaceEntry& workspace : workspaces) {
    const bool all_there = std::ranges::all_of(
        tab_workspaces,
        [&](const std::string& id) { return id == workspace.id; });
    if (!all_there) {
      targets.push_back(workspace);
    }
  }
  return targets;
}

WorkspaceSwitcherModel::WorkspaceSwitcherModel(std::vector<std::string> ids,
                                               std::string active_id)
    : ids_(std::move(ids)) {
  active_index_ = std::max(0, IndexOf(active_id));
}

WorkspaceSwitcherModel::WorkspaceSwitcherModel(const WorkspaceSwitcherModel&) =
    default;
WorkspaceSwitcherModel& WorkspaceSwitcherModel::operator=(
    const WorkspaceSwitcherModel&) = default;
WorkspaceSwitcherModel::~WorkspaceSwitcherModel() = default;

int WorkspaceSwitcherModel::IndexOf(const std::string& id) const {
  auto it = std::ranges::find(ids_, id);
  return it == ids_.end() ? -1 : static_cast<int>(it - ids_.begin());
}

std::optional<std::string> WorkspaceSwitcherModel::Next() const {
  if (active_index_ + 1 >= static_cast<int>(ids_.size())) {
    return std::nullopt;
  }
  return ids_[active_index_ + 1];
}

std::optional<std::string> WorkspaceSwitcherModel::Previous() const {
  if (active_index_ <= 0) {
    return std::nullopt;
  }
  return ids_[active_index_ - 1];
}

std::optional<std::string> WorkspaceSwitcherModel::AtNumber(int number) const {
  const int index = number - 1;
  if (number < 1 || index >= static_cast<int>(ids_.size()) ||
      index == active_index_) {
    return std::nullopt;
  }
  return ids_[index];
}

bool WorkspaceSwitcherModel::ShowsIcons() const {
  return ids_.size() > 1;
}

bool WorkspaceSwitcherModel::CanCreate() const {
  return ids_.size() < aerie_tab_model::kMaxWorkspaces;
}

NewWorkspaceDefaults PickNewWorkspaceDefaults(
    const std::vector<std::string>& names,
    const std::vector<std::string>& colours,
    base::FunctionRef<std::string(int)> default_name) {
  NewWorkspaceDefaults defaults;
  const size_t count = names.size();
  // The count after the add, or the next number that no Workspace's name
  // holds. At most `count` numbers are taken, so the search ends by then.
  defaults.number = static_cast<int>(count) + 1;
  while (std::ranges::find(names, default_name(defaults.number)) !=
         names.end()) {
    ++defaults.number;
  }
  // The preset at the count, or the next one after it that no Workspace has.
  // With every preset in use, the one at the count.
  const size_t presets = aerie::tokens::kWorkspacePresetCount;
  defaults.colour = aerie::tokens::kWorkspacePresetIds[count % presets];
  for (size_t step = 0; step < presets; ++step) {
    const char* preset = aerie::tokens::kWorkspacePresetIds[(count + step) %
                                                            presets];
    if (std::ranges::find(colours, preset) == colours.end()) {
      defaults.colour = preset;
      break;
    }
  }
  return defaults;
}

}  // namespace aerie_sidebar
