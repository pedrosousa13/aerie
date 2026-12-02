// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_TAB_MODEL_SESSION_RECORD_ID_HOOK_H_
#define CHROME_BROWSER_AERIE_TAB_MODEL_SESSION_RECORD_ID_HOOK_H_

#include <map>
#include <string>

#include "base/memory/scoped_refptr.h"

class BrowserWindowInterface;
class GURL;

namespace content {
class SiteInstance;
class WebContents;
}  // namespace content

namespace aerie_tab_model {

// The three calls that connect Chromium's session file to the Tab Model (issue
// #223). A Today tab's record id is saved with the tab as tab "extra data" under
// this key (the same per-tab key and value map that session restore already
// reads, see sessions::SessionTab::extra_data). This header has no Chromium
// dependencies, so that //chrome/browser/sessions and //chrome/browser/ui can
// include it without a cycle; the definitions are in session_record_id_hook.cc.
inline constexpr char kSessionRecordIdKey[] = "aerie.tab_record_id";
// The Workspace of a tab, saved next to its record id in the same per-tab extra
// data, for session restore and "Reopen closed tab" (issue #343, ADR 0006
// constraint 4: Chromium's session format loses the storage partition). The
// value comes from the Tab Model's record of the tab, never from its
// WebContents. On restore it is untrusted: it is validated as a Workspace id,
// and the Workspace must exist.
inline constexpr char kSessionWorkspaceIdKey[] = "aerie.tab_workspace_id";

// Called by chrome::AddRestoredTab (patches/sidebar/0040) with the extra data of
// the tab it creates, before the tab goes into its strip. When the data carries
// a valid record id, the id is kept on `contents` until TabStripAdapter reads
// it when the tab is inserted. A missing or malformed value is ignored.
void StashRestoredRecordId(content::WebContents* contents,
                           const std::map<std::string, std::string>& extra_data);

// Reads what StashRestoredRecordId kept on `contents` and forgets it. An empty
// string when there is none. TabStripAdapter calls this when it sees the tab.
std::string TakeRestoredRecordId(content::WebContents* contents);

// Called by SessionService::BuildCommandsForTab (patches/sidebar/0039) when the
// session is rebuilt. The record id to save for `contents`, or an empty string
// when it has none to save (a tab with no record, or a record that is not in
// Today).
std::string RecordIdToSave(content::WebContents* contents);

// Called by SessionService::BuildCommandsForTab and
// BrowserLiveTabContext::GetExtraDataForTab (patches/workspaces/0005 and 0006).
// The Workspace id to save for `contents`: the `workspace_id` of its Tab Model
// record, or an empty string when it has no record.
std::string WorkspaceIdToSave(content::WebContents* contents);

// Called by chrome::AddRestoredTab's CreateRestoredTab (patches/workspaces/0007)
// before it makes the WebContents of a restored tab. Returns the SiteInstance
// that puts the tab in the storage partition of its Workspace, or null when the
// window has no Workspaces (an off-the-record, popup or app window). `url` is
// the page the tab shows. A tab with no saved Workspace belongs to the active
// one. A tab whose saved Workspace is invalid or does not exist any more sets
// `*blank`: it is made in the active Workspace's partition at about:blank, and
// the caller must not restore its pages. A tab is never made in the default
// partition.
scoped_refptr<content::SiteInstance> SiteInstanceForRestoredTab(
    BrowserWindowInterface* browser,
    const std::map<std::string, std::string>& extra_data,
    const GURL& url,
    bool* blank);

}  // namespace aerie_tab_model

#endif  // CHROME_BROWSER_AERIE_TAB_MODEL_SESSION_RECORD_ID_HOOK_H_
