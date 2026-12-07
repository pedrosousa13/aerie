// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef EXTENSIONS_BROWSER_AERIE_WORKSPACE_EXTENSIONS_H_
#define EXTENSIONS_BROWSER_AERIE_WORKSPACE_EXTENSIONS_H_

#include <map>
#include <string>

#include "components/aerie_workspaces/extension_policy.h"
#include "content/public/common/child_process_id.h"
#include "extensions/common/extension_id.h"

namespace content {
class BrowserContext;
class RenderProcessHost;
class WebContents;
}  // namespace content

namespace extensions {

class Extension;
class ExtensionPrefs;

// Which extensions run in a Workspace (issue #347, ADR 0006 decision D3, threat
// model M-D1). One profile has one extension set, so by default an extension
// could read every Workspace. Instead an extension runs only in tabs with no
// Workspace until the user turns on "Allow in all Workspaces" for it on
// chrome://extensions. The decision itself is in
// //components/aerie_workspaces:extension_policy; this is the part that knows
// extensions.
namespace aerie_workspaces_access {

// The error of an API call that an extension made for a Workspace tab it may
// not run in (chrome.debugger, tabs.captureVisibleTab).
inline constexpr char kNotAllowedInWorkspaceError[] =
    "This extension is not allowed in all Workspaces.";

// Where the extensions code asks which Workspace is the home Workspace of a
// profile (TabModel::home_workspace().id). The Tab Model service registers it
// once, at startup; the extensions code does not depend on the Tab Model. With
// none registered, or an empty answer, no Workspace is home and the policy
// fails closed for every Workspace.
using HomeWorkspaceProvider = std::string (*)(content::BrowserContext*);
void SetHomeWorkspaceProvider(HomeWorkspaceProvider provider);

// The user's setting. Off for an extension that has no explicit allow, so for
// every extension that was installed before the setting existed. Stored as one
// more key of the extension's ExtensionPrefs dictionary.
bool IsAllowedInAllWorkspaces(const ExtensionPrefs& prefs,
                              const ExtensionId& extension_id);

// Writes the setting. Only the chrome://extensions page handler calls this, in
// answer to a click in the page (developer_private
// updateExtensionConfiguration); the caller reloads the extension so that every
// renderer process learns the new answer.
void SetAllowedInAllWorkspaces(ExtensionPrefs& prefs,
                               const ExtensionId& extension_id,
                               bool allowed);

// The scope of a renderer process: a renderer process serves one storage
// partition. A null process is Unknown, never "no Workspace".
aerie_workspaces::WorkspaceScope WorkspaceOfProcess(
    content::RenderProcessHost* process);

// The scope of the process with id `process_id`. The null id (a request the
// browser made itself, with no renderer behind it) is no Workspace; an id with
// no process (it exited) is Unknown.
aerie_workspaces::WorkspaceScope WorkspaceOfProcessId(
    content::ChildProcessId process_id);

// The scope of a tab. A null tab (a frame tree node that is gone) is Unknown;
// so is a guest, whose partition is not a Workspace's.
aerie_workspaces::WorkspaceScope WorkspaceOfWebContents(
    content::WebContents* contents);

// The scope of a closed tab, from the extra data that its tab restore entry
// kept (patches/workspaces/0006: the Workspace id of the tab's Tab Model
// record, under the key "aerie.tab_workspace_id" of
// chrome/browser/aerie_tab_model/session_record_id_hook.h). The storage
// partition is gone with the tab, so this is all there is to go on. No saved
// id (a tab from an older session, or one that had no record) is Unknown, not
// "no Workspace": fail closed. A tab of another device, which has no extra
// data, is Unknown too.
aerie_workspaces::WorkspaceScope WorkspaceOfClosedTab(
    const std::map<std::string, std::string>& extra_data);

// ExtensionMayRunInWorkspace of the policy component, for `extension` of
// `context`, with the setting read from the extension's prefs. A null
// `extension` (one that is not enabled) has no setting, so it is allowed only
// where every extension is.
bool ExtensionMayRunInWorkspace(
    const Extension* extension,
    content::BrowserContext* context,
    const aerie_workspaces::WorkspaceScope& scope);

// The same for the extension of `extension_id` that is enabled in `context`.
bool ExtensionMayRunInWorkspace(
    const ExtensionId& extension_id,
    content::BrowserContext* context,
    const aerie_workspaces::WorkspaceScope& scope);

// May `extension` be loaded into `process`, so that its content scripts run
// there? (patches/workspaces/0009.) A renderer process that does not know an
// extension runs none of its content scripts and cannot be asked to inject one.
bool ExtensionMayRunInProcess(const Extension& extension,
                              content::RenderProcessHost* process);

}  // namespace aerie_workspaces_access
}  // namespace extensions

#endif  // EXTENSIONS_BROWSER_AERIE_WORKSPACE_EXTENSIONS_H_
