// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/extension_policy.h"

#include <optional>
#include <string>

#include "components/aerie_workspaces/workspace_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

// The id of the home Workspace in these tests.
constexpr char kHome[] = "personal";

const ExtensionWorkspaceFacts kNewInstall = {.home_workspace_id = kHome};
// An extension id that is not in the registry (not installed, or not enabled)
// has no setting and is not a component, so it has the facts of a new install:
// that is what FactsFor of aerie_workspace_extensions.cc builds for a null
// extension.
const ExtensionWorkspaceFacts kNotInRegistry = {.home_workspace_id = kHome};
const ExtensionWorkspaceFacts kAllowed = {.allowed_in_all_workspaces = true,
                                          .home_workspace_id = kHome};
const ExtensionWorkspaceFacts kComponent = {.is_component = true,
                                            .home_workspace_id = kHome};
// No Tab Model to ask: no Workspace is home.
const ExtensionWorkspaceFacts kNoTabModel = {};
const ExtensionWorkspaceFacts kAllowedNoTabModel = {
    .allowed_in_all_workspaces = true};

const WorkspaceScope kNone = WorkspaceScope::NoWorkspace();
const WorkspaceScope kUnknown = WorkspaceScope::Unknown();

WorkspaceScope In(const std::string& id) {
  return WorkspaceScope::InWorkspace(id);
}

// The policy table. One row per (extension, scope) pair. The rule, in plain
// words:
//   - A component extension runs everywhere.
//   - Any other extension runs in a tab with no Workspace and in the home
//     Workspace, with no setting.
//   - In any other Workspace it runs only when the user allowed it in all
//     Workspaces.
//   - An unknown scope, an invalid Workspace id and a missing Tab Model (so no
//     home Workspace) never allow anything but a component extension or a tab
//     with no Workspace.
// To change the default policy (for example to grandfather an extension),
// change ExtensionMayRunInWorkspace and this table together.
struct PolicyRow {
  const char* name;
  ExtensionWorkspaceFacts extension;
  WorkspaceScope scope;
  bool allowed;
};

const PolicyRow kPolicyRows[] = {
    {"new install, no Workspace", kNewInstall, kNone, true},
    {"allowed, no Workspace", kAllowed, kNone, true},
    {"component, no Workspace", kComponent, kNone, true},
    // The home Workspace allows every extension, with no setting.
    {"new install, home", kNewInstall, In(kHome), true},
    {"allowed, home", kAllowed, In(kHome), true},
    {"component, home", kComponent, In(kHome), true},
    // Any other Workspace needs the setting.
    {"new install, other Workspace", kNewInstall, In("work"), false},
    {"new install, third Workspace", kNewInstall, In("ws-b"), false},
    {"allowed, other Workspace", kAllowed, In("work"), true},
    {"allowed, third Workspace", kAllowed, In("ws-b"), true},
    {"component, other Workspace", kComponent, In("work"), true},
    // Fail closed: a lookup that found nothing is not "no Workspace".
    {"new install, unknown", kNewInstall, kUnknown, false},
    {"allowed, unknown", kAllowed, kUnknown, false},
    {"component, unknown", kComponent, kUnknown, true},
    // An extension that is not in the registry has no setting: denied in any
    // Workspace but the home one, like a new install, and unknown denies.
    {"not in the registry, other Workspace", kNotInRegistry, In("work"), false},
    {"not in the registry, third Workspace", kNotInRegistry, In("ws-b"), false},
    {"not in the registry, home", kNotInRegistry, In(kHome), true},
    {"not in the registry, no Workspace", kNotInRegistry, kNone, true},
    {"not in the registry, unknown", kNotInRegistry, kUnknown, false},
    // Fail closed: with no Tab Model no Workspace is home.
    {"no Tab Model, home id", kNoTabModel, In(kHome), false},
    {"no Tab Model, other Workspace", kNoTabModel, In("work"), false},
    {"no Tab Model, allowed", kAllowedNoTabModel, In("work"), true},
    {"no Tab Model, no Workspace", kNoTabModel, kNone, true},
};

