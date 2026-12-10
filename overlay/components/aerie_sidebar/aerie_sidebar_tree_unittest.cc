// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_sidebar/aerie_sidebar_tree.h"

#include <optional>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/simple_test_clock.h"
#include "components/aerie_sidebar/aerie_sidebar_move.h"
#include "components/aerie_sidebar/aerie_sidebar_today_list.h"
#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/pinned_tabs.h"
#include "components/aerie_tab_model/tab_model.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_sidebar {

namespace {

using aerie_tab_model::TreeRow;

TreeRow Tab(const std::string& id, const std::string& parent, int level) {
  TreeRow row;
  row.id = id;
  row.parent = parent;
  row.level = level;
  return row;
}

TreeRow Folder(const std::string& id,
               const std::string& parent,
               int level,
               bool expanded,
               int items = 1) {
  TreeRow row;
  row.is_folder = true;
  row.id = id;
  row.parent = parent;
  row.level = level;
  row.expanded = expanded;
  row.item_count = items;
  return row;
}

// 0 t0 | 1 F (open) | 2   t1 | 3   G (shut) | 4 t2
std::vector<TreeRow> Rows() {
  return {Tab("t0", "", 0), Folder("F", "", 0, true, 2),
          Tab("t1", "F", 1), Folder("G", "F", 1, false), Tab("t2", "", 0)};
}

}  // namespace

TEST(HandleTreeKeyTest, ArrowsHomeAndEndMoveTheStopAndStopAtTheEnds) {
  const std::vector<TreeRow> rows = Rows();
  EXPECT_EQ(HandleTreeKey(rows, 0, ListKey::kUp).focus_index, 0);
  EXPECT_EQ(HandleTreeKey(rows, 1, ListKey::kDown).focus_index, 2);
  EXPECT_EQ(HandleTreeKey(rows, 4, ListKey::kDown).focus_index, 4);
  EXPECT_EQ(HandleTreeKey(rows, 3, ListKey::kHome).focus_index, 0);
  EXPECT_EQ(HandleTreeKey(rows, 1, ListKey::kEnd).focus_index, 4);
  EXPECT_EQ(HandleTreeKey({}, 0, ListKey::kDown).focus_index, -1);
}

TEST(HandleTreeKeyTest, RightOpensAShutFolderAndThenMovesToTheFirstChild) {
  const std::vector<TreeRow> rows = Rows();
  TreeKeyResult shut = HandleTreeKey(rows, 3, ListKey::kRight);
  EXPECT_EQ(shut.toggle_folder_id, "G");
  EXPECT_TRUE(shut.expand);
  EXPECT_EQ(shut.focus_index, 3);
  TreeKeyResult open = HandleTreeKey(rows, 1, ListKey::kRight);
  EXPECT_TRUE(open.toggle_folder_id.empty());
  EXPECT_EQ(open.focus_index, 2);
  // On a tab, and on an open folder with no child row, nothing.
  EXPECT_EQ(HandleTreeKey(rows, 0, ListKey::kRight).focus_index, 0);
  EXPECT_TRUE(HandleTreeKey(rows, 0, ListKey::kRight).toggle_folder_id.empty());
  std::vector<TreeRow> empty_open = {Folder("E", "", 0, true, 0), Tab("x", "", 0)};
  EXPECT_EQ(HandleTreeKey(empty_open, 0, ListKey::kRight).focus_index, 0);
}

TEST(HandleTreeKeyTest, LeftShutsAnOpenFolderElseMovesToTheParent) {
  const std::vector<TreeRow> rows = Rows();
  TreeKeyResult open = HandleTreeKey(rows, 1, ListKey::kLeft);
  EXPECT_EQ(open.toggle_folder_id, "F");
  EXPECT_FALSE(open.expand);
  EXPECT_EQ(open.focus_index, 1);
  // A tab and a shut folder go to their parent.
  EXPECT_EQ(HandleTreeKey(rows, 2, ListKey::kLeft).focus_index, 1);
  EXPECT_TRUE(HandleTreeKey(rows, 2, ListKey::kLeft).toggle_folder_id.empty());
  EXPECT_EQ(HandleTreeKey(rows, 3, ListKey::kLeft).focus_index, 1);
  // At the top level there is no parent.
  EXPECT_EQ(HandleTreeKey(rows, 0, ListKey::kLeft).focus_index, 0);
  EXPECT_EQ(HandleTreeKey(rows, 4, ListKey::kLeft).focus_index, 4);
}

TEST(HandleTreeKeyTest, ToggleFlipsAFolderAndDoesNothingOnATab) {
  const std::vector<TreeRow> rows = Rows();
  TreeKeyResult a = HandleTreeKey(rows, 1, ListKey::kToggle);
  EXPECT_EQ(a.toggle_folder_id, "F");
  EXPECT_FALSE(a.expand);
  TreeKeyResult b = HandleTreeKey(rows, 3, ListKey::kToggle);
  EXPECT_EQ(b.toggle_folder_id, "G");
  EXPECT_TRUE(b.expand);
  EXPECT_TRUE(HandleTreeKey(rows, 0, ListKey::kToggle).toggle_folder_id.empty());
}

