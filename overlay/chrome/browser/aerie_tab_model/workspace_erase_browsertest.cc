// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of the two isolation gaps of issue #344 (ADR 0006): permission
// grants are split by Workspace (G2, D2), and "Clear browsing data" and
// EraseWorkspaceData reach every Workspace partition (G3). PRE_ tests are the
// first run of a pair.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/aerie_tab_model/workspace_partitions_hook.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_paths_internal.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/aerie_tab_model/archive.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/aerie_workspaces/workspace_list.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/permissions/permission_request_manager.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/aerie_workspace_permission_key.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/permission_controller.h"
#include "content/public/browser/permission_descriptor_util.h"
#include "content/public/browser/permission_result.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/browsing_data_remover_test_util.h"
#include "content/public/test/test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"

namespace aerie_tab_model {

namespace {

using aerie_workspaces::AerieWorkspacePartition;
using aerie_workspaces::WorkspaceId;
using aerie_workspaces::WorkspacePermissionKey;

constexpr char kDirectoryTestPrefix[] = "ErasedWorkspaceDirectory";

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

}  // namespace

class AerieWorkspaceEraseBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    // The directory test restarts without ws-a: a Workspace that is listed is
    // a Workspace that exists, and its directory is kept.
    std::string name =
        testing::UnitTest::GetInstance()->current_test_info()->name();
    std::string ids = "ws-a,ws-b,ws-c";
    if (name.find(kDirectoryTestPrefix) != std::string::npos) {
      ids = base::StartsWith(name, "PRE_") ? "ws-a,ws-b" : "ws-b";
    }
    command_line->AppendSwitchASCII(TabModelService::kTestWorkspacesSwitch,
                                    ids);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
        [](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          if (request.relative_url != "/aerie-permission-worker.js") {
            return nullptr;
          }
          // Answers a message with what the worker reads for notifications.
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_content_type("application/javascript");
          response->set_content(
              "self.addEventListener('message', async e => {"
              "  const s = await navigator.permissions.query("
              "      {name: 'notifications'});"
              "  e.source.postMessage(s.state);"
              "});");
          return response;
        }));
    ASSERT_TRUE(embedded_test_server()->Start());
    profile_ = browser()->GetProfile();
    service_ = TabModelServiceFactory::GetForProfile(profile_);
    ASSERT_TRUE(service_);
    if (!service_->loaded()) {
      LoadedWaiter waiter(service_->model());
      waiter.Wait();
    }
    // A fresh test profile has no state file, which reads as "missing". Most
    // tests stand for a profile that read cleanly; the one that does not says
    // so itself.
    service_->SetLoadStatusForTesting(LoadStatus::kOk);
  }

  TabModel* model() { return service_->model(); }

  content::WebContents* ContentsOf(const std::string& id) {
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    if (!tab) {
      return nullptr;
    }
    content::WaitForLoadStop(tab->GetContents());
    return tab->GetContents();
  }

  content::WebContents* OpenIn(const std::string& workspace,
                               const std::string& path = "/title1.html") {
    BrowserWorkspaceTabs tabs(service_, browser());
    return ContentsOf(tabs.tabs().OpenInWorkspace(
        embedded_test_server()->GetURL(path), workspace));
  }

  // A tab in the in-memory partition of `workspace` (the Private Workspace,
  // issue #259).
  content::WebContents* OpenPrivate(const std::string& workspace) {
    EXPECT_TRUE(service_->AddTestWorkspace(workspace));
    NavigateParams params(browser(),
                          embedded_test_server()->GetURL("/title1.html"),
                          ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    params.storage_partition_config =
        AerieWorkspacePartition::ConfigFor(profile_, workspace,
                                           /*in_memory=*/true);
    Navigate(&params);
    content::WebContents* contents = params.navigated_or_inserted_contents;
    if (contents) {
      content::WaitForLoadStop(contents);
    }
    return contents;
  }

  std::optional<std::string> PartitionOf(content::WebContents* contents) {
    return AerieWorkspacePartition::WorkspaceIdOf(
        contents->GetSiteInstance()
            ->GetSecurityPrincipal()
            .GetStoragePartitionConfig());
  }

  std::vector<content::WebContents*> TabsOf(const std::string& workspace) {
    std::vector<content::WebContents*> found;
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [&](BrowserWindowInterface* window) {
          if (window->GetProfile() != profile_) {
            return true;
          }
          TabStripModel* strip = window->GetTabStripModel();
          for (int i = 0; i < strip->count(); ++i) {
            if (PartitionOf(strip->GetWebContentsAt(i)) == workspace) {
              found.push_back(strip->GetWebContentsAt(i));
            }
          }
          return true;
        });
    return found;
  }

  static WorkspaceId Id(const std::string& workspace) {
    return *WorkspaceId::FromString(workspace);
  }

  static base::FilePath PartitionPathOf(content::WebContents* contents) {
    return contents->GetPrimaryMainFrame()
        ->GetProcess()
        ->GetStoragePartition()
        ->GetPath();
  }

  base::FilePath Dir(const std::string& workspace) {
    return AerieWorkspacePartition::DirectoryFor(profile_->GetPath(),
                                                 Id(workspace));
  }

  void Erase(const std::string& workspace) {
    base::test::TestFuture<void> done;
    service_->EraseWorkspaceData(Id(workspace), done.GetCallback());
    ASSERT_TRUE(done.Wait());
  }

  // What "Clear browsing data" does, and waits for the Workspace partitions it
  // queues behind itself: a task that is queued later runs later.
  // `begin` is the start of the cleared range: null is all time, an hour ago
  // is "last hour".
  void ClearBrowsingData(base::Time begin = base::Time()) {
    content::BrowsingDataRemover* remover = profile_->GetBrowsingDataRemover();
    const uint64_t origins =
        content::BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB;
    {
      content::BrowsingDataRemoverCompletionObserver observer(remover);
      remover->RemoveAndReply(
          begin, base::Time::Max(),
          content::BrowsingDataRemover::DATA_TYPE_COOKIES |
              content::BrowsingDataRemover::DATA_TYPE_DOM_STORAGE,
          origins, &observer);
      observer.BlockUntilCompletion();
    }
    content::BrowsingDataRemoverCompletionObserver last(remover);
    remover->RemoveAndReply(begin, base::Time::Max(),
                            content::BrowsingDataRemover::DATA_TYPE_CACHE,
                            origins, &last);
    last.BlockUntilCompletion();
  }

  // A grant as a prompt answered in a tab of `workspace` writes it (patch
  // workspaces/0017, PermissionContextBase::UpdateSetting): under the
  // Workspace's key.
  // The browser tests run headless, where PermissionRequestManager::AddRequest
  // denies every prompt before the test auto response is read, so the prompt
  // itself is driven in workspace_permission_uitest.cc (interactive UI tests).
  void Grant(const std::string& workspace) {
    HostContentSettingsMapFactory::GetForProfile(profile_)
        ->SetContentSettingDefaultScope(
            WorkspacePermissionKey(Id(workspace)).Fold(Origin()), GURL(),
            ContentSettingsType::NOTIFICATIONS, CONTENT_SETTING_ALLOW);
  }

  std::string NotificationPermission(content::WebContents* contents) {
    return content::EvalJs(contents, "Notification.permission").ExtractString();
  }
  // What navigator.permissions.query says: granted, prompt or denied.
  std::string NotificationState(content::WebContents* contents) {
    return content::EvalJs(contents,
                           "navigator.permissions.query({name: "
                           "'notifications'}).then(s => s.state)")
        .ExtractString();
  }


  // What a service worker registered by the page of `contents` reads for the
  // notification permission: it runs in the process of that Workspace's
  // partition and has no frame.
  std::string WorkerNotificationState(content::WebContents* contents) {
    return content::EvalJs(
               contents,
               "(async () => {"
               "  const r = await navigator.serviceWorker.register("
               "      '/aerie-permission-worker.js');"
               "  await navigator.serviceWorker.ready;"
               "  return await new Promise(resolve => {"
               "    navigator.serviceWorker.addEventListener("
               "        'message', e => resolve(e.data), {once: true});"
               "    r.active.postMessage('state');"
               "  });"
               "})()")
        .ExtractString();
  }

  bool HasGrantRuleOf(const std::string& workspace) {
    const WorkspacePermissionKey key(Id(workspace));
    auto* map = HostContentSettingsMapFactory::GetForProfile(profile_);
    for (const ContentSettingPatternSource& rule :
         map->GetSettingsForOneType(ContentSettingsType::NOTIFICATIONS)) {
      if (key.OwnsPattern(rule.primary_pattern.ToString())) {
        return true;
      }
    }
    return false;
  }

  GURL Origin() {
    return embedded_test_server()->GetURL("/").DeprecatedGetOriginAsURL();
  }

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<TabModelService, DanglingUntriaged> service_ = nullptr;
};

