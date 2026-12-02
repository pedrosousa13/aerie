// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/webui/aerie_guard_settings/aerie_guard_settings_handler.h"

#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_split.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/webui/aerie_guard_settings/aerie_list_source_ui.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_adblock/browser/aerie_guard_prefs.h"
#include "components/aerie_adblock/browser/blocking_level.h"
#include "components/aerie_adblock/browser/catalogue.h"
#include "components/aerie_adblock/browser/custom_rules.h"
#include "components/aerie_adblock/browser/filter_list_state.h"
#include "components/aerie_adblock/browser/list_failure.h"
#include "components/language/core/browser/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/common/referrer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace aerie_guard {

namespace {

using aerie_adblock::ExceptionResult;
using aerie_adblock::FilterListEntry;
using aerie_adblock::FilterListManager;
using aerie_adblock::SessionKey;

// The longest string argument the handler accepts. Longer than any acceptable
// list address or host name.
constexpr size_t kMaxArgLength = 4096;

// The longest text of the user's own rules the handler passes on. The manager
// refuses more than 256 KiB itself (and says so); this only stops a message
// that is far larger than any text from being copied around.
constexpr size_t kMaxCustomRulesArgLength = 1024 * 1024;

constexpr char kStateChangedEvent[] = "aerie-guard-state-changed";

// The callback id the page's sendWithPromise put first, or null.
const std::string* CallbackId(const base::ListValue& args) {
  if (args.empty() || !args[0].is_string()) {
    return nullptr;
  }
  return &args[0].GetString();
}

// A string argument (index 1 and up, after the callback id) of at most
// kMaxArgLength bytes, or null.
const std::string* StringArg(const base::ListValue& args, size_t index) {
  if (index >= args.size() || !args[index].is_string()) {
    return nullptr;
  }
  const std::string& text = args[index].GetString();
  return text.size() <= kMaxArgLength ? &text : nullptr;
}

base::DictValue CustomRulesToValue(const aerie_adblock::CustomRules& rules) {
  base::DictValue out;
  out.Set("text", rules.text);
  out.Set("networkRules", rules.network_rules);
  out.Set("hideRules", rules.hide_rules);
  // The phrases are plural strings of the grd; the page joins them with its
  // own template (issue #204).
  out.Set("blockingRulesText",
          base::UTF16ToUTF8(l10n_util::GetPluralStringFUTF16(
              IDS_SETTINGS_AERIE_GUARD_CUSTOM_BLOCKING_RULES,
              rules.network_rules)));
  out.Set("hidingRulesText",
          base::UTF16ToUTF8(l10n_util::GetPluralStringFUTF16(
              IDS_SETTINGS_AERIE_GUARD_CUSTOM_HIDING_RULES, rules.hide_rules)));
  out.Set("ignoredExceptions", rules.ignored_exceptions);
  out.Set("dropped", rules.dropped);
  out.Set("issueCount", rules.issue_count);
  base::ListValue issues;
  for (const aerie_adblock::CustomRuleIssue& issue : rules.issues) {
    base::DictValue item;
    item.Set("line", issue.line);
    item.Set("reason", issue.reason);
    item.Set("ignored", issue.ignored);
    item.Set("rule", issue.rule);
    issues.Append(std::move(item));
  }
  out.Set("issues", std::move(issues));
  return out;
}

const char* UpdateStatusName(FilterListManager::UpdateStatus status);

// The catalogue (issue #105), grouped by category in the order of the page.
// Every row names a list by its catalogue id; the title and description are
// the page's own strings for that id. A list is "on" when the state has it and
// it is not switched off.
base::ListValue CatalogueToValue(const FilterListManager& manager) {
  const aerie_adblock::FilterListState& state = manager.state();
  base::ListValue groups;
  for (std::string_view category : aerie_adblock::CatalogueCategories()) {
    base::ListValue rows;
    for (const aerie_adblock::CatalogueEntry& entry :
         aerie_adblock::Catalogue()) {
      if (entry.category != category) {
        continue;
      }
      const FilterListEntry* list = state.Find(entry.id);
      base::DictValue row;
      row.Set("id", std::string(entry.id));
      row.Set("homepage", std::string(entry.homepage));
      row.Set("licence", std::string(entry.licence));
      base::ListValue langs;
      for (const std::string& lang : base::SplitString(
               entry.langs, ",", base::TRIM_WHITESPACE,
               base::SPLIT_WANT_NONEMPTY)) {
        langs.Append(lang);
      }
      row.Set("langs", std::move(langs));
      row.Set("on", list && list->catalogue && list->enabled);
      row.Set("rules", list ? list->rules : 0);
      row.Set("status", UpdateStatusName(manager.UpdateStatusFor(entry.id)));
      row.Set("errorCode",
              list ? aerie_adblock::ListFailureCodeForMessage(list->error)
                   : std::string());
      if (list && !list->updated.is_null()) {
        row.Set("updated", list->updated.InMillisecondsFSinceUnixEpoch());
      } else {
        row.Set("updated", base::Value());
      }
      rows.Append(std::move(row));
    }
    if (rows.empty()) {
      continue;
    }
    base::DictValue group;
    group.Set("category", std::string(category));
    group.Set("lists", std::move(rows));
    groups.Append(std::move(group));
  }
  return groups;
}

const char* UpdateStatusName(FilterListManager::UpdateStatus status) {
  switch (status) {
    case FilterListManager::UpdateStatus::kIdle:
      return "idle";
    case FilterListManager::UpdateStatus::kUpdating:
      return "updating";
    case FilterListManager::UpdateStatus::kUpdated:
      return "updated";
    case FilterListManager::UpdateStatus::kFailed:
      return "failed";
  }
  return "idle";
}

}  // namespace

