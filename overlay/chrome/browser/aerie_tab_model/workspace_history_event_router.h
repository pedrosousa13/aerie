// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_EVENT_ROUTER_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_EVENT_ROUTER_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/scoped_observation.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_service_observer.h"
#include "extensions/browser/extension_event_histogram_value.h"
#include "extensions/common/event_args.h"

class Profile;

namespace aerie_tab_model {

// chrome.history.onVisited and onVisitRemoved for the history of one Workspace
// (issue #346, ADR 0006 gap G8, decision D3). The event router that Chromium
// makes watches the profile's history service only, and sends its events to
// every extension that listens. This one watches the history service of a
// Workspace and sends each event only to the extensions that may run in that
// Workspace (aerie_workspaces::ExtensionMayRunInWorkspace: all of them in the
// home Workspace, the ones the user allowed in all Workspaces in any other, and
// none when the Workspace cannot be told). Made with the consumers of the
// Workspace, and ended before its history service.
class WorkspaceHistoryEventRouter : public history::HistoryServiceObserver {
 public:
  WorkspaceHistoryEventRouter(Profile* profile,
                              const aerie_workspaces::WorkspaceId& workspace,
                              history::HistoryService* history);
  ~WorkspaceHistoryEventRouter() override;

  WorkspaceHistoryEventRouter(const WorkspaceHistoryEventRouter&) = delete;
  WorkspaceHistoryEventRouter& operator=(const WorkspaceHistoryEventRouter&) =
      delete;

  // Stops watching, so that nothing is sent after the history service ends.
  void Shutdown();

 private:
  // history::HistoryServiceObserver:
  void OnURLVisited(history::HistoryService* history_service,
                    const history::VisitedURLInfo& visited_url_info) override;
  void OnHistoryDeletions(history::HistoryService* history_service,
                          const history::DeletionInfo& deletion_info) override;

  void Dispatch(extensions::events::HistogramValue histogram_value,
                const std::string& event_name,
                scoped_refptr<const extensions::EventArgs> event_args);

  raw_ptr<Profile> profile_;
  aerie_workspaces::WorkspaceId workspace_;
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      observation_{this};
};

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_EVENT_ROUTER_H_