// ---------------------------------------------------------------- G2: grants

// Patch 0009: upstream answers a request for an undelegated permission
// (notifications) with DENIED and source FEATURE_POLICY when the process
// partition is not the origin's home one, so the request never reaches the
// prompt. In a Workspace partition it must reach it. A headless run denies at
// the prompt itself (source UNSPECIFIED), which tells the two apart.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       NotificationsCanBeRequestedInAWorkspace) {
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  base::test::TestFuture<content::PermissionResult> result;
  profile_->GetPermissionController()->RequestPermissionFromCurrentDocument(
      a->GetPrimaryMainFrame(),
      content::PermissionRequestDescription(
          content::PermissionDescriptorUtil::
              CreatePermissionDescriptorForPermissionType(
                  blink::PermissionType::NOTIFICATIONS),
          /*user_gesture=*/true),
      result.GetCallback());
  EXPECT_NE(content::PermissionStatusSource::FEATURE_POLICY,
            result.Get().source);
}

// The Bench probe in a browser test: X grants, Y asks, both directions.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AGrantInOneWorkspaceReadsPromptInTheOtherBothWays) {
  const std::pair<std::string, std::string> directions[] = {
      {"ws-a", "ws-b"}, {"ws-b", "ws-a"}};
  for (const auto& [x, y] : directions) {
    content::WebContents* in_x = OpenIn(x);
    content::WebContents* in_y = OpenIn(y);
    ASSERT_TRUE(in_x);
    ASSERT_TRUE(in_y);
    EXPECT_EQ("prompt", NotificationState(in_x)) << x;
    Grant(x);
    // The control: the Workspace that granted reads its own grant.
    EXPECT_EQ("granted", NotificationState(in_x)) << x;
    EXPECT_EQ("granted", NotificationPermission(in_x)) << x;
    // The other one asks, and never sees the grant.
    EXPECT_EQ("prompt", NotificationState(in_y)) << y;
    EXPECT_EQ("default", NotificationPermission(in_y)) << y;
    // A tab of Y that opens after the grant reads none either.
    content::WebContents* later_in_y = OpenIn(y, "/title3.html");
    ASSERT_TRUE(later_in_y);
    EXPECT_EQ("default", NotificationPermission(later_in_y)) << y;
    Erase(x);
    Erase(y);
    ASSERT_TRUE(service_->AddTestWorkspace(x));
    ASSERT_TRUE(service_->AddTestWorkspace(y));
  }
}

