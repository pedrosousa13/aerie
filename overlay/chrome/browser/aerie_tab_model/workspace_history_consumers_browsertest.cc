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

  // The URLs that the omnibox of the window shows when `contents` is the
  // visible tab and the user types `text`, from the history, shortcuts and
  // most visited providers.
  std::vector<std::string> Omnibox(content::WebContents* contents,
                                   const std::string& text) {
    // The index loads in the background: nothing is suggested before it has.
    if (InMemoryURLIndex* index = GetInMemoryURLIndexForWebContents(contents)) {
      EXPECT_TRUE(base::test::RunUntil([&] { return index->restored(); }));
    }
    auto client = std::make_unique<ChromeAutocompleteProviderClient>(
        profile(), base::BindRepeating(
                       [](content::WebContents* contents) { return contents; },
                       contents));
    AutocompleteController controller(
        std::move(client),
        AutocompleteControllerConfig{
            .provider_types =
                static_cast<int>(AutocompleteProvider::Type::kHistoryQuick) |
                static_cast<int>(AutocompleteProvider::Type::kHistoryUrl) |
                static_cast<int>(AutocompleteProvider::Type::kShortcuts)});
    DoneWaiter waiter(&controller);
    ChromeAutocompleteSchemeClassifier classifier(profile());
    AutocompleteInput input(base::UTF8ToUTF16(text),
                            metrics::OmniboxEventProto::OTHER, classifier);
    input.set_omit_asynchronous_matches(false);
    controller.Start(input);
    EXPECT_TRUE(waiter.Wait());
    std::vector<std::string> urls;
    for (const AutocompleteMatch& match : controller.result()) {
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

  // chrome.history.search({text: ""}) as called by an extension page that is
  // in the tab `contents`; the URLs it returns.
  std::vector<std::string> ExtensionSearch(content::WebContents* contents) {
    if (!extension_) {
      dir_.WriteManifest(
          R"({"name": "h", "version": "1", "manifest_version": 3,
              "permissions": ["history"]})");
      extension_ = LoadExtension(dir_.UnpackedPath());
    }
    EXPECT_TRUE(extension_);
    auto function = base::MakeRefCounted<extensions::HistorySearchFunction>();
    function->set_extension(extension_);
    function->SetRenderFrameHost(contents->GetPrimaryMainFrame());
    std::optional<base::Value> result =
        extensions::api_test_utils::RunFunctionAndReturnSingleResult(
            function, R"([{"text": "", "maxResults": 100, "startTime": 0}])",
            profile());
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

  raw_ptr<TabModelService> service_ = nullptr;
  extensions::TestExtensionDir dir_;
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
  EXPECT_TRUE(ExtensionSearch(y).empty());
  EXPECT_FALSE(ServiceIfExists("ws-y"));
  EXPECT_FALSE(ServiceIfExists("ws-x"));
}

}  // namespace aerie_tab_model
