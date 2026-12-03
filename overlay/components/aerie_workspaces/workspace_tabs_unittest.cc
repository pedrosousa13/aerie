// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_tabs.h"

#include <map>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/test/simple_test_clock.h"
#include "components/aerie_tab_model/tab_model.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace aerie_workspaces {
namespace {

using aerie_tab_model::Section;
using aerie_tab_model::TabModel;
using aerie_tab_model::TabRecord;

// A fake WebContents factory: a "tab" is a Tab Model record plus an address.
// A well-behaved browser sets the record's Workspace when it makes the tab.
class FakeHost : public WorkspaceTabs::Host {
 public:
  explicit FakeHost(TabModel* model) : model_(model) {}

  GURL UrlOf(const std::string& id) override {
    auto it = urls_.find(id);
    return it == urls_.end() ? GURL() : it->second;
  }
  bool IsActive(const std::string& id) override { return id == active_; }
  std::string CreateTab(const GURL& url,
                        const std::string& workspace_id,
                        bool activate) override {
    created.push_back({url, workspace_id, activate});
    if (fail_create) {
      return std::string();
    }
    TabRecord record;
    record.workspace_id = ignore_workspace ? "personal" : workspace_id;
    std::string id = model_->AddTab(std::move(record));
    urls_[id] = url;
    if (activate) {
      active_ = id;
    }
    return id;
  }
  void CloseTab(const std::string& id) override {
    closed.push_back(id);
    urls_.erase(id);
    model_->RemoveTab(id);
  }

  // A tab that is already open (it was made in `workspace_id`).
  std::string Existing(const GURL& url,
                       const std::string& workspace_id,
                       Section section = Section::kToday) {
    TabRecord record;
    record.workspace_id = workspace_id;
    record.section = section;
    std::string id = model_->AddTab(std::move(record));
    urls_[id] = url;
    return id;
  }
  void Activate(const std::string& id) { active_ = id; }

  struct Created {
    GURL url;
    std::string workspace;
    bool activate;
  };
  std::vector<Created> created;
  std::vector<std::string> closed;
  bool fail_create = false;
  bool ignore_workspace = false;

 private:
  raw_ptr<TabModel> model_;
  std::map<std::string, GURL> urls_;
  std::string active_;
};

class WorkspaceTabsTest : public testing::Test {
 protected:
  WorkspaceTabsTest()
      : model_(&clock_), host_(&model_),
        tabs_(&model_, &host_,
              base::BindRepeating([](std::string_view id) {
                return id == "personal" || id == "work" || id == "play";
              })) {}