// The grant of a Workspace is written under the Workspace key, never in the
// plain origin of the profile map that the default partition reads.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AWorkspaceGrantIsNotWrittenUnderThePlainOrigin) {
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  Grant("ws-a");
  auto* map = HostContentSettingsMapFactory::GetForProfile(profile_);
  EXPECT_NE(CONTENT_SETTING_ALLOW,
            map->GetContentSetting(Origin(), Origin(),
                                   ContentSettingsType::NOTIFICATIONS));
  EXPECT_TRUE(HasGrantRuleOf("ws-a"));
  EXPECT_FALSE(HasGrantRuleOf("ws-b"));
}

// The other direction: what the profile map holds is the default partition's,
// and a Workspace does not read it.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AGrantOfTheProfileMapIsNotReadInAWorkspace) {
  auto* map = HostContentSettingsMapFactory::GetForProfile(profile_);
  map->SetContentSettingDefaultScope(Origin(), GURL(),
                                     ContentSettingsType::NOTIFICATIONS,
                                     CONTENT_SETTING_ALLOW);
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  EXPECT_EQ("default", NotificationPermission(a));
  EXPECT_EQ("prompt", NotificationState(a));
}

// A Workspace that is new, or that comes back after an erase, starts with none.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ANewWorkspaceStartsWithNoGrant) {
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  Grant("ws-a");

  content::WebContents* fresh = OpenIn("ws-c");
  ASSERT_TRUE(fresh);
  EXPECT_EQ("default", NotificationPermission(fresh));

  Erase("ws-a");
  ASSERT_TRUE(service_->AddTestWorkspace("ws-a"));
  content::WebContents* back = OpenIn("ws-a");
  ASSERT_TRUE(back);
  EXPECT_EQ("default", NotificationPermission(back));
}

// A worker has a process and no frame. It reads the grants of the Workspace
// whose partition it runs in: a grant of X is honoured in X's workers (a
// service worker's showNotification, push), and never in Y's.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AWorkerReadsTheGrantOfItsOwnWorkspaceOnly) {
  content::WebContents* in_a = OpenIn("ws-a");
  content::WebContents* in_b = OpenIn("ws-b");
  ASSERT_TRUE(in_a);
  ASSERT_TRUE(in_b);
  EXPECT_EQ("prompt", WorkerNotificationState(in_a));
  EXPECT_EQ("prompt", WorkerNotificationState(in_b));
  Grant("ws-a");
  EXPECT_EQ("granted", WorkerNotificationState(in_a));
  EXPECT_EQ("prompt", WorkerNotificationState(in_b));
}

// ----------------------------------------------------- G3: clear and erase

IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ClearBrowsingDataClearsEveryWorkspacePartition) {
  content::WebContents* a = OpenIn("ws-a");
  content::WebContents* b = OpenIn("ws-b");
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A'; "
                                 "localStorage.setItem('who', 'A');"));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B'; "
                                 "localStorage.setItem('who', 'B');"));
  // The control: both hold their data.
  ASSERT_EQ("who=A", content::EvalJs(a, "document.cookie"));
  ASSERT_EQ("who=B", content::EvalJs(b, "document.cookie"));

  ClearBrowsingData();

  EXPECT_EQ("", content::EvalJs(a, "document.cookie"));
  EXPECT_EQ("", content::EvalJs(b, "document.cookie"));
  EXPECT_EQ(true,
            content::EvalJs(a, "localStorage.getItem('who') === null"));
  EXPECT_EQ(true,
            content::EvalJs(b, "localStorage.getItem('who') === null"));
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       TheUsedPartitionsAreTheKnownWorkspacesAndTheLoadedOnes) {
  ASSERT_TRUE(OpenIn("ws-a"));
  std::vector<std::string> names;
  for (const content::StoragePartitionConfig& config :
       UsedWorkspacePartitions(profile_)) {
    names.push_back(config.partition_name());
    EXPECT_EQ(config.partition_domain(), "aerieworkspace");
  }
  EXPECT_THAT(names, testing::IsSupersetOf({"personal", "ws-a", "ws-b"}));
  for (const std::string& name : names) {
    EXPECT_TRUE(aerie_workspaces::IsValidWorkspaceId(name));
  }
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ErasingAWorkspaceRemovesWhatItHoldsAndLeavesTheOther) {
  content::WebContents* a1 = OpenIn("ws-a");
  content::WebContents* a2 = OpenIn("ws-a", "/title2.html");
  content::WebContents* b = OpenIn("ws-b");
  ASSERT_TRUE(a1);
  ASSERT_TRUE(a2);
  ASSERT_TRUE(b);
  ASSERT_TRUE(content::ExecJs(a1, "document.cookie = 'who=A'; "
                                  "localStorage.setItem('who', 'A');"));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B'; "
                                 "localStorage.setItem('who', 'B');"));
  Grant("ws-a");
  Grant("ws-b");

  // An archived tab of ws-a, and one of ws-b.
  for (const char* workspace : {"ws-a", "ws-b"}) {
    TabRecord record;
    record.workspace_id = workspace;
    const std::string id = model()->AddTab(record);
    ASSERT_FALSE(id.empty());
    ArchiveData data;
    data.url = "https://archived.test/" + std::string(workspace);
    data.title = "archived";
    data.entries = {{data.url, data.title}};
    ASSERT_TRUE(ArchiveTab(*model(), id, data, base::Time::Now()));
  }
  auto count_records = [&](const std::string& workspace) {
    size_t n = 0;
    for (const auto& [id, tab] : model()->tabs()) {
      n += tab.workspace_id == workspace;
    }
    return n;
  };
  const size_t b_records = count_records("ws-b");
  ASSERT_GE(count_records("ws-a"), 3u);

  std::vector<std::string> erased_ids;
  auto registration = service_->eraser_registry()->Register(
      base::BindRepeating(
          [](std::vector<std::string>* ids, const WorkspaceId& id,
             base::OnceClosure done) {
            ids->push_back(id.value());
            std::move(done).Run();
          },
          &erased_ids));

  content::WebContentsDestroyedWatcher closed1(a1);
  content::WebContentsDestroyedWatcher closed2(a2);
  Erase("ws-a");
  closed1.Wait();
  closed2.Wait();

  // Its tabs are closed, its records (the Archive's too) are dropped, and the
  // registered erasers ran for it and for no other Workspace.
  EXPECT_TRUE(TabsOf("ws-a").empty());
  EXPECT_EQ(0u, count_records("ws-a"));
  EXPECT_EQ(std::vector<std::string>{"ws-a"}, erased_ids);
  // Its grants are gone, and the other Workspace's are not.
  EXPECT_FALSE(HasGrantRuleOf("ws-a"));
  EXPECT_TRUE(HasGrantRuleOf("ws-b"));
  // Its partition holds nothing, and the other one holds its data. The
  // Workspace is listed again first: an erased one does not exist.
  ASSERT_TRUE(service_->AddTestWorkspace("ws-a"));
  content::WebContents* back = OpenIn("ws-a");
  ASSERT_TRUE(back);
  EXPECT_EQ("", content::EvalJs(back, "document.cookie"));
  EXPECT_EQ(true,
            content::EvalJs(back, "localStorage.getItem('who') === null"));
  EXPECT_EQ("default", NotificationPermission(back));
  EXPECT_EQ("who=B", content::EvalJs(b, "document.cookie"));
  EXPECT_EQ("B", content::EvalJs(b, "localStorage.getItem('who')"));
  EXPECT_EQ("granted", NotificationPermission(b));
  EXPECT_EQ(b_records, count_records("ws-b"));
}

