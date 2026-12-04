// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_HOOK_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_HOOK_H_

#include "components/keyed_service/core/service_access_type.h"

class GURL;

namespace content {
class WebContents;
}

namespace history {
class HistoryService;
}

namespace aerie_tab_model {

// The history that the visits of `web_contents` go into (issue #345, ADR 0006
// gap G8, decision D1). Called by the page-visit recorder
// (patches/workspaces/0020) and by the visited-link navigation throttle
// (patches/workspaces/0021). The history is:
//   - a tab of a Workspace: the HistoryService of that Workspace, made on the
//     first call that names a page that history keeps (Chrome's rule,
//     CanAddURLToHistory), so that a Workspace that only shows the new tab
//     page or an internal page pays for no service. A call about any other
//     page gets the service if there is one, and else null;
//   - a tab with no Workspace, and a tab whose Workspace cannot be told (its
//     partition names no valid Workspace id): the profile's HistoryService. A
//     caller that cannot tell may only mix into the no-Workspace history,
//     never into another Workspace's;
//   - a tab of a Workspace that keeps nothing on disk (the Private Workspace),
//     an off-the-record profile, and a profile that saves no history (for
//     `access` other than EXPLICIT_ACCESS): none, null.
//
// This header has no dependencies of its own, so that //chrome/browser/history
// and //chrome/browser can include it without a cycle; the definition is in
// workspace_history_hook.cc.
history::HistoryService* GetHistoryForWebContents(
    content::WebContents* web_contents,
    ServiceAccessType access);

// The same for a navigation of `web_contents` to `url`, which has not
// committed yet, but it never makes a service: a navigation that starts (and
// may never commit) is not a visit. For a Workspace with no service yet the
// answer is null, as there is no table to take a salt from; the first visit
// makes the service, and the writer sends the salt then.
history::HistoryService* GetHistoryForNavigation(
    content::WebContents* web_contents,
    ServiceAccessType access,
    const GURL& url);

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_HOOK_H_
