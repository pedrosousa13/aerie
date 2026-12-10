// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of "Allow in all Workspaces" (issue #347, ADR 0006 decision D3,
// threat model M-D1). A test extension has a content script, a webRequest
// listener and a script that it injects into every tab that finishes loading.
// By default none of the three reaches a Workspace tab; after the user allows
// the extension in all Workspaces all three do, in every Workspace; after the
// user takes it back they stop, also in a tab that was open at the time. The
// home Workspace (the Tab Model's own, "personal") and a tab with no Workspace
// are never affected. The same holds for what the webRequest listener sees (a
// subresource, a redirect, a worker, a service worker), for chrome.debugger,
// tabs.captureVisibleTab and activeTab, and for the URL and title of a tab in
// the tabs and webNavigation APIs.
//
// The extension reports what it sees with a request to the test server, so the
// test learns of a webRequest event without a chrome.test channel.

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/extensions/api/debugger/debugger_api.h"
#include "chrome/browser/extensions/api/developer_private/developer_private_functions.h"
#include "chrome/browser/extensions/api/page_capture/page_capture_api.h"
#include "chrome/browser/extensions/api/sessions/sessions_api.h"
#include "chrome/browser/extensions/api/tab_capture/tab_capture_registry.h"
#include "chrome/browser/extensions/api/tabs/tabs_api.h"
#include "chrome/browser/extensions/extension_browsertest.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_workspaces/extension_policy.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/aerie_workspace_extensions.h"
#include "extensions/browser/api_test_utils.h"
#include "extensions/browser/extension_function.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/permissions/active_tab_permission_granter.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/context_type.mojom.h"
#include "extensions/test/test_extension_dir.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/base/url_util.h"
#include "net/test/embedded_test_server/http_request.h"
#include "url/gurl.h"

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
// "execfail"); the page URL of each tab carries a marker, ?tab=<marker>. It
// also reports a request that has a marker but no tab (a service worker's).
constexpr char kBackground[] = R"(
const BASE = '%s';
const report = (what, url) =>
    fetch(BASE + '/aerie-' + what + '?u=' + encodeURIComponent(url));
chrome.webRequest.onBeforeRequest.addListener(details => {
  if (details.tabId >= 0 || details.url.includes('tab=')) {
    report('seen', details.url);
  }
}, {urls: ['<all_urls>']});
chrome.webNavigation.onCommitted.addListener(d => report('nav', d.url));
// chrome.tabs.onUpdated takes no listener filter in this Chromium (so the
// event router has no URL to match for it); report whether a filter is refused.
try {
  chrome.tabs.onUpdated.addListener(() => {}, {urls: ['*://127.0.0.1/*']});
  fetch(BASE + '/aerie-filt?accepted');
} catch (e) {
  fetch(BASE + '/aerie-filt?refused');
}
chrome.tabs.onUpdated.addListener((tabId, change, tab) => {
  fetch(BASE + '/aerie-upd?id=' + tabId +
        '&url=' + encodeURIComponent(change.url || '') +
        '&turl=' + encodeURIComponent(tab.url || '') +
        '&title=' + encodeURIComponent(tab.title || '') +
        '&icon=' + encodeURIComponent(tab.favIconUrl || ''));
  if (change.status !== 'complete') return;
  chrome.scripting.executeScript({
    target: {tabId},
    func: () => document.documentElement.setAttribute('data-aerie-exec', '1'),
  }).then(() => report('exec', tab.url || ''),
          () => report('execfail', tab.url || ''));
});
report('ready', '');
)";

// The content script marks the page, and answers a probe event from the page:
// does it still have its extension context?
constexpr char kContentScript[] = R"(
document.documentElement.setAttribute('data-aerie-cs', '1');
document.addEventListener('aerie-probe', () => {
  let id;
  let send = 'ok';
  try {
    id = chrome.runtime.id;
    chrome.runtime.sendMessage('ping').catch(() => {});
  } catch (e) {
    send = 'throws';
  }
  document.documentElement.setAttribute(
      'data-aerie-probe', 'id=' + id + ';send=' + send);
});
)";

// A service worker for the page of a Workspace tab. The request of the page
// for /aerie-sw-fetch is answered with a request that the worker makes itself.
constexpr char kServiceWorker[] = R"(
self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', e => e.waitUntil(clients.claim()));
self.addEventListener('fetch', e => {
  const url = new URL(e.request.url);
  if (url.pathname === '/aerie-sw-fetch') {
    e.respondWith(fetch('/echo?tab=' + url.searchParams.get('p') + 'swin'));
  }
});
)";