// The partition of a Workspace that is erased while it is loaded cannot be
// unloaded, so its directory is removed at the next start: this is the first
// run, the second one checks the directory.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       PRE_ErasedWorkspaceDirectoryIsGoneAfterRestart) {
  content::WebContents* a = OpenIn("ws-a");
  content::WebContents* b = OpenIn("ws-b");
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A';"));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B; max-age=86400';"));

  // The directory Chromium made is the directory the code names.
  const base::FilePath dir_a =
      Dir("ws-a");
  const base::FilePath dir_b =
      Dir("ws-b");
  EXPECT_EQ(dir_a, PartitionPathOf(a));
  EXPECT_EQ(dir_b, PartitionPathOf(b));
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::DirectoryExists(dir_a));
    ASSERT_TRUE(base::DirectoryExists(dir_b));
  }

  Erase("ws-a");
  // The erase said so to the next start.
  EXPECT_EQ(1u, profile_->GetPrefs()->GetList(kPendingWorkspaceErase).size());
}

IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ErasedWorkspaceDirectoryIsGoneAfterRestart) {
  const base::FilePath dir_a =
      Dir("ws-a");
  const base::FilePath dir_b =
      Dir("ws-b");
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::PathExists(dir_a);
  }));
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(base::DirectoryExists(dir_b));
  }
  EXPECT_TRUE(profile_->GetPrefs()->GetList(kPendingWorkspaceErase).empty());
  // The other Workspace is untouched: its login is still there.
  content::WebContents* b = OpenIn("ws-b");
  ASSERT_TRUE(b);
  EXPECT_EQ("who=B", content::EvalJs(b, "document.cookie"));
}

// "Clear browsing data" also removes the partition directories that no
// Workspace of the Tab Model owns: a Workspace removed without an erase, a
// crash leftover. A directory is named by a hash, so it is an orphan when it
// matches the hash of no known Workspace id.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ClearBrowsingDataRemovesOrphanPartitionDirectories) {
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  const base::FilePath dir_a =
      Dir("ws-a");
  const base::FilePath dir_b =
      Dir("ws-b");
  const base::FilePath root = dir_a.DirName();
  const base::FilePath orphan = root.AppendASCII("0123456789AB");
  const base::FilePath stranger = root.AppendASCII("not-a-hash");
  // A Workspace the Tab Model does not know, whose partition is loaded: its
  // files are open, so it waits for the next start.
  const auto ghost_config = AerieWorkspacePartition::ConfigFor(
      profile_, "ws-ghost", /*in_memory=*/false);
  ASSERT_TRUE(ghost_config);
  ASSERT_TRUE(profile_->GetStoragePartition(*ghost_config));
  const base::FilePath dir_ghost =
      Dir("ws-ghost");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    for (const base::FilePath& dir : {orphan, stranger, dir_b, dir_ghost}) {
      ASSERT_TRUE(base::CreateDirectory(dir.AppendASCII("Cache")));
      ASSERT_TRUE(base::WriteFile(dir.AppendASCII("Cache").AppendASCII("f"),
                                  "x"));
    }
  }

  ClearBrowsingData();

  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::PathExists(orphan);
  }));
  base::ScopedAllowBlockingForTesting allow_blocking;
  // A name that is no partition hash is not Aerie's to remove.
  EXPECT_TRUE(base::DirectoryExists(stranger));
  // Known Workspaces keep their directories: the loaded one and the one that
  // has no tab open.
  EXPECT_TRUE(base::DirectoryExists(dir_a));
  EXPECT_TRUE(base::DirectoryExists(dir_b));
  // The loaded orphan is queued, not deleted under a live partition.
  EXPECT_TRUE(base::DirectoryExists(dir_ghost));
  const base::ListValue& pending =
      profile_->GetPrefs()->GetList(kPendingWorkspaceErase);
  ASSERT_EQ(1u, pending.size());
  EXPECT_EQ("ws-ghost", pending[0].GetString());
}

// A Workspace whose partition is not loaded has its directory removed at once.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AWorkspaceThatIsNotLoadedLosesItsDirectoryAtOnce) {
  const base::FilePath dir =
      Dir("ws-zombie");
  const base::FilePath other =
      Dir("ws-other");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::CreateDirectory(dir.AppendASCII("Cache")));
    ASSERT_TRUE(
        base::WriteFile(dir.AppendASCII("Cache").AppendASCII("f"), "x"));
    ASSERT_TRUE(base::CreateDirectory(other));
  }
  Erase("ws-zombie");
  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_FALSE(base::PathExists(dir));
  EXPECT_TRUE(base::DirectoryExists(other));
  EXPECT_TRUE(profile_->GetPrefs()->GetList(kPendingWorkspaceErase).empty());
}