AerieGuardSettingsHandler::AerieGuardSettingsHandler(Profile* profile)
    : profile_(profile) {}
AerieGuardSettingsHandler::~AerieGuardSettingsHandler() = default;

// static
base::DictValue AerieGuardSettingsHandler::StateToValue(
    const FilterListManager& manager,
    std::string_view add_error,
    std::string_view exception_error,
    std::string_view list_error,
    std::string_view custom_error) {
  const aerie_adblock::FilterListState& state = manager.state();
  base::DictValue out;
  out.Set("ready", true);
  out.Set("busy", manager.busy());
  out.Set("autoUpdate", state.auto_update());
  out.Set("defaultLevel",
          std::string(aerie_adblock::BlockingLevelName(state.default_level())));
  out.Set("addError", std::string(add_error));
  // The page shows its own text for the code (a grd string), not the manager's
  // sentence.
  out.Set("addErrorCode",
          aerie_adblock::AddListErrorCode(std::string(add_error)));
  out.Set("exceptionError", std::string(exception_error));
  out.Set("listError", std::string(list_error));
  out.Set("customError", std::string(custom_error));
  out.Set("customRules", CustomRulesToValue(manager.custom_rules()));
  // Settings runs in the regular profile: the saved exceptions only, never
  // the in-memory ones of an incognito window.
  base::ListValue exceptions;
  for (const std::string& host :
       manager.ExceptionsFor(SessionKey::Regular())) {
    exceptions.Append(host);
  }
  out.Set("exceptions", std::move(exceptions));
  base::ListValue lists;
  for (const FilterListEntry& entry : state.lists()) {
    if (entry.catalogue) {
      continue;  // Shown by the catalogue rows, which name it by id.
    }
    base::DictValue item;
    item.Set("id", entry.id);
    item.Set("url", entry.url);
    item.Set("title", entry.title);
    item.Set("builtin", entry.builtin);
    // True for a list the user subscribed to by address: the page shows View
    // source and Unsubscribe for it. The manager decides, not the page.
    item.Set("canViewSource", manager.CanViewListSource(entry.id));
    item.Set("rules", entry.rules);
    item.Set("ignoredExceptions", entry.ignored_exceptions);
    item.Set("enabled", entry.enabled);
    item.Set("required", !aerie_adblock::CanBeDisabled(entry));
    item.Set("status", UpdateStatusName(manager.UpdateStatusFor(entry.id)));
    // Milliseconds since the epoch, or null when this list still uses the copy
    // that shipped in the build (or has not been downloaded).
    if (entry.updated.is_null()) {
      item.Set("updated", base::Value());
    } else {
      item.Set("updated", entry.updated.InMillisecondsFSinceUnixEpoch());
    }
    item.Set("error", entry.error);
    // The page shows its own text for the code, not the manager's sentence.
    item.Set("errorCode", aerie_adblock::ListFailureCodeForMessage(entry.error));
    lists.Append(std::move(item));
  }
  out.Set("lists", std::move(lists));
  out.Set("catalogue", CatalogueToValue(manager));
  return out;
}