constexpr char kManifest[] = R"({
  "name": "Aerie Workspace test",
  "version": "1",
  "manifest_version": 3,
  "permissions": ["webRequest", "scripting", "debugger", "activeTab", "tabs",
                  "webNavigation", "pageCapture", "tabCapture", "sessions"],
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
    // Before this test asks the Tab Model service for anything: does the
    // policy know the home Workspace of the fresh profile already? The browser
    // makes every service factory at startup, before it makes a profile
    // (EnsureBrowserContextKeyedServiceFactoriesBuilt), and the Tab Model's
    // factory registers the provider when it is made. A missing extension has
    // the facts of a new install, which the home Workspace allows.
    home_known_at_startup_ =
        extensions::aerie_workspaces_access::ExtensionMayRunInWorkspace(
            static_cast<const extensions::Extension*>(nullptr), profile(),
            aerie_workspaces::WorkspaceScope::InWorkspace(
                aerie_tab_model::kDefaultWorkspaceId));
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(site_dir_.CreateUniqueTempDir());
    ASSERT_TRUE(base::WriteFile(site_dir_.GetPath().AppendASCII("aerie-sw.js"),
                                kServiceWorker));
    embedded_test_server()->ServeFilesFromDirectory(site_dir_.GetPath());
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
      const size_t at = url.find(encoded);
      if (!base::StartsWith(url, prefix) || at == std::string::npos) {
        continue;
      }
      // "tab=ws-a" is not "tab=ws-a2".
      const size_t end = at + encoded.size();
      if (end == url.size() || !base::IsAsciiAlphaNumeric(url[end])) {
        ++count;
      }
    }
    return count;
  }

  // The tabs that sessions.getRecentlyClosed shows the extension: the "tab" of
  // each session, whatever of it the extension is allowed to see.
  std::vector<base::DictValue> RecentlyClosedTabs() {
    auto result = CallApi(
        base::MakeRefCounted<extensions::SessionsGetRecentlyClosedFunction>(),
        "[]");
    EXPECT_TRUE(result.has_value());
    std::vector<base::DictValue> tabs;
    if (result.has_value() && !result->empty() && (*result)[0].is_list()) {
      for (const base::Value& session : (*result)[0].GetList()) {
        const base::DictValue* tab = session.GetDict().FindDict("tab");
        if (tab) {
          tabs.push_back(tab->Clone());
        }
      }
    }
    return tabs;
  }

  // Whether a tab of `tabs` shows the page `marker` in its URL or its title.
  bool AnyTabShows(const std::vector<base::DictValue>& tabs,
                   const std::string& marker) {
    for (const base::DictValue& tab : tabs) {
      for (const char* key : {"url", "title"}) {
        const std::string* value = tab.FindString(key);
        if (value && value->find("tab=" + marker) != std::string::npos) {
          return true;
        }
      }
    }
    return false;
  }

  // The id of the home Workspace: the Tab Model's own.
  std::string HomeId() { return service_->model()->home_workspace().id; }

  // The tab updates that the extension reported for tab `tab_id`: how many, and
  // whether any of them showed the URL, the title or the icon of the page.
  int UpdateReports(int tab_id) {
    return static_cast<int>(UpdateReportQueries(tab_id).size());
  }

  bool AnyUpdateShowsThePage(int tab_id) {
    for (const GURL& report : UpdateReportQueries(tab_id)) {
      for (const char* key : {"url", "turl", "title", "icon"}) {
        std::string value;
        if (net::GetValueForKeyInQuery(report, key, &value) &&
            !value.empty()) {
          return true;
        }
      }
    }
    return false;
  }

  std::vector<GURL> UpdateReportQueries(int tab_id) {
    const std::string prefix =
        base::StringPrintf("/aerie-upd?id=%d&", tab_id);
    std::vector<GURL> reports;
    base::AutoLock lock(lock_);
    for (const std::string& url : requests_) {
      if (base::StartsWith(url, prefix)) {
        reports.push_back(GURL("http://aerie.test" + url));
      }
    }
    return reports;
  }

  // The tabs of the query `args`, as the test extension sees them.
  std::vector<base::DictValue> QueryTabs(const std::string& args) {
    auto result = CallApi(
        base::MakeRefCounted<extensions::TabsQueryFunction>(), args);
    EXPECT_TRUE(result.has_value());
    std::vector<base::DictValue> tabs;
    // The result of the call is a list of its results: here, one list of tabs.
    if (result.has_value() && !result->empty() && (*result)[0].is_list()) {
      for (const base::Value& tab : (*result)[0].GetList()) {
        tabs.push_back(tab.GetDict().Clone());
      }
    }
    return tabs;
  }

  // The tab with `tab_id` among `tabs`, or null.
  const base::DictValue* FindTab(const std::vector<base::DictValue>& tabs,
                                 int tab_id) {
    for (const base::DictValue& tab : tabs) {
      if (tab.FindInt("id") == tab_id) {
        return &tab;
      }
    }
    return nullptr;
  }

  // How many times the extension reported "/aerie-filt?<what>".
  int FilterReports(const std::string& what) {
    const std::string url = "/aerie-filt?" + what;
    base::AutoLock lock(lock_);
    return static_cast<int>(
        std::count(requests_.begin(), requests_.end(), url));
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

  // Who calls developerPrivate.updateExtensionConfiguration.
  enum class Caller {
    kExtensionsPage,  // chrome://extensions
    kOtherWebUi,      // another WebUI page
    kNotWebUi,        // a web page or an extension that holds a user gesture
  };

  // The user's switch on chrome://extensions: the real page handler, called as
  // the extensions page calls it. Waits for the reloaded extension.
  void SetAllowedInAllWorkspaces(bool allowed) {
    const int before = ReadyCount();
    EXPECT_TRUE(CallHandler(Caller::kExtensionsPage,
                            Update({{"workspacesAccess", allowed}})));
    WaitForReady(before);
  }

  base::DictValue Update(
      std::vector<std::pair<std::string, bool>> fields) const {
    base::DictValue update;
    update.Set("extensionId", extension_id_);
    for (const auto& [name, value] : fields) {
      update.Set(name, value);
    }
    return update;
  }

  // Calls developerPrivate.updateExtensionConfiguration(update). Returns
  // whether the call succeeded.
  bool CallHandler(Caller caller, base::DictValue update) {
    base::ListValue args;
    args.Append(std::move(update));
    // Even a call that holds a user gesture must come from the page.
    ExtensionFunction::ScopedUserGestureForTests gesture;
    auto function = base::MakeRefCounted<extensions::api::
        DeveloperPrivateUpdateExtensionConfigurationFunction>();
    switch (caller) {
      case Caller::kExtensionsPage:
        function->set_source_context_type(
            extensions::mojom::ContextType::kWebUi);
        function->set_source_url(GURL("chrome://extensions/"));
        break;
      case Caller::kOtherWebUi:
        function->set_source_context_type(
            extensions::mojom::ContextType::kWebUi);
        function->set_source_url(GURL("chrome://settings/"));
        break;
      case Caller::kNotWebUi:
        break;
    }
    return extensions::api_test_utils::RunFunction(function, std::move(args),
                                                   profile());
  }

  bool IsAllowed() {
    return extensions::aerie_workspaces_access::IsAllowedInAllWorkspaces(
        *extensions::ExtensionPrefs::Get(profile()), extension_id_);
  }

  const extensions::Extension* TestExtension() {
    return extensions::ExtensionRegistry::Get(profile())
        ->enabled_extensions()
        .GetByID(extension_id_);
  }

  // Runs an API function of the test extension, as the extension.
  base::expected<base::ListValue, std::string> CallApi(
      scoped_refptr<ExtensionFunction> function,
      const std::string& args) {
    function->set_extension(TestExtension());
    return extensions::api_test_utils::RunFunctionAndReturnExpected(
        function, args, profile());
  }

  int TabId(content::WebContents* contents) {
    return extensions::ExtensionTabUtil::GetTabId(contents);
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
        contents,
        embedded_test_server()->GetURL("/title1.html?tab=" + marker)));
  }

  bool HasContentScript(content::WebContents* contents) {
    return content::EvalJs(contents,
                           "document.documentElement.getAttribute("
                           "'data-aerie-cs') === '1'")
        .ExtractBool();
  }

  // What the content script says of its extension context, after the page
  // asks it: "id=<extension id>;send=ok" while it has one, anything else
  // (nothing at all included) once it has lost it.
  std::string Probe(content::WebContents* contents) {
    return content::EvalJs(contents,
                           "document.documentElement.removeAttribute("
                           "'data-aerie-probe');"
                           "document.dispatchEvent(new Event('aerie-probe'));"
                           "String(document.documentElement.getAttribute("
                           "'data-aerie-probe'))")
        .ExtractString();
  }

  // Makes a request from the page of `contents` and waits for its answer.
  void FetchFromPage(content::WebContents* contents, const std::string& url) {
    EXPECT_EQ(200, content::EvalJs(contents, "fetch('" + url +
                                                 "').then(r => r.status)"));
  }

  // The extension is told of every request in order. A request of a tab with
  // no Workspace, which it always sees, comes after the ones made before it;
  // so once that one was reported, a request that was not reported is hidden,
  // not late.
  void WaitForBarrier(const std::string& name) {
    Load(PlainTab(), name);
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return Reported("seen", name) > 0; }))
        << name;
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
  // the extension may not run there, the call also waits for a later page of
  // the plain tab, which the extension always sees: what it would have seen
  // of this page would have come first.
  Seen LoadAndObserve(content::WebContents* contents,
                      const std::string& marker,
                      bool expect_extension_active) {
    Load(contents, marker);
    if (expect_extension_active) {
      // The extension is told of every finished page, and injects a script.
      EXPECT_TRUE(base::test::RunUntil([&] {
        return Reported("exec", marker) + Reported("execfail", marker) > 0;
      })) << marker;
    } else {
      // The barrier: the events of this page came before the events of the
      // next page of a tab that has no Workspace. (The extension is told of the
      // page, but not of its URL, so it reports nothing that names it.)
      WaitForBarrier("barrier-" + marker);
    }
    return {HasContentScript(contents), HasInjectedScript(contents),
            Reported("seen", marker) > 0};
  }

  // What a Workspace tab asks of the network: a subresource, a server
  // redirect, a dedicated worker's fetch and a service worker's own fetch.
  // `p` makes the markers of the round. Registers the service worker once.
  void MakeRequests(content::WebContents* tab, const std::string& p) {
    if (!service_worker_ready_) {
      EXPECT_EQ(true, content::EvalJs(tab, R"js(
          navigator.serviceWorker.register('/aerie-sw.js').then(() =>
              new Promise(done => {
                if (navigator.serviceWorker.controller) done(true);
                navigator.serviceWorker.addEventListener(
                    'controllerchange', () => done(true));
              })))js"));
      service_worker_ready_ = true;
    }
    EXPECT_EQ("done", content::EvalJs(tab, base::StringPrintf(R"js(
        new Promise(done => {
          const img = new Image();
          img.onload = img.onerror = () => done('done');
          img.src = '/aerie-img.png?tab=%simg';
        }))js", p.c_str())));
    FetchFromPage(tab, "/server-redirect-302?/echo?tab=" + p + "red");
    EXPECT_EQ("done", content::EvalJs(tab, base::StringPrintf(R"js(
        new Promise(done => {
          const code = "fetch('" + location.origin + "/echo?tab=%swk')" +
              ".then(() => postMessage('done'), () => postMessage('done'))";
          const worker =
              new Worker(URL.createObjectURL(new Blob([code])));
          worker.onmessage = e => done(e.data);
        }))js", p.c_str())));
    FetchFromPage(tab, "/aerie-sw-fetch?p=" + p);
  }

  // How many requests of each kind of MakeRequests the extension saw.
  struct Requests {
    int subresource;
    int redirect;
    int worker;
    int service_worker;
  };
  Requests SeenRequests(const std::string& p) {
    return {Reported("seen", p + "img"), Reported("seen", p + "red"),
            Reported("seen", p + "wk"), Reported("seen", p + "swin")};
  }

  extensions::TestExtensionDir dir_;
  base::ScopedTempDir site_dir_;
  bool service_worker_ready_ = false;
  bool home_known_at_startup_ = false;
  extensions::ExtensionId extension_id_;
  raw_ptr<TabModelService, DanglingUntriaged> service_ = nullptr;
  raw_ptr<BrowserWindowInterface, DanglingUntriaged> plain_window_ = nullptr;
  base::Lock lock_;
  std::vector<std::string> requests_;
};

// Acceptance: a new extension does not run in a Workspace tab, and webRequest
// of that extension sees no request of a Workspace tab, except in the home
// Workspace, where every extension runs. It does run in a tab with no
// Workspace.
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

  // The home Workspace needs no setting.
  content::WebContents* home = OpenIn(HomeId(), "home");
  ASSERT_TRUE(home);
  ASSERT_EQ(PartitionOf(home), HomeId());
  const Seen at_home = LoadAndObserve(home, "home2", true);
  EXPECT_TRUE(at_home.content_script);
  EXPECT_TRUE(at_home.injected_script);
  EXPECT_TRUE(at_home.web_request);
}

// Acceptance: turning the setting on lets the extension run in every
// Workspace; turning it off stops it again.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       AllowingItRunsInEveryWorkspaceAndDenyingItStops) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* a = OpenIn("ws-a", "a1");
  content::WebContents* b = OpenIn("ws-b", "b1");
  content::WebContents* home = OpenIn(HomeId(), "h1");
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  ASSERT_TRUE(home);
  EXPECT_FALSE(LoadAndObserve(a, "a2", false).content_script);
  EXPECT_TRUE(LoadAndObserve(home, "h2", true).content_script);

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(IsAllowed());
  for (auto [tab, marker] : {std::pair(a, "a3"), std::pair(b, "b3"),
                             std::pair(home, "h3")}) {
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
  // The home Workspace and a tab with no Workspace were never affected.
  EXPECT_TRUE(LoadAndObserve(home, "h5", true).content_script);
  EXPECT_TRUE(LoadAndObserve(PlainTab(), "plain", true).content_script);
}

// Security: only the extensions page writes the setting. A call that holds a
// user gesture but does not come from that page is refused, and so is a call
// from another WebUI page.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       OnlyTheExtensionsPageCanTurnItOn) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  for (Caller caller : {Caller::kNotWebUi, Caller::kOtherWebUi}) {
    EXPECT_FALSE(
        CallHandler(caller, Update({{"workspacesAccess", true}})));
    EXPECT_FALSE(IsAllowed());
  }
  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(IsAllowed());
}

// Security: a call that is refused changes nothing. The check comes before
// any field of the update is applied, so a refused call that also asks for
// incognito and file access leaves both as they were.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       ARefusedCallChangesNothing) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  const bool incognito =
      extensions::util::IsIncognitoEnabled(extension_id_, profile());
  const bool file_access =
      extensions::util::AllowFileAccess(extension_id_, profile());
  for (Caller caller : {Caller::kNotWebUi, Caller::kOtherWebUi}) {
    EXPECT_FALSE(CallHandler(
        caller, Update({{"fileAccess", !file_access},
                        {"incognitoAccess", !incognito},
                        {"workspacesAccess", true}})));
    EXPECT_EQ(incognito,
              extensions::util::IsIncognitoEnabled(extension_id_, profile()));
    EXPECT_EQ(file_access,
              extensions::util::AllowFileAccess(extension_id_, profile()));
    EXPECT_FALSE(IsAllowed());
  }
}

