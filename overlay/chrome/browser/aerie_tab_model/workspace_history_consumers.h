// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_CONSUMERS_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_CONSUMERS_H_

#include <memory>

#include "base/memory/scoped_refptr.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_id.h"

namespace content {
class BrowserContext;
}

namespace favicon {
class FaviconService;
}

namespace history {
class HistoryService;
class TopSites;
}

class InMemoryURLIndex;
class ShortcutsBackend;

namespace aerie_tab_model {

class WorkspaceHistoryEventRouter;
class WorkspaceSearchTerms;

// The omnibox index, the shortcuts, the favicons and Top Sites of one Workspace
// (issue #346, ADR 0006 gap G8): the instances that the profile's keyed
// services make for the profile's history, made here for the history service of
// a Workspace. They use the same settings and the same search engines as the
// profile's (those are not private to a Workspace), and keep their databases in
// the partition directory of the Workspace. Made by the Workspace history
// service factory (WorkspaceHistoryServiceFactory::GetConsumersIfHistoryExists)
// and ended before the history service they use.
class ChromeWorkspaceHistoryConsumers
    : public aerie_workspaces::WorkspaceHistoryConsumers {
 public:
  // Sets the maker of the factory to this class. Called once, at start.
  static void Register();

  static std::unique_ptr<aerie_workspaces::WorkspaceHistoryConsumers> Make(
      content::BrowserContext* context,
      const aerie_workspaces::WorkspaceId& workspace_id,
      history::HistoryService* history);

  ~ChromeWorkspaceHistoryConsumers() override;

  // aerie_workspaces::WorkspaceHistoryConsumers:
  void Shutdown() override;

  // Each is null after Shutdown, and the shortcuts are null when their
  // database could not be opened.
  InMemoryURLIndex* url_index() const { return url_index_.get(); }
  ShortcutsBackend* shortcuts() const { return shortcuts_.get(); }
  history::TopSites* top_sites() const { return top_sites_.get(); }
  favicon::FaviconService* favicons() const { return favicons_.get(); }

 private:
  ChromeWorkspaceHistoryConsumers();

  std::unique_ptr<favicon::FaviconService> favicons_;
  std::unique_ptr<InMemoryURLIndex> url_index_;
  scoped_refptr<ShortcutsBackend> shortcuts_;
  scoped_refptr<history::TopSites> top_sites_;
  // Watch the history service of the Workspace: the extension events of its
  // visits, and the search terms of its visits (see the .cc).
  std::unique_ptr<WorkspaceHistoryEventRouter> events_;
  std::unique_ptr<WorkspaceSearchTerms> search_terms_;
};

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_CONSUMERS_H_
