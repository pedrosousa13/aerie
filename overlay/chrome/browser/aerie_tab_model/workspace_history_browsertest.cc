// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of issue #345 (ADR 0006 gap G8, decision D1): each Workspace
// has a history of its own, made on its first visit, and its visited-link
// table reaches only its own renderers.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/aerie_tab_model/workspace_history_hook.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/tabs/public/tab_interface.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace aerie_tab_model {

namespace {

using aerie_workspaces::AerieWorkspacePartition;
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

constexpr SkColor kVisited = SkColorSetRGB(255, 0, 0);
constexpr SkColor kUnvisited = SkColorSetRGB(0, 0, 255);

}  // namespace

class AerieWorkspaceHistoryBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(TabModelService::kTestWorkspacesSwitch,
                                    "ws-x,ws-y");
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
    service_->SetLoadStatusForTesting(LoadStatus::kOk);
  }

  static WorkspaceId Id(const std::string& workspace) {
    return *WorkspaceId::FromString(workspace);
  }

  base::FilePath Dir(const std::string& workspace) {
    return AerieWorkspacePartition::DirectoryFor(profile_->GetPath(),
                                                 Id(workspace));
  }

  bool FileExists(const std::string& workspace, const char* name) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return base::PathExists(Dir(workspace).AppendASCII(name));
  }

  history::HistoryService* ServiceIfExists(const std::string& workspace) {
    return WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
        profile_, Id(workspace));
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

  // The URLs in the history of `workspace`; none when it has no service.
  std::vector<std::string> HistoryOf(const std::string& workspace) {
    history::HistoryService* history = ServiceIfExists(workspace);
    if (!history) {
      return {};
    }
    base::test::TestFuture<history::QueryResults> results;
    base::CancelableTaskTracker tracker;
    history::QueryOptions options;
    options.max_count = 500;
    history->QueryHistory(std::u16string(), options, results.GetCallback(),
                          &tracker);
    std::vector<std::string> urls;
    for (const history::URLResult& result : results.Get()) {
      urls.push_back(result.url().spec());
    }
    return urls;
  }

  bool HistoryHas(const std::string& workspace, const std::string& path) {
    const std::string url = embedded_test_server()->GetURL(path).spec();
    for (const std::string& seen : HistoryOf(workspace)) {
      if (seen == url) {
        return true;
      }
    }
    return false;
  }

  // Shows a link to `target` in `contents`, big enough to read its colour:
  // the page cannot read :visited itself.
  void ShowLinkTo(content::WebContents* contents, const std::string& target) {
    ASSERT_TRUE(content::ExecJs(
        contents,
        base::StringPrintf(
            "document.head.innerHTML = '<style>html, body {margin: 0;}"
            "a {display: block; width: 300px; height: 300px;}"
            "a:link {background-color: rgb(0, 0, 255);}"
            "a:visited {background-color: rgb(255, 0, 0);}</style>';"
            "document.body.innerHTML = '<a id=\"t\" href=\"%s\">x</a>';",
            embedded_test_server()->GetURL(target).spec().c_str())));
  }

  // Makes the tab of `contents` the visible one: a renderer is told of visited
  // links only while it is visible.
  void Show(content::WebContents* contents) {
    TabStripModel* strip = browser()->tab_strip_model();
    const int index = strip->GetIndexOfWebContents(contents);
    ASSERT_NE(TabStripModel::kNoTab, index);
    strip->ActivateTabAt(index);
    content::WaitForCopyableViewInWebContents(contents);
  }

  // The colour of the link of the visible tab `contents`, read from a frame
  // that was drawn after the link was shown.
  SkColor LinkColour(content::WebContents* contents) {
    EXPECT_TRUE(content::ExecJs(
        contents,
        "new Promise(r => requestAnimationFrame("
        "    () => requestAnimationFrame(() => r(true))))"));
    content::WaitForCopyableViewInWebContents(contents);
    SkColor colour = SK_ColorTRANSPARENT;
    base::RunLoop run_loop;
    contents->GetRenderWidgetHostView()->CopyFromSurface(
        gfx::Rect(0, 0, 100, 100), gfx::Size(), base::Seconds(10),
        base::BindLambdaForTesting(
            [&](const content::CopyFromSurfaceResult& result) {
              if (result.has_value() && !result->bitmap.drawsNothing()) {
                colour = result->bitmap.getColor(10, 10) | 0xFF000000;
              }
              run_loop.Quit();
            }));
    run_loop.Run();
    return colour;
  }

  // Waits for the link to `target` in `contents` to read as `wanted`; returns
  // the colour it ended with.
  SkColor WaitForLink(content::WebContents* contents,
                      const std::string& target,
                      SkColor wanted) {
    int attempts = 0;
    SkColor colour = SK_ColorTRANSPARENT;
    Show(contents);
    base::test::RunUntil([&] {
      if (++attempts > 40) {
        return true;
      }
      ShowLinkTo(contents, target);
      colour = LinkColour(contents);
      return colour == wanted;
    });
    return colour;
  }

  void Erase(const std::string& workspace) {
    base::test::TestFuture<void> done;
    service_->EraseWorkspaceData(Id(workspace), done.GetCallback());
    ASSERT_TRUE(done.Wait());
  }

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<TabModelService, DanglingUntriaged> service_ = nullptr;
};

