// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_history_hook.h"

#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/history/history_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_history_target.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"

namespace aerie_tab_model {

namespace {

history::HistoryService* HistoryFor(content::WebContents* web_contents,
                                    ServiceAccessType access,
                                    const GURL& page,
                                    bool may_create) {
  if (!web_contents) {
    return nullptr;
  }
  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  if (!profile || profile->IsOffTheRecord()) {
    return nullptr;
  }
  const aerie_workspaces::HistoryTarget target =
      aerie_workspaces::HistoryTargetFor(web_contents->GetSiteInstance()
                                             ->GetSecurityPrincipal()
                                             .GetStoragePartitionConfig());
  switch (target.kind) {
    case aerie_workspaces::HistoryTarget::Kind::kNone:
      return nullptr;
    case aerie_workspaces::HistoryTarget::Kind::kProfile:
      return HistoryServiceFactory::GetForProfile(profile, access);
    case aerie_workspaces::HistoryTarget::Kind::kWorkspace: {
      // A Workspace that the Tab Model does not know (erased, or never made)
      // is a Workspace that cannot be told: the profile's history, never a
      // directory and a service of its own.
      TabModelService* tab_model = TabModelServiceFactory::GetForProfile(profile);
      if (!tab_model || !tab_model->WorkspaceExists(target.workspace->value())) {
        return HistoryServiceFactory::GetForProfile(profile, access);
      }
      // The same rule as the profile's service: with saving history off, only
      // explicit access gets one.
      if (access != ServiceAccessType::EXPLICIT_ACCESS &&
          profile->GetPrefs()->GetBoolean(
              ::prefs::kSavingBrowserHistoryDisabled)) {
        return nullptr;
      }
      if (!may_create || !CanAddURLToHistory(page)) {
        return aerie_workspaces::WorkspaceHistoryServiceFactory::
            GetForWorkspaceIfExists(profile, *target.workspace);
      }
      return aerie_workspaces::WorkspaceHistoryServiceFactory::GetForWorkspace(
          profile, *target.workspace);
    }
  }
  return nullptr;
}

}  // namespace

history::HistoryService* GetHistoryForWebContents(
    content::WebContents* web_contents,
    ServiceAccessType access) {
  return HistoryFor(web_contents, access,
                    web_contents ? web_contents->GetLastCommittedURL()
                                 : GURL(),
                    /*may_create=*/true);
}

history::HistoryService* GetHistoryForNavigation(
    content::WebContents* web_contents,
    ServiceAccessType access,
    const GURL& url) {
  // A navigation that starts has not visited anything: it never makes the
  // service (and its directory and databases). The first visit, a commit that
  // the recorder sees, does.
  return HistoryFor(web_contents, access, url, /*may_create=*/false);
}

}  // namespace aerie_tab_model
