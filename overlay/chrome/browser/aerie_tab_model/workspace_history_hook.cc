// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_history_hook.h"

#include <optional>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/workspace_history_consumers.h"
#include "chrome/browser/autocomplete/in_memory_url_index_factory.h"
#include "chrome/browser/autocomplete/shortcuts_backend_factory.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/history/history_utils.h"
#include "chrome/browser/history/top_sites_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_history_target.h"
#include "components/favicon/core/core_favicon_service.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_callback.h"
#include "components/history/content/browser/web_contents_top_sites_observer.h"
#include "content/public/browser/navigation_details.h"
#include "content/public/browser/navigation_entry.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/top_sites.h"
#include "components/omnibox/browser/in_memory_url_index.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "components/history/core/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/gfx/image/image.h"

namespace aerie_tab_model {

namespace {

// Which history a tab uses, and the profile it is in.
struct Resolved {
  enum class Kind {
    kNone,       // No history: no tab, a profile that is off the record, or a
                 // Workspace that keeps nothing on disk.
    kProfile,    // The profile's own: no Workspace, or one that cannot be told.
    kWorkspace,  // The history of `workspace`, a Workspace the Tab Model knows.
  };
  Kind kind = Kind::kNone;
  Profile* profile = nullptr;
  std::optional<aerie_workspaces::WorkspaceId> workspace;
};

// `off_the_record_is_profile`: an off-the-record profile is answered as "the
// profile's own" (its keyed services decide what an Incognito window may use),
// as the omnibox and the history page always did. The recorder passes false: an
// off-the-record tab records nothing.
Resolved Resolve(content::WebContents* web_contents,
                 bool off_the_record_is_profile = false) {
  Resolved resolved;
  if (!web_contents) {
    return resolved;
  }
  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  if (profile && profile->IsOffTheRecord() && off_the_record_is_profile) {
    resolved.kind = Resolved::Kind::kProfile;
    resolved.profile = profile;
    return resolved;
  }
  if (!profile || profile->IsOffTheRecord()) {
    return resolved;
  }
  const aerie_workspaces::HistoryTarget target =
      aerie_workspaces::HistoryTargetFor(web_contents->GetSiteInstance()
                                             ->GetSecurityPrincipal()
                                             .GetStoragePartitionConfig());
  switch (target.kind) {
    case aerie_workspaces::HistoryTarget::Kind::kNone:
      return resolved;
    case aerie_workspaces::HistoryTarget::Kind::kProfile:
      resolved.kind = Resolved::Kind::kProfile;
      resolved.profile = profile;
      return resolved;
    case aerie_workspaces::HistoryTarget::Kind::kWorkspace: {
      resolved.profile = profile;
      // A Workspace that the Tab Model does not know (erased, or never made)
      // is a Workspace that cannot be told: the profile's history, never a
      // directory and a service of its own.
      TabModelService* tab_model = TabModelServiceFactory::GetForProfile(profile);
      if (!tab_model || !tab_model->WorkspaceExists(target.workspace->value())) {
        resolved.kind = Resolved::Kind::kProfile;
        return resolved;
      }
      resolved.kind = Resolved::Kind::kWorkspace;
      resolved.workspace = target.workspace;
      return resolved;
    }
  }
  return resolved;
}

bool SavingDisabledFor(Profile* profile, ServiceAccessType access) {
  // The same rule as the profile's service: with saving history off, only
  // explicit access gets one.
  return access != ServiceAccessType::EXPLICIT_ACCESS &&
         profile->GetPrefs()->GetBoolean(
             ::prefs::kSavingBrowserHistoryDisabled);
}

history::HistoryService* HistoryFor(content::WebContents* web_contents,
                                    ServiceAccessType access,
                                    const GURL& page,
                                    bool may_create,
                                    bool off_the_record_is_profile = false) {
  const Resolved resolved = Resolve(web_contents, off_the_record_is_profile);
  switch (resolved.kind) {
    case Resolved::Kind::kNone:
      return nullptr;
    case Resolved::Kind::kProfile:
      return HistoryServiceFactory::GetForProfile(resolved.profile, access);
    case Resolved::Kind::kWorkspace: {
      if (SavingDisabledFor(resolved.profile, access)) {
        return nullptr;
      }
      if (!may_create || !CanAddURLToHistory(page)) {
        return aerie_workspaces::WorkspaceHistoryServiceFactory::
            GetForWorkspaceIfExists(resolved.profile, *resolved.workspace);
      }
      history::HistoryService* created =
          aerie_workspaces::WorkspaceHistoryServiceFactory::GetForWorkspace(
              resolved.profile, *resolved.workspace);
      // The first visit makes the history of the Workspace, and its consumers
      // with it, so that the omnibox index has loaded by the time the user
      // types (issue #346).
      if (created) {
        aerie_workspaces::WorkspaceHistoryServiceFactory::
            GetConsumersIfHistoryExists(resolved.profile, *resolved.workspace);
      }
      return created;
    }
  }
  return nullptr;
}

// The consumers of `workspace`, none when it has no history yet. The one place
// that asks for them without making them.
ChromeWorkspaceHistoryConsumers* ConsumersOf(
    Profile* profile,
    const aerie_workspaces::WorkspaceId& workspace) {
  return static_cast<ChromeWorkspaceHistoryConsumers*>(
      aerie_workspaces::WorkspaceHistoryServiceFactory::
          GetConsumersIfHistoryExists(profile, workspace));
}

// The consumers of the Workspace of `resolved`, none when it has no history.
ChromeWorkspaceHistoryConsumers* ConsumersOf(const Resolved& resolved) {
  if (resolved.kind != Resolved::Kind::kWorkspace) {
    return nullptr;
  }
  return ConsumersOf(resolved.profile, *resolved.workspace);
}

// The home Workspace of `profile`, when there is one to read: not for an
// off-the-record profile (its keyed services would answer with the profile's
// own history), and not without a Tab Model that knows the Workspace.
std::optional<aerie_workspaces::WorkspaceId> HomeWorkspaceOf(Profile* profile) {
  if (!profile || profile->IsOffTheRecord()) {
    return std::nullopt;
  }
  TabModelService* tab_model = TabModelServiceFactory::GetForProfile(profile);
  if (!tab_model) {
    return std::nullopt;
  }
  const std::string home = tab_model->home_workspace_id();
  if (!tab_model->WorkspaceExists(home)) {
    return std::nullopt;
  }
  return aerie_workspaces::WorkspaceId::FromString(home);
}

// A favicon service that names its target on every call (see the header).
class TabFaviconService
    : public favicon::CoreFaviconService,
      public content::WebContentsUserData<TabFaviconService> {
 public:
  ~TabFaviconService() override = default;

  base::CancelableTaskTracker::TaskId GetFaviconForPageURL(
      const GURL& page_url,
      const favicon_base::IconTypeSet& icon_types,
      int desired_size_in_dip,
      favicon_base::FaviconResultsCallback callback,
      base::CancelableTaskTracker* tracker) override {
    if (favicon::CoreFaviconService* target = Target()) {
      return target->GetFaviconForPageURL(page_url, icon_types,
                                          desired_size_in_dip,
                                          std::move(callback), tracker);
    }
    return AnswerEmpty(std::move(callback), tracker);
  }

  void SetFaviconOutOfDateForPage(const GURL& page_url) override {
    if (favicon::CoreFaviconService* target = Target()) {
      target->SetFaviconOutOfDateForPage(page_url);
    }
  }

  void SetFavicons(const base::flat_set<GURL>& page_urls,
                   const GURL& icon_url,
                   favicon_base::IconType icon_type,
                   const gfx::Image& image) override {
    if (favicon::CoreFaviconService* target = Target()) {
      target->SetFavicons(page_urls, icon_url, icon_type, image);
    }
  }

  void CloneFaviconMappingsForPages(
      const GURL& page_url_to_read,
      const favicon_base::IconTypeSet& icon_types,
      const base::flat_set<GURL>& page_urls_to_write) override {
    if (favicon::CoreFaviconService* target = Target()) {
      target->CloneFaviconMappingsForPages(page_url_to_read, icon_types,
                                           page_urls_to_write);
    }
  }

  base::CancelableTaskTracker::TaskId GetFavicon(
      const GURL& icon_url,
      favicon_base::IconType icon_type,
      int desired_size_in_dip,
      favicon_base::FaviconResultsCallback callback,
      base::CancelableTaskTracker* tracker) override {
    if (favicon::CoreFaviconService* target = Target()) {
      return target->GetFavicon(icon_url, icon_type, desired_size_in_dip,
                                std::move(callback), tracker);
    }
    return AnswerEmpty(std::move(callback), tracker);
  }

  base::CancelableTaskTracker::TaskId UpdateFaviconMappingsAndFetch(
      const base::flat_set<GURL>& page_urls,
      const GURL& icon_url,
      favicon_base::IconType icon_type,
      int desired_size_in_dip,
      favicon_base::FaviconResultsCallback callback,
      base::CancelableTaskTracker* tracker) override {
    if (favicon::CoreFaviconService* target = Target()) {
      return target->UpdateFaviconMappingsAndFetch(
          page_urls, icon_url, icon_type, desired_size_in_dip,
          std::move(callback), tracker);
    }
    return AnswerEmpty(std::move(callback), tracker);
  }

  void DeleteFaviconMappings(const base::flat_set<GURL>& page_urls,
                             favicon_base::IconType icon_type) override {
    if (favicon::CoreFaviconService* target = Target()) {
      target->DeleteFaviconMappings(page_urls, icon_type);
    }
  }

  void UnableToDownloadFavicon(const GURL& icon_url) override {
    if (favicon::CoreFaviconService* target = Target()) {
      target->UnableToDownloadFavicon(icon_url);
    }
  }

  void ClearUnableToDownloadFavicons() override {
    if (favicon::CoreFaviconService* target = Target()) {
      target->ClearUnableToDownloadFavicons();
    }
  }

  bool WasUnableToDownloadFavicon(const GURL& icon_url) const override {
    favicon::CoreFaviconService* target = Target();
    return target && target->WasUnableToDownloadFavicon(icon_url);
  }

 private:
  friend class content::WebContentsUserData<TabFaviconService>;
  WEB_CONTENTS_USER_DATA_KEY_DECL();

  explicit TabFaviconService(content::WebContents* web_contents)
      : content::WebContentsUserData<TabFaviconService>(*web_contents) {}

  favicon::CoreFaviconService* Target() const {
    content::WebContents* contents = const_cast<content::WebContents*>(&GetWebContents());
    const Resolved resolved = Resolve(contents);
    switch (resolved.kind) {
      case Resolved::Kind::kNone:
        return nullptr;
      case Resolved::Kind::kProfile:
        return FaviconServiceFactory::GetForProfile(
            resolved.profile, ServiceAccessType::IMPLICIT_ACCESS);
      case Resolved::Kind::kWorkspace: {
        ChromeWorkspaceHistoryConsumers* consumers = ConsumersOf(resolved);
        return consumers ? consumers->favicons() : nullptr;
      }
    }
    return nullptr;
  }

  // What a service with no icon for the page answers, so that the driver goes
  // on and fetches the icon from the page (the visit that makes the service
  // may be recorded a moment after the driver asks).
  static base::CancelableTaskTracker::TaskId AnswerEmpty(
      favicon_base::FaviconResultsCallback callback,
      base::CancelableTaskTracker* tracker) {
    return tracker->PostTask(
        base::SingleThreadTaskRunner::GetCurrentDefault().get(), FROM_HERE,
        base::BindOnce(std::move(callback),
                       std::vector<favicon_base::FaviconRawBitmapResult>()));
  }
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(TabFaviconService);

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

history::HistoryService* GetExistingHistoryForWebContents(
    content::WebContents* web_contents,
    ServiceAccessType access) {
  return HistoryFor(web_contents, access, GURL(), /*may_create=*/false,
                    /*off_the_record_is_profile=*/true);
}

namespace {

// The consumer of a tab: the profile's own when the tab has no Workspace (or it
// is Incognito, whose keyed services decide what it may use), that of its
// Workspace when it has history, and none when the Workspace has none yet.
template <typename Profiled, typename Pick>
auto ConsumerFor(content::WebContents* web_contents,
                 Profiled profile_consumer,
                 Pick pick) -> decltype(profile_consumer(nullptr)) {
  const Resolved resolved =
      Resolve(web_contents, /*off_the_record_is_profile=*/true);
  if (resolved.kind == Resolved::Kind::kProfile) {
    return profile_consumer(resolved.profile);
  }
  ChromeWorkspaceHistoryConsumers* consumers = ConsumersOf(resolved);
  return consumers ? pick(*consumers) : nullptr;
}

// Tells the Top Sites of the tab's own history about each main-frame commit
// (Aerie, issue #346). Chromium's observer is made with one TopSites for the
// life of the tab; this one asks for the TopSites of the tab's Workspace at the
// time, because that one is made at the first visit, after the tab.
class WorkspaceTopSitesObserver : public history::WebContentsTopSitesObserver {
 public:
  explicit WorkspaceTopSitesObserver(content::WebContents* web_contents)
      : history::WebContentsTopSitesObserver(web_contents, nullptr) {}

  void NavigationEntryCommitted(
      const content::LoadCommittedDetails& load_details) override {
    if (!load_details.is_main_frame) {
      return;
    }
    // The visit that makes the Workspace's Top Sites may be recorded a moment
    // after this commit: ask when the task runs.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&WorkspaceTopSitesObserver::Tell,
                       weak_factory_.GetWeakPtr(),
                       load_details.entry->GetVirtualURL()));
  }

 private:
  void Tell(const GURL& url) {
    if (!web_contents()) {
      return;
    }
    if (history::TopSites* top_sites =
            GetTopSitesForWebContents(web_contents())) {
      top_sites->OnNavigationCommitted(url);
    }
  }

  base::WeakPtrFactory<WorkspaceTopSitesObserver> weak_factory_{this};
};

}  // namespace

InMemoryURLIndex* GetInMemoryURLIndexForWebContents(
    content::WebContents* web_contents) {
  return ConsumerFor(
      web_contents,
      [](Profile* profile) -> InMemoryURLIndex* {
        return InMemoryURLIndexFactory::GetForProfile(profile);
      },
      [](ChromeWorkspaceHistoryConsumers& c) { return c.url_index(); });
}

ShortcutsBackend* GetShortcutsBackendForWebContents(
    content::WebContents* web_contents) {
  return ConsumerFor(
      web_contents,
      [](Profile* profile) -> ShortcutsBackend* {
        return ShortcutsBackendFactory::GetForProfile(profile).get();
      },
      [](ChromeWorkspaceHistoryConsumers& c) { return c.shortcuts(); });
}

history::TopSites* GetTopSitesForWebContents(
    content::WebContents* web_contents) {
  return ConsumerFor(
      web_contents,
      [](Profile* profile) -> history::TopSites* {
        return TopSitesFactory::GetForProfile(profile).get();
      },
      [](ChromeWorkspaceHistoryConsumers& c) { return c.top_sites(); });
}

favicon::FaviconService* GetFaviconServiceForWebContents(
    content::WebContents* web_contents) {
  return ConsumerFor(
      web_contents,
      [](Profile* profile) -> favicon::FaviconService* {
        return FaviconServiceFactory::GetForProfile(
            profile, ServiceAccessType::EXPLICIT_ACCESS);
      },
      [](ChromeWorkspaceHistoryConsumers& c) { return c.favicons(); });
}

std::unique_ptr<history::WebContentsTopSitesObserver> MakeTopSitesObserver(
    content::WebContents* web_contents) {
  return std::make_unique<WorkspaceTopSitesObserver>(web_contents);
}

history::HistoryService* GetHistoryForCallWithoutTab(
    Profile* profile,
    ServiceAccessType access) {
  // The decision of the maintainer (issue #346): a call with no tab reads the
  // home Workspace's history, never the profile's own (what was visited before
  // Workspaces is not imported). Null when there is no home Workspace to read,
  // and when it has no history yet: this never makes a service, and never
  // answers with another Workspace's or the profile's history.
  const std::optional<aerie_workspaces::WorkspaceId> home =
      HomeWorkspaceOf(profile);
  if (!home || SavingDisabledFor(profile, access)) {
    return nullptr;
  }
  return aerie_workspaces::WorkspaceHistoryServiceFactory::
      GetForWorkspaceIfExists(profile, *home);
}

history::TopSites* GetTopSitesForCallWithoutTab(Profile* profile) {
  // See GetHistoryForCallWithoutTab.
  const std::optional<aerie_workspaces::WorkspaceId> home =
      HomeWorkspaceOf(profile);
  if (!home) {
    return nullptr;
  }
  ChromeWorkspaceHistoryConsumers* consumers = ConsumersOf(profile, *home);
  return consumers ? consumers->top_sites() : nullptr;
}

favicon::CoreFaviconService* GetFaviconServiceForTab(
    content::WebContents* web_contents) {
  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  if (!profile || profile->IsOffTheRecord() ||
      aerie_workspaces::HistoryTargetFor(web_contents->GetSiteInstance()
                                             ->GetSecurityPrincipal()
                                             .GetStoragePartitionConfig())
              .kind == aerie_workspaces::HistoryTarget::Kind::kProfile) {
    return nullptr;
  }
  TabFaviconService::CreateForWebContents(web_contents);
  return TabFaviconService::FromWebContents(web_contents);
}

}  // namespace aerie_tab_model
