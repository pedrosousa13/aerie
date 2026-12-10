// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_tab_model/tab_model_types.h"

#include <set>
#include <utility>

#include "base/check.h"
#include "base/json/values_util.h"
#include "base/notreached.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace aerie_tab_model {

namespace {

// Version 1 to 2 (issue #349): the one `workspace` record becomes the first
// entry of `workspaces` and the home Workspace. Its name is cut to the cap, so
// that a long name given before the cap existed does not make the file corrupt.
// A file with no `workspace` record is left as it is: the parse finds no
// `workspaces` list and calls it corrupt.
void MigrateOneWorkspaceToList(base::DictValue& state) {
  std::optional<base::Value> workspace = state.Extract("workspace");
  if (!workspace || !workspace->is_dict()) {
    return;
  }
  base::DictValue& dict = workspace->GetDict();
  if (const std::string* name = dict.FindString("name")) {
    dict.Set("name", ClampWorkspaceName(*name));
  }
  if (const std::string* id = dict.FindString("id")) {
    state.Set("home_workspace", *id);
  }
  base::ListValue list;
  list.Append(std::move(*workspace));
  state.Set("workspaces", std::move(list));
}

// Steps from version N + 1 to N + 2, oldest first. Version 1 is the first.
constexpr MigrationStep kMigrationTable[] = {&MigrateOneWorkspaceToList};
constexpr std::span<const MigrationStep> kMigrations(kMigrationTable);
static_assert(std::size(kMigrationTable) == kSchemaVersion - 1);

const char* FolderKindToString(FolderKind kind) {
  switch (kind) {
    case FolderKind::kManual:
      return "manual";
    case FolderKind::kAuto:
      return "auto";
    case FolderKind::kSmart:
      return "smart";
  }
  NOTREACHED();
}

std::optional<FolderKind> FolderKindFromString(std::string_view text) {
  if (text == "manual") {
    return FolderKind::kManual;
  }
  if (text == "auto") {
    return FolderKind::kAuto;
  }
  if (text == "smart") {
    return FolderKind::kSmart;
  }
  return std::nullopt;
}

const char* ChangeTypeToString(ChangeType type) {
  switch (type) {
    case ChangeType::kAdded:
      return "added";
    case ChangeType::kChanged:
      return "changed";
    case ChangeType::kMoved:
      return "moved";
    case ChangeType::kRemoved:
      return "removed";
  }
  NOTREACHED();
}

std::optional<ChangeType> ChangeTypeFromString(std::string_view text) {
  if (text == "added") {
    return ChangeType::kAdded;
  }
  if (text == "changed") {
    return ChangeType::kChanged;
  }
  if (text == "moved") {
    return ChangeType::kMoved;
  }
  if (text == "removed") {
    return ChangeType::kRemoved;
  }
  return std::nullopt;
}

const char* RecordKindToString(RecordKind kind) {
  switch (kind) {
    case RecordKind::kWorkspace:
      return "workspace";
    case RecordKind::kTab:
      return "tab";
    case RecordKind::kFolder:
      return "folder";
  }
  NOTREACHED();
}

std::optional<RecordKind> RecordKindFromString(std::string_view text) {
  if (text == "workspace") {
    return RecordKind::kWorkspace;
  }
  if (text == "tab") {
    return RecordKind::kTab;
  }
  if (text == "folder") {
    return RecordKind::kFolder;
  }
  return std::nullopt;
}

void WriteRecord(const Record& record, base::DictValue& dict) {
  dict.Set("id", record.id);
  dict.Set("created", base::TimeToValue(record.created));
  dict.Set("modified", base::TimeToValue(record.modified));
  dict.Set("change", base::Int64ToValue(record.change));
}

bool ReadRecord(const base::DictValue& dict, Record& record) {
  const std::string* id = dict.FindString("id");
  std::optional<base::Time> created = base::ValueToTime(dict.Find("created"));
  std::optional<base::Time> modified = base::ValueToTime(dict.Find("modified"));
  std::optional<int64_t> change = base::ValueToInt64(dict.Find("change"));
  if (!id || id->empty() || !created || !modified || !change || *change < 0) {
    return false;
  }
  record.id = *id;
  record.created = *created;
  record.modified = *modified;
  record.change = *change;
  return true;
}

bool ReadString(const base::DictValue& dict, const char* key, std::string& out) {
  const std::string* value = dict.FindString(key);
  if (!value) {
    return false;
  }
  out = *value;
  return true;
}

// A key that may be absent, but if present must be a string.
bool ReadOptionalString(const base::DictValue& dict,
                        const char* key,
                        std::optional<std::string>& out) {
  const base::Value* value = dict.Find(key);
  if (!value) {
    out.reset();
    return true;
  }
  if (!value->is_string()) {
    return false;
  }
  out = value->GetString();
  return true;
}

bool ReadOptionalDict(const base::DictValue& dict,
                      const char* key,
                      std::optional<base::DictValue>& out) {
  const base::Value* value = dict.Find(key);
  if (!value) {
    out.reset();
    return true;
  }
  if (!value->is_dict()) {
    return false;
  }
  out = value->GetDict().Clone();
  return true;
}

bool ReadPlacement(const base::DictValue& dict,
                   std::string& workspace_id,
                   Section& section,
                   std::string& parent,
                   int& position) {
  std::string section_text;
  std::optional<int> pos = dict.FindInt("position");
  if (!ReadString(dict, "workspace_id", workspace_id) ||
      !ReadString(dict, "section", section_text) ||
      !ReadString(dict, "parent", parent) || !pos) {
    return false;
  }
  std::optional<Section> parsed = SectionFromString(section_text);
  if (!parsed) {
    return false;
  }
  section = *parsed;
  position = *pos;
  return true;
}

base::DictValue ArchiveToValue(const ArchiveData& archive) {
  base::DictValue dict;
  dict.Set("url", archive.url);
  dict.Set("title", archive.title);
  dict.Set("favicon_key", archive.favicon_key);
  dict.Set("folder", archive.folder);
  if (!archive.reason.empty()) {
    dict.Set("reason", archive.reason);
  }
  base::ListValue entries;
  for (const ArchivedNavigation& entry : archive.entries) {
    base::DictValue item;
    item.Set("url", entry.url);
    item.Set("title", entry.title);
    entries.Append(std::move(item));
  }
  dict.Set("entries", std::move(entries));
  return dict;
}

}  // namespace