base::DictValue AerieGuardSettingsHandler::PageState(
    const FilterListManager& manager,
    std::string_view add_error,
    std::string_view exception_error,
    std::string_view list_error,
    std::string_view custom_error) const {
  base::DictValue out = StateToValue(manager, add_error, exception_error,
                                     list_error, custom_error);
  // The regional lists that fit the browser's languages (issue #106). A pure
  // match of the locale and the language pref against the catalogue; it reads
  // no network, and asking turns nothing on.
  PrefService* prefs = profile_->GetPrefs();
  base::ListValue suggested;
  for (const std::string& id : aerie_adblock::SuggestCatalogueIds(
           g_browser_process->GetApplicationLocale(),
           prefs->GetString(language::prefs::kAcceptLanguages),
           aerie_adblock::Catalogue())) {
    suggested.Append(id);
  }
  out.Set("suggested", std::move(suggested));
  out.Set("languageCardDismissed",
          prefs->GetBoolean(aerie_guard::kLanguageCardDismissed));
  return out;
}

void AerieGuardSettingsHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "aerieGuard.getState",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleGetState,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.addList",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleAddList,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.removeList",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleRemoveList,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.viewSource",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleViewSource,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.setListEnabled",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleSetListEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.dismissLanguageCard",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleDismissLanguageCard,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.setCatalogueList",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleSetCatalogueList,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.updateList",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleUpdateList,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.updateAll",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleUpdateAll,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.setException",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleSetException,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.setDefaultLevel",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleSetDefaultLevel,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.setAutoUpdate",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleSetAutoUpdate,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "aerieGuard.setCustomRules",
      base::BindRepeating(&AerieGuardSettingsHandler::HandleSetCustomRules,
                          base::Unretained(this)));
}

void AerieGuardSettingsHandler::OnJavascriptDisallowed() {
  observation_.Reset();
}

void AerieGuardSettingsHandler::OnFilterListsChanged() {
  FilterListManager* manager = FilterListManager::Get();
  if (manager && IsJavascriptAllowed()) {
    FireWebUIListener(kStateChangedEvent,
                      PageState(*manager, std::string_view(),
                                std::string_view()));
  }
}

FilterListManager* AerieGuardSettingsHandler::Begin(
    const base::ListValue& args) {
  AllowJavascript();
  FilterListManager* manager = FilterListManager::Get();
  if (!manager) {
    Reject(args, "unavailable");
    return nullptr;
  }
  if (!observation_.IsObserving()) {
    observation_.Observe(manager);
  }
  return manager;
}

void AerieGuardSettingsHandler::Resolve(const base::ListValue& args,
                                        std::string_view add_error,
                                        std::string_view exception_error,
                                        std::string_view list_error,
                                        std::string_view custom_error) {
  FilterListManager* manager = FilterListManager::Get();
  const std::string* id = CallbackId(args);
  if (!manager || !id) {
    return;
  }
  ResolveJavascriptCallback(
      base::Value(*id), PageState(*manager, add_error, exception_error,
                                  list_error, custom_error));
}

void AerieGuardSettingsHandler::Reject(const base::ListValue& args,
                                       std::string_view code) {
  if (const std::string* id = CallbackId(args)) {
    AllowJavascript();
    RejectJavascriptCallback(base::Value(*id), base::Value(std::string(code)));
  }
}