// A Workspace that nothing visited has no history service and no database.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       NoServiceAndNoFilesExistAtStart) {
  for (const char* workspace : {"ws-x", "ws-y"}) {
    EXPECT_FALSE(ServiceIfExists(workspace)) << workspace;
    EXPECT_FALSE(FileExists(workspace, "History")) << workspace;
    EXPECT_FALSE(FileExists(workspace, "Favicons")) << workspace;
  }
}

// The first visit in a Workspace makes its service and its databases, in its
// partition directory, and only for that Workspace.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       TheFirstVisitMakesTheServiceAndItsFiles) {
  ASSERT_TRUE(OpenIn("ws-x", "/title1.html"));
  ASSERT_TRUE(base::test::RunUntil([&] { return ServiceIfExists("ws-x"); }));
  ASSERT_TRUE(base::test::RunUntil([&] { return HistoryHas("ws-x", "/title1.html"); }));
  EXPECT_TRUE(FileExists("ws-x", "History"));
  EXPECT_TRUE(FileExists("ws-x", "Favicons"));
  EXPECT_FALSE(ServiceIfExists("ws-y"));
  EXPECT_FALSE(FileExists("ws-y", "History"));
}

// A page visited in one Workspace is not in the history of the other, both
// ways, and not in the profile's.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       AVisitIsOnlyInTheHistoryOfItsWorkspace) {
  ASSERT_TRUE(OpenIn("ws-x", "/title1.html?x"));
  ASSERT_TRUE(OpenIn("ws-y", "/title1.html?y"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return HistoryHas("ws-x", "/title1.html?x") &&
           HistoryHas("ws-y", "/title1.html?y");
  }));
  EXPECT_FALSE(HistoryHas("ws-x", "/title1.html?y"));
  EXPECT_FALSE(HistoryHas("ws-y", "/title1.html?x"));
  history::HistoryService* profile_history = HistoryServiceFactory::GetForProfile(
      profile_, ServiceAccessType::EXPLICIT_ACCESS);
  base::test::TestFuture<history::QueryResults> results;
  base::CancelableTaskTracker tracker;
  history::QueryOptions options;
  options.max_count = 500;
  profile_history->QueryHistory(std::u16string(), options,
                                results.GetCallback(), &tracker);
  for (const history::URLResult& result : results.Get()) {
    EXPECT_EQ(std::string::npos, result.url().spec().find("title1.html?"));
  }
}

// A link to a page visited in Workspace X is :visited in X and not in Y, and
// the same the other way round.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       AVisitedLinkIsVisitedOnlyInItsWorkspace) {
  content::WebContents* x = OpenIn("ws-x", "/title1.html");
  content::WebContents* y = OpenIn("ws-y", "/title2.html");
  ASSERT_TRUE(x);
  ASSERT_TRUE(y);
  // A visit that a page makes (a click on a link) is the one that the visited
  // link table keys by the page it came from; a typed address has none.
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      x, embedded_test_server()->GetURL("/title1.html?x")));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      y, embedded_test_server()->GetURL("/title1.html?y")));
  // The table of each Workspace reaches its own renderer.
  EXPECT_EQ(kVisited, WaitForLink(x, "/title1.html?x", kVisited));
  EXPECT_EQ(kVisited, WaitForLink(y, "/title1.html?y", kVisited));
  // And not the other's: each one has proved that it receives its own table,
  // so the other Workspace's pages would be there if they were sent.
  Show(x);
  ShowLinkTo(x, "/title1.html?y");
  EXPECT_EQ(kUnvisited, LinkColour(x));
  Show(y);
  ShowLinkTo(y, "/title1.html?x");
  EXPECT_EQ(kUnvisited, LinkColour(y));
}

// Erasing a Workspace shuts its service down and removes its files, and
// leaves the other Workspace's.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       EraseRemovesTheServiceAndTheFiles) {
  ASSERT_TRUE(OpenIn("ws-x", "/title1.html?x"));
  ASSERT_TRUE(OpenIn("ws-y", "/title1.html?y"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return HistoryHas("ws-x", "/title1.html?x") &&
           HistoryHas("ws-y", "/title1.html?y");
  }));
  ASSERT_TRUE(FileExists("ws-x", "History"));
  Erase("ws-x");
  EXPECT_FALSE(ServiceIfExists("ws-x"));
  EXPECT_FALSE(FileExists("ws-x", "History"));
  EXPECT_FALSE(FileExists("ws-x", "Favicons"));
  EXPECT_TRUE(ServiceIfExists("ws-y"));
  EXPECT_TRUE(FileExists("ws-y", "History"));
  EXPECT_TRUE(HistoryHas("ws-y", "/title1.html?y"));
}