TEST(HandleTreeKeyTest, DeleteClosesATabButNeverAFolder) {
  const std::vector<TreeRow> rows = Rows();
  TreeKeyResult tab = HandleTreeKey(rows, 2, ListKey::kDelete);
  EXPECT_TRUE(tab.close_focused);
  EXPECT_EQ(tab.focus_index, 2);
  TreeKeyResult last = HandleTreeKey(rows, 4, ListKey::kDelete);
  EXPECT_TRUE(last.close_focused);
  EXPECT_EQ(last.focus_index, 3);
  TreeKeyResult folder = HandleTreeKey(rows, 1, ListKey::kDelete);
  EXPECT_FALSE(folder.close_focused);
  EXPECT_EQ(folder.focus_index, 1);
}

TEST(StopAfterCollapseTest, FocusInsideTheFolderMovesToTheFolderRow) {
  const std::vector<TreeRow> rows = Rows();
  EXPECT_EQ(StopAfterCollapse(rows, "F", 2), 1);
  EXPECT_EQ(StopAfterCollapse(rows, "F", 3), 1);
  EXPECT_EQ(StopAfterCollapse(rows, "F", 4), -1);
  EXPECT_EQ(StopAfterCollapse(rows, "F", 0), -1);
  EXPECT_EQ(StopAfterCollapse(rows, "F", 1), -1);
  EXPECT_EQ(StopAfterCollapse(rows, "nope", 2), -1);
}

TEST(RevealStaggerTest, TheFirstSixAreFifteenMsApartAndTheRestShareTheLastDelay) {
  EXPECT_EQ(RevealStaggerDelayMs(0, false), 0);
  EXPECT_EQ(RevealStaggerDelayMs(1, false), 15);
  EXPECT_EQ(RevealStaggerDelayMs(5, false), 75);
  EXPECT_EQ(RevealStaggerDelayMs(6, false), 75);
  EXPECT_EQ(RevealStaggerDelayMs(200, false), 75);
}

TEST(RevealStaggerTest, ReducedMotionHasNoStagger) {
  for (int i = 0; i < 10; ++i) {
    EXPECT_EQ(RevealStaggerDelayMs(i, true), 0);
  }
}


// Smart folder rows (issue #140): the folder row is a folder and its member rows
// follow it one level deeper, so the arrows work as in any folder, and Delete on
// a member closes the real tab (the sidebar maps the row to its tab).
namespace {
std::vector<TreeRow> SmartRows() {
  TreeRow member_a = Tab("smart:S:a", "S", 1);
  member_a.smart_member = true;
  member_a.source_id = "a";
  TreeRow member_b = Tab("smart:S:b", "S", 1);
  member_b.smart_member = true;
  member_b.source_id = "b";
  return {Folder("S", "", 0, true, 2), member_a, member_b, Tab("a", "", 0)};
}
}  // namespace

TEST(HandleTreeKeyTest, RightOnAnOpenSmartFolderGoesToItsFirstMember) {
  EXPECT_EQ(HandleTreeKey(SmartRows(), 0, ListKey::kRight).focus_index, 1);
}

TEST(HandleTreeKeyTest, LeftOnASmartMemberGoesToItsFolder) {
  EXPECT_EQ(HandleTreeKey(SmartRows(), 2, ListKey::kLeft).focus_index, 0);
}

TEST(HandleTreeKeyTest, LeftOnAnOpenSmartFolderShutsIt) {
  const TreeKeyResult result = HandleTreeKey(SmartRows(), 0, ListKey::kLeft);
  EXPECT_EQ(result.toggle_folder_id, "S");
  EXPECT_FALSE(result.expand);
}

TEST(HandleTreeKeyTest, DeleteOnASmartMemberClosesThatRow) {
  const TreeKeyResult result = HandleTreeKey(SmartRows(), 1, ListKey::kDelete);
  EXPECT_TRUE(result.close_focused);
}

TEST(HandleTreeKeyTest, UpAndDownWalkThroughMembersAndTheRealRow) {
  EXPECT_EQ(HandleTreeKey(SmartRows(), 2, ListKey::kDown).focus_index, 3);
  EXPECT_EQ(HandleTreeKey(SmartRows(), 1, ListKey::kUp).focus_index, 0);
}

// Each Workspace has its own Favorites, Pinned and Today (issue #349): the
// sidebar's lists and trees are of one Workspace, the one the window shows.

namespace {

class NoRows : public TodayList::Delegate {
 public:
  void OnRowInserted(int, const std::string&) override {}
  void OnRowRemoved(int, const std::string&) override {}
  void OnRowsReset() override { ++resets; }
  int resets = 0;
};

class PerWorkspaceTreeTest : public testing::Test {
 protected:
  PerWorkspaceTreeTest()
      : model_(&clock_,
               base::BindRepeating(
                   [](int* next) { return "r" + base::NumberToString((*next)++); },
                   &next_)) {
    clock_.SetNow(base::Time::FromSecondsSinceUnixEpoch(1700000000));
    aerie_tab_model::Workspace work;
    work.name = "Work";
    work_ = model_.AddWorkspace(std::move(work));
    home_ = model_.home_workspace_id();
  }

