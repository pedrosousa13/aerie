// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of issue #346 (ADR 0006 gap G8, decision D1): the code that
// acts for the visible tab or the omnibox takes the history of the tab's
// Workspace. A page visited in Workspace X is not offered by the omnibox, the
// history page, the favicons, Top Sites or chrome.history of Workspace Y, and
// the other way round. Nothing of this makes a history service for a Workspace
// that has not visited a page.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/aerie_tab_model/workspace_history_hook.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_provider_client.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/extensions/api/history/history_api.h"
#include "chrome/browser/extensions/api/top_sites/top_sites_api.h"
#include "chrome/browser/history_clusters/history_clusters_service_factory.h"
#include "chrome/browser/ntp_tiles/chrome_most_visited_sites_factory.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/history_clusters/core/config.h"
#include "components/history_clusters/core/history_clusters_service.h"
#include "components/ntp_tiles/most_visited_sites.h"
#include "components/ntp_tiles/ntp_tile.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "extensions/browser/aerie_workspace_extensions.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/test/extension_test_message_listener.h"
#include "chrome/browser/extensions/extension_browsertest.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/webui/history/browsing_history_handler.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/keyword_search_term.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/top_sites.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_controller_config.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_provider.h"
#include "components/omnibox/browser/in_memory_url_index.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/api_test_utils.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/image/image.h"
#include "ui/webui/resources/cr_components/history/history.mojom.h"
#include "url/gurl.h"

namespace aerie_tab_model {

namespace {

using aerie_workspaces::WorkspaceHistoryServiceFactory;
using aerie_workspaces::WorkspaceId;

class LoadedWaiter : public TabModelObserver {
 public:
  explicit LoadedWaiter(TabModel* model) : model_(model) {
    model_->AddObserver(this);
  }
  ~LoadedWaiter() override { model_->RemoveObserver(this); }
  void Wait() { run_loop_.Run(); }
  void OnModelLoaded() override { run_loop_.Quit(); }

 private:
  raw_ptr<TabModel> model_;
  base::RunLoop run_loop_;
};

// Waits until the controller says its query is over, then holds the URLs.
class DoneWaiter : public AutocompleteController::Observer {
 public:
  explicit DoneWaiter(AutocompleteController* controller)
      : controller_(controller) {
    controller_->AddObserver(this);
  }
  ~DoneWaiter() override { controller_->RemoveObserver(this); }

  void OnResultChanged(AutocompleteController* controller,
                       bool default_match_changed) override {}

  bool Wait() {
    return base::test::RunUntil([&] { return controller_->done(); });
  }