// Acceptance: taking the setting back stops the extension in a tab that was
// already open: its content script has lost its extension context (it cannot
// message the extension any more) and the extension is told of none of the
// requests that the tab makes after that.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       TurningItOffStopsAnAlreadyOpenTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  content::WebContents* tab = OpenIn("ws-a", "open1");
  ASSERT_TRUE(tab);
  ASSERT_TRUE(HasContentScript(tab));
  EXPECT_EQ("id=" + extension_id_ + ";send=ok", Probe(tab));
  FetchFromPage(tab, "/echo?tab=openon");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Reported("seen", "openon") > 0; }));

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(false));
  // The same tab, not reloaded.
  const std::string probe = Probe(tab);
  EXPECT_EQ(std::string::npos, probe.find(extension_id_)) << probe;
  EXPECT_NE("id=" + extension_id_ + ";send=ok", probe);
  FetchFromPage(tab, "/echo?tab=openoff");
  ASSERT_NO_FATAL_FAILURE(WaitForBarrier("barrier-open"));
  EXPECT_EQ(0, Reported("seen", "openoff"));
}

// Acceptance: in a Workspace tab, an extension that is not allowed sees none of
// a subresource request, a redirect, the fetch of a dedicated worker or the
// fetch of a service worker; once allowed it sees all of them.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       WebRequestSeesNoKindOfRequestOfAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-a", "kinds");
  ASSERT_TRUE(tab);

  MakeRequests(tab, "off");
  ASSERT_NO_FATAL_FAILURE(WaitForBarrier("barrier-kinds"));
  Requests off = SeenRequests("off");
  EXPECT_EQ(0, off.subresource);
  EXPECT_EQ(0, off.redirect);
  EXPECT_EQ(0, off.worker);
  EXPECT_EQ(0, off.service_worker);

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  MakeRequests(tab, "on");
  ASSERT_TRUE(base::test::RunUntil([&] {
    Requests on = SeenRequests("on");
    return on.subresource > 0 && on.redirect > 1 && on.worker > 0 &&
           on.service_worker > 0;
  })) << "the extension did not see every kind of request";
}

