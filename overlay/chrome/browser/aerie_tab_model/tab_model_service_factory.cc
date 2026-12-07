// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"

#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "extensions/browser/aerie_workspace_extensions.h"

namespace aerie_tab_model {

namespace {

// The home Workspace for the extensions policy (issue #347): the Tab Model's
// one Workspace, by id. Empty when the profile has no Tab Model.
std::string HomeWorkspaceOf(content::BrowserContext* context) {
  TabModelService* service = TabModelServiceFactory::GetForProfile(
      Profile::FromBrowserContext(context));
  return service ? service->model()->home_workspace().id : std::string();
}

}  // namespace

// static
TabModelService* TabModelServiceFactory::GetForProfile(Profile* profile) {
  return static_cast<TabModelService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// static
TabModelServiceFactory* TabModelServiceFactory::GetInstance() {
  static base::NoDestructor<TabModelServiceFactory> instance;
  return instance.get();
}

TabModelServiceFactory::TabModelServiceFactory()
    : ProfileKeyedServiceFactory(
          "AerieTabModelService",
          // In ProfileSelections (chrome/browser/profiles/profile_selections.cc)
          // an Incognito or other off-the-record profile takes the Regular
          // value, so kOwnInstance here gives a regular profile one service and
          // each off-the-record profile its own, separate one. The off-the-record
          // one keeps its model in memory: TabModelService gives it no state
          // path. Guest and system profiles default to kNone and get none.
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kOwnInstance)
              .Build()) {
  // The consumers of a Workspace's history (issue #346) use these, so they
  // are shut down before them.
  DependsOn(BookmarkModelFactory::GetInstance());
  DependsOn(HistoryServiceFactory::GetInstance());
  DependsOn(TemplateURLServiceFactory::GetInstance());
  extensions::aerie_workspaces_access::SetHomeWorkspaceProvider(
      &HomeWorkspaceOf);
}

TabModelServiceFactory::~TabModelServiceFactory() = default;

std::unique_ptr<KeyedService>
TabModelServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  return std::make_unique<TabModelService>(Profile::FromBrowserContext(context));
}

bool TabModelServiceFactory::ServiceIsCreatedWithBrowserContext() const {
  return true;
}

bool TabModelServiceFactory::ServiceIsNULLWhileTesting() const {
  return true;
}

}  // namespace aerie_tab_model
