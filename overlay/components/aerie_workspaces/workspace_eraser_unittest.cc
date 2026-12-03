// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_eraser.h"

#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

using ::testing::ElementsAre;

WorkspaceId Id(const char* id) {
  return *WorkspaceId::FromString(id);
}

// Records the calls in order. A step that takes a `done` closure keeps it, so a
// test decides when that step finishes.
class FakeHost : public WorkspaceEraser::Host {
 public:
  bool CanErase(const WorkspaceId& id) override {
    log.push_back("can-erase:" + id.value());
    return can_erase;
  }
  void CloseTabs(const WorkspaceId& id, base::OnceClosure done) override {
    log.push_back("close-tabs:" + id.value());
    if (close_tabs_at_once) {
      std::move(done).Run();
    } else {
      tabs_done = std::move(done);
    }
  }
  void DropRecords(const WorkspaceId& id) override {
    log.push_back("drop-records:" + id.value());
  }
  void ErasePartition(const WorkspaceId& id,
                      base::OnceClosure done) override {
    log.push_back("erase-partition:" + id.value());
    partition_done = std::move(done);
  }
  void EraseGrants(const WorkspaceId& id, base::OnceClosure done) override {
    log.push_back("erase-grants:" + id.value());
    grants_done = std::move(done);
  }

  std::vector<std::string> log;
  bool can_erase = true;
  bool close_tabs_at_once = true;
  base::OnceClosure tabs_done;
  base::OnceClosure partition_done;
  base::OnceClosure grants_done;
};

class WorkspaceEraserTest : public testing::Test {
 protected:
  WorkspaceEraserTest() : eraser_(&host_, &registry_) {}

  base::test::SingleThreadTaskEnvironment task_environment_;
  FakeHost host_;
  WorkspaceEraserRegistry registry_;
  WorkspaceEraser eraser_;
};

TEST_F(WorkspaceEraserTest, ClosesTabsThenDropsRecordsThenErasesTheRest) {
  bool done = false;
  eraser_.Erase(Id("ws-a"), base::BindLambdaForTesting([&] { done = true; }));
  EXPECT_THAT(host_.log,
              ElementsAre("can-erase:ws-a", "close-tabs:ws-a",
                          "can-erase:ws-a", "drop-records:ws-a",
                          "erase-partition:ws-a", "erase-grants:ws-a"));
  EXPECT_FALSE(done);
}

// A tab closes later than the call that closes it, and a live renderer can
// still write: nothing may be wiped before the tabs are gone.
TEST_F(WorkspaceEraserTest, NothingIsWipedUntilTheTabsAreGone) {
  host_.close_tabs_at_once = false;
  eraser_.Erase(Id("ws-a"), base::DoNothing());
  EXPECT_THAT(host_.log, ElementsAre("can-erase:ws-a", "close-tabs:ws-a"));

  std::move(host_.tabs_done).Run();
  EXPECT_THAT(host_.log,
              ElementsAre("can-erase:ws-a", "close-tabs:ws-a",
                          "can-erase:ws-a", "drop-records:ws-a",
                          "erase-partition:ws-a", "erase-grants:ws-a"));
}

// The user can activate the Workspace while its tabs are closing. Records and
// partition of a Workspace that is in use again must stay.
TEST_F(WorkspaceEraserTest, AWorkspaceActivatedDuringTheWaitIsNotErased) {
  host_.close_tabs_at_once = false;
  bool done = false;
  EXPECT_TRUE(eraser_.Erase(
      Id("ws-a"), base::BindLambdaForTesting([&] { done = true; })));
  host_.can_erase = false;  // It became the active Workspace.
  std::move(host_.tabs_done).Run();
  EXPECT_THAT(host_.log, ElementsAre("can-erase:ws-a", "close-tabs:ws-a",
                                     "can-erase:ws-a"));
  EXPECT_FALSE(done);
}

