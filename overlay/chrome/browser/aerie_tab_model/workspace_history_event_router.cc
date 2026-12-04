// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_history_event_router.h"

#include <memory>
#include <utility>

#include "base/memory/ref_counted.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/extensions/api/history.h"
#include "components/aerie_workspaces/extension_policy.h"
#include "components/history/core/browser/history_types.h"
#include "extensions/browser/aerie_workspace_extensions.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/event_args.h"

namespace aerie_tab_model {

namespace {

namespace history_api = extensions::api::history;

history_api::HistoryItem ItemOf(const history::URLRow& row) {
  history_api::HistoryItem item;
  item.id = base::NumberToString(row.id());
  item.url = row.url().spec();
  item.title = base::UTF16ToUTF8(row.title());
  item.last_visit_time = row.last_visit().InMillisecondsFSinceUnixEpoch();
  item.typed_count = row.typed_count();
  item.visit_count = row.visit_count();
  return item;
}

}  // namespace

WorkspaceHistoryEventRouter::WorkspaceHistoryEventRouter(
    Profile* profile,
    const aerie_workspaces::WorkspaceId& workspace,
    history::HistoryService* history)
    : profile_(profile), workspace_(workspace) {
  observation_.Observe(history);
}

WorkspaceHistoryEventRouter::~WorkspaceHistoryEventRouter() = default;

void WorkspaceHistoryEventRouter::Shutdown() {
  observation_.Reset();
}

void WorkspaceHistoryEventRouter::OnURLVisited(
    history::HistoryService* history_service,
    const history::VisitedURLInfo& visited_url_info) {
  // As the profile's router does: a 404 is not a visit to tell about.
  if (visited_url_info.response_code_category ==
      history::VisitResponseCodeCategory::k404) {
    return;
  }
  Dispatch(extensions::events::HISTORY_ON_VISITED,
           history_api::OnVisited::kEventName,
           base::MakeRefCounted<extensions::EventArgs>(
               history_api::OnVisited::Create(
                   ItemOf(visited_url_info.url_row))));
}

void WorkspaceHistoryEventRouter::OnHistoryDeletions(
    history::HistoryService* history_service,
    const history::DeletionInfo& deletion_info) {
  history_api::OnVisitRemoved::Removed removed;
  removed.all_history = deletion_info.IsAllHistory();
  removed.urls.emplace();
  for (const auto& row : deletion_info.deleted_rows()) {
    removed.urls->push_back(row.url().spec());
  }
  Dispatch(extensions::events::HISTORY_ON_VISIT_REMOVED,
           history_api::OnVisitRemoved::kEventName,
           base::MakeRefCounted<extensions::EventArgs>(
               history_api::OnVisitRemoved::Create(removed)));
}

void WorkspaceHistoryEventRouter::Dispatch(
    extensions::events::HistogramValue histogram_value,
    const std::string& event_name,
    scoped_refptr<const extensions::EventArgs> event_args) {
  extensions::EventRouter* router = extensions::EventRouter::Get(profile_);
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile_);
  if (!router || !registry) {
    return;
  }
  const aerie_workspaces::WorkspaceScope scope =
      aerie_workspaces::WorkspaceScope::InWorkspace(workspace_.value());
  // One extension at a time, never a broadcast: an extension that may not run
  // in this Workspace must not hear of its pages.
  for (const scoped_refptr<const extensions::Extension>& extension :
       registry->enabled_extensions()) {
    if (!router->ExtensionHasEventListener(extension->id(), event_name) ||
        !extensions::aerie_workspaces_access::ExtensionMayRunInWorkspace(
            extension.get(), profile_, scope)) {
      continue;
    }
    router->DispatchEventToExtension(
        extension->id(), std::make_unique<extensions::Event>(
                             histogram_value, event_name, event_args, profile_));
  }
}

}  // namespace aerie_tab_model
