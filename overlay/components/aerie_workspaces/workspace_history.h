// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_HISTORY_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_HISTORY_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "components/aerie_workspaces/workspace_eraser.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/history/core/browser/history_client.h"

namespace content {
class BrowserContext;
}

namespace history {
class HistoryService;
}

namespace aerie_workspaces {

// What the embedder keeps for one Workspace next to its HistoryService (issue
// #346): the omnibox index, the shortcuts, the favicons and Top Sites of that
// Workspace. The component only holds them and ends them in the right order;
// it does not know their types.
class WorkspaceHistoryConsumers {
 public:
  virtual ~WorkspaceHistoryConsumers() = default;
  // Called before the history service of the Workspace is shut down (when the
  // Workspace is erased, and when the profile shuts down), so that nothing of
  // the consumers uses the service after it. The destructor follows.
  virtual void Shutdown() = 0;
};

// One HistoryService for each Workspace (issue #345, ADR 0006 gap G8, decision
// D1). The service is made on the first call for a Workspace, never at start,
// and keeps the History, Favicons and (when it exists) Top Sites databases in
// the partition directory of the Workspace
// (AerieWorkspacePartition::DirectoryFor). The history stack is not changed:
// each service is an ordinary HistoryService whose visit delegate sends its
// visited-link table to the renderers of that Workspace's partition only
// (history::ContentVisitDelegate, patches/workspaces/0022 and 0023). The
// profile's own service is the one for tabs with no Workspace and is not
// touched here.
class WorkspaceHistoryServiceFactory {
 public:
  WorkspaceHistoryServiceFactory() = delete;

  // The service of `workspace_id`, made when it does not exist yet. The service
  // lives as long as `context`, or until the Workspace is erased. Null for an
  // off-the-record `context`, and while the Workspace is being erased.
  static history::HistoryService* GetForWorkspace(
      content::BrowserContext* context,
      const WorkspaceId& workspace_id);

  // The same, but makes nothing: null when the Workspace has no service yet.
  static history::HistoryService* GetForWorkspaceIfExists(
      content::BrowserContext* context,
      const WorkspaceId& workspace_id);

  // Makes the consumers of a Workspace. Called with the service of the
  // Workspace, which the consumers use and which outlives them.
  using ConsumersMaker =
      base::RepeatingCallback<std::unique_ptr<WorkspaceHistoryConsumers>(
          content::BrowserContext* context,
          const WorkspaceId& workspace_id,
          history::HistoryService* history)>;

  // The embedder sets this once, at start. Without it no Workspace has
  // consumers.
  static void SetConsumersMaker(ConsumersMaker maker);

  // The consumers of `workspace_id`, made on the first call after the
  // Workspace has a history service. Null when the Workspace has none: the
  // question never makes a history service, and the consumers are never made
  // without one. Null for an off-the-record `context`, and without a maker.
  static WorkspaceHistoryConsumers* GetConsumersIfHistoryExists(
      content::BrowserContext* context,
      const WorkspaceId& workspace_id);

  // Registers the history eraser with `registry`: for a Workspace it shuts the
  // service of the Workspace down, waits until its backend is gone, and removes
  // its History, Favicons, Top Sites and Visited Links files. `context` must
  // outlive the returned closure runner or the registry.
  [[nodiscard]] static base::ScopedClosureRunner RegisterEraser(
      content::BrowserContext* context,
      WorkspaceEraserRegistry* registry);

  // Shuts every Workspace service of `context` down. Called when the profile
  // shuts down, and when `context` is destroyed.
  static void ShutdownForContext(content::BrowserContext* context);

  // Which URLs a Workspace service records. The embedder sets this once, at
  // start (the Chrome rule: CanAddURLToHistory). Without it a service records
  // http, https, ftp and file URLs.
  static void SetCanAddUrlCallback(history::CanAddURLCallback callback);
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_HISTORY_H_
