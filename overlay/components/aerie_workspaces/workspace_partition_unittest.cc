// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_partition.h"

#include <string>

#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_workspaces {
namespace {

class WorkspacePartitionTest : public testing::Test {
 protected:
  content::BrowserTaskEnvironment task_environment_;
  content::TestBrowserContext context_;
};

TEST_F(WorkspacePartitionTest, AValidIdMakesAPersistentPartitionNamedByTheId) {
  auto config = AerieWorkspacePartition::ConfigFor(&context_, "personal");
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(config->partition_domain(), "aerieworkspace");
  EXPECT_EQ(config->partition_name(), "personal");
  EXPECT_FALSE(config->in_memory());
}

TEST_F(WorkspacePartitionTest, TheInMemoryOptionMakesAnInMemoryPartition) {
  auto config = AerieWorkspacePartition::ConfigFor(&context_, "private-1",
                                                   /*in_memory=*/true);
  ASSERT_TRUE(config.has_value());
  EXPECT_TRUE(config->in_memory());
  EXPECT_EQ(config->partition_name(), "private-1");
}

TEST_F(WorkspacePartitionTest, AnIdOfLettersDigitsAndDashesIsValid) {
  EXPECT_TRUE(IsValidWorkspaceId("a"));
  EXPECT_TRUE(IsValidWorkspaceId("0b7e1c2a-4f3d-4c8e-9a10-5d6e7f8a9b0c"));
  EXPECT_TRUE(IsValidWorkspaceId(std::string(kMaxWorkspaceIdLength, 'x')));
}

TEST_F(WorkspacePartitionTest, TheDirectoryIsNamedByAHashOfTheId) {
  const base::FilePath profile(FILE_PATH_LITERAL("/profile"));
  // The expected names are the first 6 bytes of SHA-256("personal") and
  // SHA-256("ws-a"), worked out outside the code (sha256sum).
  EXPECT_EQ(AerieWorkspacePartition::DirectoryFor(
                profile, *WorkspaceId::FromString("personal")),
            profile.AppendASCII("Storage")
                .AppendASCII("ext")
                .AppendASCII("aerieworkspace")
                .AppendASCII("4A0A339B0C6D"));
  EXPECT_EQ(AerieWorkspacePartition::DirectoryFor(
                profile, *WorkspaceId::FromString("ws-a")),
            profile.AppendASCII("Storage")
                .AppendASCII("ext")
                .AppendASCII("aerieworkspace")
                .AppendASCII("4E4FF5527149"));
}

TEST_F(WorkspacePartitionTest, OnlyAHashNamesAPartitionDirectory) {
  const base::FilePath profile(FILE_PATH_LITERAL("/profile"));
  EXPECT_EQ(AerieWorkspacePartition::DirectoryFor(
                profile, *WorkspaceId::FromString("ws-a"))
                .DirName(),
            AerieWorkspacePartition::RootDirectory(profile));
  for (const char* good : {"4A0A339B0C6D", "4E4FF5527149", "000000000000"}) {
    EXPECT_TRUE(AerieWorkspacePartition::IsPartitionDirectoryName(good))
        << good;
  }
  for (const char* bad : {"", "..", "4A0A339B0C6", "4A0A339B0C6D0",
                          "4a0a339b0c6d", "4A0A339B0C6G", "not-a-hash",
                          "4A0A339B0C6/"}) {
    EXPECT_FALSE(AerieWorkspacePartition::IsPartitionDirectoryName(bad))
        << bad;
  }
}

TEST_F(WorkspacePartitionTest, ABadIdMakesNoConfig) {
  const std::string bad_ids[] = {
      "",
      "/",
      "..",
      "../x",
      "a/b",
      "a\\b",
      "a.b",
      "a b",
      "a_b",
      "Ab",
      "AB-1",
      std::string("a\0b", 3),
      "caf\xC3\xA9",
      std::string(kMaxWorkspaceIdLength + 1, 'x'),
  };
  for (const std::string& id : bad_ids) {
    EXPECT_FALSE(IsValidWorkspaceId(id)) << id;
    EXPECT_FALSE(AerieWorkspacePartition::ConfigFor(&context_, id).has_value())
        << id;
    EXPECT_FALSE(
        AerieWorkspacePartition::ConfigFor(&context_, id, true).has_value())
        << id;
  }
}

TEST_F(WorkspacePartitionTest, WorkspacesAreOffInAnOffTheRecordProfile) {
  content::TestBrowserContext incognito;
  incognito.set_is_off_the_record(true);
  EXPECT_FALSE(
      AerieWorkspacePartition::ConfigFor(&incognito, "personal").has_value());
}

TEST_F(WorkspacePartitionTest, OnlyAWorkspaceConfigNamesAWorkspace) {
  auto config = AerieWorkspacePartition::ConfigFor(&context_, "personal");
  ASSERT_TRUE(config.has_value());
  EXPECT_TRUE(AerieWorkspacePartition::IsWorkspacePartition(*config));
  EXPECT_EQ(AerieWorkspacePartition::WorkspaceIdOf(*config), "personal");

  const auto def = content::StoragePartitionConfig::CreateDefault(&context_);
  EXPECT_FALSE(AerieWorkspacePartition::IsWorkspacePartition(def));
  EXPECT_EQ(AerieWorkspacePartition::WorkspaceIdOf(def), std::nullopt);

  // Another partition domain with a name that would be a valid id.
  const auto other = content::StoragePartitionConfig::Create(
      &context_, "othermodule", "personal", false);
  EXPECT_FALSE(AerieWorkspacePartition::IsWorkspacePartition(other));
  EXPECT_EQ(AerieWorkspacePartition::WorkspaceIdOf(other), std::nullopt);
}

}  // namespace
}  // namespace aerie_workspaces