  base::SimpleTestClock clock_;
  TabModel model_;
  FakeHost host_;
  WorkspaceTabs tabs_;
};

TEST(WorkspaceForNewTabTest, ATabOpenedFromATabTakesItsWorkspace) {
  auto exists = base::BindRepeating([](std::string_view) { return true; });
  EXPECT_EQ(WorkspaceForNewTab("work", "personal", exists), "work");
}

TEST(WorkspaceForNewTabTest, ATabWithNoSourceTakesTheActiveWorkspace) {
  auto exists = base::BindRepeating([](std::string_view) { return true; });
  EXPECT_EQ(WorkspaceForNewTab("", "play", exists), "play");
}

TEST(WorkspaceForNewTabTest, AnIdThatIsNotValidNeverComesOut) {
  auto exists = base::BindRepeating([](std::string_view) { return true; });
  EXPECT_EQ(WorkspaceForNewTab("../x", "personal", exists), "personal");
  EXPECT_EQ(WorkspaceForNewTab("", "../x", exists), "");
  EXPECT_EQ(WorkspaceForNewTab("A", "", exists), "");
}

TEST(WorkspaceForNewTabTest, ASourceWorkspaceThatIsGoneCountsAsNoSource) {
  auto exists =
      base::BindRepeating([](std::string_view id) { return id != "gone"; });
  EXPECT_EQ(WorkspaceForNewTab("gone", "personal", exists), "personal");
}

TEST_F(WorkspaceTabsTest, OpenInWorkspaceMakesATabInThatWorkspace) {
  std::string id = tabs_.OpenInWorkspace(GURL("https://a.test/"), "work");
  ASSERT_FALSE(id.empty());
  ASSERT_EQ(host_.created.size(), 1u);
  EXPECT_EQ(host_.created[0].workspace, "work");
  EXPECT_EQ(model_.GetTab(id)->workspace_id, "work");
}

TEST_F(WorkspaceTabsTest, OpenInWorkspaceRefusesABadOrMissingWorkspace) {
  EXPECT_TRUE(tabs_.OpenInWorkspace(GURL("https://a.test/"), "../x").empty());
  EXPECT_TRUE(tabs_.OpenInWorkspace(GURL("https://a.test/"), "").empty());
  EXPECT_TRUE(tabs_.OpenInWorkspace(GURL("https://a.test/"), "nope").empty());
  EXPECT_TRUE(host_.created.empty());
}

TEST_F(WorkspaceTabsTest, OpenInWorkspaceRefusesAnInvalidAddress) {
  EXPECT_TRUE(tabs_.OpenInWorkspace(GURL(), "work").empty());
  EXPECT_TRUE(host_.created.empty());
}

TEST_F(WorkspaceTabsTest, OpenFromUsesTheSourceTabsWorkspace) {
  std::string source = host_.Existing(GURL("https://a.test/"), "work");
  std::string id = tabs_.OpenFrom(GURL("https://b.test/"), source, "personal");
  ASSERT_FALSE(id.empty());
  EXPECT_EQ(model_.GetTab(id)->workspace_id, "work");
}

TEST_F(WorkspaceTabsTest, OpenFromWithNoSourceUsesTheActiveWorkspace) {
  std::string id = tabs_.OpenFrom(GURL("https://b.test/"), "", "play");
  ASSERT_FALSE(id.empty());
  EXPECT_EQ(model_.GetTab(id)->workspace_id, "play");
}

TEST_F(WorkspaceTabsTest, MoveMakesANewTabInTheTargetAndClosesTheOldOne) {
  std::string old_id = host_.Existing(GURL("https://a.test/page"), "personal");
  std::string new_id = tabs_.MoveToWorkspace(old_id, "work");
  ASSERT_FALSE(new_id.empty());
  EXPECT_NE(new_id, old_id);
  EXPECT_EQ(model_.GetTab(new_id)->workspace_id, "work");
  EXPECT_EQ(host_.created[0].url, GURL("https://a.test/page"));
  EXPECT_EQ(host_.closed, std::vector<std::string>{old_id});
  EXPECT_EQ(model_.GetTab(old_id), nullptr);
}

TEST_F(WorkspaceTabsTest, MoveKeepsTheActiveTabActive) {
  std::string active = host_.Existing(GURL("https://a.test/"), "personal");
  host_.Activate(active);
  ASSERT_FALSE(tabs_.MoveToWorkspace(active, "work").empty());
  EXPECT_TRUE(host_.created[0].activate);

  std::string other = host_.Existing(GURL("https://b.test/"), "personal");
  ASSERT_FALSE(tabs_.MoveToWorkspace(other, "work").empty());
  EXPECT_FALSE(host_.created[1].activate);
}

TEST_F(WorkspaceTabsTest, MoveRefusesWhatItCannotDoAndChangesNothing) {
  std::string tab = host_.Existing(GURL("https://a.test/"), "personal");
  std::string favorite = host_.Existing(GURL("https://f.test/"), "personal",
                                        Section::kFavorite);
  EXPECT_TRUE(tabs_.MoveToWorkspace("unknown", "work").empty());
  EXPECT_TRUE(tabs_.MoveToWorkspace(tab, "../x").empty());
  EXPECT_TRUE(tabs_.MoveToWorkspace(tab, "nope").empty());
  EXPECT_TRUE(tabs_.MoveToWorkspace(tab, "personal").empty());
  EXPECT_TRUE(tabs_.MoveToWorkspace(favorite, "work").empty());
  EXPECT_TRUE(host_.created.empty());
  EXPECT_TRUE(host_.closed.empty());
  EXPECT_NE(model_.GetTab(tab), nullptr);
}

TEST_F(WorkspaceTabsTest, ATabThatCouldNotBeMadeLeavesTheOldTabOpen) {
  std::string tab = host_.Existing(GURL("https://a.test/"), "personal");
  host_.fail_create = true;
  EXPECT_TRUE(tabs_.MoveToWorkspace(tab, "work").empty());
  EXPECT_TRUE(host_.closed.empty());
  EXPECT_NE(model_.GetTab(tab), nullptr);
}

TEST_F(WorkspaceTabsTest, ATabMadeInTheWrongWorkspaceIsClosedAndNotReturned) {
  // A host that did not put the tab in the asked Workspace must not leave a tab
  // in the default or another partition.
  host_.ignore_workspace = true;
  std::string tab = host_.Existing(GURL("https://a.test/"), "play");
  EXPECT_TRUE(tabs_.MoveToWorkspace(tab, "work").empty());
  ASSERT_EQ(host_.closed.size(), 1u);
  EXPECT_NE(host_.closed[0], tab);
  EXPECT_NE(model_.GetTab(tab), nullptr);
}

}  // namespace
}  // namespace aerie_workspaces
