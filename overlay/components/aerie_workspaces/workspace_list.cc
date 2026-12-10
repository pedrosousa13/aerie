// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_list.h"

#include <optional>
#include <string>

#include "base/values.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace aerie_workspaces {

namespace {

bool IsListed(const base::ListValue& list, const WorkspaceId& workspace_id) {
  for (const base::Value& value : list) {
    if (value.is_string() && value.GetString() == workspace_id.value()) {
      return true;
    }
  }
  return false;
}

}  // namespace

// static
void WorkspaceList::RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterListPref(kWorkspaceListPref);
  registry->RegisterBooleanPref(kWorkspaceListSeededPref, false);
}

WorkspaceList::WorkspaceList(PrefService* prefs) : prefs_(prefs) {}

bool WorkspaceList::Add(const WorkspaceId& workspace_id) {
  if (Contains(workspace_id)) {
    return false;
  }
  ScopedListPrefUpdate update(prefs_, kWorkspaceListPref);
  update->Append(workspace_id.value());
  return true;
}

bool WorkspaceList::Remove(const WorkspaceId& workspace_id) {
  if (!Contains(workspace_id)) {
    return false;
  }
  ScopedListPrefUpdate update(prefs_, kWorkspaceListPref);
  update->EraseIf([&](const base::Value& value) {
    return value.is_string() && value.GetString() == workspace_id.value();
  });
  return true;
}

bool WorkspaceList::Contains(const WorkspaceId& workspace_id) const {
  return IsListed(prefs_->GetList(kWorkspaceListPref), workspace_id);
}

std::set<WorkspaceId> WorkspaceList::All() const {
  std::set<WorkspaceId> ids;
  for (const base::Value& value : prefs_->GetList(kWorkspaceListPref)) {
    if (!value.is_string()) {
      continue;
    }
    if (std::optional<WorkspaceId> id =
            WorkspaceId::FromString(value.GetString())) {
      ids.insert(*id);
    }
  }
  return ids;
}

bool WorkspaceList::Seed(const aerie_tab_model::TabModel& model,
                         aerie_tab_model::LoadStatus status) {
  if (status != aerie_tab_model::LoadStatus::kOk ||
      prefs_->GetBoolean(kWorkspaceListSeededPref)) {
    return false;
  }
  prefs_->SetBoolean(kWorkspaceListSeededPref, true);
  auto add = [this](const std::string& id) {
    if (std::optional<WorkspaceId> valid = WorkspaceId::FromString(id)) {
      Add(*valid);
    }
  };
  for (const aerie_tab_model::Workspace& workspace : model.workspaces()) {
    add(workspace.id);
  }
  for (const auto& [record_id, tab] : model.tabs()) {
    add(tab.workspace_id);
  }
  for (const auto& [record_id, folder] : model.folders()) {
    add(folder.workspace_id);
  }
  return true;
}

}  // namespace aerie_workspaces
