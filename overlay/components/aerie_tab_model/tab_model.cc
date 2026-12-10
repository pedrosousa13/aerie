// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_tab_model/tab_model.h"

#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/json/values_util.h"
#include "base/time/clock.h"
#include "base/uuid.h"
#include "components/aerie_tab_model/session_record_id.h"

namespace aerie_tab_model {

TabModel::TabModel(const base::Clock* clock,
                   IdGenerator id_generator,
                   size_t max_change_log_entries)
    : clock_(clock),
      id_generator_(std::move(id_generator)),
      max_change_log_entries_(max_change_log_entries) {
  CHECK(clock_);
  CHECK_GT(max_change_log_entries_, 0u);
  // The Workspace of a fresh profile. Its creation is logged when the read of
  // state.json finds nothing (MergeLoaded), so a stored one is not logged twice.
  base::Time now = clock_->Now();
  Workspace home = NewWorkspace("Personal", "dusk");
  home.id = kDefaultWorkspaceId;
  home.created = now;
  home.modified = now;
  home_workspace_id_ = home.id;
  workspaces_.push_back(std::move(home));
}

TabModel::~TabModel() = default;

void TabModel::AddObserver(TabModelObserver* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.AddObserver(observer);
}

void TabModel::RemoveObserver(TabModelObserver* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.RemoveObserver(observer);
}

std::string TabModel::NewId() const {
  if (id_generator_) {
    return id_generator_.Run();
  }
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

void TabModel::AppendChange(ChangeType type,
                            RecordKind kind,
                            const std::string& record_id,
                            base::Time now) {
  ChangeRecord change;
  change.counter = next_change_++;
  change.id = NewId();
  change.type = type;
  change.kind = kind;
  change.record_id = record_id;
  change.time = now;
  change_log_.push_back(std::move(change));
  while (change_log_.size() > max_change_log_entries_) {
    change_log_.pop_front();
  }
}

void TabModel::Stamp(Record& record, ChangeType type, RecordKind kind) {
  base::Time now = clock_->Now();
  record.modified = now;
  record.change = next_change_;
  AppendChange(type, kind, record.id, now);
}

void TabModel::NotifyChanged() {
  observers_.Notify(&TabModelObserver::OnModelChanged);
}

const TabRecord* TabModel::GetTab(const std::string& id) const {
  auto it = tabs_.find(id);
  return it == tabs_.end() ? nullptr : &it->second;
}

const FolderRecord* TabModel::GetFolder(const std::string& id) const {
  auto it = folders_.find(id);
  return it == folders_.end() ? nullptr : &it->second;
}

size_t TabModel::CountFavorites(const std::string& workspace_id,
                                const std::string& except_id) const {
  size_t count = 0;
  for (const auto& [id, tab] : tabs_) {
    if (tab.section == Section::kFavorite && tab.workspace_id == workspace_id &&
        id != except_id) {
      ++count;
    }
  }
  return count;
}

bool TabModel::PlacementIsValid(const std::string& workspace_id,
                                const std::string& self_folder_id,
                                const std::string& parent) const {
  if (parent.empty()) {
    return true;
  }
  // Walk up from the new parent. Reaching the folder itself is a cycle. The
  // bound stops a loop in damaged data.
  const FolderRecord* folder = GetFolder(parent);
  if (!folder || folder->workspace_id != workspace_id) {
    return false;
  }
  for (size_t steps = 0; folder && steps <= folders_.size(); ++steps) {
    if (!self_folder_id.empty() && folder->id == self_folder_id) {
      return false;
    }
    folder = folder->parent.empty() ? nullptr : GetFolder(folder->parent);
  }
  return true;
}

const Workspace& TabModel::home_workspace() const {
  const Workspace* home = GetWorkspace(home_workspace_id_);
  CHECK(home);
  return *home;
}

const Workspace* TabModel::GetWorkspace(const std::string& id) const {
  for (const Workspace& workspace : workspaces_) {
    if (workspace.id == id) {
      return &workspace;
    }
  }
  return nullptr;
}

Workspace* TabModel::MutableWorkspace(const std::string& id) {
  return const_cast<Workspace*>(std::as_const(*this).GetWorkspace(id));
}

std::string TabModel::AddWorkspace(Workspace workspace) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The cap is the model's, not only the switcher's (issue #349).
  if (workspaces_.size() >= kMaxWorkspaces) {
    return std::string();
  }
  workspace.id = NewId();
  workspace.created = clock_->Now();
  workspace.name = ClampWorkspaceName(workspace.name);
  Stamp(workspace, ChangeType::kAdded, RecordKind::kWorkspace);
  workspaces_.push_back(std::move(workspace));
  const Workspace& added = workspaces_.back();
  observers_.Notify(&TabModelObserver::OnWorkspaceAdded, added);
  NotifyChanged();
  return added.id;
}

bool TabModel::UpdateWorkspace(const std::string& id,
                               base::FunctionRef<void(Workspace&)> mutate) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Workspace* workspace = MutableWorkspace(id);
  if (!workspace) {
    return false;
  }
  const base::Time created = workspace->created;
  mutate(*workspace);
  workspace->id = id;
  workspace->created = created;
  workspace->name = ClampWorkspaceName(workspace->name);
  Stamp(*workspace, ChangeType::kChanged, RecordKind::kWorkspace);
  observers_.Notify(&TabModelObserver::OnWorkspaceChanged, *workspace);
  NotifyChanged();
  return true;
}

bool TabModel::MoveWorkspace(const std::string& id, size_t index) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = std::ranges::find(workspaces_, id, &Workspace::id);
  if (it == workspaces_.end()) {
    return false;
  }
  Workspace moved = std::move(*it);
  workspaces_.erase(it);
  index = std::min(index, workspaces_.size());
  Stamp(moved, ChangeType::kMoved, RecordKind::kWorkspace);
  workspaces_.insert(workspaces_.begin() + index, std::move(moved));
  observers_.Notify(&TabModelObserver::OnWorkspacesReordered);
  NotifyChanged();
  return true;
}

