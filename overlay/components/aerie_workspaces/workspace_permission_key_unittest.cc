// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "content/public/browser/aerie_workspace_permission_key.h"

#include "base/strings/string_split.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace aerie_workspaces {
namespace {

GURL Origin() {
  return GURL("https://example.test");
}

TEST(WorkspacePermissionKeyTest, TheDefaultPartitionKeepsTheProfileOrigin) {
  const WorkspacePermissionKey key;
  EXPECT_FALSE(key.is_workspace());
  EXPECT_EQ(key.Fold(Origin()), Origin());
  EXPECT_EQ(key.Fold(GURL()), GURL());
}

TEST(WorkspacePermissionKeyTest, AWorkspaceFoldsItsIdIntoTheLookup) {
  const WorkspacePermissionKey a("ws-a");
  const WorkspacePermissionKey b("ws-b");
  ASSERT_TRUE(a.is_workspace());
  const GURL in_a = a.Fold(Origin());
  const GURL in_b = b.Fold(Origin());
  EXPECT_TRUE(in_a.is_valid());
  EXPECT_NE(in_a, Origin());
  EXPECT_NE(in_a, in_b);
  // A grant stored under one key is never found under another.
  EXPECT_NE(in_a.host(), in_b.host());
  // The same Workspace and origin always give the same key (read = write).
  EXPECT_EQ(in_a, WorkspacePermissionKey("ws-a").Fold(Origin()));
}

TEST(WorkspacePermissionKeyTest, TwoOriginsOfOneWorkspaceHaveTwoKeys) {
  const WorkspacePermissionKey a("ws-a");
  EXPECT_NE(a.Fold(GURL("https://example.test")),
            a.Fold(GURL("http://example.test")));
  EXPECT_NE(a.Fold(GURL("https://example.test")),
            a.Fold(GURL("https://example.test:8443")));
  EXPECT_NE(a.Fold(GURL("https://a.example.test")),
            a.Fold(GURL("https://example.test")));
}

TEST(WorkspacePermissionKeyTest, TheKeyCannotBeLoadedByAWebPage) {
  const GURL folded = WorkspacePermissionKey("ws-a").Fold(Origin());
  EXPECT_TRUE(folded.DomainIs("invalid"));
  // A very long origin still gives labels a resolver would accept.
  const GURL long_origin("https://" + std::string(200, 'a') + ".test");
  for (const std::string& label : base::SplitString(
           WorkspacePermissionKey("ws-a").Fold(long_origin).host(), ".",
           base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    EXPECT_LE(label.size(), 63u);
  }
}

TEST(WorkspacePermissionKeyTest, AnEmptyOrInvalidURLStaysAsItIs) {
  const WorkspacePermissionKey a("ws-a");
  EXPECT_EQ(a.Fold(GURL()), GURL());
  EXPECT_EQ(a.Fold(GURL("not a url")), GURL("not a url"));
}

TEST(WorkspacePermissionKeyTest, OwnsOnlyTheKeysOfItsOwnWorkspace) {
  const WorkspacePermissionKey a("ws-a");
  const WorkspacePermissionKey b("ws-b");
  const WorkspacePermissionKey tail("a");  // "ws-a" ends in "a".
  EXPECT_TRUE(a.Owns(a.Fold(Origin())));
  EXPECT_FALSE(a.Owns(b.Fold(Origin())));
  EXPECT_FALSE(tail.Owns(a.Fold(Origin())));
  EXPECT_FALSE(a.Owns(Origin()));
  EXPECT_FALSE(WorkspacePermissionKey().Owns(a.Fold(Origin())));
}

TEST(WorkspacePermissionKeyTest, OwnsAPatternOfItsOwnKeyOnly) {
  const WorkspacePermissionKey a("ws-a");
  const std::string host = a.Fold(Origin()).host();
  EXPECT_TRUE(a.OwnsPattern("[*.]" + host));
  EXPECT_TRUE(a.OwnsPattern("https://[*.]" + host + ":8443"));
  EXPECT_TRUE(a.OwnsPattern(host));
  EXPECT_FALSE(WorkspacePermissionKey("ws-b").OwnsPattern("[*.]" + host));
  EXPECT_FALSE(WorkspacePermissionKey("a").OwnsPattern("[*.]" + host));
  EXPECT_FALSE(a.OwnsPattern("[*.]example.test"));
  EXPECT_FALSE(a.OwnsPattern("[*.]" + host + "x"));
  EXPECT_FALSE(WorkspacePermissionKey().OwnsPattern("[*.]" + host));
}

TEST(WorkspacePermissionKeyTest, ABadIdIsTheDefaultKey) {
  for (const char* bad : {"", "..", "a/b", "A", "a.b", "a b"}) {
    EXPECT_FALSE(WorkspacePermissionKey(bad).is_workspace()) << bad;
    EXPECT_FALSE(IsValidWorkspaceId(bad)) << bad;
  }
  // The key accepts what the id check of the partition accepts.
  for (const char* good : {"personal", "ws-1", "0b7e1c2a-4f3d"}) {
    EXPECT_TRUE(WorkspacePermissionKey(good).is_workspace()) << good;
    EXPECT_TRUE(IsValidWorkspaceId(good)) << good;
  }
  EXPECT_FALSE(
      WorkspacePermissionKey(std::string(kMaxWorkspaceIdLength + 1, 'x'))
          .is_workspace());
}

TEST(WorkspacePermissionKeyTest, OnlyAWorkspacePartitionMakesAWorkspaceKey) {
  content::BrowserTaskEnvironment task_environment;
  content::TestBrowserContext context;
  auto workspace = AerieWorkspacePartition::ConfigFor(&context, "ws-a");
  ASSERT_TRUE(workspace.has_value());
  EXPECT_EQ(WorkspacePermissionKey::ForPartition(*workspace),
            WorkspacePermissionKey("ws-a"));
  EXPECT_FALSE(WorkspacePermissionKey::ForPartition(
                   content::StoragePartitionConfig::CreateDefault(&context))
                   .is_workspace());
  // Another domain with a valid-looking name is not a Workspace.
  EXPECT_FALSE(WorkspacePermissionKey::ForPartition(
                   content::StoragePartitionConfig::Create(
                       &context, "someotherdomain", "ws-a", false))
                   .is_workspace());
  EXPECT_FALSE(WorkspacePermissionKey::ForFrame(nullptr).is_workspace());
  EXPECT_FALSE(WorkspacePermissionKey::ForProcess(nullptr).is_workspace());
}

}  // namespace
}  // namespace aerie_workspaces
