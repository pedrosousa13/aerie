// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of "Allow in all Workspaces" (issue #347, ADR 0006 decision D3,
// threat model M-D1). A test extension has a content script, a webRequest
// listener and a script that it injects into every tab that finishes loading.
// By default none of the three reaches a Workspace tab; after the user allows
// the extension in all Workspaces all three do, in every Workspace; after the
// user takes it back they stop. A tab with no Workspace is never affected.
//
// The extension reports what it sees with a request to the test server, so the
// test learns of a webRequest event without a chrome.test channel.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/strings/string_util.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/extensions/api/developer_private/developer_private_functions.h"
#include "chrome/browser/extensions/extension_browsertest.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/api_test_utils.h"
#include "extensions/browser/aerie_workspace_extensions.h"
#include "extensions/browser/extension_function.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/context_type.mojom.h"
#include "extensions/test/test_extension_dir.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"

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

std::optional<std::string> PartitionOf(content::WebContents* contents) {
  return AerieWorkspacePartition::WorkspaceIdOf(
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig());
}

// The background of the test extension. Placeholders: %s is the base URL of the
// test server. It reports a webRequest event for a tab ("seen"), and the
// result of injecting a script into a tab that finished loading ("exec" or
// "execfail"); the page URL of each tab carries a marker, ?tab=<marker>.
constexpr char kBackground[] = R"(
const BASE = '%s';
const report = (what, url) =>
    fetch(BASE + '/aerie-' + what + '?u=' + encodeURIComponent(url));
chrome.webRequest.onBeforeRequest.addListener(details => {
  if (details.tabId >= 0) report('seen', details.url);
}, {urls: ['<all_urls>']});
chrome.tabs.onUpdated.addListener((tabId, change, tab) => {
  if (change.status !== 'complete') return;
  chrome.scripting.executeScript({
    target: {tabId},
    func: () => document.documentElement.setAttribute('data-aerie-exec', '1'),
  }).then(() => report('exec', tab.url || ''),
          () => report('execfail', tab.url || ''));
});
report('ready', '');
)";

constexpr char kContentScript[] =
    "document.documentElement.setAttribute('data-aerie-cs', '1');";

constexpr char kManifest[] = R"({
  "name": "Aerie Workspace test",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["webRequest", "scripting", "tabs"],
  "host_permissions": ["<all_urls>"],
  "background": {"service_worker": "background.js"},
  "content_scripts": [{
    "matches": ["http://*/*"],
    "js": ["content.js"],
    "run_at": "document_start"
  }]
})";

}  // namespace

