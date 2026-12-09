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

// "Workspace N" as IDS_AERIE_WORKSPACE_DEFAULT_NAME makes it in English.
std::string DefaultName(int number) {
  return "Workspace " + std::to_string(number);
}

TEST(WorkspaceSwitcherModelTest, ANewWorkspaceIsNumberedAndTakesTheNextPreset) {
  // A fresh profile: only the home Workspace, "Personal" in dusk. The second
  // Workspace is "Workspace 2", in the preset after dusk.
  NewWorkspaceDefaults second =
      PickNewWorkspaceDefaults({"Personal"}, {"dusk"}, DefaultName);
  EXPECT_EQ(second.number, 2);
  EXPECT_EQ(second.colour, "tide");
  NewWorkspaceDefaults fourth = PickNewWorkspaceDefaults(
      {"Personal", "Workspace 2", "Workspace 3"}, {"dusk", "tide", "moss"},
      DefaultName);
  EXPECT_EQ(fourth.number, 4);
  EXPECT_EQ(fourth.colour, "ember");
}

TEST(WorkspaceSwitcherModelTest,
     AfterAMiddleWorkspaceIsRemovedNoNameOrPresetRepeats) {
  // Personal, Workspace 2 (tide), Workspace 3 (moss), Workspace 4 (ember);
  // Workspace 2 was removed. By the count alone the next one would be a second
  // "Workspace 4" in a second ember: it takes the next unused of each.
  NewWorkspaceDefaults defaults = PickNewWorkspaceDefaults(
      {"Personal", "Workspace 3", "Workspace 4"}, {"dusk", "moss", "ember"},
      DefaultName);
  EXPECT_EQ(defaults.number, 5);
  EXPECT_EQ(defaults.colour, "lilac");
}

TEST(WorkspaceSwitcherModelTest, ANameTheUserGaveDoesNotTakeANumber) {
  NewWorkspaceDefaults defaults = PickNewWorkspaceDefaults(
      {"Personal", "Workspace 3 old", "Work"}, {"dusk", "#123456", "tide"},
      DefaultName);
  EXPECT_EQ(defaults.number, 4);
  EXPECT_EQ(defaults.colour, "ember");
}

TEST(WorkspaceSwitcherModelTest, WithEveryPresetInUseThePresetsCycle) {
  // Eight Workspaces hold the eight presets: the ninth takes the preset its
  // place in the list cycles to, the first one.
  const std::vector<std::string> colours = {"dusk",  "tide",  "moss",
                                            "ember", "lilac", "slate",
                                            "sand",  "mint"};
  std::vector<std::string> names = {"Personal"};
  for (int i = 2; i <= 8; ++i) {
    names.push_back(DefaultName(i));
  }
  NewWorkspaceDefaults ninth =
      PickNewWorkspaceDefaults(names, colours, DefaultName);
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
