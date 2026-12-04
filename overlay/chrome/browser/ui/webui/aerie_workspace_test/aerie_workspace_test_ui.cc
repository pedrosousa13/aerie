// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/webui/aerie_workspace_test/aerie_workspace_test_ui.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/timer/timer.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/aerie_tab_model/workspace_history_hook.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_provider_client.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/predictors/loading_predictor_config.h"
#include "chrome/browser/preloading/preloading_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_controller_config.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_provider.h"
#include "components/omnibox/browser/in_memory_url_index.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "content/public/browser/aerie_workspace_permission_key.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/preloading.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/host_port_pair.h"
#include "net/base/network_anonymization_key.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "services/network/public/mojom/host_resolver.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "url/gurl.h"

namespace aerie_workspaces {

namespace {

// The page has no text a person reads: it is a test tool.
constexpr char kHtml[] = R"(<!doctype html>
<meta charset="utf-8">
<title>workspace-test</title>
<pre id="out"></pre>
<script src="workspace_test.js"></script>
)";

// cr.sendWithPromise without cr.js: the handler answers cr.webUIResponse.
constexpr char kJs[] = R"(
const pending = new Map();
let nextId = 0;
window.cr = {
  webUIResponse(id, ok, value) {
    const p = pending.get(id);
    pending.delete(id);
    if (p) { ok ? p.resolve(value) : p.reject(value); }
  },
  webUIListenerCallback() {},
};
function call(name, ...args) {
  const id = 'ws' + (nextId++);
  return new Promise((resolve, reject) => {
    pending.set(id, {resolve, reject});
    chrome.send('workspaceTest.' + name, [id, ...args]);
  });
}
window.workspaceTest = {
  open: (url, ws, background) => call('open', url, ws || '', !!background),
  list: () => call('list'),
  move: (index, ws) => call('move', index, ws),
  activate: (index) => call('activate', index),
  close: (index) => call('close', index),
  activateWorkspace: (ws) => call('activateWorkspace', ws),
  openExternal: (url) => call('openExternal', url),
  setPermission: (origin, name, value, ws) =>
      call('setPermission', origin, name, value, ws),
  history: (ws) => call('history', ws),
  omnibox: (ws, text) => call('omnibox', ws, text),
  resolve: (ws, host) => call('resolve', ws, host),
  dnsCache: (ws) => call('dnsCache', ws),
  setClientCertChoice: (ws, host, port) =>
      call('setClientCertChoice', ws, host, port),
  clientCertChoice: (ws, host, port) =>
      call('clientCertChoice', ws, host, port),
  preloadState: () => call('preloadState'),
};
)";

// Answers one ResolveHost call, then deletes itself.
class ResolveHostWaiter : public network::mojom::ResolveHostClient {
 public:
  using Done = base::OnceCallback<void(int net_error)>;
  ResolveHostWaiter(
      Done done,
      mojo::PendingReceiver<network::mojom::ResolveHostClient> receiver)
      : done_(std::move(done)), receiver_(this, std::move(receiver)) {
    receiver_.set_disconnect_handler(base::BindOnce(
        &ResolveHostWaiter::Finish, base::Unretained(this), -1));
  }

  void OnTextResults(const std::vector<std::string>&) override {}
  void OnHostnameResults(const std::vector<net::HostPortPair>&) override {}
  void OnComplete(int32_t result,
                  const net::ResolveErrorInfo& resolve_error_info,
                  const net::AddressList& resolved_addresses,
                  const std::vector<net::HostResolverEndpointResult>&
                      alternative_endpoints) override {
    Finish(result);
  }

 private:
  void Finish(int net_error) {
    std::move(done_).Run(net_error);
    delete this;
  }

  Done done_;
  mojo::Receiver<network::mojom::ResolveHostClient> receiver_;
};