namespace {

// The hosts of the chrome:// addresses that crash, hang, kill or restart the
// browser or one of its processes (blink/public/common/chrome_debug_urls.h, the
// Chromium list `chrome::ChromeDebugURLs()` in chrome/common, and the quit and
// restart pages). A restore must never open one: it would act on load. The test
// in //chrome/browser/aerie_tab_model checks this list against Chromium's own.
bool IsDebugHost(std::string_view host) {
  static constexpr std::string_view kDebugHosts[] = {
      "badcastcrash",
      "inducebrowsercrashforrealz",
      "inducebrowserdcheckforrealz",
      "inducebrowserheapcorruption",
      "crash",
      "checkcrash",
      "crashdump",
      "delayeduithreadhang",
      "gpuclean",
      "gpucrash",
      "gpuhang",
      "gpu-java-crash",
      "hang",
      "heapcorruptioncrash",
      "kill",
      "memory-exhaust",
      "memory-pressure-critical",
      "memory-pressure-moderate",
      "blink-oom",
      "v8-oom",
      "shorthang",
      "uithreadhang",
      "java-crash",
      "webuijserror",
      "quit",
      "restart",
  };
  for (std::string_view debug : kDebugHosts) {
    if (host == debug) {
      return true;
    }
  }
  return false;
}

}  // namespace

Workspace NewWorkspace(std::string name, std::string colour) {
  Workspace workspace;
  workspace.name = std::move(name);
  workspace.icon = "ring";
  workspace.colour = std::move(colour);
  workspace.theme = "default";
  workspace.mode = "default";
  return workspace;
}

bool IsRestorableArchiveUrl(std::string_view url) {
  if (url.size() > url::kMaxURLChars) {
    return false;
  }
  const GURL parsed{std::string(url)};
  if (!parsed.is_valid()) {
    return false;
  }
  if (parsed.SchemeIs(url::kHttpScheme) || parsed.SchemeIs(url::kHttpsScheme)) {
    return true;
  }
  if (parsed.SchemeIs(url::kAboutScheme)) {
    return parsed.spec() == "about:blank";
  }
  if (parsed.SchemeIs("chrome")) {
    return !IsDebugHost(parsed.host());
  }
  // Everything else (file:, data:, blob:, filesystem:, javascript:,
  // chrome-untrusted:, chrome-extension:, devtools:, view-source:, ...) is
  // refused.
  return false;
}

