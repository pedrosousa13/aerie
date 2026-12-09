// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of Workspace isolation (issue #343, ADR 0006): every tab,
// popup and noopener window opens in the storage partition of its Workspace; a
// move makes a new WebContents in the target partition and closes the old one;
// and a tab is back in its own partition after a restart. PRE_ tests are the
// first run of a pair.

#include <optional>
#include <string>

#include "base/command_line.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/test/run_until.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/restore_pass.h"
#include "chrome/browser/aerie_tab_model/session_record_id_hook.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_workspaces/workspace_list.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/page_transition_types.h"
#include "url/url_constants.h"

namespace aerie_tab_model {

namespace {

using aerie_workspaces::AerieWorkspacePartition;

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

// The Workspace of the storage partition `contents` runs in; nullopt for the
// default partition.
std::optional<std::string> PartitionOf(content::WebContents* contents) {
  return AerieWorkspacePartition::WorkspaceIdOf(
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig());
}

}  // namespace

class AerieWorkspaceBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    // Test Workspaces that exist from the start, so a restart finds them. The
    // first run of a restart pair also has one that "is gone" in the second.
    std::string ids = "ws-a,ws-b";
    const std::string name =
        testing::UnitTest::GetInstance()->current_test_info()->name();
    if (base::StartsWith(name, "PRE_")) {
      ids += ",ws-gone";
    }
    command_line->AppendSwitchASCII(TabModelService::kTestWorkspacesSwitch,
                                    ids);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());
    profile_ = browser()->GetProfile();
    service_ = TabModelServiceFactory::GetForProfile(profile_);
    ASSERT_TRUE(service_);
    if (!service_->loaded()) {
      LoadedWaiter waiter(service_->model());
      waiter.Wait();
    }
  }

  TabModel* model() { return service_->model(); }

  // The contents of the tab of record `id`, loaded.
  content::WebContents* ContentsOf(const std::string& id) {
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    if (!tab) {
      return nullptr;
    }
    content::WaitForLoadStop(tab->GetContents());
    return tab->GetContents();
  }

  // OpenInWorkspace in the browser window; returns the record id.
  std::string OpenIn(const std::string& workspace, const std::string& path) {
    BrowserWorkspaceTabs tabs(service_, browser());
    return tabs.tabs().OpenInWorkspace(embedded_test_server()->GetURL(path),
                                       workspace);
  }

  std::string WorkspaceOfRecord(const std::string& id) {
    const TabRecord* record = model()->GetTab(id);
    return record ? record->workspace_id : std::string("<no record>");
  }

  // Every tab of every normal window of the profile.
  std::vector<content::WebContents*> AllTabs() {
    std::vector<content::WebContents*> all;
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [&](BrowserWindowInterface* window) {
          if (window->GetProfile() == profile_ &&
              window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            TabStripModel* strip = window->GetTabStripModel();
            for (int i = 0; i < strip->count(); ++i) {
              all.push_back(strip->GetWebContentsAt(i));
            }
          }
          return true;
        });
    return all;
  }

  // The Workspace of the partition `contents` runs in. A tab at about:blank has
  // no site yet, so it shows no partition until it loads a page: load one, and
  // the page then runs in the partition the tab was made for.
  std::optional<std::string> PartitionAfterLoad(content::WebContents* contents) {
    if (contents->GetLastCommittedURL() == GURL(url::kAboutBlankURL)) {
      EXPECT_TRUE(content::NavigateToURL(
          contents, embedded_test_server()->GetURL("/title3.html")));
    }
    return PartitionOf(contents);
  }

  content::WebContents* TabShowing(const std::string& path) {
    for (content::WebContents* contents : AllTabs()) {
      if (contents->GetLastCommittedURL().path() == path) {
        return contents;
      }
    }
    return nullptr;
  }

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<TabModelService, DanglingUntriaged> service_ = nullptr;
};

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       OpenInWorkspaceMakesTheTabInThatPartition) {
  const std::string id = OpenIn("ws-a", "/title1.html");
  ASSERT_FALSE(id.empty());
  content::WebContents* contents = ContentsOf(id);
  ASSERT_TRUE(contents);
  EXPECT_EQ(PartitionOf(contents), "ws-a");
  EXPECT_EQ(WorkspaceOfRecord(id), "ws-a");
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       AWorkspaceThatDoesNotExistMakesNoTab) {
  EXPECT_TRUE(OpenIn("ws-nope", "/title1.html").empty());
  EXPECT_TRUE(OpenIn("../x", "/title1.html").empty());
  EXPECT_TRUE(OpenIn("", "/title1.html").empty());
}

