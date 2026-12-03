// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_list.h"

#include <string>
#include <utility>
#include <vector>

#include "base/test/simple_test_clock.h"
#include "base/values.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;

WorkspaceId Id(const char* id) {
  return *WorkspaceId::FromString(id);
}

class WorkspaceListTest : public testing::Test {
 protected:
  WorkspaceListTest() {
    WorkspaceList::RegisterProfilePrefs(prefs_.registry());
  }

  TestingPrefServiceSimple prefs_;
  base::SimpleTestClock clock_;
};

TEST_F(WorkspaceListTest, AWorkspaceThatIsAddedIsListed) {
  WorkspaceList list(&prefs_);
  EXPECT_THAT(list.All(), IsEmpty());
  EXPECT_TRUE(list.Add(Id("ws-a")));
  EXPECT_TRUE(list.Add(Id("ws-b")));
  EXPECT_TRUE(list.Contains(Id("ws-a")));
  EXPECT_THAT(list.All(), ElementsAre(Id("ws-a"), Id("ws-b")));
}

TEST_F(WorkspaceListTest, AddingTwiceKeepsOneEntry) {
  WorkspaceList list(&prefs_);
  EXPECT_TRUE(list.Add(Id("ws-a")));
  EXPECT_FALSE(list.Add(Id("ws-a")));
  EXPECT_EQ(1u, prefs_.GetList(kWorkspaceListPref).size());
}

TEST_F(WorkspaceListTest, ARemovedWorkspaceIsNoLongerListed) {
  WorkspaceList list(&prefs_);
  list.Add(Id("ws-a"));
  list.Add(Id("ws-b"));
  EXPECT_TRUE(list.Remove(Id("ws-a")));
  EXPECT_FALSE(list.Remove(Id("ws-a")));
  EXPECT_FALSE(list.Contains(Id("ws-a")));
  EXPECT_THAT(list.All(), ElementsAre(Id("ws-b")));
}

TEST_F(WorkspaceListTest, TheListSurvivesAReadOfTheSamePref) {
  WorkspaceList(&prefs_).Add(Id("ws-a"));
  EXPECT_TRUE(WorkspaceList(&prefs_).Contains(Id("ws-a")));
}

TEST_F(WorkspaceListTest, EntriesThatAreNotValidIdsAreLeftOutOnRead) {
  base::ListValue stored;
  stored.Append("ws-a");
  stored.Append("../escape");
  stored.Append("UPPER");
  stored.Append(42);
  stored.Append("");
  prefs_.SetList(kWorkspaceListPref, std::move(stored));
  EXPECT_THAT(WorkspaceList(&prefs_).All(), ElementsAre(Id("ws-a")));
}

TEST_F(WorkspaceListTest, SeedingListsEveryWorkspaceOfTheTabModel) {
  aerie_tab_model::TabModel model(&clock_);
  aerie_tab_model::TabRecord in_a;
  in_a.section = aerie_tab_model::Section::kToday;
  in_a.workspace_id = "ws-a";
  model.AddTab(in_a);
  aerie_tab_model::TabRecord archived_in_b;
  archived_in_b.section = aerie_tab_model::Section::kToday;
  archived_in_b.workspace_id = "ws-b";
  archived_in_b.archived_at = clock_.Now();
  model.AddTab(archived_in_b);
  aerie_tab_model::FolderRecord folder;
  folder.section = aerie_tab_model::Section::kToday;
  folder.workspace_id = "ws-c";
  folder.name = "f";
  model.AddFolder(std::move(folder));
  aerie_tab_model::TabRecord damaged;
  damaged.section = aerie_tab_model::Section::kToday;
  damaged.workspace_id = "../x";
  model.AddTab(damaged);

  WorkspaceList list(&prefs_);
  list.Seed(model, aerie_tab_model::LoadStatus::kOk);

  // The Workspace record of the model, and every Workspace a record names; a
  // damaged id is dropped.
  EXPECT_TRUE(list.Contains(Id("ws-a")));
  EXPECT_TRUE(list.Contains(Id("ws-b")));
  EXPECT_TRUE(list.Contains(Id("ws-c")));
  EXPECT_TRUE(
      list.Contains(Id(aerie_tab_model::kDefaultWorkspaceId)));
  EXPECT_EQ(4u, list.All().size());
}

TEST_F(WorkspaceListTest, TheSeedRunsOnceSoARemovedWorkspaceStaysRemoved) {
  aerie_tab_model::TabModel model(&clock_);
  aerie_tab_model::TabRecord in_a;
  in_a.section = aerie_tab_model::Section::kToday;
  in_a.workspace_id = "ws-a";
  model.AddTab(in_a);
  WorkspaceList list(&prefs_);
  list.Seed(model, aerie_tab_model::LoadStatus::kOk);
  ASSERT_TRUE(list.Contains(Id("ws-a")));

  // An old tab record still names it, but it left the list on purpose.
  list.Remove(Id("ws-a"));
  list.Seed(model, aerie_tab_model::LoadStatus::kOk);
  EXPECT_FALSE(list.Contains(Id("ws-a")));
}

TEST_F(WorkspaceListTest, SeedingKeepsWhatIsListedAlready) {
  WorkspaceList list(&prefs_);
  list.Add(Id("ws-empty"));
  aerie_tab_model::TabModel model(&clock_);
  list.Seed(model, aerie_tab_model::LoadStatus::kOk);
  list.Seed(model, aerie_tab_model::LoadStatus::kOk);
  EXPECT_TRUE(list.Contains(Id("ws-empty")));
  EXPECT_EQ(2u, list.All().size());
}

// A model that did not read cleanly says nothing about which Workspaces there
// are: seeding from it would list home only, and a later clear of all time
// would take every real Workspace for an orphan.
TEST_F(WorkspaceListTest, ABadReadOfTheModelSeedsNothingAndKeepsTheSeedOpen) {
  aerie_tab_model::TabModel model(&clock_);
  aerie_tab_model::TabRecord in_a;
  in_a.section = aerie_tab_model::Section::kToday;
  in_a.workspace_id = "ws-a";
  model.AddTab(in_a);
  WorkspaceList list(&prefs_);
  for (aerie_tab_model::LoadStatus status :
       {aerie_tab_model::LoadStatus::kMissing,
        aerie_tab_model::LoadStatus::kCorrupt,
        aerie_tab_model::LoadStatus::kNewerSchema}) {
    EXPECT_FALSE(list.Seed(model, status));
    EXPECT_THAT(list.All(), IsEmpty());
    EXPECT_FALSE(prefs_.GetBoolean(kWorkspaceListSeededPref));
  }
  // A later good read still seeds.
  EXPECT_TRUE(list.Seed(model, aerie_tab_model::LoadStatus::kOk));
  EXPECT_TRUE(list.Contains(Id("ws-a")));
}

}  // namespace
}  // namespace aerie_workspaces