// "Last hour" and any clear that is not for all time leave the orphan
// directories alone: only a clear of everything may delete a whole directory
// that no Workspace owns.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ALastHourClearLeavesAnOrphanDirectoryInPlace) {
  const base::FilePath orphan =
      AerieWorkspacePartition::RootDirectory(profile_->GetPath())
          .AppendASCII("0123456789AB");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::CreateDirectory(orphan.AppendASCII("Cache")));
  }

  ClearBrowsingData(base::Time::Now() - base::Hours(1));
  // A deletion that was started wrongly is a task of the thread pool: let the
  // pool run what it has before looking.
  base::ThreadPoolInstance::Get()->FlushForTesting();
  base::RunLoop().RunUntilIdle();
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(base::DirectoryExists(orphan));
  }

  // The control: a clear of everything does delete it.
  ClearBrowsingData();
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::PathExists(orphan);
  }));
}

// A Tab Model that was missing, corrupt or newer says nothing about which
// Workspaces exist: a clear of all time then deletes no directory, whatever
// the list holds.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AClearDeletesNoOrphanWhenTheTabModelDidNotReadCleanly) {
  const base::FilePath orphan =
      AerieWorkspacePartition::RootDirectory(profile_->GetPath())
          .AppendASCII("0123456789AB");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::CreateDirectory(orphan.AppendASCII("Cache")));
  }
  for (LoadStatus status : {LoadStatus::kMissing, LoadStatus::kCorrupt,
                            LoadStatus::kNewerSchema}) {
    service_->SetLoadStatusForTesting(status);
    ClearBrowsingData();
    base::ThreadPoolInstance::Get()->FlushForTesting();
    base::RunLoop().RunUntilIdle();
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(base::DirectoryExists(orphan));
  }
}

// A listed Workspace with no tab and no folder is still a Workspace: Clear
// browsing data leaves its partition directory alone.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AnEmptyListedWorkspaceKeepsItsPartitionOnClear) {
  ASSERT_TRUE(service_->AddTestWorkspace("ws-empty"));
  ASSERT_TRUE(aerie_workspaces::WorkspaceList(profile_->GetPrefs())
                  .Contains(Id("ws-empty")));
  // No tab and no folder names it.
  for (const auto& [record_id, tab] : model()->tabs()) {
    ASSERT_NE("ws-empty", tab.workspace_id);
  }
  for (const auto& [record_id, folder] : model()->folders()) {
    ASSERT_NE("ws-empty", folder.workspace_id);
  }
  const base::FilePath dir = Dir("ws-empty");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::CreateDirectory(dir.AppendASCII("Cache")));
  }

  ClearBrowsingData();
  base::ThreadPoolInstance::Get()->FlushForTesting();
  base::RunLoop().RunUntilIdle();

  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_TRUE(base::DirectoryExists(dir));
}

// Erase takes the Workspace out of the list.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ErasingAWorkspaceUnlistsIt) {
  ASSERT_TRUE(aerie_workspaces::WorkspaceList(profile_->GetPrefs())
                  .Contains(Id("ws-a")));
  Erase("ws-a");
  EXPECT_FALSE(aerie_workspaces::WorkspaceList(profile_->GetPrefs())
                   .Contains(Id("ws-a")));
  EXPECT_FALSE(service_->WorkspaceExists("ws-a"));
  EXPECT_TRUE(aerie_workspaces::WorkspaceList(profile_->GetPrefs())
                  .Contains(Id("ws-b")));
}

// Chromium keeps the HTTP cache and the code cache of a non-default partition
// outside the profile's partition directory: on Linux, under the cache
// directory (~/.cache/<app>/...) when the profile is under ~/.config, and under
// the disk cache directory when one is configured. The test profile is in a
// temporary directory, so this fixture configures a disk cache directory to
// put them out of the profile.
class AerieWorkspaceCacheDirBrowserTest
    : public AerieWorkspaceEraseBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    AerieWorkspaceEraseBrowserTest::SetUpCommandLine(command_line);
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(cache_root_.CreateUniqueTempDir());
    command_line->AppendSwitchPath("disk-cache-dir", cache_root_.GetPath());
  }

  // The directory that holds the HTTP cache of the partition of `workspace`
  // (profile_network_context_service.cc: <disk cache dir>/<partition hash>).
  base::FilePath HttpCacheDirOf(const std::string& workspace) {
    return cache_root_.GetPath().Append(Dir(workspace).BaseName());
  }

  // And its code cache (chrome_content_browser_client.cc: the profile's cache
  // directory name, then the partition's relative path).
  base::FilePath CodeCacheDirOf(const std::string& workspace) {
    base::FilePath profile_cache;
    chrome::GetUserCacheDirectory(profile_->GetPath(), &profile_cache);
    return AerieWorkspacePartition::RootDirectory(
               cache_root_.GetPath().Append(profile_cache.BaseName()))
        .Append(Dir(workspace).BaseName());
  }

  void MakeCaches(const std::string& workspace) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    for (const base::FilePath& dir :
         {HttpCacheDirOf(workspace).AppendASCII("Cache"),
          CodeCacheDirOf(workspace).AppendASCII("Code Cache")}) {
      ASSERT_TRUE(base::CreateDirectory(dir));
      ASSERT_TRUE(base::WriteFile(dir.AppendASCII("f"), "x"));
    }
  }

  base::ScopedTempDir cache_root_;
};