// Two logins to one site stay apart in one window, in both directions.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest, TwoLoginsStayApart) {
  content::WebContents* a = ContentsOf(OpenIn("ws-a", "/title1.html"));
  content::WebContents* b = ContentsOf(OpenIn("ws-b", "/title1.html"));
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A'; "
                                 "localStorage.setItem('who', 'A');"));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B'; "
                                 "localStorage.setItem('who', 'B');"));
  EXPECT_EQ("who=A", content::EvalJs(a, "document.cookie"));
  EXPECT_EQ("who=B", content::EvalJs(b, "document.cookie"));
  EXPECT_EQ("A", content::EvalJs(a, "localStorage.getItem('who')"));
  EXPECT_EQ("B", content::EvalJs(b, "localStorage.getItem('who')"));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       ANoopenerWindowStaysInTheOpenersPartition) {
  const std::string id = OpenIn("ws-a", "/title1.html");
  content::WebContents* opener = ContentsOf(id);
  ASSERT_TRUE(opener);
  ASSERT_TRUE(content::ExecJs(opener, "document.cookie = 'who=A';"));

  content::WebContentsAddedObserver added;
  ASSERT_TRUE(content::ExecJs(
      opener, "window.open('/title2.html', '_blank', 'noopener');"));
  content::WebContents* child = added.GetWebContents();
  content::WaitForLoadStop(child);

  EXPECT_EQ(PartitionOf(child), "ws-a");
  // It shares the login of its Workspace, and no browsing context group.
  EXPECT_EQ("who=A", content::EvalJs(child, "document.cookie"));
  EXPECT_EQ(true, content::EvalJs(child, "window.opener === null"));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       APopupWithAnOpenerStaysInTheOpenersPartition) {
  content::WebContents* opener = ContentsOf(OpenIn("ws-b", "/title1.html"));
  ASSERT_TRUE(opener);
  content::WebContentsAddedObserver added;
  ASSERT_TRUE(content::ExecJs(opener, "window.open('/title2.html');"));
  content::WebContents* child = added.GetWebContents();
  content::WaitForLoadStop(child);
  EXPECT_EQ(PartitionOf(child), "ws-b");
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       AMoveMakesANewTabInTheTargetAndClosesTheOldOne) {
  const std::string id = OpenIn("ws-a", "/title1.html");
  content::WebContents* old_contents = ContentsOf(id);
  ASSERT_TRUE(old_contents);
  ASSERT_TRUE(content::ExecJs(old_contents,
                              "document.cookie = 'who=A'; "
                              "sessionStorage.setItem('k', 'v');"));
  content::WebContentsDestroyedWatcher destroyed(old_contents);

  BrowserWorkspaceTabs tabs(service_, browser());
  const std::string new_id = tabs.tabs().MoveToWorkspace(id, "ws-b");
  ASSERT_FALSE(new_id.empty());
  EXPECT_NE(new_id, id);
  destroyed.Wait();

  content::WebContents* moved = ContentsOf(new_id);
  ASSERT_TRUE(moved);
  EXPECT_EQ(embedded_test_server()->GetURL("/title1.html"),
            moved->GetLastCommittedURL());
  EXPECT_EQ(PartitionOf(moved), "ws-b");
  EXPECT_EQ(WorkspaceOfRecord(new_id), "ws-b");
  EXPECT_EQ(model()->GetTab(id), nullptr);
  // Nothing came along: no opener, no sessionStorage, no cookie.
  EXPECT_EQ(true, content::EvalJs(moved, "window.opener === null"));
  EXPECT_EQ(0, content::EvalJs(moved, "sessionStorage.length"));
  EXPECT_EQ("", content::EvalJs(moved, "document.cookie"));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       AMovedTabUsesTheNewWorkspacesLoginAfterReload) {
  content::WebContents* a = ContentsOf(OpenIn("ws-a", "/title1.html"));
  content::WebContents* b = ContentsOf(OpenIn("ws-b", "/title2.html"));
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A';"));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B';"));
  const std::string a_id =
      service_->adapter()->RecordIdForTab(
          tabs::TabInterface::MaybeGetFromContents(a));
  BrowserWorkspaceTabs tabs(service_, browser());
  const std::string moved_id = tabs.tabs().MoveToWorkspace(a_id, "ws-b");
  ASSERT_FALSE(moved_id.empty());
  content::WebContents* moved = ContentsOf(moved_id);
  ASSERT_TRUE(moved);
  content::NavigateToURLBlockUntilNavigationsComplete(
      moved, embedded_test_server()->GetURL("/title1.html"), 1);
  EXPECT_EQ("who=B", content::EvalJs(moved, "document.cookie"));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       AMoveIsRefusedForABadTargetAndTheTabStays) {
  const std::string id = OpenIn("ws-a", "/title1.html");
  ASSERT_FALSE(id.empty());
  BrowserWorkspaceTabs tabs(service_, browser());
  EXPECT_TRUE(tabs.tabs().MoveToWorkspace(id, "ws-nope").empty());
  EXPECT_TRUE(tabs.tabs().MoveToWorkspace(id, "..").empty());
  EXPECT_TRUE(tabs.tabs().MoveToWorkspace(id, "ws-a").empty());
  ASSERT_TRUE(ContentsOf(id));
  EXPECT_EQ(WorkspaceOfRecord(id), "ws-a");
}

