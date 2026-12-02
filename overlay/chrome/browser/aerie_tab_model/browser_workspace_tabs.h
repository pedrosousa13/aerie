// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_BROWSER_WORKSPACE_TABS_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_BROWSER_WORKSPACE_TABS_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "components/aerie_workspaces/workspace_tabs.h"

class BrowserWindowInterface;

namespace aerie_tab_model {

class TabModelService;

// The browser side of WorkspaceTabs for one window (issue #343): a tab is a
// WebContents that chrome::Navigate creates in the partition of its Workspace,
// and is found again through the Tab Strip Adapter's record ids. Make one when
// you need it and drop it; it holds no state.
class BrowserWorkspaceTabs : public aerie_workspaces::WorkspaceTabs::Host {
 public:
  // `service` and `browser` must outlive this object.
  BrowserWorkspaceTabs(TabModelService* service, BrowserWindowInterface* browser);
  BrowserWorkspaceTabs(const BrowserWorkspaceTabs&) = delete;
  BrowserWorkspaceTabs& operator=(const BrowserWorkspaceTabs&) = delete;
  ~BrowserWorkspaceTabs() override;

  // OpenInWorkspace(url, workspace_id) and MoveToWorkspace(tab_id,
  // workspace_id), the Tab Model API of Workspaces.
  aerie_workspaces::WorkspaceTabs& tabs() { return tabs_; }

  // WorkspaceTabs::Host:
  GURL UrlOf(const std::string& record_id) override;
  bool IsActive(const std::string& record_id) override;
  std::string CreateTab(const GURL& url,
                        const std::string& workspace_id,
                        bool activate) override;
  void CloseTab(const std::string& record_id) override;

 private:
  const raw_ptr<TabModelService> service_;
  const raw_ptr<BrowserWindowInterface> browser_;
  aerie_workspaces::WorkspaceTabs tabs_;
};

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_BROWSER_WORKSPACE_TABS_H_