 private:
  raw_ptr<AutocompleteController> controller_;
};

// A page that no provider but history, shortcuts and Top Sites knows of.
constexpr char kPageHome[] = "/title2.html?aerie=homeonly";
constexpr char kPageX[] = "/title1.html?aerie=xonly";
constexpr char kPageY[] = "/title2.html?aerie=yonly";

}  // namespace

class AerieWorkspaceHistoryConsumersBrowserTest
    : public extensions::ExtensionBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    extensions::ExtensionBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(TabModelService::kTestWorkspacesSwitch,
                                    "ws-x,ws-y");
  }

  void SetUpOnMainThread() override {
    extensions::ExtensionBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());
    service_ = TabModelServiceFactory::GetForProfile(profile());
    ASSERT_TRUE(service_);
    if (!service_->loaded()) {
      LoadedWaiter waiter(service_->model());
      waiter.Wait();
    }
    service_->SetLoadStatusForTesting(LoadStatus::kOk);
  }

  static WorkspaceId Id(const std::string& workspace) {
    return *WorkspaceId::FromString(workspace);
  }

  history::HistoryService* ServiceIfExists(const std::string& workspace) {
    return WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
        profile(), Id(workspace));
  }

  content::WebContents* OpenIn(const std::string& workspace,
                               const std::string& path) {
    BrowserWorkspaceTabs tabs(service_, browser());
    const std::string id = tabs.tabs().OpenInWorkspace(
        embedded_test_server()->GetURL(path), workspace);
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    if (!tab) {
      return nullptr;
    }
    content::WaitForLoadStop(tab->GetContents());
    return tab->GetContents();
  }

  // Waits until the history of `workspace` has the page `path`.
  bool WaitForVisit(const std::string& workspace, const std::string& path) {
    const std::string url = embedded_test_server()->GetURL(path).spec();
    return base::test::RunUntil([&] {
      history::HistoryService* history = ServiceIfExists(workspace);
      if (!history) {
        return false;
      }
      base::test::TestFuture<history::QueryResults> results;
      base::CancelableTaskTracker tracker;
      history::QueryOptions options;
      options.max_count = 100;
      history->QueryHistory(std::u16string(), options, results.GetCallback(),
                            &tracker);
      for (const history::URLResult& result : results.Get()) {
        if (result.url().spec() == url) {
          return true;
        }
      }
      return false;
    });
  }

  // One omnibox of the window. Its client asks which tab is visible at each
  // call, as the real one does, so that a test can change tabs between a query
  // and a delete.
  struct OmniboxSession {
    raw_ptr<content::WebContents> visible = nullptr;
    std::unique_ptr<AutocompleteController> controller;
  };

  static constexpr int kPageProviders =
      static_cast<int>(AutocompleteProvider::Type::kHistoryQuick) |
      static_cast<int>(AutocompleteProvider::Type::kHistoryUrl) |
      static_cast<int>(AutocompleteProvider::Type::kShortcuts);

  std::unique_ptr<OmniboxSession> NewOmnibox(
      content::WebContents* visible,
      int providers = kPageProviders) {
    auto session = std::make_unique<OmniboxSession>();
    session->visible = visible;
    auto client = std::make_unique<ChromeAutocompleteProviderClient>(
        profile(), base::BindRepeating(
                       [](OmniboxSession* session) {
                         return session->visible.get();
                       },
                       session.get()));
    session->controller = std::make_unique<AutocompleteController>(
        std::move(client),
        AutocompleteControllerConfig{.provider_types = providers});
    return session;
  }

  // The matches that the omnibox offers for `text`, once its query is over.
  std::vector<AutocompleteMatch> Query(OmniboxSession& session,
                                       const std::string& text) {
    // The index loads in the background: nothing is suggested before it has.
    if (InMemoryURLIndex* index =
            GetInMemoryURLIndexForWebContents(session.visible)) {
      EXPECT_TRUE(base::test::RunUntil([&] { return index->restored(); }));
    }
    DoneWaiter waiter(session.controller.get());
    ChromeAutocompleteSchemeClassifier classifier(profile());
    AutocompleteInput input(base::UTF8ToUTF16(text),
                            metrics::OmniboxEventProto::OTHER, classifier);
    input.set_omit_asynchronous_matches(false);
    session.controller->Start(input);
    EXPECT_TRUE(waiter.Wait());
    return std::vector<AutocompleteMatch>(session.controller->result().begin(),
                                          session.controller->result().end());
  }

  // The URLs that the omnibox of the window shows when `contents` is the
  // visible tab and the user types `text`, from the history, shortcuts and
  // most visited providers (or those of `providers`).
  std::vector<std::string> Omnibox(content::WebContents* contents,
                                   const std::string& text,
                                   int providers = kPageProviders) {
    auto session = NewOmnibox(contents, providers);
    std::vector<std::string> urls;
    for (const AutocompleteMatch& match : Query(*session, text)) {
      urls.push_back(match.destination_url.spec());
    }
    return urls;
  }

  bool Offers(const std::vector<std::string>& urls, const std::string& path) {
    const std::string url = embedded_test_server()->GetURL(path).spec();
    for (const std::string& offered : urls) {
      if (offered == url) {
        return true;
      }
    }
    return false;
  }

  // The URLs that chrome://history of the tab `contents` lists.
  std::vector<std::string> HistoryPage(content::WebContents* contents) {
    mojo::Remote<history::mojom::PageHandler> remote;
    BrowsingHistoryHandler handler(remote.BindNewPipeAndPassReceiver(),
                                   profile(), contents);
    base::test::TestFuture<history::mojom::QueryResultPtr> result;
    remote->QueryHistory(std::string(), 100, std::nullopt,
                         /*include_user_visits=*/true,
                         /*include_actor_visits=*/false, {},
                         result.GetCallback());
    std::vector<std::string> urls;
    for (const auto& entry : result.Get()->value) {
      urls.push_back(entry->url);
    }
    return urls;
  }

  // The extension that the API calls below act for: it has the history and
  // topSites permissions, and is not allowed in all Workspaces until a test
  // says so.
  const extensions::Extension* TheExtension() {
    if (!extension_) {
      dir_.WriteManifest(
          R"({"name": "h", "version": "1", "manifest_version": 3,
              "permissions": ["history", "topSites"]})");
      extension_ = LoadExtension(dir_.UnpackedPath());
    }
    EXPECT_TRUE(extension_);
    return extension_.get();
  }

  // The user's "Allow in all Workspaces" for `extension` (issue #347).
  void AllowInAllWorkspaces(const extensions::Extension* extension,
                            bool allowed) {
    extensions::aerie_workspaces_access::SetAllowedInAllWorkspaces(
        *extensions::ExtensionPrefs::Get(profile()), extension->id(), allowed);
  }

  static std::vector<std::string> UrlsOf(const std::optional<base::Value>& result) {
    std::vector<std::string> urls;
    if (result && result->is_list()) {
      for (const base::Value& item : result->GetList()) {
        if (const std::string* url = item.GetDict().FindString("url")) {
          urls.push_back(*url);
        }
      }
    }
    return urls;
  }

  // chrome.history.search({text: ""}) as called by an extension page that is
  // in the tab `contents`; the URLs it returns.
  std::vector<std::string> ExtensionSearch(content::WebContents* contents) {
    auto function = base::MakeRefCounted<extensions::HistorySearchFunction>();
    function->set_extension(TheExtension());
    function->SetRenderFrameHost(contents->GetPrimaryMainFrame());
    return UrlsOf(extensions::api_test_utils::RunFunctionAndReturnSingleResult(
        function, R"([{"text": "", "maxResults": 100, "startTime": 0}])",
        profile()));
  }

  // chrome.topSites.get() as called by an extension page that is in the tab
  // `contents`; the URLs it returns.
  std::vector<std::string> ExtensionTopSites(content::WebContents* contents) {
    auto function = base::MakeRefCounted<extensions::TopSitesGetFunction>();
    function->set_extension(TheExtension());
    function->SetRenderFrameHost(contents->GetPrimaryMainFrame());
    return UrlsOf(extensions::api_test_utils::RunFunctionAndReturnSingleResult(
        function, "[]", profile()));
  }

  void AddProfileOnlyPage();
  content::WebContents* VisitHomeAndXAndProfile();

  // The same two calls as made by a page with no tab (a background page, a
  // service worker, a popup): no frame, so no tab to name a Workspace.
  std::vector<std::string> ExtensionSearchWithoutTab() {
    auto function = base::MakeRefCounted<extensions::HistorySearchFunction>();
    function->set_extension(TheExtension());
    return UrlsOf(extensions::api_test_utils::RunFunctionAndReturnSingleResult(
        function, R"([{"text": "", "maxResults": 100, "startTime": 0}])",
        profile()));
  }

  std::vector<std::string> ExtensionTopSitesWithoutTab() {
    auto function = base::MakeRefCounted<extensions::TopSitesGetFunction>();
    function->set_extension(TheExtension());
    return UrlsOf(extensions::api_test_utils::RunFunctionAndReturnSingleResult(
        function, "[]", profile()));
  }

  // The home Workspace: the Tab Model's own.
  std::string HomeId() { return service_->model()->home_workspace().id; }

  content::WebContents* OpenUrlIn(const std::string& workspace,
                                  const GURL& url) {
    BrowserWorkspaceTabs tabs(service_, browser());
    const std::string id = tabs.tabs().OpenInWorkspace(url, workspace);
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    if (!tab) {
      return nullptr;
    }
    content::WaitForLoadStop(tab->GetContents());
    return tab->GetContents();
  }

  // Every URL that the history of `workspace` has now.
  std::vector<std::string> HistoryUrls(const std::string& workspace) {
    history::HistoryService* history = ServiceIfExists(workspace);
    std::vector<std::string> urls;
    if (!history) {
      return urls;
    }
    base::test::TestFuture<history::QueryResults> results;
    base::CancelableTaskTracker tracker;
    history::QueryOptions options;
    options.max_count = 100;
    history->QueryHistory(std::u16string(), options, results.GetCallback(),
                          &tracker);
    for (const history::URLResult& result : results.Get()) {
      urls.push_back(result.url().spec());
    }
    return urls;
  }

  // An extension with a service worker that tells the test about every
  // chrome.history.onVisited it gets.
  const extensions::Extension* LoadVisitListener(const std::string& name) {
    auto dir = std::make_unique<extensions::TestExtensionDir>();
    dir->WriteManifest(base::StringPrintf(
        R"({"name": "%s", "version": "1", "manifest_version": 3,
            "permissions": ["history"],
            "background": {"service_worker": "sw.js"}})",
        name.c_str()));
    dir->WriteFile(FILE_PATH_LITERAL("sw.js"),
                   R"(chrome.history.onVisited.addListener(
                          item => chrome.test.sendMessage(
                              'visited:' + item.url));
                      chrome.test.sendMessage('ready');)");
    ExtensionTestMessageListener ready("ready");
    const extensions::Extension* extension = LoadExtension(dir->UnpackedPath());
    EXPECT_TRUE(extension);
    EXPECT_TRUE(ready.WaitUntilSatisfied());
    listener_dirs_.push_back(std::move(dir));
    return extension;
  }

  raw_ptr<TabModelService> service_ = nullptr;
  extensions::TestExtensionDir dir_;
  std::vector<std::unique_ptr<extensions::TestExtensionDir>> listener_dirs_;
  scoped_refptr<const extensions::Extension> extension_;
};