// Security: chrome.debugger does not attach to a Workspace tab, by tab or by
// target, and does not list its target, for an extension that is not allowed.
// A tab with no Workspace is not affected; allowed, it attaches.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       TheDebuggerDoesNotAttachToAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-a", "dbg");
  ASSERT_TRUE(tab);
  const std::string by_tab =
      base::StringPrintf("[{\"tabId\": %d}, \"1.3\"]", TabId(tab));
  const std::string by_target = base::StringPrintf(
      "[{\"targetId\": \"%s\"}, \"1.3\"]",
      content::DevToolsAgentHost::GetOrCreateFor(tab)->GetId().c_str());
  const std::string detach_by_tab =
      base::StringPrintf("[{\"tabId\": %d}]", TabId(tab));
  auto listed = [&] {
    auto targets = CallApi(
        base::MakeRefCounted<extensions::DebuggerGetTargetsFunction>(), "[]");
    EXPECT_TRUE(targets.has_value());
    bool found = false;
    if (targets.has_value() && !targets->empty() && (*targets)[0].is_list()) {
      for (const base::Value& target : (*targets)[0].GetList()) {
        const std::string* url = target.GetDict().FindString("url");
        found |= url && url->find("tab=dbg") != std::string::npos;
      }
    }
    return found;
  };

  auto attach = [&](const std::string& args) {
    return CallApi(base::MakeRefCounted<extensions::DebuggerAttachFunction>(),
                   args)
        .has_value();
  };
  for (const std::string& args : {by_tab, by_target}) {
    auto attached = CallApi(
        base::MakeRefCounted<extensions::DebuggerAttachFunction>(), args);
    ASSERT_FALSE(attached.has_value());
    EXPECT_EQ(extensions::aerie_workspaces_access::kNotAllowedInWorkspaceError,
              attached.error());
  }
  EXPECT_FALSE(listed());

  // A tab with no Workspace.
  const std::string plain_args =
      base::StringPrintf("[{\"tabId\": %d}, \"1.3\"]", TabId(PlainTab()));
  EXPECT_TRUE(attach(plain_args));

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(listed());
  EXPECT_TRUE(attach(by_tab));
  EXPECT_TRUE(CallApi(
                  base::MakeRefCounted<extensions::DebuggerDetachFunction>(),
                  detach_by_tab)
                  .has_value());
}