const std::string& TabModel::active_workspace_id(WindowId window) const {
  auto it = active_workspaces_.find(window);
  return it == active_workspaces_.end() ? home_workspace_id_ : it->second;
}

bool TabModel::SetActiveWorkspace(WindowId window, const std::string& id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!GetWorkspace(id) || active_workspace_id(window) == id) {
    return false;
  }
  observers_.Notify(&TabModelObserver::OnActiveWorkspaceWillChange, window,
                    id);
  active_workspaces_[window] = id;
  observers_.Notify(&TabModelObserver::OnActiveWorkspaceChanged, window, id);
  return true;
}

void TabModel::ForgetWindow(WindowId window) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  active_workspaces_.erase(window);
}

bool TabModel::IsActiveInAnyWindow(const std::string& id) const {
  // Only windows that switched are known: a window that never switched shows
  // the home Workspace, which is never removed anyway.
  for (const auto& [window, active] : active_workspaces_) {
    if (active == id) {
      return true;
    }
  }
  return false;
}

std::string TabModel::NeighbourOf(const std::string& id) const {
  auto it = std::ranges::find(workspaces_, id, &Workspace::id);
  if (it == workspaces_.end()) {
    return home_workspace_id_;
  }
  if (it != workspaces_.begin()) {
    return std::prev(it)->id;
  }
  return std::next(it) != workspaces_.end() ? std::next(it)->id
                                            : home_workspace_id_;
}

std::string TabModel::AddTab(TabRecord tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (tab.workspace_id.empty()) {
    tab.workspace_id = home_workspace_id_;
  }
  if (!PlacementIsValid(tab.workspace_id, std::string(), tab.parent)) {
    return std::string();
  }
  if (tab.section == Section::kFavorite &&
      CountFavorites(tab.workspace_id, std::string()) >= kFavoritesCap) {
    return std::string();
  }
  tab.id = NewId();
  tab.created = clock_->Now();
  Stamp(tab, ChangeType::kAdded, RecordKind::kTab);
  const std::string id = tab.id;
  auto [it, inserted] = tabs_.emplace(id, std::move(tab));
  CHECK(inserted);
  observers_.Notify(&TabModelObserver::OnTabAdded, it->second);
  NotifyChanged();
  return id;
}

std::string TabModel::AddFolder(FolderRecord folder) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (folder.workspace_id.empty()) {
    folder.workspace_id = home_workspace_id_;
  }
  if (!PlacementIsValid(folder.workspace_id, std::string(), folder.parent)) {
    return std::string();
  }
  folder.id = NewId();
  folder.created = clock_->Now();
  Stamp(folder, ChangeType::kAdded, RecordKind::kFolder);
  const std::string id = folder.id;
  auto [it, inserted] = folders_.emplace(id, std::move(folder));
  CHECK(inserted);
  observers_.Notify(&TabModelObserver::OnFolderAdded, it->second);
  NotifyChanged();
  return id;
}

