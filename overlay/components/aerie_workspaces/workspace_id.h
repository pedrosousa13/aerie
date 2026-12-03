// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ID_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ID_H_

#include <algorithm>
#include <compare>
#include <optional>
#include <string>
#include <string_view>

#include "base/strings/string_util.h"

// Header only, with no dependency beyond //base, so that content-level headers
// (the permission key) can include it too.

namespace aerie_workspaces {

// The longest Workspace id that names a partition.
inline constexpr size_t kMaxWorkspaceIdLength = 64;

// A Workspace id is 1 to kMaxWorkspaceIdLength lowercase ASCII letters,
// digits and '-' (ids are random UUIDs, ADR 0006; Chromium wants a lowercase
// partition name).
// The id becomes the partition name and part of a path, so nothing else may
// reach it (ADR 0006, issues #343 and #344): no '/', no "..", no empty id.
inline bool IsValidWorkspaceId(std::string_view id) {
  return !id.empty() && id.size() <= kMaxWorkspaceIdLength &&
         std::ranges::all_of(id, [](char c) {
           return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-';
         });
}

// A Workspace id that passed IsValidWorkspaceId. Only FromString makes one, so
// code that holds a WorkspaceId needs no check of its own. A string is
// validated once, where it enters: a pref read, a partition config, a test
// helper. The id is never logged or sent.
class WorkspaceId {
 public:
  // nullopt for an id that fails IsValidWorkspaceId.
  static std::optional<WorkspaceId> FromString(std::string_view id) {
    if (!IsValidWorkspaceId(id)) {
      return std::nullopt;
    }
    return WorkspaceId(std::string(id));
  }

  const std::string& value() const { return value_; }

  friend bool operator==(const WorkspaceId&, const WorkspaceId&) = default;
  friend auto operator<=>(const WorkspaceId&, const WorkspaceId&) = default;

 private:
  explicit WorkspaceId(std::string value) : value_(std::move(value)) {}

  std::string value_;
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_ID_H_
