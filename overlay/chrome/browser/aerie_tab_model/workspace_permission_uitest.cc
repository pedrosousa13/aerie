// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Interactive UI test of the real permission prompt in a Workspace (issue #344,
// ADR 0006 gap G2). It is not an aerie_browser_tests test: the browser tests run
// with --ozone-platform=headless, and PermissionRequestManager::AddRequest
// (components/permissions/permission_request_manager.cc) denies every request
// at once when display::Screen::IsHeadless() is true, before the auto response
// for tests is read. Run with
// ./aerie test-cpp --target aerie_interactive_ui_tests.

#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/test/test_future.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/permissions/permission_request_manager.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/aerie_workspace_permission_key.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"

namespace aerie_tab_model {

class AerieWorkspacePermissionUiTest : public InProcessBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(TabModelService::kTestWorkspacesSwitch,
                                    "ws-a,ws-b");
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());
    service_ = TabModelServiceFactory::GetForProfile(browser()->GetProfile());
    ASSERT_TRUE(service_);
  }

  content::WebContents* OpenIn(const std::string& workspace,
                               const std::string& path) {
    BrowserWorkspaceTabs tabs(service_, browser());
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(
        tabs.tabs().OpenInWorkspace(embedded_test_server()->GetURL(path),
                                    workspace));
    if (!tab) {
      return nullptr;
    }
    content::WaitForLoadStop(tab->GetContents());
    return tab->GetContents();
  }

  // The page asks; the prompt is answered by the test auto response, and the
  // grant goes through PermissionContextBase::UpdateSetting (patch 0017).
  std::string RequestNotifications(content::WebContents* contents) {
    // A prompt of a hidden tab waits until the tab is shown.
    TabStripModel* strip = browser()->tab_strip_model();
    strip->ActivateTabAt(strip->GetIndexOfWebContents(contents));
    auto* manager =
        permissions::PermissionRequestManager::FromWebContents(contents);
    EXPECT_TRUE(manager);
    manager->set_auto_response_for_test(
        permissions::PermissionRequestManager::ACCEPT_ALL);
    return content::EvalJs(contents, "Notification.requestPermission()")
        .ExtractString();
  }
  // The prompt is dismissed: the request resolves as "default".
  void DismissNotifications(content::WebContents* contents) {
    TabStripModel* strip = browser()->tab_strip_model();
    strip->ActivateTabAt(strip->GetIndexOfWebContents(contents));
    auto* manager =
        permissions::PermissionRequestManager::FromWebContents(contents);
    ASSERT_TRUE(manager);
    manager->set_auto_response_for_test(
        permissions::PermissionRequestManager::DISMISS);
    EXPECT_EQ("default", content::EvalJs(
                             contents, "Notification.requestPermission()"));
  }
  std::string State(content::WebContents* contents) {
    return content::EvalJs(contents,
                           "navigator.permissions.query({name: "
                           "'notifications'}).then(s => s.state)")
        .ExtractString();
  }
  std::string Permission(content::WebContents* contents) {
    return content::EvalJs(contents, "Notification.permission").ExtractString();
  }

  raw_ptr<TabModelService, DanglingUntriaged> service_ = nullptr;
};

IN_PROC_BROWSER_TEST_F(AerieWorkspacePermissionUiTest,
                       APromptAnsweredInOneWorkspaceIsAPromptInTheOtherBothWays) {
  const std::pair<std::string, std::string> directions[] = {
      {"ws-a", "ws-b"}, {"ws-b", "ws-a"}};
  int round = 0;
  for (const auto& [x, y] : directions) {
    const std::string path = "/title" + std::to_string(++round) + ".html";
    content::WebContents* in_x = OpenIn(x, path);
    content::WebContents* in_y = OpenIn(y, path);
    ASSERT_TRUE(in_x);
    ASSERT_TRUE(in_y);
    // Both start at prompt: no grant crosses in from the earlier round.
    ASSERT_EQ("prompt", State(in_x)) << x;
    ASSERT_EQ("prompt", State(in_y)) << y;

    ASSERT_EQ("granted", RequestNotifications(in_x)) << x;
    EXPECT_EQ("granted", State(in_x)) << x;
    EXPECT_EQ("granted", Permission(in_x)) << x;

    // The other Workspace, same origin, never sees it.
    EXPECT_EQ("prompt", State(in_y)) << y;
    EXPECT_EQ("default", Permission(in_y)) << y;

    // The grant sits under the Workspace key, not in the plain origin.
    const GURL origin =
        embedded_test_server()->GetURL("/").DeprecatedGetOriginAsURL();
    auto* map = HostContentSettingsMapFactory::GetForProfile(
        browser()->GetProfile());
    EXPECT_NE(CONTENT_SETTING_ALLOW,
              map->GetContentSetting(origin, origin,
                                     ContentSettingsType::NOTIFICATIONS));
    EXPECT_EQ(CONTENT_SETTING_ALLOW,
              map->GetContentSetting(
                  aerie_workspaces::WorkspacePermissionKey(
                      *aerie_workspaces::WorkspaceId::FromString(x))
                      .Fold(origin),
                  GURL(), ContentSettingsType::NOTIFICATIONS));

    // Reset for the other direction.
    map->ClearSettingsForOneType(ContentSettingsType::NOTIFICATIONS);
  }
}

// The embargo counts of PermissionDecisionAutoBlocker are kept per Workspace:
// dismissing the prompt again and again in one Workspace blocks the site there
// and never in another, and erasing the Workspace clears the counts.
IN_PROC_BROWSER_TEST_F(AerieWorkspacePermissionUiTest,
                       ARepeatedDismissalInOneWorkspaceDoesNotEmbargoTheOther) {
  content::WebContents* in_a = OpenIn("ws-a", "/title1.html");
  content::WebContents* in_b = OpenIn("ws-b", "/title1.html");
  ASSERT_TRUE(in_a);
  ASSERT_TRUE(in_b);
  ASSERT_EQ("prompt", State(in_a));
  ASSERT_EQ("prompt", State(in_b));

  // The prompt is dismissed until the site is embargoed in A (three
  // dismissals; one more is allowed for).
  for (int i = 0; i < 4 && State(in_a) != "denied"; ++i) {
    DismissNotifications(in_a);
  }
  EXPECT_EQ("denied", State(in_a));
  // Same origin, other Workspace: still asks.
  EXPECT_EQ("prompt", State(in_b));

  // Erasing A clears its counts: a new A asks again.
  base::test::TestFuture<void> done;
  service_->EraseWorkspaceData(
      *aerie_workspaces::WorkspaceId::FromString("ws-a"), done.GetCallback());
  ASSERT_TRUE(done.Wait());
  ASSERT_TRUE(service_->AddTestWorkspace("ws-a"));
  content::WebContents* back = OpenIn("ws-a", "/title1.html");
  ASSERT_TRUE(back);
  EXPECT_EQ("prompt", State(back));
}

}  // namespace aerie_tab_model