bool TabModel::UpdateTab(const std::string& id,
                         base::FunctionRef<void(TabRecord&)> mutate) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = tabs_.find(id);
  if (it == tabs_.end()) {
    return false;
  }
  TabRecord& tab = it->second;
  const base::Time created = tab.created;
  const std::string workspace_id = tab.workspace_id;
  const Section section = tab.section;
  const std::string parent = tab.parent;
  const int position = tab.position;
  mutate(tab);
  tab.id = id;
  tab.created = created;
  tab.workspace_id = workspace_id;
  tab.section = section;
  tab.parent = parent;
  tab.position = position;
  Stamp(tab, ChangeType::kChanged, RecordKind::kTab);
  observers_.Notify(&TabModelObserver::OnTabChanged, tab);
  NotifyChanged();
  return true;
}

bool TabModel::UpdateFolder(const std::string& id,
                            base::FunctionRef<void(FolderRecord&)> mutate) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = folders_.find(id);
  if (it == folders_.end()) {
    return false;
  }
  FolderRecord& folder = it->second;
  const base::Time created = folder.created;
  const std::string workspace_id = folder.workspace_id;
  const Section section = folder.section;
  const std::string parent = folder.parent;
  const int position = folder.position;
  mutate(folder);
  folder.id = id;
  folder.created = created;
  folder.workspace_id = workspace_id;
  folder.section = section;
  folder.parent = parent;
  folder.position = position;
  Stamp(folder, ChangeType::kChanged, RecordKind::kFolder);
  observers_.Notify(&TabModelObserver::OnFolderChanged, folder);
  NotifyChanged();
  return true;
}

bool TabModel::MoveTab(const std::string& id,
                       Section section,
                       const std::string& parent,
                       int position) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = tabs_.find(id);
  if (it == tabs_.end()) {
    return false;
  }
  TabRecord& tab = it->second;
  if (!PlacementIsValid(tab.workspace_id, std::string(), parent)) {
    return false;
  }
  if (section == Section::kFavorite && tab.section != Section::kFavorite &&
      CountFavorites(tab.workspace_id, id) >= kFavoritesCap) {
    return false;
  }
  Placement from{tab.section, tab.parent, tab.position};
  // A tab that enters Favorites remembers where it came from; one that leaves
  // them forgets it (issue #180).
  if (section == Section::kFavorite && tab.section != Section::kFavorite) {
    tab.previous_section = tab.section;
  } else if (section != Section::kFavorite &&
             tab.section == Section::kFavorite) {
    tab.previous_section.reset();
  }
  // A tab that leaves the folder that auto-filed it is no longer filed
  // (issue #139).
  if (tab.parent != parent) {
    tab.filed_by.reset();
  }
  tab.section = section;
  tab.parent = parent;
  tab.position = position;
  Stamp(tab, ChangeType::kMoved, RecordKind::kTab);
  observers_.Notify(&TabModelObserver::OnTabMoved, tab, from);
  NotifyChanged();
  return true;
}

bool TabModel::MoveTabToWorkspace(const std::string& id,
                                  const std::string& workspace_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = tabs_.find(id);
  if (it == tabs_.end() || !it->second.archived_at ||
      !GetWorkspace(workspace_id)) {
    return false;
  }
  TabRecord& tab = it->second;
  Placement from{tab.section, tab.parent, tab.position};
  if (!tab.parent.empty()) {
    tab.filed_by.reset();
  }
  tab.workspace_id = workspace_id;
  tab.parent.clear();
  Stamp(tab, ChangeType::kMoved, RecordKind::kTab);
  observers_.Notify(&TabModelObserver::OnTabMoved, tab, from);
  NotifyChanged();
  return true;
}

bool TabModel::MoveFolder(const std::string& id,
                          Section section,
                          const std::string& parent,
                          int position) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = folders_.find(id);
  if (it == folders_.end()) {
    return false;
  }
  FolderRecord& folder = it->second;
  if (!PlacementIsValid(folder.workspace_id, id, parent)) {
    return false;
  }
  Placement from{folder.section, folder.parent, folder.position};
  folder.section = section;
  folder.parent = parent;
  folder.position = position;
  Stamp(folder, ChangeType::kMoved, RecordKind::kFolder);
  observers_.Notify(&TabModelObserver::OnFolderMoved, folder, from);
  NotifyChanged();
  return true;
}

bool TabModel::RemoveTab(const std::string& id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = tabs_.find(id);
  if (it == tabs_.end()) {
    return false;
  }
  TabRecord tab = std::move(it->second);
  tabs_.erase(it);
  AppendChange(ChangeType::kRemoved, RecordKind::kTab, id, clock_->Now());
  observers_.Notify(&TabModelObserver::OnTabRemoved, tab);
  NotifyChanged();
  return true;
}

