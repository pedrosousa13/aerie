// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_tabs.h"

#include <optional>
#include <utility>

#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/aerie_workspaces/workspace_partition.h"

namespace aerie_workspaces {

std::string WorkspaceForNewTab(std::string_view source_workspace,
                               std::string_view active_workspace,
                               const WorkspaceExistsFn& exists) {
  // Both ids are checked here, where they enter: an id that is not valid
  // never leaves this function.
  if (std::optional<WorkspaceId> source = WorkspaceId::FromString(
          source_workspace);
      source && exists.Run(source->value())) {
    return source->value();
  }
  std::optional<WorkspaceId> active = WorkspaceId::FromString(active_workspace);
  return active ? active->value() : std::string();
}

WorkspaceTabs::WorkspaceTabs(aerie_tab_model::TabModel* model,
                             Host* host,
                             WorkspaceExistsFn exists)
    : model_(model), host_(host), exists_(std::move(exists)) {}

WorkspaceTabs::~WorkspaceTabs() = default;

std::string WorkspaceTabs::OpenInWorkspace(const GURL& url,
                                           const std::string& workspace_id) {
  std::optional<WorkspaceId> workspace = WorkspaceId::FromString(workspace_id);
  if (!url.is_valid() || !workspace || !exists_.Run(workspace->value())) {
    return std::string();
  }
  const std::string id =
      host_->CreateTab(url, workspace->value(), /*activate=*/true);
  if (id.empty()) {
    return std::string();
  }
  // The Workspace is fixed when the tab is made. A host that made the tab in
  // another Workspace must not leave it open.
  const aerie_tab_model::TabRecord* record = model_->GetTab(id);
  if (!record || record->workspace_id != workspace->value()) {
    host_->CloseTab(id);
    return std::string();
  }
  return id;
}

std::string WorkspaceTabs::OpenFrom(const GURL& url,
                                    const std::string& source_record_id,
                                    const std::string& active_workspace) {
  std::string source_workspace;
  if (const aerie_tab_model::TabRecord* source =
          source_record_id.empty() ? nullptr : model_->GetTab(source_record_id)) {
    source_workspace = source->workspace_id;
  }
  return OpenInWorkspace(
      url, WorkspaceForNewTab(source_workspace, active_workspace, exists_));
}

std::string WorkspaceTabs::MoveToWorkspace(const std::string& tab_id,
                                           const std::string& workspace_id) {
  std::optional<WorkspaceId> workspace = WorkspaceId::FromString(workspace_id);
  if (!workspace || !exists_.Run(workspace->value())) {
    return std::string();
  }
  const aerie_tab_model::TabRecord* tab = model_->GetTab(tab_id);
  if (!tab || tab->section != aerie_tab_model::Section::kToday ||
      tab->workspace_id == workspace->value()) {
    return std::string();
  }
  const GURL url = host_->UrlOf(tab_id);
  if (!url.is_valid()) {
    return std::string();
  }
  const bool activate = host_->IsActive(tab_id);
  // A new WebContents in the target partition, with no opener, no referrer and
  // no storage of the old one. The old tab goes only when the new one is there.
  const std::string new_id =
      host_->CreateTab(url, workspace->value(), activate);
  if (new_id.empty()) {
    return std::string();
  }
  const aerie_tab_model::TabRecord* made = model_->GetTab(new_id);
  if (!made || made->workspace_id != workspace->value()) {
    host_->CloseTab(new_id);
    return std::string();
  }
  // The tab lands at the end of the target's Today (issue #351), after its
  // folders too, whatever place the strip gave it.
  model_->MoveTab(new_id, aerie_tab_model::Section::kToday, std::string(),
                  aerie_tab_model::LastPosition(
                      *model_, aerie_tab_model::Section::kToday, std::string(),
                      workspace->value()));
  host_->CloseTab(tab_id);
  return new_id;
}

}  // namespace aerie_workspaces