TEST(AerieExtensionPolicyTest, ThePolicyTable) {
  for (const PolicyRow& row : kPolicyRows) {
    EXPECT_EQ(ExtensionMayRunInWorkspace(row.extension, row.scope),
              row.allowed)
        << row.name;
  }
}

TEST(AerieExtensionPolicyTest, AnInvalidWorkspaceIsDeniedEvenWithTheSettingOn) {
  // Fail closed: a partition that claims to be a Workspace but whose name is
  // not an id is not trusted.
  for (const std::string bad : {"", "..", "a/b", "Ab", "a.b"}) {
    EXPECT_FALSE(ExtensionMayRunInWorkspace(kNewInstall, In(bad))) << bad;
    EXPECT_FALSE(ExtensionMayRunInWorkspace(kAllowed, In(bad))) << bad;
    EXPECT_TRUE(ExtensionMayRunInWorkspace(kComponent, In(bad))) << bad;
    // Not even when the Tab Model claims that invalid id as its home.
    ExtensionWorkspaceFacts home_is_bad = {.home_workspace_id = bad};
    EXPECT_FALSE(ExtensionMayRunInWorkspace(home_is_bad, In(bad))) << bad;
  }
}

class WorkspaceScopeOfPartitionTest : public testing::Test {
 protected:
  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext context_;
};

TEST_F(WorkspaceScopeOfPartitionTest, TheDefaultPartitionHasNoWorkspace) {
  EXPECT_EQ(WorkspaceScopeOfPartition(
                content::StoragePartitionConfig::CreateDefault(&context_)),
            kNone);
}

TEST_F(WorkspaceScopeOfPartitionTest, AWorkspacePartitionNamesItsWorkspace) {
  auto config = AerieWorkspacePartition::ConfigFor(&context_, "work");
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(WorkspaceScopeOfPartition(*config), In("work"));
}

TEST_F(WorkspaceScopeOfPartitionTest, AnotherKindOfPartitionIsUnknown) {
  EXPECT_EQ(WorkspaceScopeOfPartition(content::StoragePartitionConfig::Create(
                &context_, "guestdomain", "work", /*in_memory=*/false)),
            kUnknown);
}

TEST_F(WorkspaceScopeOfPartitionTest,
       AWorkspaceDomainWithABadNameIsStillAWorkspace) {
  // Not "no Workspace": that would allow everything.
  const WorkspaceScope scope =
      WorkspaceScopeOfPartition(content::StoragePartitionConfig::Create(
          &context_, "aerieworkspace", "Bad Name", /*in_memory=*/false));
  EXPECT_FALSE(scope.is_no_workspace());
  EXPECT_FALSE(scope.is_unknown());
  EXPECT_FALSE(ExtensionMayRunInWorkspace(kAllowed, scope));
}

// The mapping of a lookup that may have failed.
TEST_F(WorkspaceScopeOfPartitionTest, AFailedLookupIsUnknown) {
  EXPECT_EQ(WorkspaceScopeOfSource(/*browser_initiated=*/false, nullptr),
            kUnknown);
}

TEST_F(WorkspaceScopeOfPartitionTest, ABrowserInitiatedRequestHasNoWorkspace) {
  EXPECT_EQ(WorkspaceScopeOfSource(/*browser_initiated=*/true, nullptr), kNone);
}

TEST_F(WorkspaceScopeOfPartitionTest, AWorkspacePartitionWinsWithNoFrame) {
  auto config = AerieWorkspacePartition::ConfigFor(&context_, "work");
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(WorkspaceScopeOfSource(/*browser_initiated=*/true, &*config),
            In("work"));
  EXPECT_EQ(WorkspaceScopeOfSource(/*browser_initiated=*/false, &*config),
            In("work"));
}

TEST_F(WorkspaceScopeOfPartitionTest, TheDefaultPartitionOfALookupIsNone) {
  auto config = content::StoragePartitionConfig::CreateDefault(&context_);
  EXPECT_EQ(WorkspaceScopeOfSource(/*browser_initiated=*/false, &config),
            kNone);
}

}  // namespace
}  // namespace aerie_workspaces
