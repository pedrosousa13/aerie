// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_hook.h"

#include <string>

#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/aerie_workspaces/workspace_tabs.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"

namespace aerie_tab_model {

namespace {

// The Workspace of the page that asked for the new tab, from its tab's record.
// Falls back to the partition of the page's SiteInstance only when no tab record
// is known. Empty when nothing but the browser asked for the tab (a link from
// another app, a new tab command): Chromium then names the active tab as the
// source, and the active Workspace is the answer, not that tab's.
std::string SourceWorkspace(TabModelService& service,
                            const NavigateParams& params) {
  if (!params.is_renderer_initiated && !params.source_site_instance) {
    return std::string();
  }
  if (params.source_contents && service.adapter()) {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(params.source_contents);
    if (tab) {
      const TabRecord* record =
          service.model()->GetTab(service.adapter()->RecordIdForTab(tab));
      if (record) {
        return record->workspace_id;
      }
    }
  }
  if (params.source_site_instance) {
    return aerie_workspaces::AerieWorkspacePartition::WorkspaceIdOf(
               params.source_site_instance->GetSecurityPrincipal()
                   .GetStoragePartitionConfig())
        .value_or(std::string());
  }
  return std::string();
}

}  // namespace

std::optional<content::StoragePartitionConfig> PartitionForNewTab(
    const NavigateParams& params) {
  if (!params.browser) {
    return std::nullopt;
  }
  Profile* profile = params.browser->GetProfile();
  if (profile->IsOffTheRecord() ||
      params.browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return std::nullopt;
  }
  TabModelService* service = TabModelServiceFactory::GetForProfile(profile);
  if (!service) {
    return std::nullopt;
  }
  if (params.storage_partition_config) {
    const std::optional<std::string> asked =
        aerie_workspaces::AerieWorkspacePartition::WorkspaceIdOf(
            *params.storage_partition_config);
    if (asked && service->WorkspaceExists(*asked)) {
      return params.storage_partition_config;
    }
  }
  const std::string workspace = aerie_workspaces::WorkspaceForNewTab(
      SourceWorkspace(*service, params), service->active_workspace_id(),
      service->workspace_exists_fn());
  return aerie_workspaces::AerieWorkspacePartition::ConfigFor(profile,
                                                              workspace);
}

}  // namespace aerie_tab_model