// The wipe of a partition that is loaded (a tab used it in this run) deletes
// the HTTP cache entries from the disk, it does not just mark them stale
// (DATA_TYPE_LOGICAL_CLEAR does that): the directory stays until the next
// start, so the entries must be gone before.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceCacheDirBrowserTest,
                       ErasingALoadedWorkspaceDeletesItsHttpCacheEntries) {
  auto entries_in = [&](const base::FilePath& dir) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    int count = 0;
    base::FileEnumerator files(dir, /*recursive=*/true,
                               base::FileEnumerator::FILES);
    for (base::FilePath file = files.Next(); !file.empty();
         file = files.Next()) {
      // A simple cache entry is <16 hex digits>_0 (the stream of the headers).
      if (file.BaseName().value().ends_with("_0")) {
        ++count;
      }
    }
    return count;
  };
  content::WebContents* a = OpenIn("ws-a", "/cachetime");
  ASSERT_TRUE(a);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return entries_in(HttpCacheDirOf("ws-a")) > 0; }));

  Erase("ws-a");
  EXPECT_EQ(0, entries_in(HttpCacheDirOf("ws-a")));
}

// Erasing a Workspace leaves nothing on disk (security acceptance criteria):
// the HTTP cache and the code cache that live outside the profile go too, and
// another Workspace's stay.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceCacheDirBrowserTest,
                       ErasingAWorkspaceRemovesItsCachesOutsideTheProfile) {
  MakeCaches("ws-a");
  MakeCaches("ws-b");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::DirectoryExists(HttpCacheDirOf("ws-a")));
    ASSERT_TRUE(base::DirectoryExists(CodeCacheDirOf("ws-a")));
  }

  Erase("ws-a");

  base::ScopedAllowBlockingForTesting allow_blocking;
  EXPECT_FALSE(base::PathExists(HttpCacheDirOf("ws-a")));
  EXPECT_FALSE(base::PathExists(CodeCacheDirOf("ws-a")));
  EXPECT_TRUE(base::DirectoryExists(HttpCacheDirOf("ws-b")));
  EXPECT_TRUE(base::DirectoryExists(CodeCacheDirOf("ws-b")));
}

// The orphans of a clear of everything lose their caches outside the profile
// as well.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceCacheDirBrowserTest,
                       AnOrphanLosesItsCachesOutsideTheProfileToo) {
  // "ws-gone" is listed by no one: its directory is an orphan.
  MakeCaches("ws-gone");
  const base::FilePath partition_dir = Dir("ws-gone");
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::CreateDirectory(partition_dir));
  }

  ClearBrowsingData();

  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return !base::PathExists(partition_dir) &&
           !base::PathExists(HttpCacheDirOf("ws-gone")) &&
           !base::PathExists(CodeCacheDirOf("ws-gone"));
  }));
}

// The same call serves the in-memory partition of a Private Workspace.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ThePrivateWorkspaceIsErasedWithTheSameCall) {
  content::WebContents* priv = OpenPrivate("ws-private");
  ASSERT_TRUE(priv);
  ASSERT_TRUE(PartitionOf(priv).has_value());
  ASSERT_TRUE(content::ExecJs(priv, "document.cookie = 'who=P'; "
                                    "localStorage.setItem('who', 'P');"));
  ASSERT_EQ("who=P", content::EvalJs(priv, "document.cookie"));
  content::WebContentsDestroyedWatcher closed(priv);

  Erase("ws-private");
  closed.Wait();
  {
    // Nothing of it is left on disk after the erase.
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_FALSE(base::PathExists(Dir("ws-private")));
  }

  content::WebContents* again = OpenPrivate("ws-private");
  ASSERT_TRUE(again);
  EXPECT_EQ("", content::EvalJs(again, "document.cookie"));
  EXPECT_EQ(true,
            content::EvalJs(again, "localStorage.getItem('who') === null"));
}