// Security: tabs.captureVisibleTab gives no screenshot of a Workspace tab to an
// extension that is not allowed, even though it has access to all sites.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       CaptureVisibleTabRefusesAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-a", "cap");
  ASSERT_TRUE(tab);
  TabStripModel* strip = browser()->tab_strip_model();
  strip->ActivateTabAt(strip->GetIndexOfWebContents(tab));
  ASSERT_EQ(tab, strip->GetActiveWebContents());

  auto refused = CallApi(
      base::MakeRefCounted<extensions::TabsCaptureVisibleTabFunction>(), "[]");
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(extensions::aerie_workspaces_access::kNotAllowedInWorkspaceError,
            refused.error());

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  auto captured = CallApi(
      base::MakeRefCounted<extensions::TabsCaptureVisibleTabFunction>(), "[]");
  // Whatever the capture itself does in this test, it is not this refusal.
  EXPECT_TRUE(captured.has_value() ||
              captured.error() !=
                  extensions::aerie_workspaces_access::
                      kNotAllowedInWorkspaceError)
      << captured.error();
}

// Security: no activeTab grant for a Workspace tab to an extension that is not
// allowed, so a click on it does not give it the page. A tab with no Workspace
// still gets the grant.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       NoActiveTabGrantForAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-a", "act");
  ASSERT_TRUE(tab);
  auto grant = [&](content::WebContents* contents) {
    extensions::ActiveTabPermissionGranter* granter =
        extensions::ActiveTabPermissionGranter::FromWebContents(contents);
    EXPECT_TRUE(granter);
    granter->GrantIfRequested(TestExtension());
    return granter->IsGranted(TestExtension());
  };
  EXPECT_FALSE(grant(tab));
  EXPECT_TRUE(grant(PlainTab()));

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(grant(tab));
}