// One omnibox query as the omnibox of a window shows its history, shortcuts and
// most visited sites while `tab` is the visible tab (issue #346). It waits until
// the Workspace's index and shortcuts have loaded (they load in the
// background, a moment after the Workspace's first visit), asks once, and
// deletes itself after it has answered with the URLs of the suggestions.
class OmniboxQuery : public AutocompleteController::Observer {
 public:
  using Done = base::OnceCallback<void(std::vector<std::string> urls)>;

  OmniboxQuery(Profile* profile,
               content::WebContents* tab,
               std::string text,
               Done done)
      : profile_(profile),
        tab_(tab->GetWeakPtr()),
        text_(std::move(text)),
        done_(std::move(done)) {
    poll_.Start(FROM_HERE, base::Milliseconds(50), this,
                &OmniboxQuery::Poll);
    give_up_.Start(FROM_HERE, base::Seconds(10), this, &OmniboxQuery::Start);
  }

  ~OmniboxQuery() override {
    if (controller_) {
      controller_->RemoveObserver(this);
    }
  }

  void OnResultChanged(AutocompleteController* controller,
                       bool default_match_changed) override {
    if (controller->done()) {
      Finish();
    }
  }

 private:
  void Poll() {
    if (!tab_) {
      return Finish();
    }
    InMemoryURLIndex* index =
        aerie_tab_model::GetInMemoryURLIndexForWebContents(tab_.get());
    ShortcutsBackend* shortcuts =
        aerie_tab_model::GetShortcutsBackendForWebContents(tab_.get());
    if ((index && !index->restored()) ||
        (shortcuts && !shortcuts->initialized())) {
      return;
    }
    Start();
  }

  void Start() {
    poll_.Stop();
    give_up_.Stop();
    if (started_ || !tab_) {
      return Finish();
    }
    started_ = true;
    controller_ = std::make_unique<AutocompleteController>(
        std::make_unique<ChromeAutocompleteProviderClient>(
            profile_,
            base::BindRepeating(
                [](base::WeakPtr<content::WebContents> tab) {
                  return tab.get();
                },
                tab_)),
        AutocompleteControllerConfig{
            .provider_types =
                static_cast<int>(AutocompleteProvider::Type::kHistoryQuick) |
                static_cast<int>(AutocompleteProvider::Type::kHistoryUrl) |
                static_cast<int>(AutocompleteProvider::Type::kShortcuts)});
    controller_->AddObserver(this);
    ChromeAutocompleteSchemeClassifier classifier(profile_);
    AutocompleteInput input(base::UTF8ToUTF16(text_),
                            metrics::OmniboxEventProto::OTHER, classifier);
    controller_->Start(input);
    if (controller_->done()) {
      Finish();
    }
  }

  void Finish() {
    if (finished_) {
      return;
    }
    finished_ = true;
    poll_.Stop();
    give_up_.Stop();
    std::vector<std::string> urls;
    if (controller_) {
      for (const AutocompleteMatch& match : controller_->result()) {
        urls.push_back(match.destination_url.spec());
      }
    }
    std::move(done_).Run(std::move(urls));
    // The controller may be in the middle of telling this object: end it after.
    base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                                  this);
  }

  raw_ptr<Profile> profile_;
  base::WeakPtr<content::WebContents> tab_;
  std::string text_;
  Done done_;
  std::unique_ptr<AutocompleteController> controller_;
  base::RepeatingTimer poll_;
  base::OneShotTimer give_up_;
  bool started_ = false;
  bool finished_ = false;
};

class WorkspaceTestHandler : public content::WebUIMessageHandler {
 public:
  WorkspaceTestHandler() = default;
  ~WorkspaceTestHandler() override = default;

