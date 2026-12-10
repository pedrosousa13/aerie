// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_TYPES_H_
#define COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_TYPES_H_

#include <stddef.h>
#include <stdint.h>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"

// The records of the Tab Model (issue #176, spec #1 of issue #142). They are
// plain data: no Chromium tab, no profile, no file. The model that owns them
// is in tab_model.h.
//
// Every record has a stable id, `created`, `modified` and `change`. `change` is
// the model's change counter at the record's last write; it only grows. Together
// with the change log (ChangeRecord) it is what a later sync reads.
namespace aerie_tab_model {

// The version of state.json. Bump it, and add a step to the migration table in
// tab_model_types.cc, when a field changes meaning.
//
// Version 2 (issue #349): many Workspaces. The one `workspace` record became
// the `workspaces` list, and `home_workspace` names the home Workspace.
inline constexpr int kSchemaVersion = 2;

// How many change records the log keeps. The oldest go first.
inline constexpr size_t kMaxChangeLogEntries = 1000;

// The most Favorites one Workspace holds (the design says 12). A constant, not
// a pref.
inline constexpr size_t kFavoritesCap = 12;

// The id of the Workspace that a fresh profile gets: the home Workspace. A
// fixed id lets tabs opened before state.json is read name their Workspace.
inline constexpr char kDefaultWorkspaceId[] = "personal";

// The most Workspaces a profile has (the maintainer, 2026-12-02, issue #349).
// The model refuses a tenth; a state file that lists more is corrupt.
inline constexpr size_t kMaxWorkspaces = 9;

// The longest Workspace name, in characters (Unicode code points). The model
// cuts a longer name; a state file that holds one is corrupt.
inline constexpr size_t kMaxWorkspaceNameLength = 24;

// A window, as the Tab Model knows it: the value of its SessionID. The model
// keeps the active Workspace of each window (issue #349) and nothing else.
using WindowId = int32_t;

// `name` cut to kMaxWorkspaceNameLength characters, never in the middle of a
// character. Invalid UTF-8 is replaced first.
std::string ClampWorkspaceName(std::string_view name);

enum class Section { kToday, kPinned, kFavorite };
enum class FolderKind { kManual, kAuto, kSmart };
enum class ChangeType { kAdded, kChanged, kMoved, kRemoved };
enum class RecordKind { kWorkspace, kTab, kFolder };

// The names are persisted values; do not rename them.
const char* SectionToString(Section section);
std::optional<Section> SectionFromString(std::string_view text);

struct Record {
  std::string id;
  base::Time created;
  base::Time modified;
  int64_t change = 0;
};

// The theme ids, mode values and colour preset names are persisted values
// (ADR 0007). The model stores them as text and does not check them: the editor
// that writes them owns the list.
struct Workspace : Record {
  std::string name;
  std::string icon;
  // One of the 8 presets, or a custom colour as "#rrggbb".
  std::string colour;
  std::string theme;
  std::string mode;
};

// A Workspace record with the defaults every new one gets: `name` and the
// preset or custom `colour`, the "ring" icon, and the default theme and mode
// (the home Workspace of a fresh profile and "New workspace" alike).
Workspace NewWorkspace(std::string name, std::string colour);

// Which folder auto-filed a tab, and by which rule (issue #139). Set when the
// auto-filing controller files the tab, and cleared when the tab leaves that
// folder by any other way (Undo, a move, a delete).
struct FiledBy {
  std::string folder_id;
  std::string rule_id;

  bool operator==(const FiledBy&) const = default;
};

// How many navigation entries an archived tab keeps: the one it showed and up
// to four before it (issue #183), so that a restored tab keeps its Back.
inline constexpr size_t kMaxArchivedNavigationEntries = 5;

// Whether an address of an archived record may be handed back to Chromium to
// load. Chromium's own session restore (components/sessions,
// chrome/browser/sessions) filters nothing per entry, so Aerie uses an
// allowlist: http, https, about:blank, and chrome:// pages except the debug
// addresses that crash, hang or kill the browser. Everything else (file:,
// data:, blob:, filesystem:, javascript:, chrome-untrusted:, devtools:,
// view-source:, chrome-extension:, ...) and an address that does not parse or
// is longer than `url::kMaxURLChars` is refused. A state file is user data on
// disk; it must not be able to run script or a privileged page in a restore.
bool IsRestorableArchiveUrl(std::string_view url);

// One navigation entry of an archived tab. Only the address and the title: the
// page state of a session entry holds form data and scroll position, and the
// Archive does not write that to disk.
struct ArchivedNavigation {
  std::string url;
  std::string title;

  bool operator==(const ArchivedNavigation&) const = default;
};

// What an archived tab keeps beside `archived_at` (issue #183). The record of an
// archived tab stays in the model as a Today record that no row shows.
inline constexpr char kArchiveReasonCleared[] = "cleared";

struct ArchiveData {
  // The page the tab showed, its title and the key its favicon is looked up by
  // (the page address, for the favicon service).
  std::string url;
  std::string title;
  std::string favicon_key;
  // The Today folder the tab was in. Restore puts the tab back there if the
  // folder still exists. The record's own `parent` follows a deleted folder up,
  // this one does not.
  std::string folder;
  // Why the tab was archived: empty for the timer (and for a record written
  // before there was a reason), or `kArchiveReasonCleared` for Today's Clear
  // (issue #266). Read back only when it is one of those two.
  std::string reason;
  // The last entries, oldest first; the last one is the page shown. At most
  // kMaxArchivedNavigationEntries.
  std::vector<ArchivedNavigation> entries;