// ---- Seam 1: the omnibox and the history page.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       TheOmniboxOffersOnlyThePagesOfTheTabsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));

  // The control: each Workspace's omnibox offers its own page.
  EXPECT_TRUE(Offers(Omnibox(x, "xonly"), kPageX));
  EXPECT_TRUE(Offers(Omnibox(y, "yonly"), kPageY));
  // The other's page is not offered, by the text that names it either.
  EXPECT_FALSE(Offers(Omnibox(y, "xonly"), kPageX));
  EXPECT_FALSE(Offers(Omnibox(x, "yonly"), kPageY));
  EXPECT_FALSE(Offers(Omnibox(y, "title1"), kPageX));
  EXPECT_FALSE(Offers(Omnibox(x, "title2"), kPageY));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       AShortcutOfOneWorkspaceIsNotOfferedInTheOther) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));
  ShortcutsBackend* shortcuts_x = GetShortcutsBackendForWebContents(x);
  ShortcutsBackend* shortcuts_y = GetShortcutsBackendForWebContents(y);
  ASSERT_TRUE(shortcuts_x && shortcuts_y);
  EXPECT_NE(shortcuts_x, shortcuts_y);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return shortcuts_x->initialized() && shortcuts_y->initialized();
  }));

  AutocompleteMatch match;
  match.destination_url = embedded_test_server()->GetURL(kPageX);
  match.contents = u"x only";
  match.type = omnibox::AutocompleteMatchType::kHistoryUrl;
  shortcuts_x->AddOrUpdateShortcut(u"zzshort", match);

  EXPECT_TRUE(Offers(Omnibox(x, "zzshort"), kPageX));
  EXPECT_FALSE(Offers(Omnibox(y, "zzshort"), kPageX));
  EXPECT_TRUE(shortcuts_y->shortcuts_map().empty());
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       TheHistoryPageListsOnlyThePagesOfTheTabsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));

  const std::vector<std::string> page_x = HistoryPage(x);
  const std::vector<std::string> page_y = HistoryPage(y);
  EXPECT_TRUE(Offers(page_x, kPageX));
  EXPECT_TRUE(Offers(page_y, kPageY));
  EXPECT_FALSE(Offers(page_x, kPageY));
  EXPECT_FALSE(Offers(page_y, kPageX));
}

