// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_sidebar/aerie_workspace_switcher_model.h"

#include <optional>
#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_sidebar {
namespace {

std::vector<std::string> Ids(int count) {
  std::vector<std::string> ids;
  for (int i = 0; i < count; ++i) {
    ids.push_back("ws" + std::to_string(i));
  }
  return ids;
}

TEST(WorkspaceSwitcherModelTest, NextAndPreviousFollowTheOrder) {
  WorkspaceSwitcherModel model(Ids(3), "ws1");
  EXPECT_EQ(model.Next(), "ws2");
  EXPECT_EQ(model.Previous(), "ws0");
  EXPECT_EQ(model.active_index(), 1);
}

TEST(WorkspaceSwitcherModelTest, TheEndsDoNotWrap) {
  EXPECT_EQ(WorkspaceSwitcherModel(Ids(3), "ws2").Next(), std::nullopt);
  EXPECT_EQ(WorkspaceSwitcherModel(Ids(3), "ws0").Previous(), std::nullopt);
  EXPECT_EQ(WorkspaceSwitcherModel(Ids(1), "ws0").Next(), std::nullopt);
  EXPECT_EQ(WorkspaceSwitcherModel(Ids(1), "ws0").Previous(), std::nullopt);
}

TEST(WorkspaceSwitcherModelTest, ShortcutNumbersPickByOrder) {
  WorkspaceSwitcherModel model(Ids(3), "ws0");
  EXPECT_EQ(model.AtNumber(1), std::nullopt);  // already there
  EXPECT_EQ(model.AtNumber(3), "ws2");
  EXPECT_EQ(model.AtNumber(4), std::nullopt);
  EXPECT_EQ(model.AtNumber(0), std::nullopt);
  EXPECT_EQ(model.AtNumber(10), std::nullopt);
  EXPECT_EQ(WorkspaceSwitcherModel(Ids(9), "ws0").AtNumber(9), "ws8");
}

TEST(WorkspaceSwitcherModelTest, OneWorkspaceHidesTheIconsAndMoveToWorkspace) {
  WorkspaceSwitcherModel one(Ids(1), "ws0");
  EXPECT_FALSE(one.ShowsIcons());
  EXPECT_FALSE(one.ShowsMoveToWorkspace());
  EXPECT_TRUE(one.CanCreate());
  WorkspaceSwitcherModel two(Ids(2), "ws0");
  EXPECT_TRUE(two.ShowsIcons());
  EXPECT_TRUE(two.ShowsMoveToWorkspace());
}

TEST(WorkspaceSwitcherModelTest, NineWorkspacesRefuseNewWorkspace) {
  EXPECT_TRUE(WorkspaceSwitcherModel(Ids(8), "ws0").CanCreate());
  EXPECT_FALSE(WorkspaceSwitcherModel(Ids(9), "ws0").CanCreate());
}

TEST(WorkspaceSwitcherModelTest, AnUnknownActiveIdCountsAsTheFirst) {
  WorkspaceSwitcherModel model(Ids(3), "gone");
  EXPECT_EQ(model.active_index(), 0);
  EXPECT_EQ(model.Next(), "ws1");
}

TEST(WorkspaceSwitcherModelTest, ANewWorkspaceIsNumberedAndTakesTheNextPreset) {
  // "Workspace N" with N the count after the add, and the preset after the
  // ones in use, in the design's preset order.
  NewWorkspaceDefaults second = WorkspaceSwitcherModel(Ids(1), "ws0").NewDefaults();
  EXPECT_EQ(second.number, 2);
  EXPECT_EQ(second.colour, "tide");
  NewWorkspaceDefaults ninth = WorkspaceSwitcherModel(Ids(8), "ws0").NewDefaults();
  EXPECT_EQ(ninth.number, 9);
  EXPECT_EQ(ninth.colour, "dusk");
}

TEST(WorkspaceSwitcherModelTest, IndexOfFindsAWorkspace) {
  WorkspaceSwitcherModel model(Ids(3), "ws0");
  EXPECT_EQ(model.IndexOf("ws2"), 2);
  EXPECT_EQ(model.IndexOf("nope"), -1);
}

}  // namespace
}  // namespace aerie_sidebar
