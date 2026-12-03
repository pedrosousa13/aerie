// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_LIST_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_LIST_H_

#include <set>

#include "base/memory/raw_ptr.h"
#include "components/aerie_workspaces/workspace_id.h"

class PrefRegistrySimple;
class PrefService;

namespace aerie_tab_model {
class TabModel;
enum class LoadStatus;
}

namespace aerie_workspaces {

// The profile pref that lists the Workspaces that exist: a list of Workspace
// ids (issue #344, ADR 0006 constraint 7). It is the one source of truth for
// which Workspaces there are. "Clear browsing data", erase and orphan
// detection enumerate it, not the tabs: a Workspace with no tab and no folder
// is still a Workspace, and its data is not an orphan.
inline constexpr char kWorkspaceListPref[] = "aerie.workspaces.list";
// Set once the list was seeded from the Tab Model. The seed is a migration of a
// profile from before the list, and it runs once: after it, a Workspace that
// leaves the list stays out even if an old tab record still names it.
inline constexpr char kWorkspaceListSeededPref[] =
    "aerie.workspaces.list_seeded";

// Reads and writes the list. Every entry is read back as a WorkspaceId, and an
// entry that is not a valid id is dropped (the pref came from disk).
class WorkspaceList {
 public:
  // Called from aerie_tab_model::RegisterProfilePrefs.
  static void RegisterProfilePrefs(PrefRegistrySimple* registry);

  // `prefs` must outlive this object and have the pref registered.
  explicit WorkspaceList(PrefService* prefs);

  // Lists `workspace_id`. False when it was listed already.
  bool Add(const WorkspaceId& workspace_id);
  // Unlists `workspace_id`. False when it was not listed.
  bool Remove(const WorkspaceId& workspace_id);
  bool Contains(const WorkspaceId& workspace_id) const;
  std::set<WorkspaceId> All() const;

  // The migration of a profile that has Workspaces and no list: lists the
  // Workspace of the Tab Model and every Workspace that one of its tabs
  // (archived ones too) or folders names, so that none of them is seen as an
  // orphan. An id that is not valid is dropped. Keeps what is listed. Runs
  // once per profile: later calls do nothing.
  //
  // Seeds only from a model that was read cleanly (`status` kOk): a missing,
  // corrupt or newer-schema file says nothing about which Workspaces exist, and
  // a list seeded from it would hold home only. For any other status nothing
  // is seeded and the seed stays open for a later start. Returns whether it
  // seeded.
  bool Seed(const aerie_tab_model::TabModel& model,
            aerie_tab_model::LoadStatus status);

 private:
  const raw_ptr<PrefService> prefs_;
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_LIST_H_
