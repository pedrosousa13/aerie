// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/aerie_tab_model/workspace_history_consumers.h"

#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/favicon/chrome_favicon_client.h"
#include "chrome/browser/history/history_utils.h"
#include "chrome/browser/profiles/profile.h"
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
#include "components/keyed_service/core/keyed_service.h"
#include "components/keyed_service/core/refcounted_keyed_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/common/url_constants.h"

namespace aerie_tab_model {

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
  return consumers;
}

ChromeWorkspaceHistoryConsumers::ChromeWorkspaceHistoryConsumers() = default;

ChromeWorkspaceHistoryConsumers::~ChromeWorkspaceHistoryConsumers() = default;

void ChromeWorkspaceHistoryConsumers::Shutdown() {
  // The reverse of the order they were made in: the index and the shortcuts and
  // Top Sites watch the history service, which outlives all of them.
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