TEST_F(WorkspaceEraserTest, ARefusedErasePassesNoStepAndDoesNotFinish) {
  host_.can_erase = false;
  bool done = false;
  EXPECT_FALSE(eraser_.Erase(
      Id("ws-a"), base::BindLambdaForTesting([&] { done = true; })));
  EXPECT_THAT(host_.log, ElementsAre("can-erase:ws-a"));
  EXPECT_FALSE(done);
}

TEST_F(WorkspaceEraserTest, AnEraserThatIsGoneBeforeTheTabsCloseDoesNothing) {
  host_.close_tabs_at_once = false;
  {
    WorkspaceEraser short_lived(&host_, &registry_);
    short_lived.Erase(Id("ws-a"), base::DoNothing());
  }
  std::move(host_.tabs_done).Run();
  EXPECT_THAT(host_.log, ElementsAre("can-erase:ws-a", "close-tabs:ws-a"));
}

TEST_F(WorkspaceEraserTest, FinishesOnlyWhenEveryStepIsDone) {
  std::vector<std::string> registered_calls;
  base::OnceClosure registered_done;
  auto subscription = registry_.Register(base::BindLambdaForTesting(
      [&](const WorkspaceId& id, base::OnceClosure done) {
        registered_calls.push_back(id.value());
        registered_done = std::move(done);
      }));
  bool done = false;
  eraser_.Erase(Id("ws-a"), base::BindLambdaForTesting([&] { done = true; }));
  EXPECT_THAT(registered_calls, ElementsAre("ws-a"));

  std::move(host_.partition_done).Run();
  std::move(host_.grants_done).Run();
  EXPECT_FALSE(done);  // The history eraser has not finished.
  std::move(registered_done).Run();
  EXPECT_TRUE(done);
}

TEST_F(WorkspaceEraserTest, TheRegisteredErasersStartAfterTheTabsAreClosed) {
  std::vector<std::string> order;
  auto subscription = registry_.Register(base::BindLambdaForTesting(
      [&](const WorkspaceId&, base::OnceClosure done) {
        order = host_.log;  // What had happened when the eraser started.
        std::move(done).Run();
      }));
  eraser_.Erase(Id("ws-a"), base::DoNothing());
  EXPECT_THAT(order,
              ElementsAre("can-erase:ws-a", "close-tabs:ws-a",
                          "can-erase:ws-a", "drop-records:ws-a",
                          "erase-partition:ws-a", "erase-grants:ws-a"));
}

TEST(WorkspaceEraserRegistryTest, RunsEveryRegisteredEraser) {
  base::test::SingleThreadTaskEnvironment task_environment;
  WorkspaceEraserRegistry registry;
  std::vector<std::string> calls;
  auto first = registry.Register(base::BindLambdaForTesting(
      [&](const WorkspaceId& id, base::OnceClosure done) {
        calls.push_back("first:" + id.value());
        std::move(done).Run();
      }));
  auto second = registry.Register(base::BindLambdaForTesting(
      [&](const WorkspaceId& id, base::OnceClosure done) {
        calls.push_back("second:" + id.value());
        std::move(done).Run();
      }));
  bool done = false;
  registry.EraseAll(Id("ws-a"),
                    base::BindLambdaForTesting([&] { done = true; }));
  EXPECT_THAT(calls, ElementsAre("first:ws-a", "second:ws-a"));
  EXPECT_TRUE(done);
}

TEST(WorkspaceEraserRegistryTest, AnUnregisteredEraserIsNotRun) {
  base::test::SingleThreadTaskEnvironment task_environment;
  WorkspaceEraserRegistry registry;
  int runs = 0;
  {
    auto subscription = registry.Register(base::BindLambdaForTesting(
        [&](const WorkspaceId&, base::OnceClosure done) {
          ++runs;
          std::move(done).Run();
        }));
    EXPECT_EQ(registry.size(), 1u);
  }
  EXPECT_EQ(registry.size(), 0u);
  bool done = false;
  registry.EraseAll(Id("ws-a"),
                    base::BindLambdaForTesting([&] { done = true; }));
  EXPECT_EQ(runs, 0);
  EXPECT_TRUE(done);
}

}  // namespace
}  // namespace aerie_workspaces