  void RegisterMessages() override {
    Register("workspaceTest.open", &WorkspaceTestHandler::HandleOpen);
    Register("workspaceTest.list", &WorkspaceTestHandler::HandleList);
    Register("workspaceTest.move", &WorkspaceTestHandler::HandleMove);
    Register("workspaceTest.activate", &WorkspaceTestHandler::HandleActivate);
    Register("workspaceTest.close", &WorkspaceTestHandler::HandleClose);
    Register("workspaceTest.activateWorkspace",
             &WorkspaceTestHandler::HandleActivateWorkspace);
    Register("workspaceTest.openExternal",
             &WorkspaceTestHandler::HandleOpenExternal);
    Register("workspaceTest.setPermission",
             &WorkspaceTestHandler::HandleSetPermission);
    Register("workspaceTest.history", &WorkspaceTestHandler::HandleHistory);
    Register("workspaceTest.resolve", &WorkspaceTestHandler::HandleResolve);
    Register("workspaceTest.omnibox", &WorkspaceTestHandler::HandleOmnibox);
    Register("workspaceTest.dnsCache", &WorkspaceTestHandler::HandleDnsCache);
    Register("workspaceTest.setClientCertChoice",
             &WorkspaceTestHandler::HandleSetClientCertChoice);
    Register("workspaceTest.clientCertChoice",
             &WorkspaceTestHandler::HandleClientCertChoice);
    Register("workspaceTest.preloadState",
             &WorkspaceTestHandler::HandlePreloadState);
  }

 private:
  using Handler = void (WorkspaceTestHandler::*)(const base::ListValue&);
  void Register(const char* name, Handler handler) {
    web_ui()->RegisterMessageCallback(
        name, base::BindRepeating(handler, base::Unretained(this)));
  }

