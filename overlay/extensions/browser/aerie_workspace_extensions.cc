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
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/manifest.h"

namespace extensions::aerie_workspaces_access {

namespace {

// The key in the extension's dictionary in the "extensions.settings" pref.
constexpr char kPrefAllowedInAllWorkspaces[] = "aerie_allow_in_all_workspaces";

// The key of a closed tab's extra data that holds its Workspace id: the same
// string as kSessionWorkspaceIdKey of
// chrome/browser/aerie_tab_model/session_record_id_hook.h, which this code may
// not include (a test pins that the two are equal).
constexpr char kClosedTabWorkspaceKey[] = "aerie.tab_workspace_id";

HomeWorkspaceProvider g_home_workspace_provider = nullptr;

// The one place the facts are built. No extension, or no prefs, gives the facts
// of an extension that was never allowed.
aerie_workspaces::ExtensionWorkspaceFacts FactsFor(
    const Extension* extension,
    content::BrowserContext* context) {
  aerie_workspaces::ExtensionWorkspaceFacts facts;
  if (g_home_workspace_provider) {
    facts.home_workspace_id = g_home_workspace_provider(context);
  }
  if (!extension) {
    return facts;
  }
  facts.is_component = Manifest::IsComponentLocation(extension->location());
  if (const ExtensionPrefs* prefs = ExtensionPrefs::Get(context)) {
    facts.allowed_in_all_workspaces =
        IsAllowedInAllWorkspaces(*prefs, extension->id());
  }
  return facts;
}

}  // namespace

void SetHomeWorkspaceProvider(HomeWorkspaceProvider provider) {
  g_home_workspace_provider = provider;
}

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

aerie_workspaces::WorkspaceScope WorkspaceOfProcess(
    content::RenderProcessHost* process) {
  const content::StoragePartitionConfig* partition =
      process ? &process->GetStoragePartition()->GetConfig() : nullptr;
  return aerie_workspaces::WorkspaceScopeOfSource(
      /*browser_initiated=*/false, partition);
}

aerie_workspaces::WorkspaceScope WorkspaceOfProcessId(
    content::ChildProcessId process_id) {
  if (process_id.is_null()) {
    return aerie_workspaces::WorkspaceScopeOfSource(
        /*browser_initiated=*/true, nullptr);
  }
  return WorkspaceOfProcess(content::RenderProcessHost::FromID(process_id));
}

aerie_workspaces::WorkspaceScope WorkspaceOfWebContents(
    content::WebContents* contents) {
  if (!contents) {
    return aerie_workspaces::WorkspaceScope::Unknown();
  }
  const content::StoragePartitionConfig config =
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig();
  return aerie_workspaces::WorkspaceScopeOfSource(
      /*browser_initiated=*/false, &config);
}

aerie_workspaces::WorkspaceScope WorkspaceOfClosedTab(
    const std::map<std::string, std::string>& extra_data) {
  const auto it = extra_data.find(kClosedTabWorkspaceKey);
  if (it == extra_data.end() || it->second.empty()) {
    return aerie_workspaces::WorkspaceScope::Unknown();
  }
  return aerie_workspaces::WorkspaceScope::InWorkspace(it->second);
}

bool ExtensionMayRunInWorkspace(
    const Extension* extension,
    content::BrowserContext* context,
    const aerie_workspaces::WorkspaceScope& scope) {
  return aerie_workspaces::ExtensionMayRunInWorkspace(
      FactsFor(extension, context), scope);
}

bool ExtensionMayRunInWorkspace(
    const ExtensionId& extension_id,
    content::BrowserContext* context,
    const aerie_workspaces::WorkspaceScope& scope) {
  ExtensionRegistry* registry = ExtensionRegistry::Get(context);
  return ExtensionMayRunInWorkspace(
      registry ? registry->enabled_extensions().GetByID(extension_id)
               : nullptr,
      context, scope);
}

bool ExtensionMayRunInProcess(const Extension& extension,
                              content::RenderProcessHost* process) {
  return ExtensionMayRunInWorkspace(&extension, process->GetBrowserContext(),
                                    WorkspaceOfProcess(process));
}

}  // namespace extensions::aerie_workspaces_access