namespace {

std::optional<ArchiveData> ArchiveFromValue(const base::DictValue& dict) {
  ArchiveData archive;
  const base::ListValue* entries = dict.FindList("entries");
  if (!ReadString(dict, "url", archive.url) ||
      !ReadString(dict, "title", archive.title) ||
      !ReadString(dict, "favicon_key", archive.favicon_key) ||
      !ReadString(dict, "folder", archive.folder) || !entries ||
      entries->size() > kMaxArchivedNavigationEntries) {
    return std::nullopt;
  }
  // Added by issue #266 without a schema bump: absent in older files, and a
  // value that is not a known reason reads as none.
  if (const std::string* reason = dict.FindString("reason");
      reason && *reason == kArchiveReasonCleared) {
    archive.reason = *reason;
  }
  for (const base::Value& value : *entries) {
    const base::DictValue* item = value.GetIfDict();
    ArchivedNavigation entry;
    if (!item || !ReadString(*item, "url", entry.url) ||
        !ReadString(*item, "title", entry.title)) {
      return std::nullopt;
    }
    // An entry that Chromium must not load is dropped, not the whole record.
    if (!IsRestorableArchiveUrl(entry.url)) {
      continue;
    }
    archive.entries.push_back(std::move(entry));
  }
  // The page that was archived must still be there: if the entry that
  // `url` names was refused, the record is not restored onto another page.
  if (archive.entries.empty() || archive.entries.back().url != archive.url) {
    return std::nullopt;
  }
  return archive;
}

}  // namespace

const char* SectionToString(Section section) {
  switch (section) {
    case Section::kToday:
      return "today";
    case Section::kPinned:
      return "pinned";
    case Section::kFavorite:
      return "favorite";
  }
  NOTREACHED();
}

std::optional<Section> SectionFromString(std::string_view text) {
  if (text == "today") {
    return Section::kToday;
  }
  if (text == "pinned") {
    return Section::kPinned;
  }
  if (text == "favorite") {
    return Section::kFavorite;
  }
  return std::nullopt;
}

base::DictValue WorkspaceToValue(const Workspace& workspace) {
  base::DictValue dict;
  WriteRecord(workspace, dict);
  dict.Set("name", workspace.name);
  dict.Set("icon", workspace.icon);
  dict.Set("colour", workspace.colour);
  dict.Set("theme", workspace.theme);
  dict.Set("mode", workspace.mode);
  return dict;
}

std::optional<Workspace> WorkspaceFromValue(const base::DictValue& dict) {
  Workspace workspace;
  if (!ReadRecord(dict, workspace) || !ReadString(dict, "name", workspace.name) ||
      !ReadString(dict, "icon", workspace.icon) ||
      !ReadString(dict, "colour", workspace.colour) ||
      !ReadString(dict, "theme", workspace.theme) ||
      !ReadString(dict, "mode", workspace.mode)) {
    return std::nullopt;
  }
  return workspace;
}

base::DictValue TabToValue(const TabRecord& tab) {
  base::DictValue dict;
  WriteRecord(tab, dict);
  dict.Set("workspace_id", tab.workspace_id);
  dict.Set("section", SectionToString(tab.section));
  dict.Set("parent", tab.parent);
  dict.Set("position", tab.position);
  if (tab.pinned_url) {
    dict.Set("pinned_url", *tab.pinned_url);
  }
  if (tab.manual_name) {
    dict.Set("manual_name", *tab.manual_name);
  }
  dict.Set("last_active", base::TimeToValue(tab.last_active));
  dict.Set("sleeping", tab.sleeping);
  if (tab.archived_at) {
    dict.Set("archived_at", base::TimeToValue(*tab.archived_at));
  }
  if (tab.archive) {
    dict.Set("archive", ArchiveToValue(*tab.archive));
  }
  if (tab.previous_section) {
    dict.Set("previous_section", SectionToString(*tab.previous_section));
  }
  if (tab.last_title) {
    dict.Set("last_title", *tab.last_title);
  }
  if (tab.keep_loaded) {
    dict.Set("keep_loaded", true);
  }
  if (tab.filed_by) {
    base::DictValue filed;
    filed.Set("folder_id", tab.filed_by->folder_id);
    filed.Set("rule_id", tab.filed_by->rule_id);
    dict.Set("filed_by", std::move(filed));
  }
  return dict;
}