// Security: a tab whose Workspace cannot be told records into the profile's
// history, never into a Workspace's.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       ATabWhoseWorkspaceCannotBeToldUsesTheProfileHistory) {
  history::HistoryService* profile_history = HistoryServiceFactory::GetForProfile(
      profile_, ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(profile_history);
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  struct Case {
    const char* domain;
    const char* name;
  };
  // An id that is not valid, a valid id that no Workspace has, and a tab of no
  // Workspace.
  for (const Case& c : {Case{"aerieworkspace", "Bad/Name"},
                        Case{"aerieworkspace", "ghost"},
                        Case{"somethingelse", "ws-x"}}) {
    scoped_refptr<content::SiteInstance> instance =
        content::SiteInstance::CreateForFixedStoragePartition(
            profile_, url,
            content::StoragePartitionConfig::Create(profile_, c.domain, c.name,
                                                    /*in_memory=*/false));
    std::unique_ptr<content::WebContents> contents =
        content::WebContents::Create(
            content::WebContents::CreateParams(profile_, std::move(instance)));
    EXPECT_EQ(profile_history, GetHistoryForNavigation(
                                   contents.get(),
                                   ServiceAccessType::EXPLICIT_ACCESS, url))
        << c.name;
  }
  EXPECT_FALSE(ServiceIfExists("ghost"));
  EXPECT_FALSE(ServiceIfExists("ws-x"));
}

// A navigation that starts is not a visit: the throttle that takes the salt
// asks for the history of a fresh Workspace and gets none, and makes no
// service, directory or file. Only a commit that the recorder sees does.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       ANavigationThatStartsMakesNoServiceAndNoFiles) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  scoped_refptr<content::SiteInstance> instance =
      content::SiteInstance::CreateForFixedStoragePartition(
          profile_, url,
          *AerieWorkspacePartition::ConfigFor(profile_, "ws-x"));
  std::unique_ptr<content::WebContents> contents = content::WebContents::Create(
      content::WebContents::CreateParams(profile_, std::move(instance)));
  EXPECT_FALSE(GetHistoryForNavigation(
      contents.get(), ServiceAccessType::IMPLICIT_ACCESS, url));
  EXPECT_FALSE(ServiceIfExists("ws-x"));
  EXPECT_FALSE(FileExists("ws-x", "History"));
  EXPECT_FALSE(FileExists("ws-x", "Favicons"));
  // The first visit makes it, and from then on the throttle finds it.
  ASSERT_TRUE(OpenIn("ws-x", "/title1.html"));
  ASSERT_TRUE(base::test::RunUntil([&] { return ServiceIfExists("ws-x"); }));
  EXPECT_EQ(ServiceIfExists("ws-x"),
            GetHistoryForNavigation(contents.get(),
                                    ServiceAccessType::IMPLICIT_ACCESS, url));
}

// A visit right before the erase leaves nothing behind: not the databases, and
// not the visited-link table file, which its writer may still be writing when
// the history backend is gone.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceHistoryBrowserTest,
                       AVisitRightBeforeTheEraseLeavesNoFiles) {
  for (int i = 0; i < 3; ++i) {
    // An erase takes the Workspace with it: each round uses a new one.
    const std::string workspace = base::StringPrintf("ws-r%d", i);
    ASSERT_TRUE(service_->AddTestWorkspace(workspace));
    content::WebContents* x = OpenIn(workspace, "/title1.html");
    ASSERT_TRUE(x);
    ASSERT_TRUE(content::NavigateToURLFromRenderer(
        x, embedded_test_server()->GetURL(
               base::StringPrintf("/title1.html?r%d", i))));
    // No wait for the history to show it: the write is still pending.
    Erase(workspace);
    EXPECT_FALSE(ServiceIfExists(workspace));
    for (const char* file : {"History", "Favicons", "Top Sites", "Visited Links"}) {
      EXPECT_FALSE(FileExists(workspace, file)) << file;
    }
    // Let anything late on the thread pool finish, then look again.
    base::ThreadPoolInstance::Get()->FlushForTesting();
    for (const char* file : {"History", "Favicons", "Top Sites", "Visited Links"}) {
      EXPECT_FALSE(FileExists(workspace, file)) << file;
    }
  }
}

}  // namespace aerie_tab_model
