// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_history_consumers.h"

#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/aerie_tab_model/workspace_history_event_router.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/favicon/chrome_favicon_client.h"
#include "chrome/browser/history/history_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/chrome_template_url_service_client.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/search_engines/ui_thread_search_terms_data.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/favicon/core/favicon_service_impl.h"
#include "components/history/core/browser/history_constants.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/top_sites_impl.h"
#include "components/omnibox/browser/in_memory_url_index.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "components/omnibox/browser/shortcuts_constants.h"
#include "components/search_engines/template_url_service.h"
#include "ui/base/page_transition_types.h"
#include "base/memory/weak_ptr.h"
#include "base/callback_list.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/keyed_service/core/refcounted_keyed_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/common/url_constants.h"

namespace aerie_tab_model {

// The search terms of the visits of one Workspace (issue #346, ADR 0006 gap
// G8). The search engines are the profile's, and so is the object that turns a
// visit to a search page into a search term and a keyword visit; but that
// object watches the profile's history service only, and writes into it. Here
// each visit of a Workspace goes through the same object, with its writes sent
// to the history service of the Workspace (ChromeTemplateURLServiceClient::
// ScopedHistoryTarget), so that the omnibox of the Workspace suggests its own
// searches and the profile's history gets none of them.
class WorkspaceSearchTerms : public history::HistoryServiceObserver {
 public:
  WorkspaceSearchTerms(Profile* profile, history::HistoryService* history)
      : profile_(profile), history_(history) {
    observation_.Observe(history);
  }
  ~WorkspaceSearchTerms() override = default;

  void Shutdown() {
    observation_.Reset();
    on_loaded_ = base::CallbackListSubscription();
    pending_.clear();
  }

 private:
  void OnURLVisited(history::HistoryService* history_service,
                    const history::VisitedURLInfo& info) override {
    // The same filters as the profile's: no 404, no visit of an actor.
    if (info.response_code_category ==
        history::VisitResponseCodeCategory::k404) {
      return;
    }
    if (info.visit_row.source.has_value() &&
        info.visit_row.source.value() == history::SOURCE_ACTOR) {
      return;
    }
    TemplateURLService::URLVisitedDetails details;
    details.url = info.url_row.url();
    details.is_keyword_transition = ui::PageTransitionCoreTypeIs(
        info.visit_row.transition, ui::PAGE_TRANSITION_KEYWORD);
    TemplateURLService* templates =
        TemplateURLServiceFactory::GetForProfile(profile_);
    if (!templates) {
      return;
    }
    if (templates->loaded()) {
      Apply(templates, details);
      return;
    }
    // The engines are not loaded yet: the service would keep the visit for the
    // profile's history. Keep it here, and apply it when they are.
    pending_.push_back(details);
    if (!on_loaded_) {
      on_loaded_ = templates->RegisterOnLoadedCallback(base::BindOnce(
          &WorkspaceSearchTerms::OnLoaded, base::Unretained(this)));
      templates->Load();
    }
  }

  void OnLoaded() {
    TemplateURLService* templates =
        TemplateURLServiceFactory::GetForProfile(profile_);
    std::vector<TemplateURLService::URLVisitedDetails> pending;
    pending.swap(pending_);
    on_loaded_ = base::CallbackListSubscription();
    if (!templates) {
      return;
    }
    for (const auto& details : pending) {
      Apply(templates, details);
    }
  }

  void Apply(TemplateURLService* templates,
             const TemplateURLService::URLVisitedDetails& details) {
    ChromeTemplateURLServiceClient::ScopedHistoryTarget target(history_);
    templates->OnHistoryURLVisited(details);
  }

  raw_ptr<Profile> profile_;
  raw_ptr<history::HistoryService> history_;
  std::vector<TemplateURLService::URLVisitedDetails> pending_;
  base::CallbackListSubscription on_loaded_;
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      observation_{this};
};

// static
void ChromeWorkspaceHistoryConsumers::Register() {
  aerie_workspaces::WorkspaceHistoryServiceFactory::SetConsumersMaker(
      base::BindRepeating(&ChromeWorkspaceHistoryConsumers::Make));
}

// static
std::unique_ptr<aerie_workspaces::WorkspaceHistoryConsumers>
ChromeWorkspaceHistoryConsumers::Make(
    content::BrowserContext* context,
    const aerie_workspaces::WorkspaceId& workspace_id,
    history::HistoryService* history) {
  Profile* profile = Profile::FromBrowserContext(context);
  if (!profile || !history) {
    return nullptr;
  }
  const base::FilePath directory =
      aerie_workspaces::AerieWorkspacePartition::DirectoryFor(
          context->GetPath(), workspace_id);
  auto consumers =
      std::unique_ptr<ChromeWorkspaceHistoryConsumers>(
          new ChromeWorkspaceHistoryConsumers());

  consumers->favicons_ = std::make_unique<favicon::FaviconServiceImpl>(
      std::make_unique<ChromeFaviconClient>(profile), history);

  SchemeSet schemes;
  schemes.insert(content::kChromeUIScheme);
  consumers->url_index_ = std::make_unique<InMemoryURLIndex>(
      BookmarkModelFactory::GetForBrowserContext(profile), history,
      TemplateURLServiceFactory::GetForProfile(profile), directory, schemes);
  consumers->url_index_->Init();

  consumers->shortcuts_ = base::MakeRefCounted<ShortcutsBackend>(
      TemplateURLServiceFactory::GetForProfile(profile),
      std::make_unique<UIThreadSearchTermsData>(), history,
      directory.Append(kShortcutsDatabaseName), /*suppress_db=*/false);
  if (!consumers->shortcuts_->Init()) {
    static_cast<RefcountedKeyedService*>(consumers->shortcuts_.get())
        ->ShutdownOnUIThread();
    consumers->shortcuts_.reset();
  }

  // The pages of Chrome's own stores are not Workspace history: no prepopulated
  // tile.
  auto top_sites = base::MakeRefCounted<history::TopSitesImpl>(
      profile->GetPrefs(), history,
      TemplateURLServiceFactory::GetForProfile(profile),
      history::PrepopulatedPageList(),
      base::BindRepeating(&CanAddURLToHistory));
  top_sites->Init(directory.Append(history::kTopSitesFilename));
  consumers->top_sites_ = std::move(top_sites);

  consumers->events_ = std::make_unique<WorkspaceHistoryEventRouter>(
      profile, workspace_id, history);
  consumers->search_terms_ =
      std::make_unique<WorkspaceSearchTerms>(profile, history);
  return consumers;
}

ChromeWorkspaceHistoryConsumers::ChromeWorkspaceHistoryConsumers() = default;

ChromeWorkspaceHistoryConsumers::~ChromeWorkspaceHistoryConsumers() = default;

void ChromeWorkspaceHistoryConsumers::Shutdown() {
  // The reverse of the order they were made in: the index and the shortcuts and
  // Top Sites watch the history service, which outlives all of them.
  if (search_terms_) {
    search_terms_->Shutdown();
    search_terms_.reset();
  }
  if (events_) {
    events_->Shutdown();
    events_.reset();
  }
  if (top_sites_) {
    top_sites_->ShutdownOnUIThread();
    top_sites_.reset();
  }
  if (shortcuts_) {
    static_cast<RefcountedKeyedService*>(shortcuts_.get())
        ->ShutdownOnUIThread();
    shortcuts_.reset();
  }
  if (url_index_) {
    static_cast<KeyedService*>(url_index_.get())->Shutdown();
    url_index_.reset();
  }
  if (favicons_) {
    favicons_->Shutdown();
    favicons_.reset();
  }
}

}  // namespace aerie_tab_model