class AerieWorkspaceExtensionsBrowserTest
    : public extensions::ExtensionBrowserTest {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    extensions::ExtensionBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(TabModelService::kTestWorkspacesSwitch,
                                    "ws-a,ws-b");
  }

  void SetUpOnMainThread() override {
    extensions::ExtensionBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    embedded_test_server()->RegisterRequestMonitor(base::BindRepeating(
        &AerieWorkspaceExtensionsBrowserTest::OnRequest,
        base::Unretained(this)));
    ASSERT_TRUE(embedded_test_server()->Start());
    service_ = TabModelServiceFactory::GetForProfile(profile());
    ASSERT_TRUE(service_);
    if (!service_->loaded()) {
      LoadedWaiter waiter(service_->model());
      waiter.Wait();
    }
  }

  // Runs on the test server's thread.
  void OnRequest(const net::test_server::HttpRequest& request) {
    base::AutoLock lock(lock_);
    requests_.push_back(request.relative_url);
  }

  // How many requests of the kind `what` ("seen", "exec", ...) whose page URL
  // holds `marker` the extension has reported.
  int Reported(const std::string& what, const std::string& marker) {
    const std::string prefix = "/aerie-" + what + "?";
    const std::string encoded = "tab%3D" + marker;
    base::AutoLock lock(lock_);
    int count = 0;
    for (const std::string& url : requests_) {
      if (base::StartsWith(url, prefix) &&
          url.find(encoded) != std::string::npos &&
          // "tab=ws-a" is not "tab=ws-a2".
          (url.size() == url.find(encoded) + encoded.size() ||
           !base::IsAsciiAlphaNumeric(url[url.find(encoded) + encoded.size()]))) {
        ++count;
      }
    }
    return count;
  }

  int ReadyCount() {
    base::AutoLock lock(lock_);
    int count = 0;
    for (const std::string& url : requests_) {
      count += base::StartsWith(url, "/aerie-ready?") ? 1 : 0;
    }
    return count;
  }

  // Loads the test extension and waits until its background has started and so
  // has its webRequest listener.
  void LoadTestExtension() {
    const int before = ReadyCount();
    // The base URL without its closing "/".
    std::string base = embedded_test_server()->base_url().spec();
    base.pop_back();
    dir_.WriteManifest(kManifest);
    dir_.WriteFile(FILE_PATH_LITERAL("background.js"),
                   base::StringPrintf(kBackground, base.c_str()));
    dir_.WriteFile(FILE_PATH_LITERAL("content.js"), kContentScript);
    const extensions::Extension* extension = LoadExtension(dir_.UnpackedPath());
    ASSERT_TRUE(extension);
    extension_id_ = extension->id();
    WaitForReady(before);
  }

  void WaitForReady(int before) {
    ASSERT_TRUE(base::test::RunUntil([&] { return ReadyCount() > before; }));
  }

  // The user's switch on chrome://extensions: the real page handler, called as
  // the extensions page calls it. Waits for the reloaded extension.
  void SetAllowedInAllWorkspaces(bool allowed) {
    const int before = ReadyCount();
    ExpectHandlerAnswers(/*from_extensions_page=*/true, allowed,
                         /*succeeds=*/true);
    WaitForReady(before);
  }

  // Calls developerPrivate.updateExtensionConfiguration({workspacesAccess}).
  void ExpectHandlerAnswers(bool from_extensions_page,
                            bool allowed,
                            bool succeeds) {
    base::DictValue parameters;
    parameters.Set("extensionId", extension_id_);
    parameters.Set("workspacesAccess", allowed);
    base::ListValue args;
    args.Append(std::move(parameters));
    // Even a call that holds a user gesture must come from the page.
    ExtensionFunction::ScopedUserGestureForTests gesture;
    auto function = base::MakeRefCounted<
        extensions::api::DeveloperPrivateUpdateExtensionConfigurationFunction>();
    if (from_extensions_page) {
      function->set_source_context_type(extensions::mojom::ContextType::kWebUi);
    }
    EXPECT_EQ(succeeds,
              extensions::api_test_utils::RunFunction(function, std::move(args),
                                                      profile()));
  }

  bool IsAllowed() {
    return extensions::aerie_workspaces_access::IsAllowedInAllWorkspaces(
        *extensions::ExtensionPrefs::Get(profile()), extension_id_);
  }

  // A tab with no Workspace. Every tab of a normal window is in a Workspace
  // (issue #343), so this is the tab of a popup window, which has none.
  content::WebContents* PlainTab() {
    if (!plain_window_) {
      plain_window_ = CreateBrowserForPopup(profile());
    }
    return plain_window_->GetTabStripModel()->GetActiveWebContents();
  }

  content::WebContents* OpenIn(const std::string& workspace,
                               const std::string& marker) {
    BrowserWorkspaceTabs tabs(service_, browser());
    const std::string id = tabs.tabs().OpenInWorkspace(
        embedded_test_server()->GetURL("/title1.html?tab=" + marker),
        workspace);
    EXPECT_FALSE(id.empty());
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    if (!tab) {
      return nullptr;
    }
    content::WaitForLoadStop(tab->GetContents());
    return tab->GetContents();
  }

  void Load(content::WebContents* contents, const std::string& marker) {
    ASSERT_TRUE(content::NavigateToURL(
        contents, embedded_test_server()->GetURL("/title1.html?tab=" + marker)));
  }

  bool HasContentScript(content::WebContents* contents) {
    return content::EvalJs(contents,
                           "document.documentElement.getAttribute("
                           "'data-aerie-cs') === '1'")
        .ExtractBool();
  }

  bool HasInjectedScript(content::WebContents* contents) {
    return content::EvalJs(contents,
                           "document.documentElement.getAttribute("
                           "'data-aerie-exec') === '1'")
        .ExtractBool();
  }

  // The state of the extension in a tab, after its page finished loading and
  // the extension had its say: waits until the extension reported the page
  // (the injection runs after the load), then reads the page.
  struct Seen {
    bool content_script;
    bool injected_script;
    bool web_request;
  };

  // Loads a page in `contents` and tells what the extension did there. When
  // the extension may not run there, the call also waits for a later page of the
  // plain tab, which the extension always sees: what it would have seen of this
  // page would have come first.
  Seen LoadAndObserve(content::WebContents* contents,
                      const std::string& marker,
                      bool expect_extension_active) {
    Load(contents, marker);
    // The extension is told of every finished page, so it reports a page
    // whether or not its injection works.
    EXPECT_TRUE(base::test::RunUntil([&] {
      return Reported("exec", marker) + Reported("execfail", marker) > 0;
    })) << marker;
    if (!expect_extension_active) {
      // The barrier: the events of this page came before the events of the
      // next page of a tab that has no Workspace.
      const std::string barrier = "barrier-" + marker;
      Load(PlainTab(), barrier);
      EXPECT_TRUE(base::test::RunUntil(
          [&] { return Reported("seen", barrier) > 0; }))
          << barrier;
    }
    return {HasContentScript(contents), HasInjectedScript(contents),
            Reported("seen", marker) > 0};
  }

  extensions::TestExtensionDir dir_;
  extensions::ExtensionId extension_id_;
  raw_ptr<TabModelService, DanglingUntriaged> service_ = nullptr;
  raw_ptr<BrowserWindowInterface, DanglingUntriaged> plain_window_ = nullptr;
  base::Lock lock_;
  std::vector<std::string> requests_;
};

