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

constexpr ExtensionWorkspaceFacts kNewInstall = {.is_component = false,
                                                 .allowed_in_all_workspaces =
                                                     false};
constexpr ExtensionWorkspaceFacts kAllowed = {.is_component = false,
                                              .allowed_in_all_workspaces =
                                                  true};
constexpr ExtensionWorkspaceFacts kComponent = {.is_component = true,
                                                .allowed_in_all_workspaces =
                                                    false};

// ADR 0006, decision D3: an extension runs in a Workspace only when the user
// allowed it; a tab with no Workspace is not affected.
TEST(AerieExtensionPolicyTest, ATabWithNoWorkspaceIsAlwaysAllowed) {
  EXPECT_TRUE(ExtensionMayRunInWorkspace(kNewInstall, std::nullopt));
  EXPECT_TRUE(ExtensionMayRunInWorkspace(kAllowed, std::nullopt));
  EXPECT_TRUE(ExtensionMayRunInWorkspace(kComponent, std::nullopt));
}

TEST(AerieExtensionPolicyTest, AWorkspaceWithTheSettingOffIsDenied) {
  EXPECT_FALSE(ExtensionMayRunInWorkspace(kNewInstall, "work"));
  EXPECT_FALSE(ExtensionMayRunInWorkspace(kNewInstall, "ws-b"));
}

TEST(AerieExtensionPolicyTest, AWorkspaceWithTheSettingOnIsAllowed) {
  EXPECT_TRUE(ExtensionMayRunInWorkspace(kAllowed, "work"));
  EXPECT_TRUE(ExtensionMayRunInWorkspace(kAllowed, "ws-b"));
}

TEST(AerieExtensionPolicyTest, AComponentExtensionIsAlwaysAllowed) {
  EXPECT_TRUE(ExtensionMayRunInWorkspace(kComponent, "work"));
}

TEST(AerieExtensionPolicyTest, AnInvalidWorkspaceIsDeniedEvenWithTheSettingOn) {
  // Fail closed: a partition that claims to be a Workspace but whose name is
  // not an id is not trusted.
  for (const std::string bad : {"", "..", "a/b", "Ab", "a.b"}) {
    EXPECT_FALSE(ExtensionMayRunInWorkspace(kNewInstall, bad)) << bad;
    EXPECT_FALSE(ExtensionMayRunInWorkspace(kAllowed, bad)) << bad;
  }
}

class WorkspaceOfPartitionTest : public testing::Test {
 protected:
  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext context_;
};

TEST_F(WorkspaceOfPartitionTest, TheDefaultPartitionHasNoWorkspace) {
  EXPECT_EQ(WorkspaceOfPartition(content::StoragePartitionConfig::CreateDefault(
                &context_)),
            std::nullopt);
}

TEST_F(WorkspaceOfPartitionTest, AWorkspacePartitionNamesItsWorkspace) {
  auto config = AerieWorkspacePartition::ConfigFor(&context_, "work");
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(WorkspaceOfPartition(*config), "work");
}

TEST_F(WorkspaceOfPartitionTest, AnotherKindOfPartitionHasNoWorkspace) {
  EXPECT_EQ(WorkspaceOfPartition(content::StoragePartitionConfig::Create(
                &context_, "guestdomain", "work", /*in_memory=*/false)),
            std::nullopt);
}

TEST_F(WorkspaceOfPartitionTest, AWorkspaceDomainWithABadNameIsStillAWorkspace) {
  // Not nullopt: that would read as "no Workspace" and allow everything.
  const std::optional<std::string> workspace =
      WorkspaceOfPartition(content::StoragePartitionConfig::Create(
          &context_, "aerieworkspace", "Bad Name", /*in_memory=*/false));
  ASSERT_TRUE(workspace.has_value());
  EXPECT_FALSE(ExtensionMayRunInWorkspace(kAllowed, workspace));
}

}  // namespace
}  // namespace aerie_workspaces