// ---- Seam 2: favicons and Top Sites.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       AFaviconOfOneWorkspaceIsNotServedInTheOther) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));
  favicon::FaviconService* favicons_x = GetFaviconServiceForWebContents(x);
  favicon::FaviconService* favicons_y = GetFaviconServiceForWebContents(y);
  ASSERT_TRUE(favicons_x && favicons_y);
  EXPECT_NE(favicons_x, favicons_y);

  const GURL page = embedded_test_server()->GetURL(kPageX);
  const GURL icon = embedded_test_server()->GetURL("/aerie-icon.png");
  SkBitmap bitmap;
  bitmap.allocN32Pixels(16, 16);
  bitmap.eraseColor(SK_ColorRED);
  favicons_x->SetFavicons({page}, icon, favicon_base::IconType::kFavicon,
                          gfx::Image::CreateFrom1xBitmap(bitmap));

  auto served = [&](favicon::FaviconService* service) {
    base::test::TestFuture<const favicon_base::FaviconRawBitmapResult&> result;
    base::CancelableTaskTracker tracker;
    service->GetRawFaviconForPageURL(
        page, {favicon_base::IconType::kFavicon}, 16,
        /*fallback_to_host=*/false, result.GetCallback(), &tracker);
    return result.Get().is_valid();
  };
  EXPECT_TRUE(base::test::RunUntil([&] { return served(favicons_x); }));
  EXPECT_FALSE(served(favicons_y));
  // The profile's own service never saw it either.
  EXPECT_FALSE(served(FaviconServiceFactory::GetForProfile(
      profile(), ServiceAccessType::EXPLICIT_ACCESS)));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       TopSitesFollowTheTabsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));
  history::TopSites* top_x = GetTopSitesForWebContents(x);
  history::TopSites* top_y = GetTopSitesForWebContents(y);
  ASSERT_TRUE(top_x && top_y);
  EXPECT_NE(top_x, top_y);

  auto sites = [&](history::TopSites* top) {
    top->SyncWithHistory();
    base::test::TestFuture<const history::MostVisitedURLList&> list;
    top->GetMostVisitedURLs(list.GetCallback());
    std::vector<std::string> urls;
    for (const history::MostVisitedURL& site : list.Get()) {
      urls.push_back(site.url.spec());
    }
    return urls;
  };
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Offers(sites(top_x), kPageX); }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Offers(sites(top_y), kPageY); }));
  EXPECT_FALSE(Offers(sites(top_x), kPageY));
  EXPECT_FALSE(Offers(sites(top_y), kPageX));
}

