// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef EXTENSIONS_BROWSER_AERIE_WORKSPACE_EXTENSIONS_H_
#define EXTENSIONS_BROWSER_AERIE_WORKSPACE_EXTENSIONS_H_

#include <optional>
#include <string>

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

// The Workspace of a renderer process: nullopt for a process of the default
// partition. A renderer process serves one storage partition.
std::optional<std::string> WorkspaceOfProcess(
    content::RenderProcessHost* process);

// The Workspace of a tab: nullopt for a tab of the default partition.
std::optional<std::string> WorkspaceOfWebContents(
    content::WebContents* contents);

// ExtensionMayRunInWorkspace of the policy component, for `extension` of
// `context`, with the setting read from the extension's prefs.
bool ExtensionMayRunInWorkspace(const Extension& extension,
                                content::BrowserContext* context,
                                const std::optional<std::string>& workspace);

// The same for the extension of `extension_id` that is enabled in `context`; an
// id that is not enabled is not allowed in a Workspace.
bool ExtensionMayRunInWorkspace(const ExtensionId& extension_id,
                                content::BrowserContext* context,
                                const std::optional<std::string>& workspace);

// May `extension` be loaded into `process`, so that its content scripts run
// there? (patches/workspaces/0009.) A renderer process that does not know an
// extension runs none of its content scripts and cannot be asked to inject one.
bool ExtensionMayRunInProcess(const Extension& extension,
                              content::RenderProcessHost* process);

}  // namespace aerie_workspaces_access
}  // namespace extensions

#endif  // EXTENSIONS_BROWSER_AERIE_WORKSPACE_EXTENSIONS_H_
