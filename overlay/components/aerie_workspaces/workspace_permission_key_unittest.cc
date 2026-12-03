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

WorkspacePermissionKey Key(const char* id) {
  return WorkspacePermissionKey(*WorkspaceId::FromString(id));
}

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
  const WorkspacePermissionKey a = Key("ws-a");
  const WorkspacePermissionKey b = Key("ws-b");
  ASSERT_TRUE(a.is_workspace());
  const GURL in_a = a.Fold(Origin());
  const GURL in_b = b.Fold(Origin());
  EXPECT_TRUE(in_a.is_valid());
  EXPECT_NE(in_a, Origin());
  EXPECT_NE(in_a, in_b);
  // A grant stored under one key is never found under another.
  EXPECT_NE(in_a.host(), in_b.host());
  // The same Workspace and origin always give the same key (read = write).
  EXPECT_EQ(in_a, Key("ws-a").Fold(Origin()));
}

TEST(WorkspacePermissionKeyTest, TwoOriginsOfOneWorkspaceHaveTwoKeys) {
  const WorkspacePermissionKey a = Key("ws-a");
  EXPECT_NE(a.Fold(GURL("https://example.test")),
            a.Fold(GURL("http://example.test")));
  EXPECT_NE(a.Fold(GURL("https://example.test")),
            a.Fold(GURL("https://example.test:8443")));
  EXPECT_NE(a.Fold(GURL("https://a.example.test")),
            a.Fold(GURL("https://example.test")));
}

TEST(WorkspacePermissionKeyTest, TheKeyCannotBeLoadedByAWebPage) {
  const GURL folded = Key("ws-a").Fold(Origin());
  EXPECT_TRUE(folded.DomainIs("invalid"));
  // A very long origin still gives labels a resolver would accept.
  const GURL long_origin("https://" + std::string(200, 'a') + ".test");
  for (const std::string& label : base::SplitString(
           Key("ws-a").Fold(long_origin).host(), ".",
           base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    EXPECT_LE(label.size(), 63u);
  }
}

TEST(WorkspacePermissionKeyTest, AnEmptyOrInvalidURLStaysAsItIs) {
  const WorkspacePermissionKey a = Key("ws-a");
  EXPECT_EQ(a.Fold(GURL()), GURL());
  EXPECT_EQ(a.Fold(GURL("not a url")), GURL("not a url"));
}

TEST(WorkspacePermissionKeyTest, OwnsOnlyTheKeysOfItsOwnWorkspace) {
  const WorkspacePermissionKey a = Key("ws-a");
  const WorkspacePermissionKey b = Key("ws-b");
  const WorkspacePermissionKey tail = Key("a");  // "ws-a" ends in "a".
  EXPECT_TRUE(a.Owns(a.Fold(Origin())));
  EXPECT_FALSE(a.Owns(b.Fold(Origin())));
  EXPECT_FALSE(tail.Owns(a.Fold(Origin())));
  EXPECT_FALSE(a.Owns(Origin()));
  EXPECT_FALSE(WorkspacePermissionKey().Owns(a.Fold(Origin())));
}

TEST(WorkspacePermissionKeyTest, OwnsAPatternOfItsOwnKeyOnly) {
  const WorkspacePermissionKey a = Key("ws-a");
  const std::string host(a.Fold(Origin()).host());
  EXPECT_TRUE(a.OwnsPattern("[*.]" + host));
  EXPECT_TRUE(a.OwnsPattern("https://[*.]" + host + ":8443"));
  EXPECT_TRUE(a.OwnsPattern(host));
  EXPECT_FALSE(Key("ws-b").OwnsPattern("[*.]" + host));
  EXPECT_FALSE(Key("a").OwnsPattern("[*.]" + host));
  EXPECT_FALSE(a.OwnsPattern("[*.]example.test"));
  EXPECT_FALSE(a.OwnsPattern("[*.]" + host + "x"));
  EXPECT_FALSE(WorkspacePermissionKey().OwnsPattern("[*.]" + host));
}

// A Workspace-domain partition whose name is no valid id is not the default
// partition: a worker there must never read the grants of the plain profile
// origin, so the key is denied (fail closed).
TEST(WorkspacePermissionKeyTest, ABadPartitionNameIsADeniedKey) {
  content::BrowserTaskEnvironment task_environment;
  content::TestBrowserContext context;
  for (const char* bad : {"..", "a/b", "A", "a.b", "a b", ""}) {
    const WorkspacePermissionKey key = WorkspacePermissionKey::ForPartition(
        content::StoragePartitionConfig::Create(
            &context, content::kAerieWorkspacePartitionDomain, bad, false));
    EXPECT_TRUE(key.is_denied()) << bad;
    EXPECT_FALSE(key.is_workspace()) << bad;
  }
}

TEST(WorkspacePermissionKeyTest, ADeniedKeyNeverFoldsToThePlainOrigin) {
  const WorkspacePermissionKey denied = WorkspacePermissionKey::Denied();
  EXPECT_TRUE(denied.is_denied());
  EXPECT_NE(denied.Fold(Origin()), Origin());
  EXPECT_TRUE(denied.Fold(Origin()).DomainIs("invalid"));
  // It is not the key of any Workspace either.
  EXPECT_NE(denied.Fold(Origin()), Key("ws-a").Fold(Origin()));
  EXPECT_FALSE(denied.Owns(denied.Fold(Origin())));
}

TEST(WorkspacePermissionKeyTest, OnlyAWorkspacePartitionMakesAWorkspaceKey) {
  content::BrowserTaskEnvironment task_environment;
  content::TestBrowserContext context;
  auto workspace = AerieWorkspacePartition::ConfigFor(&context, "ws-a");
  ASSERT_TRUE(workspace.has_value());
  EXPECT_EQ(WorkspacePermissionKey::ForPartition(*workspace),
            Key("ws-a"));
  EXPECT_FALSE(WorkspacePermissionKey::ForPartition(
                   content::StoragePartitionConfig::CreateDefault(&context))
                   .is_workspace());
  // Another domain with a valid-looking name is not a Workspace.
  EXPECT_FALSE(WorkspacePermissionKey::ForPartition(
                   content::StoragePartitionConfig::Create(
                       &context, "someotherdomain", "ws-a", false))
                   .is_workspace());
  EXPECT_FALSE(WorkspacePermissionKey::ForPartition(
                   content::StoragePartitionConfig::CreateDefault(&context))
                   .is_denied());
}

// A worker whose process is unknown cannot be placed in a Workspace, so it
// gets no grant at all.
TEST(WorkspacePermissionKeyTest, AWorkerWithNoProcessIsDenied) {
  EXPECT_TRUE(WorkspacePermissionKey::ForProcess(nullptr).is_denied());
}

// A frame lookup with no frame is the pre-folded worker path (the origins are
// folded by the caller), so it stays the plain key.
TEST(WorkspacePermissionKeyTest, ANullFrameIsThePlainKey) {
  const WorkspacePermissionKey key = WorkspacePermissionKey::ForFrame(nullptr);
  EXPECT_FALSE(key.is_workspace());
  EXPECT_FALSE(key.is_denied());
}

}  // namespace
}  // namespace aerie_workspaces
