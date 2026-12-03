// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_orphans.h"

#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/time/time.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;

const base::FilePath::CharType kProfile[] = FILE_PATH_LITERAL("/profile");

WorkspaceId Id(const char* id) {
  return *WorkspaceId::FromString(id);
}

std::string NameOf(const char* id) {
  return AerieWorkspacePartition::DirectoryFor(base::FilePath(kProfile),
                                               Id(id))
      .BaseName()
      .AsUTF8Unsafe();
}

TEST(WorkspaceOrphansTest, ADirectoryOfAListedWorkspaceIsNotAnOrphan) {
  const std::set<WorkspaceId> listed = {Id("ws-a"), Id("ws-b")};
  EXPECT_THAT(FindOrphanDirectoryNames(base::FilePath(kProfile),
                                       {NameOf("ws-a"), NameOf("ws-b")},
                                       listed),
              IsEmpty());
}

TEST(WorkspaceOrphansTest, AListedWorkspaceWithNoTabIsNotAnOrphan) {
  // The list is the source of truth: a Workspace that has no tab and no
  // folder, only its list entry, keeps its directory.
  const std::set<WorkspaceId> listed = {Id("ws-empty")};
  EXPECT_THAT(FindOrphanDirectoryNames(base::FilePath(kProfile),
                                       {NameOf("ws-empty")}, listed),
              IsEmpty());
}

TEST(WorkspaceOrphansTest, ADirectoryThatNoListedWorkspaceOwnsIsAnOrphan) {
  const std::set<WorkspaceId> listed = {Id("ws-a")};
  EXPECT_THAT(FindOrphanDirectoryNames(base::FilePath(kProfile),
                                       {NameOf("ws-a"), NameOf("ws-gone")},
                                       listed),
              ElementsAre(NameOf("ws-gone")));
}

TEST(WorkspaceOrphansTest, ANameThatIsNoPartitionHashIsLeftAlone) {
  EXPECT_THAT(FindOrphanDirectoryNames(
                  base::FilePath(kProfile),
                  {"not-a-hash", "0123456789a", "0123456789ABC", ".."}, {}),
              IsEmpty());
}

TEST(WorkspaceOrphansTest, AnEmptyListMakesEveryHashDirectoryAnOrphan) {
  EXPECT_THAT(FindOrphanDirectoryNames(base::FilePath(kProfile),
                                       {NameOf("ws-a")}, {}),
              ElementsAre(NameOf("ws-a")));
}

TEST(WorkspaceOrphansTest, OnlyAFullRangeUnfilteredClearMayDeleteOrphans) {
  const base::Time now = base::Time::Now();
  EXPECT_TRUE(OrphanDeletionAllowed(base::Time(), base::Time::Max(),
                                    /*filtered=*/false));
  // "Last hour", "last 24 hours" and any other part of the time.
  EXPECT_FALSE(OrphanDeletionAllowed(now - base::Hours(1), base::Time::Max(),
                                     /*filtered=*/false));
  EXPECT_FALSE(OrphanDeletionAllowed(base::Time(), now, /*filtered=*/false));
  // Clear of some sites only.
  EXPECT_FALSE(OrphanDeletionAllowed(base::Time(), base::Time::Max(),
                                     /*filtered=*/true));
}

}  // namespace
}  // namespace aerie_workspaces
