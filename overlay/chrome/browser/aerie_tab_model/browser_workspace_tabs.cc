// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"

#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"

namespace aerie_tab_model {

BrowserWorkspaceTabs::BrowserWorkspaceTabs(TabModelService* service,
                                           BrowserWindowInterface* browser)
    : service_(service),
      browser_(browser),
      tabs_(service->model(), this, service->workspace_exists_fn()) {}

BrowserWorkspaceTabs::~BrowserWorkspaceTabs() = default;

GURL BrowserWorkspaceTabs::UrlOf(const std::string& record_id) {
  tabs::TabInterface* tab = service_->adapter()->TabForRecord(record_id);
  return tab ? tab->GetContents()->GetLastCommittedURL() : GURL();
}

bool BrowserWorkspaceTabs::IsActive(const std::string& record_id) {
  tabs::TabInterface* tab = service_->adapter()->TabForRecord(record_id);
  return tab && tab->IsActivated();
}

std::string BrowserWorkspaceTabs::CreateTab(const GURL& url,
                                            const std::string& workspace_id,
                                            bool activate) {
  auto config = aerie_workspaces::AerieWorkspacePartition::ConfigFor(
      browser_->GetProfile(), workspace_id);
  if (!config) {
    return std::string();
  }
  // A fresh tab: no source contents, no opener, no referrer, so the page learns
  // nothing about where it came from.
  NavigateParams params(browser_, url, ui::PAGE_TRANSITION_TYPED);
  params.disposition = activate ? WindowOpenDisposition::kNewForegroundTab
                                : WindowOpenDisposition::kNewBackgroundTab;
  params.storage_partition_config = std::move(config);
  Navigate(&params);
  content::WebContents* contents = params.navigated_or_inserted_contents;
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  return tab ? service_->adapter()->RecordIdForTab(tab) : std::string();
}

void BrowserWorkspaceTabs::CloseTab(const std::string& record_id) {
  tabs::TabInterface* tab = service_->adapter()->TabForRecord(record_id);
  if (!tab) {
    return;
  }
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  TabStripModel* strip = window ? window->GetTabStripModel() : nullptr;
  const int index = strip ? strip->GetIndexOfWebContents(tab->GetContents())
                          : TabStripModel::kNoTab;
  if (index != TabStripModel::kNoTab) {
    strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
  }
}

}  // namespace aerie_tab_model
