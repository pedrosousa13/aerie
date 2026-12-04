// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_AERIE_WORKSPACE_TEST_AERIE_WORKSPACE_TEST_UI_H_
#define CHROME_BROWSER_UI_WEBUI_AERIE_WORKSPACE_TEST_AERIE_WORKSPACE_TEST_UI_H_

#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"
#include "content/public/common/url_constants.h"

namespace aerie_workspaces {

inline constexpr char kWorkspaceTestHost[] = "workspace-test";

class WorkspaceTestUI;

// chrome://workspace-test (issue #343, ADR 0006 constraint 8): the page the
// Bench and the browser tests drive over CDP. Test builds only: it is built when
// the GN arg aerie_test_workspaces is true (`./aerie build` sets it; an official
// build, AERIE_OFFICIAL_BUILD=1, does not), and it is served only when the
// browser was started with --aerie-test-workspaces. A web page cannot load it.
class WorkspaceTestUIConfig
    : public content::DefaultWebUIConfig<WorkspaceTestUI> {
 public:
  WorkspaceTestUIConfig()
      : DefaultWebUIConfig(content::kChromeUIScheme, kWorkspaceTestHost) {}
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

// chrome.send("workspaceTest.<name>", [callbackId, ...args]), answered with
// cr.webUIResponse(callbackId, true, result). A Workspace id is a string; a tab
// is named by its index in the window's tab strip.
//
//   open [url, workspaceId, background]    -> {index}   ("" = the usual choice)
//   list []                                -> [{index, targetId, url, title,
//                                               workspace, pid, active}]
//   move [index, workspaceId]              -> {}   (a new tab, the old one closed)
//   activate [index]                       -> {ms}
//   close [index]                          -> {}
//   activateWorkspace [workspaceId]        -> {}
//   openExternal [url]                     -> {}   (what a link from another app does)
//   setPermission [origin, name, value, workspaceId] -> {}
//   history [workspaceId]                  -> [url]
//   resolve [workspaceId, host]            -> {}   (also puts the name in the host cache)
//   dnsCache [workspaceId]                 -> [host]
//   setClientCertChoice [workspaceId, host, label] -> {}
//   clientCertChoice [workspaceId, host]   -> "remembered" | null
//   preloadState []                        -> {preloading, loading_predictor}
// A Workspace id the page has not seen is created as a test Workspace first.
// The host cache and the client certificate choice are read and written
// through test calls of the Workspace's network context (patch
// workspaces/0036).
class WorkspaceTestUI : public content::WebUIController {
 public:
  explicit WorkspaceTestUI(content::WebUI* web_ui);
  ~WorkspaceTestUI() override;
  WorkspaceTestUI(const WorkspaceTestUI&) = delete;
  WorkspaceTestUI& operator=(const WorkspaceTestUI&) = delete;
};

}  // namespace aerie_workspaces

#endif  // CHROME_BROWSER_UI_WEBUI_AERIE_WORKSPACE_TEST_AERIE_WORKSPACE_TEST_UI_H_
