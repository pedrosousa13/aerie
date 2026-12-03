// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_id.h"

#include <set>
#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

TEST(WorkspaceIdTest, AcceptsAValidId) {
  for (const char* good : {"a", "personal", "ws-1",
                           "0b7e1c2a-4f3d-4c8e-9a10-5d6e7f8a9b0c"}) {
    auto id = WorkspaceId::FromString(good);
    ASSERT_TRUE(id.has_value()) << good;
    EXPECT_EQ(good, id->value());
  }
  EXPECT_TRUE(WorkspaceId::FromString(std::string(kMaxWorkspaceIdLength, 'x')));
}

TEST(WorkspaceIdTest, RejectsEmptyTraversalAndOverlongIds) {
  for (const char* bad : {"", ".", "..", "../x", "a/b", "a\\b", "A", "a.b",
                          "a b", "a\nb", "é", "ws_a"}) {
    EXPECT_FALSE(WorkspaceId::FromString(bad)) << bad;
  }
  EXPECT_FALSE(
      WorkspaceId::FromString(std::string(kMaxWorkspaceIdLength + 1, 'x')));
  // A NUL inside the id is not a valid character either.
  EXPECT_FALSE(WorkspaceId::FromString(std::string("a\0b", 3)));
}

TEST(WorkspaceIdTest, MakesTheSameChoicesAsIsValidWorkspaceId) {
  for (const char* id : {"", "a", "..", "ws-a", "A", "a/b", "x-1"}) {
    EXPECT_EQ(IsValidWorkspaceId(id), WorkspaceId::FromString(id).has_value())
        << id;
  }
}

TEST(WorkspaceIdTest, ComparesByValue) {
  const auto a = *WorkspaceId::FromString("ws-a");
  const auto a_again = *WorkspaceId::FromString("ws-a");
  const auto b = *WorkspaceId::FromString("ws-b");
  EXPECT_EQ(a, a_again);
  EXPECT_NE(a, b);
  EXPECT_LT(a, b);
  std::set<WorkspaceId> set = {b, a, a_again};
  EXPECT_EQ(2u, set.size());
}

}  // namespace
}  // namespace aerie_workspaces