// An id that is not a Workspace id cannot be built, so it cannot reach an
// erase.
// An id of a Workspace that has no data leaves the others alone.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       ErasingAnUnknownWorkspaceLeavesTheOthersAlone) {
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A';"));
  for (const char* bad : {"", "..", "../x", "a/b", "A", "ws.a"}) {
    EXPECT_FALSE(WorkspaceId::FromString(bad)) << bad;
  }
  Erase("ws-unknown");
  EXPECT_EQ(1u, TabsOf("ws-a").size());
  EXPECT_EQ("who=A", content::EvalJs(a, "document.cookie"));
  EXPECT_TRUE(profile_->GetPrefs()->GetList(kPendingWorkspaceErase).empty());
}

// A page that holds a beforeunload or an unload handler cannot veto the erase
// or make it wait: the tabs of the Workspace are deleted, not closed.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       APageWithABeforeUnloadHandlerDoesNotStopTheErase) {
  content::WebContents* a = OpenIn("ws-a");
  content::WebContents* b = OpenIn("ws-b");
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  ASSERT_TRUE(content::ExecJs(
      a,
      "window.addEventListener('beforeunload', e => {"
      "  e.preventDefault(); e.returnValue = 'stay'; });"
      "window.addEventListener('unload', () => {});",
      content::EXECUTE_SCRIPT_DEFAULT_OPTIONS));
  ASSERT_TRUE(content::ExecJs(b, "document.cookie = 'who=B';"));

  Erase("ws-a");
  EXPECT_TRUE(TabsOf("ws-a").empty());
  EXPECT_EQ(1u, TabsOf("ws-b").size());
  EXPECT_EQ("who=B", content::EvalJs(b, "document.cookie"));
}

// The home and the active Workspace stay listed and in use whatever happens,
// so an erase of either is refused before anything is touched.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       TheHomeAndTheActiveWorkspaceCannotBeErased) {
  ASSERT_TRUE(service_->AddTestWorkspace("ws-a"));
  ASSERT_TRUE(service_->ActivateTestWorkspace("ws-a"));
  content::WebContents* a = OpenIn("ws-a");
  ASSERT_TRUE(a);
  ASSERT_TRUE(content::ExecJs(a, "document.cookie = 'who=A';"));

  bool ran = false;
  EXPECT_FALSE(service_->EraseWorkspaceData(
      Id("ws-a"), base::BindLambdaForTesting([&] { ran = true; })));
  EXPECT_FALSE(service_->EraseWorkspaceData(
      Id(service_->model()->home_workspace().id),
      base::BindLambdaForTesting([&] { ran = true; })));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(ran);
  EXPECT_EQ(1u, TabsOf("ws-a").size());
  EXPECT_EQ("who=A", content::EvalJs(a, "document.cookie"));
  EXPECT_TRUE(profile_->GetPrefs()->GetList(kPendingWorkspaceErase).empty());
  EXPECT_TRUE(service_->WorkspaceExists("ws-a"));
}

// ------------------------------------------------------------- reachability

// No web page, and not the test page either, has a way to start an erase.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       AWebPageCannotStartAnErase) {
  content::WebContents* page = OpenIn("ws-a");
  ASSERT_TRUE(page);
  ASSERT_TRUE(content::ExecJs(page, "document.cookie = 'who=A';"));
  // A web page has no bridge to the browser: no chrome.send, no WebUI.
  EXPECT_EQ(true, content::EvalJs(page, "typeof chrome === 'undefined' || "
                                        "typeof chrome.send === 'undefined'"));

  // The test page answers only to the switch, and offers no erase.
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("chrome://workspace-test/"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* test_page =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ("object", content::EvalJs(test_page, "typeof workspaceTest"));
  EXPECT_EQ(false,
            content::EvalJs(test_page,
                            "Object.keys(workspaceTest).some(k => "
                            "/erase|delete|clear|wipe/i.test(k))"));
  EXPECT_EQ("who=A", content::EvalJs(page, "document.cookie"));
}

// The delete confirmation (for the editor issue) says everything is erased.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceEraseBrowserTest,
                       TheDeleteConfirmationSaysEverythingIsErased) {
  const std::u16string text =
      l10n_util::GetStringFUTF16(IDS_AERIE_WORKSPACE_DELETE_CONFIRM, u"Work");
  EXPECT_NE(text.find(u"Work"), std::u16string::npos);
  EXPECT_NE(text.find(u"erases everything"), std::u16string::npos);
  EXPECT_NE(text.find(u"cannot be undone"), std::u16string::npos);
  for (const char16_t* thing :
       {u"tabs", u"Archive", u"logins", u"cookies", u"caches", u"history",
        u"permissions"}) {
    EXPECT_NE(text.find(thing), std::u16string::npos);
  }
}

}  // namespace aerie_tab_model