bool TabModel::RemoveFolder(const std::string& id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = folders_.find(id);
  if (it == folders_.end()) {
    return false;
  }
  FolderRecord folder = std::move(it->second);
  folders_.erase(it);
  // What was inside moves up one level.
  for (auto& [tab_id, tab] : tabs_) {
    if (tab.parent == id) {
      Placement from{tab.section, tab.parent, tab.position};
      tab.parent = folder.parent;
      tab.filed_by.reset();
      Stamp(tab, ChangeType::kMoved, RecordKind::kTab);
      observers_.Notify(&TabModelObserver::OnTabMoved, tab, from);
    }
  }
  for (auto& [folder_id, child] : folders_) {
    if (child.parent == id) {
      Placement from{child.section, child.parent, child.position};
      child.parent = folder.parent;
      Stamp(child, ChangeType::kMoved, RecordKind::kFolder);
      observers_.Notify(&TabModelObserver::OnFolderMoved, child, from);
    }
  }
  AppendChange(ChangeType::kRemoved, RecordKind::kFolder, id, clock_->Now());
  observers_.Notify(&TabModelObserver::OnFolderRemoved, folder);
  NotifyChanged();
  return true;
}

size_t TabModel::RemoveWorkspace(const std::string& workspace_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Ids first: removal changes the maps.
  std::vector<std::string> tab_ids;
  for (const auto& [id, tab] : tabs_) {
    if (tab.workspace_id == workspace_id) {
      tab_ids.push_back(id);
    }
  }
  std::vector<std::string> folder_ids;
  for (const auto& [id, folder] : folders_) {
    if (folder.workspace_id == workspace_id) {
      folder_ids.push_back(id);
    }
  }
  size_t removed = 0;
  for (const std::string& id : tab_ids) {
    removed += RemoveTab(id);
  }
  for (const std::string& id : folder_ids) {
    removed += RemoveFolder(id);
  }
  // The Workspace record itself (issue #349). Its windows move first, so no
  // window is left on a Workspace that does not exist.
  if (workspace_id != home_workspace_id_) {
    auto it = std::ranges::find(workspaces_, workspace_id, &Workspace::id);
    if (it != workspaces_.end()) {
      const std::string neighbour = NeighbourOf(workspace_id);
      std::vector<WindowId> moved;
      for (const auto& [window, active] : active_workspaces_) {
        if (active == workspace_id) {
          moved.push_back(window);
        }
      }
      for (WindowId window : moved) {
        observers_.Notify(&TabModelObserver::OnActiveWorkspaceWillChange,
                          window, neighbour);
      }
      for (WindowId window : moved) {
        active_workspaces_[window] = neighbour;
      }
      for (WindowId window : moved) {
        observers_.Notify(&TabModelObserver::OnActiveWorkspaceChanged, window,
                          neighbour);
      }
      Workspace gone = std::move(*it);
      workspaces_.erase(it);
      AppendChange(ChangeType::kRemoved, RecordKind::kWorkspace, workspace_id,
                   clock_->Now());
      observers_.Notify(&TabModelObserver::OnWorkspaceRemoved, gone);
      NotifyChanged();
    }
  }
  return removed;
}

base::DictValue TabModel::ToValue() const {
  base::DictValue dict;
  dict.Set("version", kSchemaVersion);
  dict.Set("next_change", base::Int64ToValue(next_change_));
  base::ListValue workspaces;
  for (const Workspace& workspace : workspaces_) {
    workspaces.Append(WorkspaceToValue(workspace));
  }
  dict.Set("workspaces", std::move(workspaces));
  dict.Set("home_workspace", home_workspace_id_);
  base::ListValue tabs;
  for (const auto& [id, tab] : tabs_) {
    tabs.Append(TabToValue(tab));
  }
  dict.Set("tabs", std::move(tabs));
  base::ListValue folders;
  for (const auto& [id, folder] : folders_) {
    folders.Append(FolderToValue(folder));
  }
  dict.Set("folders", std::move(folders));
  base::ListValue changes;
  for (const ChangeRecord& change : change_log_) {
    changes.Append(ChangeToValue(change));
  }
  dict.Set("changes", std::move(changes));
  return dict;
}

