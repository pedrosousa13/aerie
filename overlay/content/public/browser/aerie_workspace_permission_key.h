// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The Workspace key of a permission grant (issue #344, ADR 0006, gap G2 and
// decision D2). Header only, with no dependency beyond //base, //url and the
// content public headers, so that components/permissions can include it as it
// includes aerie_workspace_partition.h.

#ifndef CONTENT_PUBLIC_BROWSER_AERIE_WORKSPACE_PERMISSION_KEY_H_
#define CONTENT_PUBLIC_BROWSER_AERIE_WORKSPACE_PERMISSION_KEY_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/strings/string_util.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "content/public/browser/aerie_workspace_partition.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "url/gurl.h"

namespace aerie_workspaces {

// HostContentSettingsMap is one map for the whole profile, keyed by origin. A
// grant of a Workspace is kept in that map under a different origin: the real
// origin, folded with the id of the Workspace into a host that no web page can
// load (the `.invalid` top-level domain, RFC 6761). The read and the write fold
// the same way, so a grant made in Workspace A is stored under a key that
// Workspace B never looks up, and a Workspace that never had a grant reads
// none.
//
// The default partition, which is no Workspace, keeps the plain origin and the
// plain profile map.
//
// A partition that claims to be a Workspace's but cannot be placed (a bad
// partition name, a worker with no process) is not the default partition: its
// key is "denied", which folds to a key that no grant is ever stored under, and
// which a caller turns into a denial. Falling back to the plain origin would
// hand the profile's grants to a Workspace worker (fail closed).
//
// The key holds only a WorkspaceId (workspace_id.h: lowercase letters, digits
// and '-'); any other partition counts as the default one. The id is never
// logged or sent.
class WorkspacePermissionKey {
 public:
  // The key of the default partition: no Workspace.
  WorkspacePermissionKey() = default;

  // The key of Workspace `workspace_id`.
  explicit WorkspacePermissionKey(const WorkspaceId& workspace_id)
      : workspace_id_(workspace_id.value()) {}

  // The key of a request that cannot be placed. See the class comment.
  static WorkspacePermissionKey Denied() {
    WorkspacePermissionKey key;
    key.denied_ = true;
    return key;
  }

  static WorkspacePermissionKey ForPartition(
      const content::StoragePartitionConfig& config) {
    if (config.partition_domain() != content::kAerieWorkspacePartitionDomain) {
      return WorkspacePermissionKey();
    }
    // A Workspace-domain partition whose name is no valid id is denied.
    std::optional<WorkspaceId> id =
        WorkspaceId::FromString(config.partition_name());
    return id ? WorkspacePermissionKey(*id) : Denied();
  }

  // The key of the Workspace whose partition holds the frame. Null: default
  // (the lookup of a worker, whose origins the caller folded already).
  static WorkspacePermissionKey ForFrame(content::RenderFrameHost* frame) {
    return frame ? ForProcess(frame->GetProcess()) : WorkspacePermissionKey();
  }

  // The key of the Workspace whose partition holds the process (a worker has a
  // process and no frame). A null process, or one with no partition, is
  // denied: the Workspace is not known, and the plain origin is not its own.
  static WorkspacePermissionKey ForProcess(content::RenderProcessHost* host) {
    if (!host || !host->GetStoragePartition()) {
      return Denied();
    }
    return ForPartition(host->GetStoragePartition()->GetConfig());
  }

  bool is_workspace() const { return !workspace_id_.empty(); }
  bool is_denied() const { return denied_; }
  const std::string& workspace_id() const { return workspace_id_; }

  // The URL to look up or write in the profile's content settings for
  // `origin`. For the default key, `origin` itself; for an empty or invalid
  // URL, also `origin` (a wildcard secondary origin stays a wildcard). For a
  // Workspace:
  // https://<hex of the origin, in labels>.<id>.grants.aerie.invalid/
  // The hex is the whole serialisation of the origin, so two origins never
  // share a key and nothing is hashed. For a denied key, a fixed key that no
  // grant is stored under.
  GURL Fold(const GURL& origin) const {
    if (denied_) {
      return GURL(std::string("https://denied") + kHostSuffix + "/");
    }
    if (!is_workspace() || !origin.is_valid() || origin.is_empty()) {
      return origin;
    }
    const std::string hex = base::ToLowerASCII(HexOf(origin.spec()));
    std::string host;
    for (size_t i = 0; i < hex.size(); i += kLabelLength) {
      host += hex.substr(i, kLabelLength);
      host += '.';
    }
    host += workspace_id_;
    host += kHostSuffix;
    return GURL("https://" + host + "/");
  }

  // True when `url` is a key that this Workspace's Fold made: erasing the
  // Workspace removes every grant for which this holds.
  bool Owns(const GURL& url) const {
    if (!is_workspace() || !url.is_valid() || !url.SchemeIs("https")) {
      return false;
    }
    const std::string suffix = "." + workspace_id_ + kHostSuffix;
    const std::string_view host = url.host();
    return host.size() > suffix.size() && host.ends_with(suffix);
  }

  // The same for a content-settings pattern as its string form (the pattern
  // that SetContentSettingDefaultScope made from a folded URL, for example
  // "[*.]<hex>.<id>.grants.aerie.invalid" or the same with a scheme and a
  // port). Erasing a Workspace removes the settings whose primary pattern this
  // says is its own.
  bool OwnsPattern(std::string_view pattern) const {
    if (!is_workspace()) {
      return false;
    }
    const std::string suffix = "." + workspace_id_ + kHostSuffix;
    const size_t at = pattern.find(suffix);
    if (at == std::string_view::npos) {
      return false;
    }
    const size_t end = at + suffix.size();
    return end == pattern.size() || pattern[end] == ':' || pattern[end] == '/';
  }

  friend bool operator==(const WorkspacePermissionKey&,
                         const WorkspacePermissionKey&) = default;

 private:
  static constexpr char kHostSuffix[] = ".grants.aerie.invalid";
  // A DNS label is 63 characters at most.
  static constexpr size_t kLabelLength = 60;

  static std::string HexOf(std::string_view bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char c : bytes) {
      out += kDigits[c >> 4];
      out += kDigits[c & 15];
    }
    return out;
  }

  std::string workspace_id_;
  bool denied_ = false;
};

}  // namespace aerie_workspaces

#endif  // CONTENT_PUBLIC_BROWSER_AERIE_WORKSPACE_PERMISSION_KEY_H_
