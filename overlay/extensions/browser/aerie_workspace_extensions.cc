// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "extensions/browser/aerie_workspace_extensions.h"

#include "base/values.h"
#include "components/aerie_workspaces/extension_policy.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/manifest.h"

namespace extensions::aerie_workspaces_access {

namespace {

// The key in the extension's dictionary in the "extensions.settings" pref.
constexpr char kPrefAllowedInAllWorkspaces[] = "aerie_allow_in_all_workspaces";

aerie_workspaces::ExtensionWorkspaceFacts FactsFor(
    const Extension& extension,
    const ExtensionPrefs& prefs) {
  return {
      .is_component = Manifest::IsComponentLocation(extension.location()),
      .allowed_in_all_workspaces =
          IsAllowedInAllWorkspaces(prefs, extension.id()),
  };
}

}  // namespace

bool IsAllowedInAllWorkspaces(const ExtensionPrefs& prefs,
                              const ExtensionId& extension_id) {
  bool allowed = false;
  return prefs.ReadPrefAsBoolean(extension_id, kPrefAllowedInAllWorkspaces,
                                 &allowed) &&
         allowed;
}

void SetAllowedInAllWorkspaces(ExtensionPrefs& prefs,
                               const ExtensionId& extension_id,
                               bool allowed) {
  // Off is the absence of the key, so that an extension that was never allowed
  // and one that was allowed and then denied look the same.
  prefs.UpdateExtensionPref(
      extension_id, kPrefAllowedInAllWorkspaces,
      allowed ? std::optional<base::Value>(base::Value(true)) : std::nullopt);
}

std::optional<std::string> WorkspaceOfProcess(
    content::RenderProcessHost* process) {
  if (!process) {
    return std::nullopt;
  }
  return aerie_workspaces::WorkspaceOfPartition(
      process->GetStoragePartition()->GetConfig());
}

std::optional<std::string> WorkspaceOfWebContents(
    content::WebContents* contents) {
  if (!contents) {
    return std::nullopt;
  }
  return aerie_workspaces::WorkspaceOfPartition(
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig());
}

bool ExtensionMayRunInWorkspace(const Extension& extension,
                                content::BrowserContext* context,
                                const std::optional<std::string>& workspace) {
  if (!workspace) {
    return true;
  }
  ExtensionPrefs* prefs = ExtensionPrefs::Get(context);
  if (!prefs) {
    // No prefs, so no setting that could allow it: fail closed.
    return aerie_workspaces::ExtensionMayRunInWorkspace(
        {.is_component = Manifest::IsComponentLocation(extension.location())},
        workspace);
  }
  return aerie_workspaces::ExtensionMayRunInWorkspace(
      FactsFor(extension, *prefs), workspace);
}

bool ExtensionMayRunInWorkspace(const ExtensionId& extension_id,
                                content::BrowserContext* context,
                                const std::optional<std::string>& workspace) {
  if (!workspace) {
    return true;
  }
  ExtensionRegistry* registry = ExtensionRegistry::Get(context);
  const Extension* extension =
      registry ? registry->enabled_extensions().GetByID(extension_id)
               : nullptr;
  return extension &&
         ExtensionMayRunInWorkspace(*extension, context, workspace);
}

bool ExtensionMayRunInProcess(const Extension& extension,
                              content::RenderProcessHost* process) {
  return ExtensionMayRunInWorkspace(extension, process->GetBrowserContext(),
                                    WorkspaceOfProcess(process));
}

}  // namespace extensions::aerie_workspaces_access