  BrowserWindowInterface* GetBrowser() {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_ui()->GetWebContents());
    return tab ? tab->GetBrowserWindowInterface() : nullptr;
  }

  aerie_tab_model::TabModelService* Service() {
    BrowserWindowInterface* browser = GetBrowser();
    return browser ? aerie_tab_model::TabModelServiceFactory::GetForProfile(
                         browser->GetProfile())
                   : nullptr;
  }

  void Reply(const base::ListValue& args, base::Value value) {
    AllowJavascript();
    ResolveJavascriptCallback(args[0], value);
  }

  void Fail(const base::ListValue& args, const char* why) {
    AllowJavascript();
    RejectJavascriptCallback(args[0], base::Value(why));
  }

  int IndexArg(const base::ListValue& args, size_t i, TabStripModel* strip) {
    if (args.size() <= i || !args[i].is_int()) {
      return -1;
    }
    const int index = args[i].GetInt();
    return (index >= 0 && index < strip->count()) ? index : -1;
  }

  // A Workspace id from the page: validated, and created as a test Workspace
  // when the page has not seen it. Empty when it is not a valid id.
  std::string WorkspaceArg(const base::ListValue& args, size_t i) {
    auto* service = Service();
    if (!service || args.size() <= i || !args[i].is_string()) {
      return std::string();
    }
    const std::string& id = args[i].GetString();
    return service->AddTestWorkspace(id) ? id : std::string();
  }

  void HandleOpen(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    if (!browser || args.size() != 4 || !args[1].is_string() ||
        !args[2].is_string() || !args[3].is_bool()) {
      return Fail(args, "bad open");
    }
    NavigateParams params(browser, GURL(args[1].GetString()),
                          ui::PAGE_TRANSITION_TYPED);
    params.disposition = args[3].GetBool()
                             ? WindowOpenDisposition::kNewBackgroundTab
                             : WindowOpenDisposition::kNewForegroundTab;
    if (!args[2].GetString().empty()) {
      const std::string workspace = WorkspaceArg(args, 2);
      if (workspace.empty()) {
        return Fail(args, "bad workspace");
      }
      params.storage_partition_config =
          AerieWorkspacePartition::ConfigFor(browser->GetProfile(), workspace);
    }
    Navigate(&params);
    base::DictValue result;
    result.Set("index", browser->GetTabStripModel()->GetIndexOfWebContents(
                            params.navigated_or_inserted_contents));
    Reply(args, base::Value(std::move(result)));
  }

  void HandleOpenExternal(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    if (!browser || args.size() != 2 || !args[1].is_string()) {
      return Fail(args, "bad openExternal");
    }
    // What a link from another app does: a new foreground tab, no source tab and
    // no Workspace asked for. The window's active Workspace takes it.
    NavigateParams params(browser, GURL(args[1].GetString()),
                          ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    Navigate(&params);
    Reply(args, base::Value(base::DictValue()));
  }

  void HandleList(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    auto* service = Service();
    if (!browser || !service) {
      return Fail(args, "no browser");
    }
    TabStripModel* strip = browser->GetTabStripModel();
    base::ListValue tabs;
    for (int i = 0; i < strip->count(); ++i) {
      content::WebContents* contents = strip->GetWebContentsAt(i);
      // The Workspace is the tab's own, from its Tab Model record.
      const aerie_tab_model::TabRecord* record = service->model()->GetTab(
          service->adapter()->RecordIdForTab(strip->GetTabAtIndex(i)));
      base::DictValue tab;
      tab.Set("index", i);
      tab.Set("targetId",
              content::DevToolsAgentHost::GetOrCreateFor(contents)->GetId());
      tab.Set("url", contents->GetLastCommittedURL().spec());
      tab.Set("title", contents->GetTitle());
      tab.Set("workspace", record ? record->workspace_id : std::string());
      const base::Process& process =
          contents->GetPrimaryMainFrame()->GetProcess()->GetProcess();
      if (process.IsValid()) {
        tab.Set("pid", static_cast<int>(process.Pid()));
      }
      tab.Set("active", strip->active_index() == i);
      tabs.Append(std::move(tab));
    }
    Reply(args, base::Value(std::move(tabs)));
  }

  void HandleMove(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    auto* service = Service();
    if (!browser || !service) {
      return Fail(args, "no browser");
    }
    TabStripModel* strip = browser->GetTabStripModel();
    const int index = IndexArg(args, 1, strip);
    const std::string workspace = WorkspaceArg(args, 2);
    if (index < 0 || args.size() != 3 || workspace.empty()) {
      return Fail(args, "bad move");
    }
    const std::string tab_id =
        service->adapter()->RecordIdForTab(strip->GetTabAtIndex(index));
    aerie_tab_model::BrowserWorkspaceTabs tabs(service, browser);
    if (tabs.tabs().MoveToWorkspace(tab_id, workspace).empty()) {
      return Fail(args, "move refused");
    }
    Reply(args, base::Value(base::DictValue()));
  }

  void HandleActivate(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    if (!browser) {
      return Fail(args, "no browser");
    }
    const int index = IndexArg(args, 1, browser->GetTabStripModel());
    if (index < 0) {
      return Fail(args, "bad activate");
    }
    const double ms = base::Time::Now().InMillisecondsFSinceUnixEpoch();
    browser->GetTabStripModel()->ActivateTabAt(index);
    base::DictValue result;
    result.Set("ms", ms);
    Reply(args, base::Value(std::move(result)));
  }

  void HandleClose(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    if (!browser) {
      return Fail(args, "no browser");
    }
    const int index = IndexArg(args, 1, browser->GetTabStripModel());
    if (index < 0) {
      return Fail(args, "bad close");
    }
    browser->GetTabStripModel()->CloseWebContentsAt(index,
                                                    TabCloseTypes::CLOSE_NONE);
    Reply(args, base::Value(base::DictValue()));
  }

  void HandleActivateWorkspace(const base::ListValue& args) {
    auto* service = Service();
    const std::string workspace = WorkspaceArg(args, 1);
    if (!service || workspace.empty() ||
        !service->ActivateTestWorkspace(workspace)) {
      return Fail(args, "bad workspace");
    }
    Reply(args, base::Value(base::DictValue()));
  }

  // A grant is made for one Workspace: it is written under that Workspace's
  // key, the way a prompt answered in a tab of the Workspace writes it (issue
  // #344, patches/workspaces/0017). History is per profile until its own issue
  // splits it by Workspace.
  void HandleSetPermission(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    if (!browser || args.size() != 5 || !args[1].is_string() ||
        !args[2].is_string() || !args[3].is_string() ||
        WorkspaceArg(args, 4).empty()) {
      return Fail(args, "bad setPermission");
    }
    ContentSettingsType type;
    const std::string& name = args[2].GetString();
    if (name == "notifications") {
      type = ContentSettingsType::NOTIFICATIONS;
    } else if (name == "geolocation") {
      type = ContentSettingsType::GEOLOCATION;
    } else if (name == "camera") {
      type = ContentSettingsType::MEDIASTREAM_CAMERA;
    } else if (name == "microphone") {
      type = ContentSettingsType::MEDIASTREAM_MIC;
    } else {
      return Fail(args, "unknown permission");
    }
    ContentSetting setting;
    const std::string& value = args[3].GetString();
    if (value == "allow") {
      setting = CONTENT_SETTING_ALLOW;
    } else if (value == "block") {
      setting = CONTENT_SETTING_BLOCK;
    } else if (value == "default") {
      setting = CONTENT_SETTING_DEFAULT;
    } else {
      return Fail(args, "unknown value");
    }
    const GURL origin(args[1].GetString());
    if (!origin.is_valid()) {
      return Fail(args, "bad origin");
    }
    std::optional<aerie_workspaces::WorkspaceId> workspace_id =
        aerie_workspaces::WorkspaceId::FromString(WorkspaceArg(args, 4));
    if (!workspace_id) {
      return Fail(args, "bad workspace");
    }
    const aerie_workspaces::WorkspacePermissionKey key(*workspace_id);
    HostContentSettingsMapFactory::GetForProfile(browser->GetProfile())
        ->SetContentSettingDefaultScope(key.Fold(origin), GURL(), type,
                                        setting);
    Reply(args, base::Value(base::DictValue()));
  }

  void HandleHistory(const base::ListValue& args) {
    // The history of that Workspace (issue #345). A Workspace that has not
    // visited a page has no service, and an empty history.
    BrowserWindowInterface* browser = GetBrowser();
    std::optional<aerie_workspaces::WorkspaceId> workspace =
        aerie_workspaces::WorkspaceId::FromString(WorkspaceArg(args, 1));
    if (!browser || !workspace) {
      return Fail(args, "bad history");
    }
    history::HistoryService* history =
        aerie_workspaces::WorkspaceHistoryServiceFactory::
            GetForWorkspaceIfExists(browser->GetProfile(), *workspace);
    if (!history) {
      AllowJavascript();
      ResolveJavascriptCallback(args[0], base::Value(base::ListValue()));
      return;
    }
    // The visit of a page the Bench has just opened is written on the
    // backend's own sequence: ask after what is queued there.
    history->FlushForTest(base::BindOnce(
        &WorkspaceTestHandler::QueryHistory, weak_factory_.GetWeakPtr(),
        args[0].Clone(), history->AsWeakPtr()));
  }

  void QueryHistory(base::Value callback_id,
                    base::WeakPtr<history::HistoryService> history) {
    if (!history) {
      return;
    }
    history::QueryOptions options;
    options.max_count = 500;
    history->QueryHistory(
        std::u16string(), options,
        base::BindOnce(&WorkspaceTestHandler::OnHistory,
                       weak_factory_.GetWeakPtr(), std::move(callback_id)),
        &tracker_);
  }

  void OnHistory(base::Value callback_id, history::QueryResults results) {
    base::ListValue urls;
    for (const history::URLResult& result : results) {
      urls.Append(result.url().spec());
    }
    AllowJavascript();
    ResolveJavascriptCallback(callback_id, base::Value(std::move(urls)));
  }

  void HandleOmnibox(const base::ListValue& args) {
    // What the omnibox of a window suggests for `text` while the newest tab of
    // that Workspace is the visible one (issue #346). A Workspace with no tab
    // has no omnibox to ask.
    BrowserWindowInterface* browser = GetBrowser();
    const std::string workspace = WorkspaceArg(args, 1);
    if (!browser || workspace.empty() || args.size() != 3 ||
        !args[2].is_string()) {
      return Fail(args, "bad omnibox");
    }
    content::WebContents* tab = nullptr;
    TabStripModel* strip = browser->GetTabStripModel();
    for (int i = strip->count() - 1; i >= 0 && !tab; --i) {
      content::WebContents* contents = strip->GetWebContentsAt(i);
      std::optional<std::string> id = AerieWorkspacePartition::WorkspaceIdOf(
          contents->GetSiteInstance()
              ->GetSecurityPrincipal()
              .GetStoragePartitionConfig());
      if (id && *id == workspace) {
        tab = contents;
      }
    }
    if (!tab) {
      return Reply(args, base::Value(base::ListValue()));
    }
    // Deletes itself after it has answered.
    new OmniboxQuery(browser->GetProfile(), tab, args[2].GetString(),
                     base::BindOnce(&WorkspaceTestHandler::OnOmnibox,
                                    weak_factory_.GetWeakPtr(),
                                    args[0].Clone()));
  }

  void OnOmnibox(base::Value callback_id, std::vector<std::string> urls) {
    base::ListValue list;
    for (const std::string& url : urls) {
      list.Append(url);
    }
    AllowJavascript();
    ResolveJavascriptCallback(callback_id, base::Value(std::move(list)));
  }

  // The network context of a Workspace's own storage partition, or null when
  // the Workspace argument at `i` is not usable.
  network::mojom::NetworkContext* NetworkContextOf(const base::ListValue& args,
                                                   size_t i) {
    BrowserWindowInterface* browser = GetBrowser();
    const std::string workspace = WorkspaceArg(args, i);
    if (!browser || workspace.empty()) {
      return nullptr;
    }
    Profile* profile = browser->GetProfile();
    auto config = AerieWorkspacePartition::ConfigFor(profile, workspace);
    if (!config) {
      return nullptr;
    }
    return profile->GetStoragePartition(*config, /*can_create=*/true)
        ->GetNetworkContext();
  }

  // Resolves a name through the Workspace's own resolver, as a page's request
  // would: a real lookup, so the answer is cached (or not) by that Workspace's
  // own host cache. Nothing is put in the cache by hand.
  void HandleResolve(const base::ListValue& args) {
    network::mojom::NetworkContext* context = NetworkContextOf(args, 1);
    if (!context || args.size() != 3 || !args[2].is_string()) {
      return Fail(args, "bad resolve");
    }
    context->CreateHostResolver(std::nullopt,
                                resolver_.BindNewPipeAndPassReceiver());
    mojo::PendingRemote<network::mojom::ResolveHostClient> client;
    // The answer needs no network context: only the resolver pipe, which this
    // handler owns and which closes with the context.
    new ResolveHostWaiter(
        base::BindOnce(&WorkspaceTestHandler::OnResolved,
                       weak_factory_.GetWeakPtr(), args[0].Clone()),
        client.InitWithNewPipeAndPassReceiver());
    resolver_->ResolveHost(
        network::mojom::HostResolverHost::NewHostPortPair(
            net::HostPortPair(args[2].GetString(), 80)),
        net::NetworkAnonymizationKey(), nullptr, std::move(client));
  }

  void OnResolved(base::Value callback_id, int net_error) {
    resolver_.reset();
    Done(std::move(callback_id));
  }

  void Done(base::Value callback_id) {
    AllowJavascript();
    ResolveJavascriptCallback(callback_id, base::Value(base::DictValue()));
  }

  void HandleDnsCache(const base::ListValue& args) {
    network::mojom::NetworkContext* context = NetworkContextOf(args, 1);
    if (!context || args.size() != 2) {
      return Fail(args, "bad dnsCache");
    }
    context->GetHostCacheHostsForTesting(
        base::BindOnce(&WorkspaceTestHandler::OnHosts,
                       weak_factory_.GetWeakPtr(), args[0].Clone()));
  }

  void OnHosts(base::Value callback_id, const std::vector<std::string>& hosts) {
    base::ListValue list;
    for (const std::string& host : hosts) {
      list.Append(host);
    }
    AllowJavascript();
    ResolveJavascriptCallback(callback_id, base::Value(std::move(list)));
  }

  // The context of the Workspace in args[1] and the server "host:port" of
  // args[2] and args[3], for the two client certificate calls. Null and no
  // server when an argument is not usable.
  network::mojom::NetworkContext* ClientCertArgs(const base::ListValue& args,
                                                 net::HostPortPair* server) {
    network::mojom::NetworkContext* context = NetworkContextOf(args, 1);
    if (!context || args.size() != 4 || !args[2].is_string() ||
        !args[3].is_int() || args[3].GetInt() <= 0 ||
        args[3].GetInt() > 65535) {
      return nullptr;
    }
    *server = net::HostPortPair(args[2].GetString(),
                                static_cast<uint16_t>(args[3].GetInt()));
    return context;
  }

  // The direct set: "continue without a client certificate" for the server, in
  // the Workspace's session. Used only where a real handshake cannot be made.
  void HandleSetClientCertChoice(const base::ListValue& args) {
    net::HostPortPair server;
    network::mojom::NetworkContext* context = ClientCertArgs(args, &server);
    if (!context) {
      return Fail(args, "bad setClientCertChoice");
    }
    context->RememberClientCertChoiceForTesting(
        server, base::BindOnce(&WorkspaceTestHandler::Done,
                               weak_factory_.GetWeakPtr(), args[0].Clone()));
  }

  void HandleClientCertChoice(const base::ListValue& args) {
    net::HostPortPair server;
    network::mojom::NetworkContext* context = ClientCertArgs(args, &server);
    if (!context) {
      return Fail(args, "bad clientCertChoice");
    }
    context->HasClientCertChoiceForTesting(
        server, base::BindOnce(&WorkspaceTestHandler::OnClientCertChoice,
                               weak_factory_.GetWeakPtr(), args[0].Clone()));
  }

  void OnClientCertChoice(base::Value callback_id, bool found) {
    AllowJavascript();
    ResolveJavascriptCallback(callback_id, base::Value(found));
  }

  // Gap G5: whether preloading (link prefetch, DNS prefetch, preconnect,
  // prerender) is on for the profile, and whether the loading predictor may
  // preconnect (the loading predictor always uses the default partition).
  void HandlePreloadState(const base::ListValue& args) {
    BrowserWindowInterface* browser = GetBrowser();
    if (!browser) {
      return Fail(args, "no window");
    }
    Profile* profile = browser->GetProfile();
    base::DictValue state;
    state.Set("preloading",
              prefetch::IsSomePreloadingEnabled(*profile->GetPrefs()) ==
                  content::PreloadingEligibility::kEligible);
    state.Set("preconnect_allowed", predictors::IsPreconnectAllowed(profile));
    AllowJavascript();
    ResolveJavascriptCallback(args[0], base::Value(std::move(state)));
  }

  mojo::Remote<network::mojom::HostResolver> resolver_;
  base::CancelableTaskTracker tracker_;
  base::WeakPtrFactory<WorkspaceTestHandler> weak_factory_{this};
};

}  // namespace

bool WorkspaceTestUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  return base::CommandLine::ForCurrentProcess()->HasSwitch(
      aerie_tab_model::TabModelService::kTestWorkspacesSwitch);
}

WorkspaceTestUI::WorkspaceTestUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kWorkspaceTestHost);
  source->SetRequestFilter(
      base::BindRepeating([](const std::string& path) { return true; }),
      base::BindRepeating(
          [](const std::string& path,
             content::WebUIDataSource::GotDataCallback callback) {
            const bool js = path == "workspace_test.js";
            std::move(callback).Run(
                base::MakeRefCounted<base::RefCountedString>(
                    std::string(js ? kJs : kHtml)));
          }));
  web_ui->AddMessageHandler(std::make_unique<WorkspaceTestHandler>());
}

WorkspaceTestUI::~WorkspaceTestUI() = default;

}  // namespace aerie_workspaces