// Security: an extension that is not allowed, even with the tabs permission
// and access to all sites, learns neither the URL nor the title nor the icon of
// a tab of another Workspace: not from tabs.query (whose url and title filters
// do not match it either), not from tabs.onUpdated, and it gets no
// webNavigation event for it. Allowed, it learns all of it. The home Workspace
// is not hidden.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       ABlockedExtensionLearnsNoUrlOrTitleOfAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-b", "page");
  content::WebContents* home = OpenIn(HomeId(), "homepage");
  ASSERT_TRUE(tab);
  ASSERT_TRUE(home);
  const int id = TabId(tab);
  const int home_id = TabId(home);
  const std::string by_url = "[{\"url\": \"*://127.0.0.1/*\"}]";

  auto tabs = QueryTabs("[{}]");
  const base::DictValue* seen = FindTab(tabs, id);
  ASSERT_TRUE(seen);
  for (const char* key : {"url", "pendingUrl", "title", "favIconUrl"}) {
    EXPECT_FALSE(seen->Find(key)) << key;
  }
  // The pages have no title of their own, so the title of a tab is its URL;
  // each tab is asked for by its own title.
  auto title_query = [](content::WebContents* contents) {
    return "[{\"title\": \"" + base::UTF16ToUTF8(contents->GetTitle()) +
           "\"}]";
  };
  EXPECT_FALSE(FindTab(QueryTabs(by_url), id));
  EXPECT_FALSE(FindTab(QueryTabs(title_query(tab)), id));
  // The home Workspace is as visible as it was.
  const base::DictValue* home_seen = FindTab(tabs, home_id);
  ASSERT_TRUE(home_seen);
  EXPECT_TRUE(home_seen->FindString("url"));
  EXPECT_TRUE(home_seen->FindString("title"));
  EXPECT_TRUE(FindTab(QueryTabs(title_query(home)), home_id));
  EXPECT_TRUE(FindTab(QueryTabs(by_url), home_id));

  ASSERT_NO_FATAL_FAILURE(Load(tab, "blocked"));
  EXPECT_FALSE(FindTab(QueryTabs(title_query(tab)), id));
  ASSERT_TRUE(base::test::RunUntil([&] { return UpdateReports(id) > 0; }));
  ASSERT_NO_FATAL_FAILURE(WaitForBarrier("barrier-blocked"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Reported("nav", "barrier-blocked") > 0; }));
  EXPECT_FALSE(AnyUpdateShowsThePage(id));
  EXPECT_EQ(0, Reported("nav", "blocked"));

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  tabs = QueryTabs("[{}]");
  seen = FindTab(tabs, id);
  ASSERT_TRUE(seen);
  const std::string* url = seen->FindString("url");
  ASSERT_TRUE(url);
  EXPECT_NE(url->find("tab=blocked"), std::string::npos);
  EXPECT_TRUE(seen->FindString("title"));
  EXPECT_TRUE(FindTab(QueryTabs(by_url), id));
  EXPECT_TRUE(FindTab(QueryTabs(title_query(tab)), id));
  ASSERT_NO_FATAL_FAILURE(Load(tab, "allowed"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Reported("nav", "allowed") > 0; }));
  EXPECT_TRUE(AnyUpdateShowsThePage(id));
}