// Acceptance: a new extension does not run in a Workspace tab, and webRequest
// of that extension sees no request of a Workspace tab. It does run in a tab
// with no Workspace.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       ANewExtensionRunsOnlyInATabWithNoWorkspace) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  EXPECT_FALSE(IsAllowed());

  ASSERT_FALSE(PartitionOf(PlainTab()));
  const Seen plain = LoadAndObserve(PlainTab(), "plain", true);
  EXPECT_TRUE(plain.content_script);
  EXPECT_TRUE(plain.injected_script);
  EXPECT_TRUE(plain.web_request);

  for (const char* workspace : {"ws-a", "ws-b"}) {
    content::WebContents* tab = OpenIn(workspace, workspace);
    ASSERT_TRUE(tab);
    ASSERT_EQ(PartitionOf(tab), workspace);
    const Seen seen = LoadAndObserve(tab, std::string(workspace) + "2", false);
    EXPECT_FALSE(seen.content_script) << workspace;
    EXPECT_FALSE(seen.injected_script) << workspace;
    EXPECT_FALSE(seen.web_request) << workspace;
    // Not even the opening request was seen.
    EXPECT_EQ(0, Reported("seen", workspace)) << workspace;
  }
}

// Acceptance: turning the setting on lets the extension run in every
// Workspace; turning it off stops it again.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       AllowingItRunsInEveryWorkspaceAndDenyingItStops) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* a = OpenIn("ws-a", "a1");
  content::WebContents* b = OpenIn("ws-b", "b1");
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  EXPECT_FALSE(LoadAndObserve(a, "a2", false).content_script);

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(IsAllowed());
  for (auto [tab, marker] : {std::pair(a, "a3"), std::pair(b, "b3")}) {
    const Seen seen = LoadAndObserve(tab, marker, true);
    EXPECT_TRUE(seen.content_script) << marker;
    EXPECT_TRUE(seen.injected_script) << marker;
    EXPECT_TRUE(seen.web_request) << marker;
  }
  // A tab opened after it is allowed gets it too.
  content::WebContents* fresh = OpenIn("ws-a", "a4");
  ASSERT_TRUE(fresh);
  EXPECT_TRUE(HasContentScript(fresh));
  EXPECT_GT(Reported("seen", "a4"), 0);

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(false));
  EXPECT_FALSE(IsAllowed());
  for (auto [tab, marker] : {std::pair(a, "a5"), std::pair(b, "b5"),
                             std::pair(fresh, "a6")}) {
    const Seen seen = LoadAndObserve(tab, marker, false);
    EXPECT_FALSE(seen.content_script) << marker;
    EXPECT_FALSE(seen.injected_script) << marker;
    EXPECT_FALSE(seen.web_request) << marker;
  }
  // A tab with no Workspace was never affected.
  EXPECT_TRUE(LoadAndObserve(PlainTab(), "plain", true).content_script);
}

// Security: only the extensions page writes the setting. A call that holds a
// user gesture but does not come from that page is refused.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       OnlyTheExtensionsPageCanTurnItOn) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  ExpectHandlerAnswers(/*from_extensions_page=*/false, /*allowed=*/true,
                       /*succeeds=*/false);
  EXPECT_FALSE(IsAllowed());
  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(IsAllowed());
}

}  // namespace aerie_tab_model