// A tab opened with no source takes the window's active Workspace, and never
// the default partition. The one Workspace is "personal".
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       ANewTabWithNoSourceTakesTheActiveWorkspace) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title1.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(PartitionOf(contents), "personal");

  // What a link from another app does, with another Workspace active.
  ASSERT_TRUE(service_->ActivateTestWorkspace("ws-b"));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title2.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  EXPECT_EQ(PartitionOf(browser()->GetTabStripModel()->GetActiveWebContents()),
            "ws-b");
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       ATabOpenedFromATabTakesItsWorkspace) {
  content::WebContents* source = ContentsOf(OpenIn("ws-a", "/title1.html"));
  ASSERT_TRUE(source);
  ASSERT_TRUE(service_->ActivateTestWorkspace("ws-b"));

  NavigateParams params(browser(),
                        embedded_test_server()->GetURL("/title2.html"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewBackgroundTab;
  params.source_contents = source;
  params.is_renderer_initiated = true;
  Navigate(&params);
  ASSERT_TRUE(params.navigated_or_inserted_contents);
  EXPECT_EQ(PartitionOf(params.navigated_or_inserted_contents), "ws-a");
  const std::string id = service_->adapter()->RecordIdForTab(
      tabs::TabInterface::MaybeGetFromContents(
          params.navigated_or_inserted_contents));
  EXPECT_EQ(WorkspaceOfRecord(id), "ws-a");
}

// No tab of a window with Workspaces is in the default partition: not the
// window's first tab, not a background tab, and a blank tab stays in its
// Workspace when it loads a page.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       NoTabIsInTheDefaultPartition) {
  OpenIn("ws-a", "/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title2.html"),
      WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL(url::kAboutBlankURL),
      WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_GE(AllTabs().size(), 4u);
  for (content::WebContents* contents : AllTabs()) {
    EXPECT_TRUE(PartitionAfterLoad(contents)) << contents->GetLastCommittedURL();
  }
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       WorkspacesAreOffInAnIncognitoWindow) {
  BrowserWindowInterface* incognito = CreateIncognitoBrowser();
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      incognito, embedded_test_server()->GetURL("/title1.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents =
      incognito->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(PartitionOf(contents), std::nullopt);
  EXPECT_FALSE(
      AerieWorkspacePartition::ConfigFor(incognito->GetProfile(), "ws-a"));
}

// A popup or app window is not a window with Workspaces: its tabs get no
// Workspace partition.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       APopupWindowGetsNoWorkspacePartition) {
  BrowserWindowInterface* popup = CreateBrowserForPopup(profile_);
  ASSERT_TRUE(popup);
  ASSERT_EQ(popup->GetType(), BrowserWindowInterface::TYPE_POPUP);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      popup, embedded_test_server()->GetURL("/title1.html"),
      WindowOpenDisposition::kCurrentTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  EXPECT_EQ(PartitionOf(popup->GetTabStripModel()->GetActiveWebContents()),
            std::nullopt);
  EXPECT_EQ(TabModelService::ForWorkspaceWindow(popup), nullptr);
}

// Session data from before Workspaces has no saved Workspace: the tab belongs to
// the active one, never to the default partition. A saved id that differs from
// the tab's record cannot move it into another Workspace.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       ATabWithNoSavedWorkspaceRestoresInTheActiveOne) {
  bool blank = true;
  scoped_refptr<content::SiteInstance> instance = SiteInstanceForRestoredTab(
      browser(), {}, embedded_test_server()->GetURL("/title1.html"), &blank);
  ASSERT_TRUE(instance);
  EXPECT_FALSE(blank);
  EXPECT_EQ(
      AerieWorkspacePartition::WorkspaceIdOf(
          instance->GetSecurityPrincipal().GetStoragePartitionConfig()),
      service_->windowless_workspace_id());
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       ASavedWorkspaceThatDiffersFromTheRecordDoesNotWin) {
  const std::string id = OpenIn("ws-a", "/title1.html");
  ASSERT_FALSE(id.empty());
  bool blank = true;
  scoped_refptr<content::SiteInstance> instance = SiteInstanceForRestoredTab(
      browser(),
      {{kSessionRecordIdKey, id}, {kSessionWorkspaceIdKey, "ws-b"}},
      embedded_test_server()->GetURL("/title1.html"), &blank);
  ASSERT_TRUE(instance);
  EXPECT_FALSE(blank);
  EXPECT_EQ(
      AerieWorkspacePartition::WorkspaceIdOf(
          instance->GetSecurityPrincipal().GetStoragePartitionConfig()),
      "ws-a");
}

