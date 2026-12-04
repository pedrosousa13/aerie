// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_history.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "components/aerie_workspaces/workspace_eraser.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace aerie_workspaces {
namespace {

class WorkspaceHistoryTest : public testing::Test {
 protected:
  static WorkspaceId Id(const char* id) { return *WorkspaceId::FromString(id); }

  history::HistoryService* Service(const char* id) {
    return WorkspaceHistoryServiceFactory::GetForWorkspace(&context_, Id(id));
  }

  base::FilePath Dir(const char* id) {
    return AerieWorkspacePartition::DirectoryFor(context_.GetPath(), Id(id));
  }

  // Records a visit and waits until the backend has written the databases.
  void Visit(const char* id, const char* url) {
    history::HistoryService* service = Service(id);
    ASSERT_TRUE(service);
    service->AddPage(GURL(url), base::Time::Now(), history::SOURCE_BROWSED);
    base::test::TestFuture<void> flushed;
    service->FlushForTest(flushed.GetCallback());
    ASSERT_TRUE(flushed.Wait());
  }

  void Erase(WorkspaceEraserRegistry* registry, const char* id) {
    base::test::TestFuture<void> done;
    registry->EraseAll(Id(id), done.GetCallback());
    ASSERT_TRUE(done.Wait());
  }

  bool HasFile(const char* id, const char* name) {
    return base::PathExists(Dir(id).AppendASCII(name));
  }

  void Touch(const char* id, const char* name) {
    ASSERT_TRUE(base::CreateDirectory(Dir(id)));
    ASSERT_TRUE(base::WriteFile(Dir(id).AppendASCII(name), "x"));
  }

  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext context_;
};

TEST_F(WorkspaceHistoryTest, NothingExistsUntilAWorkspaceIsAsked) {
  EXPECT_FALSE(WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
      &context_, Id("ws-a")));
  EXPECT_FALSE(base::PathExists(
      AerieWorkspacePartition::RootDirectory(context_.GetPath())));
}

TEST_F(WorkspaceHistoryTest, AWorkspaceGetsOneServiceAndTheSameOneEveryTime) {
  history::HistoryService* a = Service("ws-a");
  ASSERT_TRUE(a);
  EXPECT_EQ(a, Service("ws-a"));
  EXPECT_EQ(a, WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
                   &context_, Id("ws-a")));
  history::HistoryService* b = Service("ws-b");
  ASSERT_TRUE(b);
  EXPECT_NE(a, b);
  // Asking for b made nothing for a third Workspace.
  EXPECT_FALSE(WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
      &context_, Id("ws-c")));
}

TEST_F(WorkspaceHistoryTest, TheDatabasesLiveInTheWorkspacePartitionDirectory) {
  ASSERT_NO_FATAL_FAILURE(Visit("ws-a", "https://example.test/a"));
  EXPECT_TRUE(HasFile("ws-a", "History"));
  EXPECT_TRUE(HasFile("ws-a", "Favicons"));
  // Nothing of it in the profile directory, and nothing for another Workspace.
  EXPECT_FALSE(base::PathExists(context_.GetPath().AppendASCII("History")));
  EXPECT_FALSE(base::PathExists(Dir("ws-b")));
}

TEST_F(WorkspaceHistoryTest, AVisitInOneWorkspaceIsNotInTheOther) {
  ASSERT_NO_FATAL_FAILURE(Visit("ws-a", "https://example.test/a"));
  ASSERT_NO_FATAL_FAILURE(Visit("ws-b", "https://example.test/b"));
  auto urls_of = [&](const char* id) {
    base::test::TestFuture<history::QueryResults> results;
    base::CancelableTaskTracker tracker;
    Service(id)->QueryHistory(std::u16string(), history::QueryOptions(),
                              results.GetCallback(), &tracker);
    std::vector<std::string> urls;
    for (const history::URLResult& result : results.Get()) {
      urls.push_back(result.url().spec());
    }
    return urls;
  };
  EXPECT_EQ(urls_of("ws-a"),
            std::vector<std::string>{"https://example.test/a"});
  EXPECT_EQ(urls_of("ws-b"),
            std::vector<std::string>{"https://example.test/b"});
}

TEST_F(WorkspaceHistoryTest, TheEraserShutsTheServiceDownAndRemovesItsFiles) {
  WorkspaceEraserRegistry registry;
  auto registration =
      WorkspaceHistoryServiceFactory::RegisterEraser(&context_, &registry);
  ASSERT_NO_FATAL_FAILURE(Visit("ws-a", "https://example.test/a"));
  ASSERT_NO_FATAL_FAILURE(Visit("ws-b", "https://example.test/b"));
  ASSERT_NO_FATAL_FAILURE(Touch("ws-a", "Top Sites"));
  ASSERT_NO_FATAL_FAILURE(Touch("ws-b", "Top Sites"));
  history::HistoryService* b = Service("ws-b");

  ASSERT_NO_FATAL_FAILURE(Erase(&registry, "ws-a"));

  EXPECT_FALSE(WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
      &context_, Id("ws-a")));
  EXPECT_FALSE(HasFile("ws-a", "History"));
  EXPECT_FALSE(HasFile("ws-a", "Favicons"));
  EXPECT_FALSE(HasFile("ws-a", "Top Sites"));
  // The other Workspace keeps its service and every file.
  EXPECT_EQ(b, Service("ws-b"));
  EXPECT_TRUE(HasFile("ws-b", "History"));
  EXPECT_TRUE(HasFile("ws-b", "Favicons"));
  EXPECT_TRUE(HasFile("ws-b", "Top Sites"));
}

TEST_F(WorkspaceHistoryTest, TheEraserRemovesFilesOfAServiceThatNeverStarted) {
  // After a restart the files are there and no service is.
  WorkspaceEraserRegistry registry;
  auto registration =
      WorkspaceHistoryServiceFactory::RegisterEraser(&context_, &registry);
  for (const char* name : {"History", "Favicons", "Top Sites"}) {
    ASSERT_NO_FATAL_FAILURE(Touch("ws-a", name));
    ASSERT_NO_FATAL_FAILURE(Touch("ws-b", name));
  }
  ASSERT_NO_FATAL_FAILURE(Erase(&registry, "ws-a"));
  for (const char* name : {"History", "Favicons", "Top Sites"}) {
    EXPECT_FALSE(HasFile("ws-a", name)) << name;
    EXPECT_TRUE(HasFile("ws-b", name)) << name;
  }
  EXPECT_FALSE(WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
      &context_, Id("ws-a")));
}

TEST_F(WorkspaceHistoryTest, AnErasedWorkspaceStartsWithEmptyHistoryAgain) {
  WorkspaceEraserRegistry registry;
  auto registration =
      WorkspaceHistoryServiceFactory::RegisterEraser(&context_, &registry);
  ASSERT_NO_FATAL_FAILURE(Visit("ws-a", "https://example.test/a"));
  ASSERT_NO_FATAL_FAILURE(Erase(&registry, "ws-a"));
  ASSERT_NO_FATAL_FAILURE(Visit("ws-a", "https://example.test/again"));
  base::test::TestFuture<history::QueryResults> results;
  base::CancelableTaskTracker tracker;
  Service("ws-a")->QueryHistory(std::u16string(), history::QueryOptions(),
                                results.GetCallback(), &tracker);
  ASSERT_EQ(1u, results.Get().size());
  EXPECT_EQ("https://example.test/again", results.Get()[0].url().spec());
}

}  // namespace
}  // namespace aerie_workspaces