std::optional<TabRecord> TabFromValue(const base::DictValue& dict,
                                      bool* drop_record) {
  TabRecord tab;
  std::optional<base::Time> last_active =
      base::ValueToTime(dict.Find("last_active"));
  std::optional<bool> sleeping = dict.FindBool("sleeping");
  if (!ReadRecord(dict, tab) ||
      !ReadPlacement(dict, tab.workspace_id, tab.section, tab.parent,
                     tab.position) ||
      !ReadOptionalString(dict, "pinned_url", tab.pinned_url) ||
      !ReadOptionalString(dict, "manual_name", tab.manual_name) ||
      !ReadOptionalString(dict, "last_title", tab.last_title) ||
      !last_active || !sleeping) {
    return std::nullopt;
  }
  tab.last_active = *last_active;
  tab.sleeping = *sleeping;
  if (const base::Value* archived = dict.Find("archived_at")) {
    std::optional<base::Time> time = base::ValueToTime(archived);
    if (!time) {
      return std::nullopt;
    }
    tab.archived_at = *time;
  }
  // Added by issue #183 without a schema bump: absent in older files.
  if (const base::Value* archive = dict.Find("archive")) {
    const base::DictValue* archive_dict = archive->GetIfDict();
    std::optional<ArchiveData> parsed =
        archive_dict ? ArchiveFromValue(*archive_dict) : std::nullopt;
    if (parsed) {
      tab.archive = std::move(*parsed);
    } else if (tab.archived_at && drop_record) {
      // A bad archive loses only its own record, never the rest of the file;
      // an archived record with no usable archive has nothing to restore.
      *drop_record = true;
    }
    // On a live record the bad archive is left out and the record is kept.
  }
  // Added by issue #180 without a schema bump: absent in older files.
  if (const base::Value* previous = dict.Find("previous_section")) {
    std::optional<Section> section =
        previous->is_string() ? SectionFromString(previous->GetString())
                              : std::nullopt;
    if (!section) {
      return std::nullopt;
    }
    tab.previous_section = *section;
  }
  // Added by issue #139 without a schema bump: absent in older files.
  if (const base::Value* filed = dict.Find("filed_by")) {
    const base::DictValue* filed_dict = filed->GetIfDict();
    const std::string* folder_id =
        filed_dict ? filed_dict->FindString("folder_id") : nullptr;
    const std::string* rule_id =
        filed_dict ? filed_dict->FindString("rule_id") : nullptr;
    if (!folder_id || !rule_id) {
      return std::nullopt;
    }
    tab.filed_by = FiledBy{*folder_id, *rule_id};
  }
  // Added by issue #267 without a schema bump: absent in older files.
  if (const base::Value* keep = dict.Find("keep_loaded")) {
    if (!keep->is_bool()) {
      return std::nullopt;
    }
    tab.keep_loaded = keep->GetBool();
  }
  return tab;
}

base::DictValue FolderToValue(const FolderRecord& folder) {
  base::DictValue dict;
  WriteRecord(folder, dict);
  dict.Set("workspace_id", folder.workspace_id);
  dict.Set("section", SectionToString(folder.section));
  dict.Set("parent", folder.parent);
  dict.Set("position", folder.position);
  dict.Set("name", folder.name);
  dict.Set("icon", folder.icon);
  dict.Set("kind", FolderKindToString(folder.kind));
  dict.Set("expanded", folder.expanded);
  if (folder.rules) {
    dict.Set("rules", folder.rules->Clone());
  }
  if (folder.behaviour) {
    dict.Set("behaviour", folder.behaviour->Clone());
  }
  return dict;
}