// chrome://workspace-test answers with the switch, to a browser that is
// driven: its handler is reached through chrome.send, which only a WebUI page
// has.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest, TheTestPageIsServedWithTheSwitch) {
  ASSERT_TRUE(content::NavigateToURL(
      browser()->GetTabStripModel()->GetActiveWebContents(),
      GURL("chrome://workspace-test/")));
  EXPECT_EQ("object",
            content::EvalJs(browser()->GetTabStripModel()->GetActiveWebContents(),
                            "typeof workspaceTest"));
  EXPECT_EQ("function",
            content::EvalJs(browser()->GetTabStripModel()->GetActiveWebContents(),
                            "typeof chrome.send"));
}

// A web page cannot navigate to chrome://workspace-test/, by a script or by a
// link, and has no chrome.send to reach its handler with.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       AWebPageCannotReachTheTestPageOrItsHandler) {
  content::WebContents* page = ContentsOf(OpenIn("ws-a", "/title1.html"));
  ASSERT_TRUE(page);
  const GURL url = page->GetLastCommittedURL();

  EXPECT_EQ("undefined",
            content::EvalJs(page, "typeof (window.chrome && window.chrome.send)"));
  EXPECT_TRUE(content::ExecJs(page,
                              "location.href = 'chrome://workspace-test/';"));
  content::RunAllTasksUntilIdle();
  EXPECT_EQ(url, page->GetLastCommittedURL());

  EXPECT_TRUE(content::ExecJs(
      page,
      "const a = document.createElement('a');"
      "a.href = 'chrome://workspace-test/'; document.body.appendChild(a);"
      "a.click();"));
  content::RunAllTasksUntilIdle();
  EXPECT_EQ(url, page->GetLastCommittedURL());
}

// A tab keeps its Workspace across a restart, with its login (a session
// cookie), and a tab whose Workspace is gone comes back blank.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       PRE_EachTabIsBackInItsOwnPartition) {
  SessionStartupPref::SetStartupPref(
      profile_, SessionStartupPref(SessionStartupPref::LAST));
  // This profile read as "missing" (a fresh one), so the Workspace list is not
  // seeded yet and the next start, which reads cleanly, would list every
  // Workspace a tab record names, "ws-gone" too. The test means a Workspace
  // that left the list, so it marks the seed as done.
  profile_->GetPrefs()->SetBoolean(aerie_workspaces::kWorkspaceListSeededPref,
                                   true);
  content::WebContents* a = ContentsOf(OpenIn("ws-a", "/title1.html"));
  content::WebContents* b = ContentsOf(OpenIn("ws-b", "/title2.html"));
  content::WebContents* gone = ContentsOf(OpenIn("ws-gone", "/simple_page.html"));
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  ASSERT_TRUE(gone);
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A';"));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B';"));
  // Let the ids reach the session service before the browser is shut down.
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceBrowserTest,
                       EachTabIsBackInItsOwnPartition) {
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return service_->restore_pass()->finished(); }));
  content::WebContents* a = TabShowing("/title1.html");
  content::WebContents* b = TabShowing("/title2.html");
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  // A restored tab that is not the selected one loads when it is needed.
  a->GetController().LoadIfNecessary();
  b->GetController().LoadIfNecessary();
  content::WaitForLoadStop(a);
  content::WaitForLoadStop(b);
  EXPECT_EQ(PartitionOf(a), "ws-a");
  EXPECT_EQ(PartitionOf(b), "ws-b");
  EXPECT_EQ(WorkspaceOfRecord(service_->adapter()->RecordIdForTab(
                tabs::TabInterface::MaybeGetFromContents(a))),
            "ws-a");
  EXPECT_EQ(WorkspaceOfRecord(service_->adapter()->RecordIdForTab(
                tabs::TabInterface::MaybeGetFromContents(b))),
            "ws-b");
  // The session cookie of each login survived the restart.
  EXPECT_EQ("who=A", content::EvalJs(a, "document.cookie"));
  EXPECT_EQ("who=B", content::EvalJs(b, "document.cookie"));

  // The tab of the Workspace that is gone is blank, in the active Workspace's
  // partition, and not in the default one.
  EXPECT_FALSE(TabShowing("/simple_page.html"));
  for (content::WebContents* contents : AllTabs()) {
    EXPECT_TRUE(PartitionAfterLoad(contents)) << contents->GetLastCommittedURL();
    EXPECT_NE(PartitionOf(contents), "ws-gone");
  }
}

}  // namespace aerie_tab_model
