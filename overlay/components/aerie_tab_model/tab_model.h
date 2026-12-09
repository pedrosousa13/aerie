// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_H_
#define COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_H_

#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "base/sequence_checker.h"
#include "components/aerie_tab_model/tab_model_observer.h"
#include "components/aerie_tab_model/tab_model_types.h"

namespace base {
class Clock;
}

namespace aerie_tab_model {

// The tabs, folders and Workspaces of a profile (issues #176 and #349). Headless:
// no Views, no Chromium tab. It lives on one sequence. Time comes from the
// injected clock, so tests control `modified`, the change log and, later, the
// auto-archive and sleep timers.
//
// Every write stamps the record (`modified`, `change`), appends a ChangeRecord
// to a bounded log and tells the observers. The model does not read or write
// files; see TabModelPersistence.
class TabModel {
 public:
  using IdGenerator = base::RepeatingCallback<std::string()>;

  // `clock` must outlive the model. An empty `id_generator` makes random UUIDs.
  explicit TabModel(const base::Clock* clock,
                    IdGenerator id_generator = IdGenerator(),
                    size_t max_change_log_entries = kMaxChangeLogEntries);
  TabModel(const TabModel&) = delete;
  TabModel& operator=(const TabModel&) = delete;
  ~TabModel();

  void AddObserver(TabModelObserver* observer);
  void RemoveObserver(TabModelObserver* observer);

  // The Workspaces, in the user's order (issue #349): 1 to kMaxWorkspaces.
  // A new model has one, the home Workspace: "Personal", colour `dusk`, theme
  // `default`, mode `default`.
  const std::vector<Workspace>& workspaces() const { return workspaces_; }
  // The home Workspace. It is never removed. What runs extensions with no
  // setting and what a call with no tab reads (ADR 0006, D3).
  const Workspace& home_workspace() const;
  const std::string& home_workspace_id() const { return home_workspace_id_; }
  // Null for an unknown id.
  const Workspace* GetWorkspace(const std::string& id) const;

  // Adds `workspace` after the others and returns its new id. The model sets
  // id, created, modified and change, and cuts the name to
  // kMaxWorkspaceNameLength characters. Returns an empty string, and adds
  // nothing, when kMaxWorkspaces Workspaces exist.
  std::string AddWorkspace(Workspace workspace);
  // Calls `mutate` on Workspace `id` and logs a change. The id and created
  // time are put back after it, and the name is cut to the cap. Returns false
  // for an unknown id.
  bool UpdateWorkspace(const std::string& id,
                       base::FunctionRef<void(Workspace&)> mutate);
  // Moves Workspace `id` to `index` of the list (clamped to the end). False
  // for an unknown id.
  bool MoveWorkspace(const std::string& id, size_t index);

  // The active Workspace of window `window` (issue #349): the home Workspace
  // until the window switches. Kept in memory only.
  const std::string& active_workspace_id(WindowId window) const;
  // Switches `window` to Workspace `id` and tells the observers. False, and
  // nothing changes, for an unknown id or the Workspace that is already active.
  bool SetActiveWorkspace(WindowId window, const std::string& id);
  // The window is gone: forget its active Workspace.
  void ForgetWindow(WindowId window);
  // True when some window shows Workspace `id`.
  bool IsActiveInAnyWindow(const std::string& id) const;
  // Where a window that shows Workspace `id` goes when it is removed: the
  // Workspace before it in the list, else the one after it, else the home
  // Workspace (also for an unknown id).
  std::string NeighbourOf(const std::string& id) const;

  const TabRecord* GetTab(const std::string& id) const;
  const FolderRecord* GetFolder(const std::string& id) const;
  const std::map<std::string, TabRecord>& tabs() const { return tabs_; }
  const std::map<std::string, FolderRecord>& folders() const { return folders_; }

  // Adds `tab` and returns its new id. The model sets id, created, modified and
  // change. An empty `workspace_id` becomes the Workspace's. Returns an empty
  // string, and adds nothing, when the parent folder does not exist or the
  // Favorites cap (kFavoritesCap) is reached.
  std::string AddTab(TabRecord tab);
  std::string AddFolder(FolderRecord folder);

  // Calls `mutate` on the record and logs a change. The placement fields (workspace,
  // section, parent, position) and the id and created time are put back after
  // `mutate`: use MoveTab to change them. Returns false for an unknown id.
  bool UpdateTab(const std::string& id,
                 base::FunctionRef<void(TabRecord&)> mutate);
  bool UpdateFolder(const std::string& id,
                    base::FunctionRef<void(FolderRecord&)> mutate);

  // Returns false, and changes nothing, for an unknown id or parent, a parent
  // in another Workspace, a folder moved into itself or below itself, or a
  // move into Favorites that would pass the cap.
  bool MoveTab(const std::string& id,
               Section section,
               const std::string& parent,
               int position);
  // Moves the archived record `id` to Workspace `workspace_id`, at the top
  // level of its section (issue #349): what restores an archived tab whose
  // own Workspace is gone (only data from elsewhere has one) uses it, so the
  // tab's row shows in the Workspace it opens in. Returns false, and changes
  // nothing, for an unknown id or Workspace, or a record that is not archived:
  // an open tab is made in its Workspace's storage partition and cannot change
  // Workspace.
  bool MoveTabToWorkspace(const std::string& id,
                          const std::string& workspace_id);
  bool MoveFolder(const std::string& id,
                  Section section,
                  const std::string& parent,
                  int position);

