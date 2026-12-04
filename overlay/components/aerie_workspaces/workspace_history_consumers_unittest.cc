// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The per-Workspace consumers of a history service (issue #346, ADR 0006 gap
// G8): the omnibox index, the shortcuts, the favicons and Top Sites of one
// Workspace, kept next to the history service of that Workspace. This tests the
// lookup (the map), not the consumers: the test makes its own consumers.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/test/test_future.h"
#include "components/aerie_workspaces/workspace_eraser.h"
#include "components/aerie_workspaces/workspace_history.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/history/core/browser/history_service.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

// What the maker was asked, and what became of each consumer set.
struct Log {
  std::vector<std::string> made;
  std::vector<std::string> shut_down;
  std::vector<std::string> destroyed;
  // Whether the history service of the Workspace still existed when its
  // consumers were shut down: they must go first.
  std::map<std::string, bool> service_alive_at_shutdown;
};

class FakeConsumers : public WorkspaceHistoryConsumers {
 public:
  FakeConsumers(content::BrowserContext* context,
                const WorkspaceId& id,
                history::HistoryService* history,
                Log* log)
      : context_(context), id_(id), history_(history), log_(log) {}
  ~FakeConsumers() override { log_->destroyed.push_back(id_.value()); }

  void Shutdown() override {
    log_->shut_down.push_back(id_.value());
    log_->service_alive_at_shutdown[id_.value()] =
        WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(context_, id_) ==
        history_;
  }

  history::HistoryService* history() const { return history_; }

 private:
  raw_ptr<content::BrowserContext> context_;
  WorkspaceId id_;
  raw_ptr<history::HistoryService> history_;
  raw_ptr<Log> log_;
};

class WorkspaceHistoryConsumersTest : public testing::Test {
 protected:
  void SetUp() override {
    WorkspaceHistoryServiceFactory::SetConsumersMaker(base::BindRepeating(
        [](Log* log, content::BrowserContext* context, const WorkspaceId& id,
           history::HistoryService* history)
            -> std::unique_ptr<WorkspaceHistoryConsumers> {
          log->made.push_back(id.value());
          return std::make_unique<FakeConsumers>(context, id, history, log);
        },
        &log_));
  }

  void TearDown() override {
    WorkspaceHistoryServiceFactory::ShutdownForContext(&context_);
    WorkspaceHistoryServiceFactory::SetConsumersMaker({});
  }

  static WorkspaceId Id(const char* id) { return *WorkspaceId::FromString(id); }

  history::HistoryService* Service(const char* id) {
    return WorkspaceHistoryServiceFactory::GetForWorkspace(&context_, Id(id));
  }

  FakeConsumers* Consumers(const char* id) {
    return static_cast<FakeConsumers*>(
        WorkspaceHistoryServiceFactory::GetConsumersIfHistoryExists(
            &context_, Id(id)));
  }

  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext context_;
  Log log_;
};

TEST_F(WorkspaceHistoryConsumersTest, AskingForAWorkspaceWithNoServiceMakesNone) {
  EXPECT_EQ(nullptr, Consumers("ws-a"));
  // Neither the consumers nor the history service of the Workspace were made
  // by the question, and the maker was not even asked.
  EXPECT_TRUE(log_.made.empty());
  EXPECT_EQ(nullptr, WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
                         &context_, Id("ws-a")));
  EXPECT_FALSE(base::PathExists(
      AerieWorkspacePartition::RootDirectory(context_.GetPath())));
}

TEST_F(WorkspaceHistoryConsumersTest, AWorkspaceWithAServiceGetsItsConsumersOnce) {
  history::HistoryService* history = Service("ws-a");
  ASSERT_TRUE(history);
  EXPECT_TRUE(log_.made.empty());  // Made when asked for, not with the service.

  FakeConsumers* consumers = Consumers("ws-a");
  ASSERT_TRUE(consumers);
  EXPECT_EQ(history, consumers->history());
  EXPECT_EQ(consumers, Consumers("ws-a"));
  EXPECT_EQ(std::vector<std::string>{"ws-a"}, log_.made);
}

TEST_F(WorkspaceHistoryConsumersTest, EachWorkspaceHasItsOwnConsumers) {
  history::HistoryService* a = Service("ws-a");
  history::HistoryService* b = Service("ws-b");
  ASSERT_TRUE(a && b);
  FakeConsumers* consumers_a = Consumers("ws-a");
  FakeConsumers* consumers_b = Consumers("ws-b");
  ASSERT_TRUE(consumers_a && consumers_b);
  EXPECT_NE(consumers_a, consumers_b);
  EXPECT_EQ(a, consumers_a->history());
  EXPECT_EQ(b, consumers_b->history());
  // A third Workspace with no service has none, whatever the others hold.
  EXPECT_EQ(nullptr, Consumers("ws-c"));
}

TEST_F(WorkspaceHistoryConsumersTest, WithoutAMakerThereAreNoConsumers) {
  WorkspaceHistoryServiceFactory::SetConsumersMaker({});
  ASSERT_TRUE(Service("ws-a"));
  EXPECT_EQ(nullptr, Consumers("ws-a"));
}

TEST_F(WorkspaceHistoryConsumersTest, AnOffTheRecordContextHasNone) {
  content::TestBrowserContext otr;
  otr.set_is_off_the_record(true);
  EXPECT_EQ(nullptr, WorkspaceHistoryServiceFactory::GetConsumersIfHistoryExists(
                         &otr, Id("ws-a")));
}

TEST_F(WorkspaceHistoryConsumersTest, ErasingAWorkspaceEndsItsConsumersBeforeItsService) {
  WorkspaceEraserRegistry registry;
  auto registration =
      WorkspaceHistoryServiceFactory::RegisterEraser(&context_, &registry);
  ASSERT_TRUE(Service("ws-a"));
  ASSERT_TRUE(Service("ws-b"));
  ASSERT_TRUE(Consumers("ws-a"));
  ASSERT_TRUE(Consumers("ws-b"));

  base::test::TestFuture<void> done;
  registry.EraseAll(Id("ws-a"), done.GetCallback());
  ASSERT_TRUE(done.Wait());

  EXPECT_EQ(std::vector<std::string>{"ws-a"}, log_.shut_down);
  EXPECT_EQ(std::vector<std::string>{"ws-a"}, log_.destroyed);
  EXPECT_TRUE(log_.service_alive_at_shutdown["ws-a"]);
  EXPECT_EQ(nullptr, Consumers("ws-a"));
  // The other Workspace is untouched.
  EXPECT_TRUE(Consumers("ws-b"));
}

TEST_F(WorkspaceHistoryConsumersTest, ShuttingTheContextDownEndsEveryConsumerFirst) {
  ASSERT_TRUE(Service("ws-a"));
  ASSERT_TRUE(Service("ws-b"));
  ASSERT_TRUE(Consumers("ws-a"));
  ASSERT_TRUE(Consumers("ws-b"));

  WorkspaceHistoryServiceFactory::ShutdownForContext(&context_);

  EXPECT_EQ(2u, log_.shut_down.size());
  EXPECT_EQ(2u, log_.destroyed.size());
  EXPECT_TRUE(log_.service_alive_at_shutdown["ws-a"]);
  EXPECT_TRUE(log_.service_alive_at_shutdown["ws-b"]);
  EXPECT_EQ(nullptr, Consumers("ws-a"));
}

}  // namespace
}  // namespace aerie_workspaces