void AerieGuardSettingsHandler::HandleGetState(const base::ListValue& args) {
  if (!CallbackId(args)) {
    return;
  }
  if (Begin(args)) {
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleAddList(const base::ListValue& args) {
  const std::string* url = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!url) {
    Reject(args, "bad_argument");
    return;
  }
  FilterListManager* manager = Begin(args);
  if (!manager) {
    return;
  }
  std::string error;
  // On success the manager's own change notice updates the page later.
  manager->AddList(GURL(*url), &error);
  Resolve(args, error, std::string_view());
}

void AerieGuardSettingsHandler::HandleRemoveList(const base::ListValue& args) {
  const std::string* id = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!id) {
    Reject(args, "bad_argument");
    return;
  }
  if (FilterListManager* manager = Begin(args)) {
    manager->RemoveList(*id);
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleViewSource(const base::ListValue& args) {
  const std::string* id = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!id || args.size() != 2) {
    Reject(args, "bad_argument");
    return;
  }
  FilterListManager* manager = Begin(args);
  if (!manager) {
    return;
  }
  // By list id only. The manager accepts the id of a list the user added by
  // address and nothing else: not an address, not a built-in list, not the
  // user's own rules. The page is opened in a new tab and never fetches the
  // list's address.
  if (!manager->CanViewListSource(*id)) {
    Reject(args, "unknown_list");
    return;
  }
  using ui::mojom::WindowOpenDisposition;
  // A null result means no tab was opened (a delegate refused it): reject, so
  // the page tells the user instead of showing nothing.
  if (!web_ui()->GetWebContents()->OpenURL(
          content::OpenURLParams(ListSourceUrl(*id), content::Referrer(),
                                 WindowOpenDisposition::kNewForegroundTab,
                                 ui::PAGE_TRANSITION_LINK,
                                 /*is_renderer_initiated=*/false),
          /*navigation_handle_callback=*/{})) {
    Reject(args, "open_failed");
    return;
  }
  Resolve(args, std::string_view(), std::string_view());
}

void AerieGuardSettingsHandler::HandleSetListEnabled(
    const base::ListValue& args) {
  const std::string* id = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!id || args.size() != 3 || !args[2].is_bool()) {
    Reject(args, "bad_argument");
    return;
  }
  FilterListManager* manager = Begin(args);
  if (!manager) {
    return;
  }
  // The manager refuses EasyList whatever the page sends.
  std::string_view error;
  switch (manager->SetListEnabled(*id, args[2].GetBool())) {
    case aerie_adblock::FilterListState::EnableResult::kOk:
      break;
    case aerie_adblock::FilterListState::EnableResult::kRequired:
      error = "required";
      break;
    case aerie_adblock::FilterListState::EnableResult::kUnknownList:
      error = "unknown_list";
      break;
    case aerie_adblock::FilterListState::EnableResult::kTooLarge:
      error = "too_large";
      break;
  }
  Resolve(args, std::string_view(), std::string_view(), error);
}

void AerieGuardSettingsHandler::HandleSetCatalogueList(
    const base::ListValue& args) {
  const std::string* id = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!id || args.size() != 3 || !args[2].is_bool()) {
    Reject(args, "bad_argument");
    return;
  }
  FilterListManager* manager = Begin(args);
  if (!manager) {
    return;
  }
  // The message names a catalogue id and nothing else. The manager looks the
  // id up in the table the build shipped: an unknown id, and so any address,
  // is refused before anything is added or fetched.
  switch (manager->SetCatalogueListEnabled(*id, args[2].GetBool())) {
    case FilterListManager::CatalogueResult::kOk:
      Resolve(args, std::string_view(), std::string_view());
      break;
    case FilterListManager::CatalogueResult::kUnknownId:
      Reject(args, "unknown_list");
      break;
    case FilterListManager::CatalogueResult::kTooMany:
      Resolve(args, std::string_view(), std::string_view(), "too_many");
      break;
    case FilterListManager::CatalogueResult::kTooLarge:
      Resolve(args, std::string_view(), std::string_view(), "too_large");
      break;
  }
}