std::optional<FolderRecord> FolderFromValue(const base::DictValue& dict) {
  FolderRecord folder;
  std::string kind_text;
  if (!ReadRecord(dict, folder) ||
      !ReadPlacement(dict, folder.workspace_id, folder.section, folder.parent,
                     folder.position) ||
      !ReadString(dict, "name", folder.name) ||
      !ReadString(dict, "icon", folder.icon) ||
      !ReadString(dict, "kind", kind_text) ||
      !ReadOptionalDict(dict, "rules", folder.rules) ||
      !ReadOptionalDict(dict, "behaviour", folder.behaviour)) {
    return std::nullopt;
  }
  std::optional<FolderKind> kind = FolderKindFromString(kind_text);
  if (!kind) {
    return std::nullopt;
  }
  folder.kind = *kind;
  // Added by issue #181 without a schema bump: absent in older files (no folder
  // was drawn before), which read as collapsed.
  if (const base::Value* expanded = dict.Find("expanded")) {
    if (!expanded->is_bool()) {
      return std::nullopt;
    }
    folder.expanded = expanded->GetBool();
  }
  return folder;
}

base::DictValue ChangeToValue(const ChangeRecord& change) {
  base::DictValue dict;
  dict.Set("counter", base::Int64ToValue(change.counter));
  dict.Set("id", change.id);
  dict.Set("type", ChangeTypeToString(change.type));
  dict.Set("kind", RecordKindToString(change.kind));
  dict.Set("record_id", change.record_id);
  dict.Set("time", base::TimeToValue(change.time));
  return dict;
}

std::optional<ChangeRecord> ChangeFromValue(const base::DictValue& dict) {
  ChangeRecord change;
  std::optional<int64_t> counter = base::ValueToInt64(dict.Find("counter"));
  std::optional<base::Time> time = base::ValueToTime(dict.Find("time"));
  std::string type_text;
  std::string kind_text;
  if (!counter || *counter < 1 || !time || !ReadString(dict, "id", change.id) ||
      !ReadString(dict, "type", type_text) ||
      !ReadString(dict, "kind", kind_text) ||
      !ReadString(dict, "record_id", change.record_id)) {
    return std::nullopt;
  }
  std::optional<ChangeType> type = ChangeTypeFromString(type_text);
  std::optional<RecordKind> kind = RecordKindFromString(kind_text);
  if (!type || !kind) {
    return std::nullopt;
  }
  change.counter = *counter;
  change.type = *type;
  change.kind = *kind;
  change.time = *time;
  return change;
}

std::string ClampWorkspaceName(std::string_view name) {
  std::string valid;
  if (!base::IsStringUTF8(name)) {
    // Replaces what is not UTF-8 with U+FFFD.
    valid = base::UTF16ToUTF8(base::UTF8ToUTF16(name));
  } else {
    valid = std::string(name);
  }
  // In valid UTF-8 every character starts with a byte that is not a
  // continuation byte (10xxxxxx).
  size_t count = 0;
  for (size_t i = 0; i < valid.size(); ++i) {
    if ((static_cast<unsigned char>(valid[i]) & 0xC0) == 0x80) {
      continue;
    }
    if (count == kMaxWorkspaceNameLength) {
      valid.resize(i);
      break;
    }
    ++count;
  }
  return valid;
}

ModelState::ModelState() = default;
ModelState::ModelState(ModelState&&) = default;
ModelState& ModelState::operator=(ModelState&&) = default;
ModelState::~ModelState() = default;

base::DictValue StateToValue(const ModelState& state) {
  base::DictValue dict;
  dict.Set("version", kSchemaVersion);
  dict.Set("next_change", base::Int64ToValue(state.next_change));
  base::ListValue workspaces;
  for (const Workspace& workspace : state.workspaces) {
    workspaces.Append(WorkspaceToValue(workspace));
  }
  dict.Set("workspaces", std::move(workspaces));
  dict.Set("home_workspace", state.home_workspace_id);
  base::ListValue tabs;
  for (const TabRecord& tab : state.tabs) {
    tabs.Append(TabToValue(tab));
  }
  dict.Set("tabs", std::move(tabs));
  base::ListValue folders;
  for (const FolderRecord& folder : state.folders) {
    folders.Append(FolderToValue(folder));
  }
  dict.Set("folders", std::move(folders));
  base::ListValue changes;
  for (const ChangeRecord& change : state.changes) {
    changes.Append(ChangeToValue(change));
  }
  dict.Set("changes", std::move(changes));
  return dict;
}