// Security: pageCapture.saveAsMHTML returns the page itself, so it is refused
// for a tab of a Workspace to an extension that is not allowed. A tab with no
// Workspace is not refused.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       PageCaptureRefusesAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-a", "mhtml");
  ASSERT_TRUE(tab);
  const std::string args =
      base::StringPrintf("[{\"tabId\": %d}]", TabId(tab));
  auto refused = CallApi(
      base::MakeRefCounted<extensions::PageCaptureSaveAsMHTMLFunction>(),
      args);
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(extensions::aerie_workspaces_access::kNotAllowedInWorkspaceError,
            refused.error());

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  auto saved = CallApi(
      base::MakeRefCounted<extensions::PageCaptureSaveAsMHTMLFunction>(),
      args);
  // Whatever the capture itself does in this test, it is not this refusal.
  EXPECT_TRUE(saved.has_value() ||
              saved.error() !=
                  extensions::aerie_workspaces_access::
                      kNotAllowedInWorkspaceError)
      << saved.error();
}

// Security: tabCapture.capture and tabCapture.getMediaStreamId both ask
// TabCaptureRegistry::CanCaptureWebContents, which refuses a Workspace tab to
// an extension that is not allowed. (Called directly: a click on the extension
// is what grants it a tab, and an extension that is not allowed never gets
// that grant, see NoActiveTabGrantForAWorkspaceTab.)
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       TabCaptureRefusesAWorkspaceTab) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* tab = OpenIn("ws-a", "tabcap");
  ASSERT_TRUE(tab);
  auto can_capture = [&](content::WebContents* contents, std::string& error) {
    return extensions::TabCaptureRegistry::CanCaptureWebContents(
        *TestExtension(), *profile(), *contents, error);
  };
  std::string error;
  EXPECT_FALSE(can_capture(tab, error));
  EXPECT_EQ(extensions::aerie_workspaces_access::kNotAllowedInWorkspaceError,
            error);
  // A tab with no Workspace is not refused for this reason.
  error.clear();
  can_capture(PlainTab(), error);
  EXPECT_NE(extensions::aerie_workspaces_access::kNotAllowedInWorkspaceError,
            error);

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  error.clear();
  can_capture(tab, error);
  EXPECT_NE(extensions::aerie_workspaces_access::kNotAllowedInWorkspaceError,
            error);
}