  bool operator==(const ArchiveData&) const = default;
};

struct TabRecord : Record {
  std::string workspace_id;
  Section section = Section::kToday;
  // The id of the folder that holds this tab. Empty: the section itself.
  std::string parent;
  int position = 0;
  std::optional<std::string> pinned_url;
  std::optional<std::string> manual_name;
  base::Time last_active;
  bool sleeping = false;
  std::optional<base::Time> archived_at;
  // Set with `archived_at` by ArchiveTab (archive.h).
  std::optional<ArchiveData> archive;
  // Where the tab was before it became a Favorite (issue #180): removing the
  // Favorite puts it back there. Set by TabModel::MoveTab when a tab enters
  // Favorites, cleared when it leaves them. Absent for every other tab.
  std::optional<Section> previous_section;
  // The page title as the tab last showed it. Kept for Pinned and Favorites
  // tabs only (issue #180): after a restart their tabs are created unloaded and
  // have no title until they load, so the row shows this one.
  std::optional<std::string> last_title;
  // Set while the tab sits in the folder that auto-filed it (issue #139).
  std::optional<FiledBy> filed_by;
  // The user asked for this tab to stay loaded (issue #267, "Keep loaded"): the
  // idle sleep timer and auto-archive skip it, whatever a folder says. Written
  // only when true, so older files read as false.
  bool keep_loaded = false;
};

struct FolderRecord : Record {
  std::string workspace_id;
  Section section = Section::kToday;
  std::string parent;
  int position = 0;
  std::string name;
  std::string icon;
  FolderKind kind = FolderKind::kManual;
  // Whether the folder shows its children (issue #181). Kept in the record, so
  // it survives a restart. Written by SetFolderExpanded.
  bool expanded = false;
  // Owned by the slices that define them (auto-filing rules and the folder
  // behaviours). Stored as they are.
  std::optional<base::DictValue> rules;
  std::optional<base::DictValue> behaviour;
};

struct ChangeRecord {
  // The model's change counter at this write; strictly increasing.
  int64_t counter = 0;
  std::string id;
  ChangeType type = ChangeType::kAdded;
  RecordKind kind = RecordKind::kTab;
  std::string record_id;
  base::Time time;
};

// All the model holds, as it is read from or written to state.json.
struct ModelState {
  ModelState();
  ModelState(ModelState&&);
  ModelState& operator=(ModelState&&);
  ~ModelState();

  // In the user's order. 1 to kMaxWorkspaces of them.
  std::vector<Workspace> workspaces;
  // The id of the home Workspace, one of `workspaces`.
  std::string home_workspace_id;
  std::vector<TabRecord> tabs;
  std::vector<FolderRecord> folders;
  std::vector<ChangeRecord> changes;
  // The counter value the next write gets. At least 1.
  int64_t next_change = 1;
};

enum class LoadStatus {
  kOk,
  // No state.json yet: a fresh profile.
  kMissing,
  // Not JSON, wrong shape, an id used twice, more than kMaxWorkspaces
  // Workspaces or a name longer than kMaxWorkspaceNameLength.
  kCorrupt,
  // Written by a newer build.
  kNewerSchema,
};

// The step at index i turns the JSON of version i + 1 into version i + 2.
using MigrationStep = void (*)(base::DictValue&);

// Migrates `state` in place from its own `version` field up to `target`, and
// sets the field. Returns kOk, kCorrupt (no valid version, or a version below 1)
// or kNewerSchema (a version above `target`).
LoadStatus MigrateToVersion(base::DictValue& state,
                            std::span<const MigrationStep> steps,
                            int target);

struct ParseResult {
  ParseResult();
  ParseResult(ParseResult&&);
  ParseResult& operator=(ParseResult&&);
  ~ParseResult();

  LoadStatus status = LoadStatus::kCorrupt;
  // Set when `status` is kOk.
  std::optional<ModelState> state;
};

// Migrates (a copy of) `json` to kSchemaVersion and reads it. Strict: a record
// with a missing or wrongly typed field makes the whole file kCorrupt.
ParseResult ParseState(const base::DictValue& json);
// The same with an explicit table, for tests.
ParseResult ParseState(const base::DictValue& json,
                       std::span<const MigrationStep> steps,
                       int target);

base::DictValue StateToValue(const ModelState& state);

base::DictValue WorkspaceToValue(const Workspace& workspace);
base::DictValue TabToValue(const TabRecord& tab);
base::DictValue FolderToValue(const FolderRecord& folder);
base::DictValue ChangeToValue(const ChangeRecord& change);

std::optional<Workspace> WorkspaceFromValue(const base::DictValue& dict);
std::optional<TabRecord> TabFromValue(const base::DictValue& dict,
                                      bool* drop_record = nullptr);
std::optional<FolderRecord> FolderFromValue(const base::DictValue& dict);
std::optional<ChangeRecord> ChangeFromValue(const base::DictValue& dict);

}  // namespace aerie_tab_model

#endif  // COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_TYPES_H_