LoadStatus MigrateToVersion(base::DictValue& state,
                            std::span<const MigrationStep> steps,
                            int target) {
  CHECK_GE(target, 1);
  CHECK_GE(steps.size(), static_cast<size_t>(target - 1));
  std::optional<int> version = state.FindInt("version");
  if (!version || *version < 1) {
    return LoadStatus::kCorrupt;
  }
  if (*version > target) {
    return LoadStatus::kNewerSchema;
  }
  for (int v = *version; v < target; ++v) {
    steps[v - 1](state);
  }
  state.Set("version", target);
  return LoadStatus::kOk;
}

ParseResult::ParseResult() = default;
ParseResult::ParseResult(ParseResult&&) = default;
ParseResult& ParseResult::operator=(ParseResult&&) = default;
ParseResult::~ParseResult() = default;

ParseResult ParseState(const base::DictValue& json) {
  return ParseState(json, kMigrations, kSchemaVersion);
}

ParseResult ParseState(const base::DictValue& json,
                       std::span<const MigrationStep> steps,
                       int target) {
  ParseResult result;
  base::DictValue migrated = json.Clone();
  result.status = MigrateToVersion(migrated, steps, target);
  if (result.status != LoadStatus::kOk) {
    return result;
  }
  result.status = LoadStatus::kCorrupt;

  ModelState state;
  std::optional<int64_t> next = base::ValueToInt64(migrated.Find("next_change"));
  const base::ListValue* workspaces = migrated.FindList("workspaces");
  const std::string* home = migrated.FindString("home_workspace");
  const base::ListValue* tabs = migrated.FindList("tabs");
  const base::ListValue* folders = migrated.FindList("folders");
  const base::ListValue* changes = migrated.FindList("changes");
  if (!next || *next < 1 || !workspaces || !home || !tabs || !folders ||
      !changes) {
    return result;
  }
  state.next_change = *next;

  // The list is checked whole: 1 to kMaxWorkspaces records, each with a name
  // within the cap and a non-empty id used once, and the home among them. A
  // file that breaks any of it is not one this build wrote.
  if (workspaces->empty() || workspaces->size() > kMaxWorkspaces) {
    return result;
  }
  std::set<std::string> ids;
  bool home_listed = false;
  for (const base::Value& item : *workspaces) {
    const base::DictValue* dict = item.GetIfDict();
    std::optional<Workspace> workspace =
        dict ? WorkspaceFromValue(*dict) : std::nullopt;
    if (!workspace || workspace->id.empty() ||
        workspace->change >= state.next_change ||
        ClampWorkspaceName(workspace->name) != workspace->name ||
        !ids.insert(workspace->id).second) {
      return result;
    }
    home_listed |= workspace->id == *home;
    state.workspaces.push_back(std::move(*workspace));
  }
  if (!home_listed) {
    return result;
  }
  state.home_workspace_id = *home;

  for (const base::Value& item : *tabs) {
    const base::DictValue* dict = item.GetIfDict();
    bool drop_record = false;
    std::optional<TabRecord> tab =
        dict ? TabFromValue(*dict, &drop_record) : std::nullopt;
    if (tab && drop_record) {
      continue;
    }
    if (!tab || tab->change >= state.next_change ||
        !ids.insert(tab->id).second) {
      return result;
    }
    state.tabs.push_back(std::move(*tab));
  }
  for (const base::Value& item : *folders) {
    const base::DictValue* dict = item.GetIfDict();
    std::optional<FolderRecord> folder =
        dict ? FolderFromValue(*dict) : std::nullopt;
    if (!folder || folder->change >= state.next_change ||
        !ids.insert(folder->id).second) {
      return result;
    }
    state.folders.push_back(std::move(*folder));
  }
  int64_t previous = 0;
  for (const base::Value& item : *changes) {
    const base::DictValue* dict = item.GetIfDict();
    std::optional<ChangeRecord> change =
        dict ? ChangeFromValue(*dict) : std::nullopt;
    if (!change || change->counter <= previous ||
        change->counter >= state.next_change) {
      return result;
    }
    previous = change->counter;
    state.changes.push_back(std::move(*change));
  }
  result.status = LoadStatus::kOk;
  result.state = std::move(state);
  return result;
}

}  // namespace aerie_tab_model