void TabModel::MergeLoaded(std::optional<ModelState> stored) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  loaded_ = true;
  if (!stored) {
    Workspace* home = MutableWorkspace(home_workspace_id_);
    if (home && home->change == 0) {
      Stamp(*home, ChangeType::kAdded, RecordKind::kWorkspace);
      NotifyChanged();
    }
    observers_.Notify(&TabModelObserver::OnModelLoaded);
    return;
  }

  // Put this run's counters behind the stored ones.
  const int64_t shift = stored->next_change - 1;
  for (auto& [id, tab] : tabs_) {
    tab.change += shift;
  }
  for (auto& [id, folder] : folders_) {
    folder.change += shift;
  }
  for (ChangeRecord& change : change_log_) {
    change.counter += shift;
  }
  next_change_ += shift;

  std::deque<ChangeRecord> log;
  for (ChangeRecord& change : stored->changes) {
    log.push_back(std::move(change));
  }
  for (ChangeRecord& change : change_log_) {
    log.push_back(std::move(change));
  }
  change_log_ = std::move(log);
  while (change_log_.size() > max_change_log_entries_) {
    change_log_.pop_front();
  }

  // The Workspaces made or edited before the read finished lose to the stored
  // ones: nothing writes them that early (the switcher waits for the read).
  const std::string old_workspace_id = home_workspace_id_;
  workspaces_ = std::move(stored->workspaces);
  home_workspace_id_ = std::move(stored->home_workspace_id);
  // A window that switched to a Workspace the file does not have goes home.
  std::erase_if(active_workspaces_, [this](const auto& entry) {
    return !GetWorkspace(entry.second);
  });

  for (TabRecord& tab : stored->tabs) {
    stored_tab_ids_.insert(tab.id);
    // Open when it was saved: it waits for a restored tab to claim it.
    if (tab.section == Section::kToday && !tab.sleeping && !tab.archived_at) {
      awaiting_restore_.insert(tab.id);
    }
    tabs_.emplace(tab.id, std::move(tab));
  }
  for (FolderRecord& folder : stored->folders) {
    folders_.emplace(folder.id, std::move(folder));
  }

  if (home_workspace_id_ != old_workspace_id) {
    for (auto& [id, tab] : tabs_) {
      if (tab.workspace_id == old_workspace_id) {
        tab.workspace_id = home_workspace_id_;
        Stamp(tab, ChangeType::kChanged, RecordKind::kTab);
      }
    }
    for (auto& [id, folder] : folders_) {
      if (folder.workspace_id == old_workspace_id) {
        folder.workspace_id = home_workspace_id_;
        Stamp(folder, ChangeType::kChanged, RecordKind::kFolder);
      }
    }
  }

  NotifyChanged();
  observers_.Notify(&TabModelObserver::OnModelLoaded);
}

std::string TabModel::ClaimRestoredTab(std::string_view raw_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The id is checked where it is read (StashRestoredRecordId) and again here:
  // the second check is deliberate defence in depth, so that the model does not
  // rely on its callers.
  std::optional<std::string> id = ParseSessionRecordId(raw_id);
  if (!id) {
    return std::string();
  }
  auto it = awaiting_restore_.find(*id);
  if (it == awaiting_restore_.end()) {
    return std::string();
  }
  // Only the set says what can be claimed; the record must still be there and
  // still be an open Today tab.
  const TabRecord* record = GetTab(*id);
  if (!record || record->section != Section::kToday || record->sleeping ||
      record->archived_at) {
    awaiting_restore_.erase(it);
    return std::string();
  }
  std::string claimed = std::move(*id);
  awaiting_restore_.erase(it);
  return claimed;
}

std::string TabModel::ClaimRestoredTabInPlaceOf(const std::string& fresh_id,
                                                std::string_view raw_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const TabRecord* fresh = GetTab(fresh_id);
  // The record that is replaced must be one this run made for the tab.
  if (!fresh || fresh->section != Section::kToday ||
      stored_tab_ids_.contains(fresh_id)) {
    return std::string();
  }
  std::string claimed = ClaimRestoredTab(raw_id);
  if (!claimed.empty()) {
    RemoveTab(fresh_id);
  }
  return claimed;
}

bool TabModel::MarkAwaitingRestore(const std::string& id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const TabRecord* record = GetTab(id);
  if (!record || record->section != Section::kToday || record->sleeping ||
      record->archived_at) {
    return false;
  }
  awaiting_restore_.insert(id);
  return true;
}

bool TabModel::IsAwaitingRestore(const std::string& id) const {
  return awaiting_restore_.contains(id);
}

size_t TabModel::RemoveUnclaimedRestoredTabs() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::set<std::string> unclaimed;
  unclaimed.swap(awaiting_restore_);
  size_t removed = 0;
  for (const std::string& id : unclaimed) {
    if (RemoveTab(id)) {
      ++removed;
    }
  }
  return removed;
}

}  // namespace aerie_tab_model