// ---- Seam 3: chrome.history.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       ChromeHistoryAnswersWithTheCallingTabsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));

  // The extension may read a Workspace's history only where it may run.
  AllowInAllWorkspaces(TheExtension(), true);
  const std::vector<std::string> from_x = ExtensionSearch(x);
  const std::vector<std::string> from_y = ExtensionSearch(y);
  EXPECT_TRUE(Offers(from_x, kPageX));
  EXPECT_FALSE(Offers(from_x, kPageY));
  EXPECT_TRUE(Offers(from_y, kPageY));
  EXPECT_FALSE(Offers(from_y, kPageX));
}

// ---- Seam 4 (browser side): a Workspace with no visit has no consumers, and
// never gets the profile's data in their place.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       AWorkspaceThatVisitedNothingGetsNoServiceAndNoProfileData) {
  // The profile's own history has a page, as it can for a tab with no Workspace.
  history::HistoryService* profile_history =
      HistoryServiceFactory::GetForProfile(
          profile(), ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(profile_history);
  const GURL profile_page =
      embedded_test_server()->GetURL("/title3.html?aerie=profileonly");
  profile_history->AddPage(profile_page, base::Time::Now(),
                           history::SOURCE_BROWSED);

  // A tab of Workspace Y that has not committed a page the history keeps.
  BrowserWorkspaceTabs tabs(service_, browser());
  const std::string id =
      tabs.tabs().OpenInWorkspace(GURL("chrome://version/"), "ws-y");
  tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
  ASSERT_TRUE(tab);
  content::WebContents* y = tab->GetContents();
  content::WaitForLoadStop(y);
  ASSERT_FALSE(ServiceIfExists("ws-y"));

  // Asking for its consumers makes no service, and gives none.
  EXPECT_EQ(nullptr, GetInMemoryURLIndexForWebContents(y));
  EXPECT_EQ(nullptr, GetShortcutsBackendForWebContents(y));
  EXPECT_EQ(nullptr, GetTopSitesForWebContents(y));
  EXPECT_EQ(nullptr, GetFaviconServiceForWebContents(y));
  EXPECT_EQ(nullptr, GetExistingHistoryForWebContents(
                         y, ServiceAccessType::EXPLICIT_ACCESS));
  EXPECT_FALSE(Offers(Omnibox(y, "profileonly"), "/title3.html?aerie=profileonly"));
  EXPECT_TRUE(HistoryPage(y).empty());
  AllowInAllWorkspaces(TheExtension(), true);
  EXPECT_TRUE(ExtensionSearch(y).empty());
  EXPECT_TRUE(ExtensionTopSites(y).empty());
  EXPECT_FALSE(ServiceIfExists("ws-y"));
  EXPECT_FALSE(ServiceIfExists("ws-x"));
}

// ---- Review round 1 (issue #346).

// NTP tiles: the New Tab Page's most visited tiles of a Workspace tab are the
// Top Sites of that Workspace.
class TileProbe : public ntp_tiles::MostVisitedSites::Observer {
 public:
  void OnURLsAvailable(
      bool is_user_triggered,
      const std::map<ntp_tiles::SectionType, ntp_tiles::NTPTilesVector>&
          sections) override {
    urls_.clear();
    for (const auto& [section, tiles] : sections) {
      for (const ntp_tiles::NTPTile& tile : tiles) {
        urls_.push_back(tile.url.spec());
      }
    }
  }
  void OnIconMadeAvailable(const GURL& site_url) override {}
  const std::vector<std::string>& urls() const { return urls_; }

