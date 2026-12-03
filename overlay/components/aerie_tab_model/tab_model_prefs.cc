// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_tab_model/tab_model_prefs.h"

#include <algorithm>

#include "components/aerie_workspaces/workspace_list.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace aerie_tab_model {

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterStringPref(kArchiveAfter, kDefaultArchiveAfter);
  registry->RegisterStringPref(kArchiveKeep, kDefaultArchiveKeep);
  registry->RegisterIntegerPref(kSleepAfterMinutes, kDefaultSleepAfterMinutes);
  registry->RegisterStringPref(kPinnedClose, kDefaultPinnedClose);
  registry->RegisterStringPref(kLinksOpen, kLinksOpenNewTab);
  registry->RegisterBooleanPref(kFolderRulesEnabled, true);
  registry->RegisterBooleanPref(kTidyTitles, true);
  registry->RegisterListPref(kTidyOffSites);
  registry->RegisterListPref(kPendingWorkspaceErase);
  aerie_workspaces::WorkspaceList::RegisterProfilePrefs(registry);
  registry->RegisterBooleanPref(kRenameRulesEnabled, true);
  registry->RegisterListPref(kRenameRules);
}

std::optional<base::TimeDelta> ParseArchiveAfter(std::string_view value) {
  for (const ArchiveAfterOption& option : kArchiveAfterOptions) {
    if (value == option.value) {
      if (option.hours == 0) {
        return std::nullopt;
      }
      return base::Hours(option.hours);
    }
  }
  // Anything unknown is the first, 12h.
  return base::Hours(kArchiveAfterOptions[0].hours);
}

std::optional<base::TimeDelta> ParseArchiveKeep(std::string_view value) {
  if (value == "forever") {
    return std::nullopt;
  }
  if (value == "7d") {
    return base::Days(7);
  }
  if (value == "90d") {
    return base::Days(90);
  }
  // "30d", and anything unknown.
  return base::Days(30);
}

std::optional<base::TimeDelta> SleepAfterFromMinutes(int minutes) {
  if (minutes == 0) {
    return std::nullopt;
  }
  if (minutes < 0) {
    minutes = kDefaultSleepAfterMinutes;
  }
  minutes = std::clamp(minutes, kMinSleepAfterMinutes, kMaxSleepAfterMinutes);
  return base::Minutes(minutes);
}

std::optional<base::TimeDelta> GetArchiveAfter(const PrefService& prefs) {
  return ParseArchiveAfter(prefs.GetString(kArchiveAfter));
}

std::optional<base::TimeDelta> GetArchiveKeep(const PrefService& prefs) {
  return ParseArchiveKeep(prefs.GetString(kArchiveKeep));
}

std::optional<base::TimeDelta> GetSleepAfter(const PrefService& prefs) {
  return SleepAfterFromMinutes(prefs.GetInteger(kSleepAfterMinutes));
}

LinksOpen GetLinksOpen(const PrefService& prefs) {
  return LinksOpenFromString(prefs.GetString(kLinksOpen))
      .value_or(LinksOpen::kNewTab);
}

GlobalBehaviour GetGlobalBehaviour(const PrefService& prefs) {
  GlobalBehaviour global;
  global.archive_after = GetArchiveAfter(prefs);
  global.sleep_after = GetSleepAfter(prefs);
  global.links = GetLinksOpen(prefs);
  return global;
}

bool AreFolderRulesEnabled(const PrefService& prefs) {
  return prefs.GetBoolean(kFolderRulesEnabled);
}

TitleSettings GetTitleSettings(const PrefService& prefs) {
  return MakeTitleSettings(prefs.GetBoolean(kTidyTitles),
                           prefs.GetList(kTidyOffSites),
                           prefs.GetBoolean(kRenameRulesEnabled),
                           prefs.GetList(kRenameRules));
}

}  // namespace aerie_tab_model