  bool RemoveTab(const std::string& id);
  // What was inside the folder moves up to the folder's own parent.
  bool RemoveFolder(const std::string& id);

  // Removes every record of Workspace `workspace_id`: its tabs, the archived
  // records among them (an archived record is a tab record that no row shows),
  // and its folders, then the Workspace record itself (issue #349). Records of
  // other Workspaces stay. A window that showed the Workspace switches to the
  // one before it in the list (the one after it, for the first). The home
  // Workspace keeps its record; only its tabs and folders go. Returns how many
  // tab and folder records were removed. Only the erase calls it
  // (TabModelService::EraseWorkspaceData, issue #344): the partition, history
  // and grants go with it there.
  size_t RemoveWorkspace(const std::string& workspace_id);

  const std::deque<ChangeRecord>& change_log() const { return change_log_; }
  // The counter the next write gets.
  int64_t next_change() const { return next_change_; }

  // The JSON of state.json.
  base::DictValue ToValue() const;

  // Joins what was read from disk with what this run wrote while the read was
  // going on. The stored records and log come first; this run's records keep
  // their ids, and their counters move up behind the stored ones. A stored
  // Today tab that was neither sleeping nor archived was open in the run that
  // saved it. It is kept, and it waits for a restored tab to claim it (issue
  // #223, ClaimRestoredTab); what no tab claims by the end of the restore pass
  // is removed by RemoveUnclaimedRestoredTabs. Pass nullopt when there is
  // nothing stored. Then tells the observers with OnModelLoaded.
  void MergeLoaded(std::optional<ModelState> stored);
  // True once MergeLoaded has run.
  bool loaded() const { return loaded_; }

  // The join with session restore (issue #223). A restored tab carries the id
  // of the record it had in the run that saved the session. `raw_id` is that
  // value as it came from the session file: untrusted. It is checked
  // (ParseSessionRecordId), and then only looked up, never used to index
  // anything else.
  //
  // Returns the id of the record that the tab re-attaches to, and the record is
  // no longer waiting. The record keeps its section, folder, position and
  // manual name; nothing is written. Returns an empty string, and changes
  // nothing, for no id, a malformed id, an id that is unknown or whose record
  // is not waiting (a record this run made, a Pinned or sleeping record, a
  // record that another tab claimed already). The caller then gives the tab a
  // fresh record. Never matches by anything but the id.
  std::string ClaimRestoredTab(std::string_view raw_id);
  // Same, for a tab that was inserted, and got the fresh record `fresh_id`,
  // before the read of state.json was merged. On a claim the fresh record is
  // removed (only if it is a Today record that this run made, not one that came
  // from state.json). On no claim nothing changes.
  std::string ClaimRestoredTabInPlaceOf(const std::string& fresh_id,
                                        std::string_view raw_id);
  // Makes the awake Today record `id`, which lost its tab because the window
  // closed while Chromium's session still keeps the tab (the last window of the
  // profile closed, or the browser quitting), wait for a claim like a stored
  // record does. Returns false, and does nothing, for any other record. If the
  // browser quits, the record is saved and the next launch claims it; if the
  // process lives on and a new window opens, the next restore pass removes what
  // no restored tab claimed.
  bool MarkAwaitingRestore(const std::string& id);
  // Today records that were open when the model was saved and that no restored
  // tab has claimed yet. They have no tab and are not shown: lists and counts of
  // what the user sees skip them (FolderIsEmpty, the delete-folder count).
  // awaiting_restore_count is a test seam.
  bool IsAwaitingRestore(const std::string& id) const;
  size_t awaiting_restore_count() const { return awaiting_restore_.size(); }
  // Ends the restore pass: removes (and logs) every record that still waits.
  // Returns how many were removed; only tests read the count. Folders are not
  // touched: a folder is the user's own and stays, empty if need be.
  size_t RemoveUnclaimedRestoredTabs();

 private:
  // Sets modified and change on `record`, appends a ChangeRecord.
  void Stamp(Record& record, ChangeType type, RecordKind kind);
  void AppendChange(ChangeType type,
                    RecordKind kind,
                    const std::string& record_id,
                    base::Time now);
  std::string NewId() const;
  size_t CountFavorites(const std::string& workspace_id,
                        const std::string& except_id) const;
  bool PlacementIsValid(const std::string& workspace_id,
                        const std::string& self_folder_id,
                        const std::string& parent) const;
  void NotifyChanged();
  Workspace* MutableWorkspace(const std::string& id);

  const raw_ptr<const base::Clock> clock_;
  IdGenerator id_generator_;
  const size_t max_change_log_entries_;

  std::vector<Workspace> workspaces_;
  std::string home_workspace_id_;
  // Windows that switched away from the home Workspace.
  std::map<WindowId, std::string> active_workspaces_;
  std::map<std::string, TabRecord> tabs_;
  std::map<std::string, FolderRecord> folders_;
  std::deque<ChangeRecord> change_log_;
  int64_t next_change_ = 1;
  bool loaded_ = false;
  // Ids of the stored Today tabs that wait for a restored tab (issue #223). Not
  // saved: it only covers the start of one run.
  std::set<std::string> awaiting_restore_;
  // Ids of every tab that came from state.json, to tell them from the records
  // this run made.
  std::set<std::string> stored_tab_ids_;

  base::ObserverList<TabModelObserver> observers_;
  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace aerie_tab_model

#endif  // COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_H_