// Security: a listener filter is matched against the real URL of a tab by the
// event router, before any Workspace check could hide the event. tabs.onUpdated
// has no listener filter in this Chromium, so there is nothing to hide; if a
// Chromium update adds one, this fails and the filter needs a gate (the
// webNavigation events are dropped for a blocked extension, filters or not).
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       TabsOnUpdatedTakesNoListenerFilter) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FilterReports("refused") + FilterReports("accepted") > 0;
  }));
  EXPECT_EQ(1, FilterReports("refused"));
  EXPECT_EQ(0, FilterReports("accepted"));
}

// Security: sessions.getRecentlyClosed builds its tabs from the tab restore
// entries, not from a WebContents. A tab that was closed in another Workspace
// shows an extension that is not allowed no URL, title or icon; the Workspace
// comes from the extra data of the entry. A tab closed in the home Workspace is
// shown as it was, and the closed Workspace tab is shown once allowed.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       SessionsHidesAClosedTabOfAnotherWorkspace) {
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* other = OpenIn("ws-b", "closedother");
  content::WebContents* home = OpenIn(HomeId(), "closedhome");
  ASSERT_TRUE(other);
  ASSERT_TRUE(home);
  TabStripModel* strip = browser()->tab_strip_model();
  for (content::WebContents* tab : {other, home}) {
    const int index = strip->GetIndexOfWebContents(tab);
    ASSERT_NE(TabStripModel::kNoTab, index);
    strip->CloseWebContentsAt(index,
                              TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  }

  // Both are in the list: only the one of the home Workspace is readable.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return RecentlyClosedTabs().size() >= 2; }));
  std::vector<base::DictValue> closed = RecentlyClosedTabs();
  EXPECT_TRUE(AnyTabShows(closed, "closedhome"));
  EXPECT_FALSE(AnyTabShows(closed, "closedother"));
  int hidden = 0;
  for (const base::DictValue& tab : closed) {
    hidden += (!tab.Find("url") && !tab.Find("title") &&
               !tab.Find("favIconUrl"))
                  ? 1
                  : 0;
  }
  EXPECT_GE(hidden, 1);

  ASSERT_NO_FATAL_FAILURE(SetAllowedInAllWorkspaces(true));
  EXPECT_TRUE(AnyTabShows(RecentlyClosedTabs(), "closedother"));
}

// The policy knows the home Workspace from the start: a fresh profile's first
// tab in the home Workspace runs the extension, with no setting.
IN_PROC_BROWSER_TEST_F(AerieWorkspaceExtensionsBrowserTest,
                       AFreshProfilesHomeTabRunsTheExtension) {
  EXPECT_TRUE(home_known_at_startup_);
  ASSERT_NO_FATAL_FAILURE(LoadTestExtension());
  content::WebContents* home = OpenIn(HomeId(), "firsthome");
  ASSERT_TRUE(home);
  EXPECT_EQ(aerie_tab_model::kDefaultWorkspaceId, HomeId());
  EXPECT_TRUE(extensions::aerie_workspaces_access::ExtensionMayRunInWorkspace(
      TestExtension(), profile(),
      aerie_workspaces::WorkspaceScope::InWorkspace(HomeId())));
  EXPECT_TRUE(LoadAndObserve(home, "firsthome2", true).content_script);
}

}  // namespace aerie_tab_model