  std::string Tab(const std::string& workspace,
                  aerie_tab_model::Section section,
                  int position = 0) {
    aerie_tab_model::TabRecord tab;
    tab.workspace_id = workspace;
    tab.section = section;
    tab.position = position;
    return model_.AddTab(std::move(tab));
  }

  std::vector<std::string> RowIds(aerie_tab_model::Section section,
                                  const std::string& workspace) {
    std::vector<std::string> ids;
    for (const aerie_tab_model::TreeRow& row :
         aerie_tab_model::BuildVisibleRows(
             model_, section, [](const std::string&) { return true; },
             workspace)) {
      ids.push_back(row.id);
    }
    return ids;
  }

  base::SimpleTestClock clock_;
  int next_ = 1;
  aerie_tab_model::TabModel model_;
  std::string home_;
  std::string work_;
};

TEST_F(PerWorkspaceTreeTest, PinnedAndTodayTreesShowOnlyTheirWorkspace) {
  using aerie_tab_model::Section;
  const std::string home_pinned = Tab(home_, Section::kPinned);
  const std::string work_pinned = Tab(work_, Section::kPinned);
  const std::string home_today = Tab(home_, Section::kToday);
  const std::string work_today = Tab(work_, Section::kToday, 0);
  const std::string work_folder = aerie_tab_model::CreateFolder(
      model_, Section::kToday, std::string(), "Trips", work_);
  ASSERT_FALSE(work_folder.empty());
  EXPECT_EQ(model_.GetFolder(work_folder)->workspace_id, work_);

  EXPECT_EQ(RowIds(Section::kPinned, home_),
            std::vector<std::string>{home_pinned});
  EXPECT_EQ(RowIds(Section::kPinned, work_),
            std::vector<std::string>{work_pinned});
  EXPECT_EQ(RowIds(Section::kToday, home_),
            std::vector<std::string>{home_today});
  EXPECT_EQ(RowIds(Section::kToday, work_),
            (std::vector<std::string>{work_folder, work_today}));
  // No Workspace named: the home one.
  EXPECT_EQ(RowIds(Section::kToday, std::string()),
            std::vector<std::string>{home_today});
}

TEST_F(PerWorkspaceTreeTest, TheListsFollowTheWorkspaceTheyAreSetTo) {
  using aerie_tab_model::Section;
  const std::string home_fav = Tab(home_, Section::kFavorite);
  const std::string work_fav = Tab(work_, Section::kFavorite);
  const std::string work_today = Tab(work_, Section::kToday);
  NoRows delegate;
  TodayList favorites(&model_, &delegate, Section::kFavorite);
  TodayList today(&model_, &delegate);
  model_.MergeLoaded(std::nullopt);
  EXPECT_EQ(favorites.rows(), std::vector<std::string>{home_fav});
  EXPECT_TRUE(today.rows().empty());

  favorites.SetWorkspace(work_);
  today.SetWorkspace(work_);
  EXPECT_EQ(favorites.rows(), std::vector<std::string>{work_fav});
  EXPECT_EQ(today.rows(), std::vector<std::string>{work_today});
  EXPECT_EQ(delegate.resets, 2);
  // A tab added to the other Workspace does not reach this list.
  Tab(home_, Section::kToday);
  EXPECT_EQ(today.rows(), std::vector<std::string>{work_today});
}

TEST_F(PerWorkspaceTreeTest, EachWorkspaceHasItsOwnTwelveFavorites) {
  using aerie_tab_model::Section;
  for (int i = 0; i < 12; ++i) {
    ASSERT_FALSE(Tab(home_, Section::kFavorite, i).empty());
  }
  auto listed = [](const std::string&) { return true; };
  auto url = [](const std::string&) { return std::string("https://a.test/"); };
  // A drag into the full home Favorites is refused...
  MoveRequest into_home;
  into_home.id = Tab(home_, Section::kToday);
  into_home.section = Section::kFavorite;
  EXPECT_EQ(ApplyMove(model_, into_home, listed, url),
            MoveResult::kRefusedFavoritesFull);
  // ...and one into the other Workspace's Favorites is not.
  MoveRequest into_work;
  into_work.id = Tab(work_, Section::kToday);
  into_work.section = Section::kFavorite;
  EXPECT_EQ(ApplyMove(model_, into_work, listed, url), MoveResult::kMoved);
  EXPECT_EQ(aerie_tab_model::SectionTabIds(model_, Section::kFavorite, work_),
            std::vector<std::string>{into_work.id});
  EXPECT_EQ(
      aerie_tab_model::SectionTabIds(model_, Section::kFavorite, home_).size(),
      12u);
}

}  // namespace

}  // namespace aerie_sidebar