 private:
  std::vector<std::string> urls_;
};

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       TheNewTabPageTilesFollowTheTabsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));
  // A page that only the profile's own history has.
  HistoryServiceFactory::GetForProfile(profile(),
                                       ServiceAccessType::EXPLICIT_ACCESS)
      ->AddPage(embedded_test_server()->GetURL("/title3.html?aerie=profileonly"),
                base::Time::Now(), history::SOURCE_BROWSED);

  // The New Tab Page itself, opened in each Workspace.
  content::WebContents* ntp_x = OpenUrlIn("ws-x", GURL("chrome://newtab/"));
  content::WebContents* ntp_y = OpenUrlIn("ws-y", GURL("chrome://newtab/"));
  ASSERT_TRUE(ntp_x && ntp_y);

  auto tiles = [&](content::WebContents* ntp, auto offered) {
    std::unique_ptr<ntp_tiles::MostVisitedSites> sites =
        ChromeMostVisitedSitesFactory::NewForWebContents(profile(), ntp);
    EXPECT_TRUE(sites);
    sites->EnableTileTypes(
        ntp_tiles::MostVisitedSites::EnableTileTypesOptions().with_top_sites(
            true));
    TileProbe probe;
    sites->AddMostVisitedURLsObserver(&probe, 8);
    EXPECT_TRUE(base::test::RunUntil([&] {
      if (sites->top_sites()) {
        sites->top_sites()->SyncWithHistory();
      }
      sites->Refresh();
      return offered(probe.urls());
    }));
    sites->RemoveMostVisitedURLsObserver(&probe);
    return probe.urls();
  };
  const std::vector<std::string> in_x = tiles(ntp_x, [&](const auto& urls) {
    return Offers(urls, kPageX);
  });
  const std::vector<std::string> in_y = tiles(ntp_y, [&](const auto& urls) {
    return Offers(urls, kPageY);
  });
  EXPECT_FALSE(Offers(in_x, kPageY));
  EXPECT_FALSE(Offers(in_y, kPageX));
  EXPECT_FALSE(Offers(in_x, "/title3.html?aerie=profileonly"));
  EXPECT_FALSE(Offers(in_y, "/title3.html?aerie=profileonly"));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       ChromeTopSitesAnswersWithTheCallingTabsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));
  AllowInAllWorkspaces(TheExtension(), true);

  EXPECT_TRUE(base::test::RunUntil([&] {
    GetTopSitesForWebContents(x)->SyncWithHistory();
    return Offers(ExtensionTopSites(x), kPageX);
  }));
  EXPECT_TRUE(base::test::RunUntil([&] {
    GetTopSitesForWebContents(y)->SyncWithHistory();
    return Offers(ExtensionTopSites(y), kPageY);
  }));
  EXPECT_FALSE(Offers(ExtensionTopSites(x), kPageY));
  EXPECT_FALSE(Offers(ExtensionTopSites(y), kPageX));
}

// ---- A call with no tab reads the home Workspace's history (issue #346).

const char kProfileOnlyPage[] = "/title3.html?aerie=profileonly";

// A page only in the profile's own history, as from before Workspaces.
void AerieWorkspaceHistoryConsumersBrowserTest::AddProfileOnlyPage() {
  history::HistoryService* profile_history =
      HistoryServiceFactory::GetForProfile(
          profile(), ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(profile_history);
  profile_history->AddPage(embedded_test_server()->GetURL(kProfileOnlyPage),
                           base::Time::Now(), history::SOURCE_BROWSED);
}

// A page visited in the home Workspace and one in Workspace X, and the profile
// only page. Returns the tab of the home Workspace.
content::WebContents*
AerieWorkspaceHistoryConsumersBrowserTest::VisitHomeAndXAndProfile() {
  content::WebContents* home = OpenIn(HomeId(), kPageHome);
  content::WebContents* x = OpenIn("ws-x", kPageX);
  if (!home || !x || !WaitForVisit(HomeId(), kPageHome) ||
      !WaitForVisit("ws-x", kPageX)) {
    return nullptr;
  }
  AddProfileOnlyPage();
  return home;
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       ChromeHistoryWithoutATabReadsTheHomeWorkspace) {
  ASSERT_TRUE(VisitHomeAndXAndProfile());
  const std::vector<std::string> urls = ExtensionSearchWithoutTab();
  EXPECT_TRUE(Offers(urls, kPageHome));
  EXPECT_FALSE(Offers(urls, kPageX));
  EXPECT_FALSE(Offers(urls, kProfileOnlyPage));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       ChromeTopSitesWithoutATabReadsTheHomeWorkspace) {
  content::WebContents* home = VisitHomeAndXAndProfile();
  ASSERT_TRUE(home);
  EXPECT_TRUE(base::test::RunUntil([&] {
    GetTopSitesForWebContents(home)->SyncWithHistory();
    return Offers(ExtensionTopSitesWithoutTab(), kPageHome);
  }));
  const std::vector<std::string> urls = ExtensionTopSitesWithoutTab();
  EXPECT_FALSE(Offers(urls, kPageX));
  EXPECT_FALSE(Offers(urls, kProfileOnlyPage));
}

// The home Workspace has no history yet, and the profile's has a page: a call
// with no tab gets nothing, never the profile's page.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       AHomeWorkspaceWithNoHistoryAnswersAnEmptyListToACallWithNoTab) {
  ASSERT_FALSE(ServiceIfExists(HomeId()));
  AddProfileOnlyPage();
  EXPECT_TRUE(ExtensionSearchWithoutTab().empty());
  EXPECT_TRUE(ExtensionTopSitesWithoutTab().empty());
  EXPECT_FALSE(ServiceIfExists(HomeId()));
}