void AerieGuardSettingsHandler::HandleDismissLanguageCard(
    const base::ListValue& args) {
  if (!CallbackId(args)) {
    return;
  }
  if (args.size() != 1) {
    Reject(args, "bad_argument");
    return;
  }
  if (Begin(args)) {
    // The profile remembers it: a new page or a new window does not ask again.
    profile_->GetPrefs()->SetBoolean(aerie_guard::kLanguageCardDismissed, true);
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleUpdateList(const base::ListValue& args) {
  const std::string* id = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!id) {
    Reject(args, "bad_argument");
    return;
  }
  if (FilterListManager* manager = Begin(args)) {
    manager->UpdateList(*id);
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleUpdateAll(const base::ListValue& args) {
  if (!CallbackId(args)) {
    return;
  }
  if (FilterListManager* manager = Begin(args)) {
    manager->UpdateAll();
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleSetException(
    const base::ListValue& args) {
  const std::string* host = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  if (!host || args.size() != 3 || !args[2].is_bool()) {
    Reject(args, "bad_argument");
    return;
  }
  FilterListManager* manager = Begin(args);
  if (!manager) {
    return;
  }
  // The regular profile, whichever profile this page runs in: the manager
  // saves the exception to disk for it, and an incognito window's in-memory
  // exceptions are never touched from here.
  std::string_view error;
  switch (manager->SetException(*host, args[2].GetBool(),
                                profile_->GetOriginalProfile())) {
    case ExceptionResult::kOk:
      break;
    case ExceptionResult::kInvalidHost:
      error = "invalid_host";
      break;
    case ExceptionResult::kTableFull:
      error = "table_full";
      break;
    case ExceptionResult::kSavedInRegularProfile:
      error = "locked";
      break;
  }
  Resolve(args, std::string_view(), error);
}

void AerieGuardSettingsHandler::HandleSetDefaultLevel(
    const base::ListValue& args) {
  const std::string* name = StringArg(args, 1);
  if (!CallbackId(args)) {
    return;
  }
  // Only the two level names are accepted. Anything else changes nothing.
  std::optional<aerie_adblock::BlockingLevel> level =
      name && args.size() == 2 ? aerie_adblock::BlockingLevelFromName(*name)
                               : std::nullopt;
  if (!level) {
    Reject(args, "bad_argument");
    return;
  }
  if (FilterListManager* manager = Begin(args)) {
    manager->SetDefaultBlockingLevel(*level);
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleSetAutoUpdate(
    const base::ListValue& args) {
  if (!CallbackId(args)) {
    return;
  }
  if (args.size() != 2 || !args[1].is_bool()) {
    Reject(args, "bad_argument");
    return;
  }
  if (FilterListManager* manager = Begin(args)) {
    manager->SetAutoUpdate(args[1].GetBool());
    Resolve(args, std::string_view(), std::string_view());
  }
}

void AerieGuardSettingsHandler::HandleSetCustomRules(
    const base::ListValue& args) {
  if (!CallbackId(args)) {
    return;
  }
  if (args.size() != 2 || !args[1].is_string() ||
      args[1].GetString().size() > kMaxCustomRulesArgLength) {
    Reject(args, "bad_argument");
    return;
  }
  FilterListManager* manager = Begin(args);
  if (!manager) {
    return;
  }
  // The manager bounds and parses the text before it saves or applies any of
  // it. The answer comes when the check, the write and the change are done.
  manager->SetCustomRules(
      args[1].GetString(),
      base::BindOnce(&AerieGuardSettingsHandler::OnCustomRulesSaved,
                     weak_factory_.GetWeakPtr(), *CallbackId(args)));
}

void AerieGuardSettingsHandler::OnCustomRulesSaved(
    std::string callback_id,
    aerie_adblock::CustomRulesFailure failure) {
  FilterListManager* manager = FilterListManager::Get();
  if (!manager || !IsJavascriptAllowed()) {  // The page went away meanwhile.
    return;
  }
  ResolveJavascriptCallback(
      base::Value(callback_id),
      PageState(*manager, std::string_view(), std::string_view(),
                std::string_view(),
                aerie_adblock::CustomRulesFailureCode(failure)));
}

}  // namespace aerie_guard
