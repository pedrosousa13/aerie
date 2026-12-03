// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_orphans.h"

#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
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

TEST(WorkspaceOrphansTest, OnlyAFullRangeUnnarrowedClearMayDeleteOrphans) {
  const base::Time now = base::Time::Now();
  EXPECT_TRUE(OrphanDeletionAllowed(base::Time(), base::Time::Max(),
                                    /*narrowed_to_sites=*/false,
                                    /*tab_model_read_ok=*/true));
  // "Last hour", "last 24 hours" and any other part of the time.
  EXPECT_FALSE(OrphanDeletionAllowed(now - base::Hours(1), base::Time::Max(),
                                     /*narrowed_to_sites=*/false,
                                     /*tab_model_read_ok=*/true));
  EXPECT_FALSE(OrphanDeletionAllowed(base::Time(), now,
                                     /*narrowed_to_sites=*/false,
                                     /*tab_model_read_ok=*/true));
  // Clear of some sites only.
  EXPECT_FALSE(OrphanDeletionAllowed(base::Time(), base::Time::Max(),
                                     /*narrowed_to_sites=*/true,
                                     /*tab_model_read_ok=*/true));
}

// A Tab Model that was missing, corrupt or too new says nothing about which
// Workspaces exist, so no directory can be called an orphan.
TEST(WorkspaceOrphansTest, NothingIsDeletedWhenTheTabModelDidNotReadCleanly) {
  EXPECT_FALSE(OrphanDeletionAllowed(base::Time(), base::Time::Max(),
                                     /*narrowed_to_sites=*/false,
                                     /*tab_model_read_ok=*/false));
}

// A clear can start while the one before it still deletes. A Workspace made in
// between must keep its directory from both.
TEST(OrphanClaimSetTest, ACancelReachesEveryClaimSetInFlight) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath dir_a = temp.GetPath().AppendASCII("aaaaaaaaaaaa");
  const base::FilePath dir_b = temp.GetPath().AppendASCII("bbbbbbbbbbbb");
  ASSERT_TRUE(base::CreateDirectory(dir_a));
  ASSERT_TRUE(base::CreateDirectory(dir_b));

  OrphanClaimSet set;
  scoped_refptr<OrphanClaims> first = set.Start();
  scoped_refptr<OrphanClaims> second = set.Start();
  set.CancelAll("aaaaaaaaaaaa");

  EXPECT_THAT(first->Claim("aaaaaaaaaaaa", {dir_a}), IsEmpty());
  EXPECT_THAT(second->Claim("aaaaaaaaaaaa", {dir_a}), IsEmpty());
  EXPECT_TRUE(base::DirectoryExists(dir_a));
  // A name that was not cancelled is moved out of the way.
  EXPECT_THAT(first->Claim("bbbbbbbbbbbb", {dir_b}),
              ElementsAre(temp.GetPath().AppendASCII(
                  "bbbbbbbbbbbb.aerie-trash")));
  EXPECT_FALSE(base::PathExists(dir_b));
}

TEST(OrphanClaimSetTest, AReleasedClaimSetIsNoLongerKept) {
  OrphanClaimSet set;
  scoped_refptr<OrphanClaims> claims = set.Start();
  EXPECT_EQ(1u, set.size());
  set.Release(claims);
  EXPECT_EQ(0u, set.size());
}

}  // namespace
}  // namespace aerie_workspaces