// ---- Events: chrome.history.onVisited.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       AVisitEventReachesOnlyTheExtensionsAllowedInItsWorkspace) {
  const extensions::Extension* denied = LoadVisitListener("denied");
  const extensions::Extension* allowed = LoadVisitListener("allowed");
  ASSERT_TRUE(denied && allowed);
  AllowInAllWorkspaces(allowed, true);
  const std::string url_x = embedded_test_server()->GetURL(kPageX).spec();
  const std::string url_home =
      embedded_test_server()->GetURL("/title3.html?aerie=home").spec();

  ExtensionTestMessageListener allowed_x("visited:" + url_x);
  allowed_x.set_extension_id(allowed->id());
  ExtensionTestMessageListener denied_x("visited:" + url_x);
  denied_x.set_extension_id(denied->id());
  ASSERT_TRUE(OpenIn("ws-x", kPageX));
  EXPECT_TRUE(allowed_x.WaitUntilSatisfied());

  // The home Workspace needs no setting: both extensions hear its visit. It
  // comes after the visit of X, so the event of X is on its way to the denied
  // extension by then, if it were to get one at all.
  ExtensionTestMessageListener allowed_home("visited:" + url_home);
  allowed_home.set_extension_id(allowed->id());
  ExtensionTestMessageListener denied_home("visited:" + url_home);
  denied_home.set_extension_id(denied->id());
  ASSERT_TRUE(OpenUrlIn(HomeId(), GURL(url_home)));
  EXPECT_TRUE(allowed_home.WaitUntilSatisfied());
  EXPECT_TRUE(denied_home.WaitUntilSatisfied());
  EXPECT_FALSE(denied_x.was_satisfied());
}

// ---- Search terms.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       ASearchInAWorkspaceIsSuggestedThereAndNotInTheProfile) {
  TemplateURLService* templates =
      TemplateURLServiceFactory::GetForProfile(profile());
  ASSERT_TRUE(templates);
  if (!templates->loaded()) {
    base::test::TestFuture<void> loaded;
    auto subscription = templates->RegisterOnLoadedCallback(loaded.GetCallback());
    templates->Load();
    ASSERT_TRUE(loaded.Wait());
  }
  TemplateURLData data;
  data.SetShortName(u"Aerie test search");
  data.SetKeyword(u"aeriesearch");
  data.SetURL(embedded_test_server()
                  ->GetURL("/title1.html?aerieq={searchTerms}")
                  .spec());
  TemplateURL* engine = templates->Add(std::make_unique<TemplateURL>(data));
  ASSERT_TRUE(engine);
  templates->SetUserSelectedDefaultSearchProvider(engine);

  content::WebContents* x =
      OpenIn("ws-x", "/title1.html?aerieq=zebrafish");
  content::WebContents* y = OpenIn("ws-y", kPageY);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", "/title1.html?aerieq=zebrafish"));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageY));

  auto terms_of = [&](history::HistoryService* history) {
    base::test::TestFuture<history::KeywordSearchTermVisitList> terms;
    base::CancelableTaskTracker tracker;
    history->QueryMostRepeatedQueriesForKeyword(engine->id(), 10,
                                                terms.GetCallback(), &tracker);
    std::vector<std::u16string> out;
    for (const auto& visit : terms.Get()) {
      out.push_back(visit->term);
    }
    return out;
  };
  // The term is in the history of X, and not in the profile's or Y's.
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !terms_of(ServiceIfExists("ws-x")).empty(); }));
  EXPECT_THAT(terms_of(ServiceIfExists("ws-x")),
              testing::ElementsAre(u"zebrafish"));
  EXPECT_TRUE(terms_of(HistoryServiceFactory::GetForProfile(
                           profile(), ServiceAccessType::EXPLICIT_ACCESS))
                  .empty());
  EXPECT_TRUE(terms_of(ServiceIfExists("ws-y")).empty());

  // The omnibox of X suggests the search; that of Y does not.
  const int search = static_cast<int>(AutocompleteProvider::Type::kSearch);
  const std::string suggested = "/title1.html?aerieq=zebrafish";
  EXPECT_TRUE(Offers(Omnibox(x, "zebra", search), suggested));
  EXPECT_FALSE(Offers(Omnibox(y, "zebra", search), suggested));
}

