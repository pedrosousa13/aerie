// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_PREFS_H_
#define COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_PREFS_H_

#include <optional>
#include <string_view>

#include "base/time/time.h"
#include "components/aerie_tab_model/folder_behaviour.h"
#include "components/aerie_tab_model/title_settings.h"

class PrefRegistrySimple;
class PrefService;

namespace aerie_tab_model {

// How long a Today tab stays before it is archived: "12h" (default), "24h",
// "7d" or "never". A profile pref. The names are also string literals in the
// settings_private allowlist (patches/sidebar/0010), and a test compares them.
inline constexpr char kArchiveAfter[] = "aerie.tabs.archive_after";
// How long the Archive keeps an archived tab (issue #183): "7d", "30d"
// (default), "90d" or "forever". A profile pref. Also a settings_private
// allowlist literal (patches/sidebar/0049).
inline constexpr char kArchiveKeep[] = "aerie.tabs.archive_keep";
// Minutes of idle time before a tab sleeps: 15 to 480, or 0 for never. Default
// 60.
inline constexpr char kSleepAfterMinutes[] = "aerie.tabs.sleep_after_minutes";

// How a link that would open a new tab opens (issue #141): "new-tab" (default)
// or "in-place". The global value that a folder's "Links open" inherits. Also a
// settings_private allowlist literal (patches/sidebar/0053).
inline constexpr char kLinksOpen[] = "aerie.tabs.links_open";
inline constexpr char kLinksOpenNewTab[] = "new-tab";
inline constexpr char kLinksOpenInPlace[] = "in-place";

// What Ctrl+W and the close button do on a Pinned tab (issue #180):
// "reset-sleep-switch" (default), "sleep" or "close". Parsed by
// ParsePinnedCloseMode (pinned_tabs.h). Also a settings_private allowlist
// literal (patches/sidebar/0036).
inline constexpr char kPinnedClose[] = "aerie.tabs.pinned_close";
inline constexpr char kPinnedCloseResetSleepSwitch[] = "reset-sleep-switch";
inline constexpr char kPinnedCloseSleep[] = "sleep";
inline constexpr char kPinnedCloseClose[] = "close";

// The global switch "Folder rules everywhere" (issue #139): when it is off, no
// folder files a new tab, whatever its own switches say. A profile pref, on by
// default. Mirrored in the footer of the folder editor sheet and in Settings,
// Sidebar. Also a settings_private allowlist literal (patches/sidebar/0038).
inline constexpr char kFolderRulesEnabled[] = "aerie.folders.rules_enabled";

// The titles of the sidebar (issue #146). `kTidyTitles` is the global switch of
// the built-in tidy (on by default); `kTidyOffSites` lists hosts where it is off;
// `kRenameRulesEnabled` is the "All rules" switch; `kRenameRules` is the ordered
// list of rename rules (rename_rules.h). Profile prefs, and settings_private
// allowlist literals (patches/sidebar/0050). Whatever they hold is read through
// GetTitleSettings, which checks it.
inline constexpr char kTidyTitles[] = "aerie.tabs.tidy_titles";
inline constexpr char kTidyOffSites[] = "aerie.tabs.tidy_off_sites";
inline constexpr char kRenameRulesEnabled[] = "aerie.tabs.rename_rules_enabled";
inline constexpr char kRenameRules[] = "aerie.tabs.rename_rules";

// Ids of Workspaces that were erased while their storage partition was loaded
// (issue #344, TabModelService::EraseWorkspaceData). A loaded partition keeps
// its files open, so its directory is removed at the next start, before any
// tab uses it. A list of strings. Each one is read back as a WorkspaceId
// (components/aerie_workspaces/workspace_id.h) and dropped when it is not one.
inline constexpr char kPendingWorkspaceErase[] =
    "aerie.workspaces.pending_erase";

inline constexpr char kDefaultArchiveAfter[] = "12h";
inline constexpr char kDefaultArchiveKeep[] = "30d";
inline constexpr char kDefaultPinnedClose[] = "reset-sleep-switch";
inline constexpr int kDefaultSleepAfterMinutes = 60;
inline constexpr int kMinSleepAfterMinutes = 15;
inline constexpr int kMaxSleepAfterMinutes = 8 * 60;

// Called from chrome::RegisterProfilePrefs (patches/sidebar/0010).
void RegisterProfilePrefs(PrefRegistrySimple* registry);

// The archive delay for a pref value. nullopt means never. A value that is not
// one of the four falls back to the default of 12 hours.
std::optional<base::TimeDelta> ParseArchiveAfter(std::string_view value);

// The values `aerie.tabs.archive_after` can hold, in the order the Archive
// panel's menu shows them, and the delay each one means (0 is never). One table
// for the parser and the panel, so they cannot drift apart.
struct ArchiveAfterOption {
  const char* value;
  int hours;
};
inline constexpr ArchiveAfterOption kArchiveAfterOptions[] = {
    {"12h", 12}, {"24h", 24}, {"7d", 7 * 24}, {"never", 0}};

// How long archived records are kept for a pref value. nullopt means for ever.
// A value that is not one of the four falls back to 30 days.
std::optional<base::TimeDelta> ParseArchiveKeep(std::string_view value);

// The sleep delay for a pref value. nullopt means never (0). Other values are
// clamped to 15 minutes to 8 hours; a negative one means the default.
std::optional<base::TimeDelta> SleepAfterFromMinutes(int minutes);

// The same, read from the prefs.
std::optional<base::TimeDelta> GetArchiveAfter(const PrefService& prefs);
std::optional<base::TimeDelta> GetArchiveKeep(const PrefService& prefs);
std::optional<base::TimeDelta> GetSleepAfter(const PrefService& prefs);

// The global "Links open" value. A value that is not one of the two is
// "new-tab".
LinksOpen GetLinksOpen(const PrefService& prefs);

// The three global values that a folder's behaviour inherits (folder_behaviour.h),
// read from the prefs.
GlobalBehaviour GetGlobalBehaviour(const PrefService& prefs);

// The global folder-rules switch.
bool AreFolderRulesEnabled(const PrefService& prefs);

// The tidy switches and the rename rules, checked (rename_rules.h).
TitleSettings GetTitleSettings(const PrefService& prefs);

}  // namespace aerie_tab_model

#endif  // COMPONENTS_AERIE_TAB_MODEL_TAB_MODEL_PREFS_H_
