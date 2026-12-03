// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_history_target.h"

#include <optional>

#include "components/aerie_workspaces/workspace_id.h"
#include "content/public/browser/aerie_workspace_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

class WorkspaceHistoryTargetTest : public testing::Test {
 protected:
  content::StoragePartitionConfig Config(const char* domain,
                                         const char* name,
                                         bool in_memory = false) {
    return content::StoragePartitionConfig::Create(&context_, domain, name,
                                                   in_memory);
  }

  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext context_;
};

// ---- Which history a tab records into (the page-visit recorder).

TEST_F(WorkspaceHistoryTargetTest, TheDefaultPartitionRecordsIntoTheProfile) {
  const HistoryTarget target = HistoryTargetFor(
      content::StoragePartitionConfig::CreateDefault(&context_));
  EXPECT_EQ(target.kind, HistoryTarget::Kind::kProfile);
  EXPECT_FALSE(target.workspace.has_value());
}

TEST_F(WorkspaceHistoryTargetTest, AWorkspacePartitionRecordsIntoItsWorkspace) {
  const HistoryTarget target =
      HistoryTargetFor(Config("aerieworkspace", "ws-a"));
  EXPECT_EQ(target.kind, HistoryTarget::Kind::kWorkspace);
  ASSERT_TRUE(target.workspace.has_value());
  EXPECT_EQ(target.workspace->value(), "ws-a");
}

// Security: a tab whose Workspace cannot be told never gets another
// Workspace's history. It gets the profile's, so a missed case only mixes into
// the no-Workspace history.
TEST_F(WorkspaceHistoryTargetTest, AnInvalidWorkspaceNameFallsBackToTheProfile) {
  for (const char* name : {"", "WS-A", "a/b", "..", "ws a"}) {
    const HistoryTarget target =
        HistoryTargetFor(Config("aerieworkspace", name));
    EXPECT_EQ(target.kind, HistoryTarget::Kind::kProfile) << name;
    EXPECT_FALSE(target.workspace.has_value()) << name;
  }
}

TEST_F(WorkspaceHistoryTargetTest, AnotherPartitionDomainIsNotAWorkspace) {
  const HistoryTarget target = HistoryTargetFor(Config("persist", "ws-a"));
  EXPECT_EQ(target.kind, HistoryTarget::Kind::kProfile);
}

// The Private Workspace keeps nothing on disk, so it records nothing.
TEST_F(WorkspaceHistoryTargetTest, AnInMemoryWorkspaceRecordsNothing) {
  const HistoryTarget target = HistoryTargetFor(
      Config("aerieworkspace", "private-1", /*in_memory=*/true));
  EXPECT_EQ(target.kind, HistoryTarget::Kind::kNone);
  EXPECT_FALSE(target.workspace.has_value());
}

// ---- Which renderers get a visited-link table.

TEST_F(WorkspaceHistoryTargetTest, AWorkspaceTableReachesOnlyItsOwnPartition) {
  const std::optional<WorkspaceId> a = WorkspaceId::FromString("ws-a");
  EXPECT_TRUE(VisitedTableReaches(a, Config("aerieworkspace", "ws-a")));
  EXPECT_FALSE(VisitedTableReaches(a, Config("aerieworkspace", "ws-b")));
  EXPECT_FALSE(VisitedTableReaches(
      a, content::StoragePartitionConfig::CreateDefault(&context_)));
  EXPECT_FALSE(VisitedTableReaches(
      a, Config("aerieworkspace", "ws-a", /*in_memory=*/true)));
  EXPECT_FALSE(VisitedTableReaches(a, Config("persist", "ws-a")));
}

TEST_F(WorkspaceHistoryTargetTest, TheProfileTableNeverReachesAWorkspace) {
  EXPECT_TRUE(VisitedTableReaches(
      std::nullopt, content::StoragePartitionConfig::CreateDefault(&context_)));
  EXPECT_FALSE(VisitedTableReaches(std::nullopt, Config("aerieworkspace", "ws-a")));
  // Not even a partition of the Workspace domain whose name is not an id.
  EXPECT_FALSE(VisitedTableReaches(std::nullopt, Config("aerieworkspace", "A/b")));
  EXPECT_FALSE(VisitedTableReaches(
      std::nullopt, Config("aerieworkspace", "private-1", /*in_memory=*/true)));
}

}  // namespace
}  // namespace aerie_workspaces