// ---- Deleting a suggestion.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       ADeleteGoesToTheWorkspaceThatOfferedTheMatch) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  content::WebContents* y = OpenIn("ws-y", kPageX);
  ASSERT_TRUE(x && y);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(WaitForVisit("ws-y", kPageX));
  ShortcutsBackend* shortcuts_x = GetShortcutsBackendForWebContents(x);
  ShortcutsBackend* shortcuts_y = GetShortcutsBackendForWebContents(y);
  ASSERT_TRUE(shortcuts_x && shortcuts_y);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return shortcuts_x->initialized() && shortcuts_y->initialized();
  }));
  AutocompleteMatch shortcut;
  shortcut.destination_url = embedded_test_server()->GetURL(kPageX);
  shortcut.contents = u"the page";
  shortcut.type = omnibox::AutocompleteMatchType::kHistoryUrl;
  shortcuts_x->AddOrUpdateShortcut(u"zzdel", shortcut);
  shortcuts_y->AddOrUpdateShortcut(u"zzdel", shortcut);

  // The user sees the suggestion of X, then switches to the tab of Y, then
  // deletes it.
  auto omnibox = NewOmnibox(x);
  std::optional<AutocompleteMatch> offered;
  for (const AutocompleteMatch& match : Query(*omnibox, "zzdel")) {
    if (match.provider &&
        match.provider->type() == AutocompleteProvider::Type::kShortcuts) {
      offered = match;
    }
  }
  ASSERT_TRUE(offered);
  omnibox->visible = y;
  omnibox->controller->DeleteMatch(*offered);

  // The shortcut and the page are gone from X, the Workspace that offered them,
  // and still in Y.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return shortcuts_x->shortcuts_map().empty() &&
           !Offers(HistoryUrls("ws-x"), kPageX);
  }));
  EXPECT_FALSE(shortcuts_y->shortcuts_map().empty());
  EXPECT_TRUE(Offers(HistoryUrls("ws-y"), kPageX));
}

// ---- An extension that is not allowed in a Workspace.

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       AnExtensionNotAllowedInAWorkspaceCannotReadItsHistory) {
  content::WebContents* x = OpenIn("ws-x", kPageX);
  ASSERT_TRUE(x);
  ASSERT_TRUE(WaitForVisit("ws-x", kPageX));
  ASSERT_TRUE(base::test::RunUntil([&] {
    GetTopSitesForWebContents(x)->SyncWithHistory();
    return true;
  }));

  // Not allowed in all Workspaces: an extension page in the tab of X reads
  // nothing of X, however it came to be there.
  EXPECT_FALSE(Offers(ExtensionSearch(x), kPageX));
  EXPECT_TRUE(ExtensionTopSites(x).empty());

  // Allowed: the same calls answer.
  AllowInAllWorkspaces(TheExtension(), true);
  EXPECT_TRUE(Offers(ExtensionSearch(x), kPageX));
  EXPECT_TRUE(base::test::RunUntil([&] {
    GetTopSitesForWebContents(x)->SyncWithHistory();
    return Offers(ExtensionTopSites(x), kPageX);
  }));

  // And not again once the user takes it back.
  AllowInAllWorkspaces(TheExtension(), false);
  EXPECT_FALSE(Offers(ExtensionSearch(x), kPageX));
  EXPECT_TRUE(ExtensionTopSites(x).empty());
}

// ---- History clusters (Journeys).

IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryConsumersBrowserTest,
                       HistoryClustersAreOff) {
  // Helium turns Journeys off (disable-history-clusters.patch), so no cluster
  // is made from the profile's history, no omnibox action and no tab of
  // chrome://history shows one.
  EXPECT_FALSE(
      history_clusters::GetConfig().is_journeys_enabled_no_locale_check);
  history_clusters::HistoryClustersService* clusters =
      HistoryClustersServiceFactory::GetForBrowserContext(profile());
  if (clusters) {
    EXPECT_FALSE(clusters->IsJourneysEnabledAndVisible());
  }
}

}  // namespace aerie_tab_model
