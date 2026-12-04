// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_HOOK_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_HOOK_H_

#include <memory>

#include "components/keyed_service/core/service_access_type.h"

class GURL;
class Profile;

namespace content {
class WebContents;
}

namespace favicon {
class CoreFaviconService;
class FaviconService;
}

namespace history {
class HistoryService;
class TopSites;
class WebContentsTopSitesObserver;
}

class InMemoryURLIndex;
class ShortcutsBackend;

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

// The consumers of history that act for the visible tab or the omnibox (issue
// #346, ADR 0006 gap G8). Each one answers for `web_contents` as
// GetHistoryForWebContents does, with one difference that is the point of the
// issue: none of them ever makes a Workspace's history service or consumers. A
// tab of a Workspace that has no history service yet has no omnibox index, no
// shortcuts, no favicons and no Top Sites, and gets null here; it is never
// handed the profile's in their place, because the profile's history is the
// history of the tabs with no Workspace.
//   - a tab of a Workspace with a history service: the consumers of that
//     Workspace;
//   - a tab with no Workspace, and a tab whose Workspace cannot be told: the
//     profile's own;
//   - a tab of a Workspace that keeps nothing on disk, an off-the-record
//     profile, and no tab at all (null `web_contents`): null. A caller with no
//     tab chooses its own fallback (the extension API uses the profile's
//     history; see patches/workspaces/0029).
history::HistoryService* GetExistingHistoryForWebContents(
    content::WebContents* web_contents,
    ServiceAccessType access);
InMemoryURLIndex* GetInMemoryURLIndexForWebContents(
    content::WebContents* web_contents);
ShortcutsBackend* GetShortcutsBackendForWebContents(
    content::WebContents* web_contents);
history::TopSites* GetTopSitesForWebContents(
    content::WebContents* web_contents);
favicon::FaviconService* GetFaviconServiceForWebContents(
    content::WebContents* web_contents);

// A favicon service for the tab itself, which a favicon driver keeps for the
// life of the tab. It does not name a service: it asks for the favicon service
// of the tab (GetFaviconServiceForWebContents) on every call, so a tab that
// opens before its Workspace has a history uses the Workspace's service as soon
// as there is one; before that it answers "no icon" and saves nothing. Owned by
// the tab. Null for a tab that is in no Workspace partition (and one in an
// off-the-record profile): that tab's driver keeps the service it always had.
// The observer that tells Top Sites about the commits of the tab: it tells the
// Top Sites of the tab's own Workspace (GetTopSitesForWebContents), never the
// profile's for a Workspace tab. For the tab's lifetime (issue #346).
std::unique_ptr<history::WebContentsTopSitesObserver> MakeTopSitesObserver(
    content::WebContents* web_contents);

// The history, and the Top Sites, that an extension call with no tab acts on (a
// background page, a service worker, a popup): the home Workspace's, never the
// profile's own (issue #346). Null when the profile is off the record, has no
// Tab Model, or its home Workspace has no history yet; callers treat null as
// "no history" (an empty answer).
history::HistoryService* GetHistoryForCallWithoutTab(Profile* profile,
                                                     ServiceAccessType access);
history::TopSites* GetTopSitesForCallWithoutTab(Profile* profile);

favicon::CoreFaviconService* GetFaviconServiceForTab(
    content::WebContents* web_contents);

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_WORKSPACE_HISTORY_HOOK_H_
