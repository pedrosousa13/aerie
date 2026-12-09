// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_ADBLOCK_BROWSER_FILTER_LIST_MANAGER_H_
#define COMPONENTS_AERIE_ADBLOCK_BROWSER_FILTER_LIST_MANAGER_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "components/aerie_adblock/browser/blocking_level.h"
#include "components/aerie_adblock/browser/custom_rules.h"
#include "components/aerie_adblock/browser/filter_engine_service.h"
#include "components/aerie_adblock/browser/filter_list_fetcher.h"
#include "components/aerie_adblock/browser/filter_list_state.h"
#include "components/aerie_adblock/browser/session_key.h"
#include "url/gurl.h"

namespace network {
class SharedURLLoaderFactory;
}

namespace aerie_adblock {

// What SetException() did.
enum class ExceptionResult {
  kOk,
  kInvalidHost,  // Not a site name.
  kTableFull,    // Too many exceptions already (saved or for the session).
  // An off-the-record session tried to turn back on a host whose exception was
  // saved by the regular profile. Nothing changed.
  kSavedInRegularProfile,
};

// Lets the user manage the filter lists (issue #10): add, remove and update
// lists, per-site exceptions, and the scheduled update. It keeps the
// FilterListState, saves it (filter_list_storage.h), downloads lists
// (filter_list_fetcher.h), checks them (CheckList) and tells the
// FilterEngineService what to block with.
//
// Rules:
//   - A list that fails the download or the check never replaces the copy in
//     use. Its error is shown, the old rules keep blocking.
//   - Nothing is fetched except from a list's own address: a built-in list's
//     publisher address, a catalogue list's address (shipped in the build, see
//     catalogue.h), or the address the user typed. There is no other server.
//   - The count and total size of the lists in use are capped
//     (kMaxListsInUse, kMaxTotalListBytes), so a rebuild stays bounded. The
//     cap is checked when a list is turned on and when a copy is downloaded,
//     and enforced again where the engine is rebuilt, on the size of the text
//     it reads: a list that would go over is left out and shows an error.
//   - The scheduled update runs when automatic updates are on and a day has
//     passed since the last check; a fresh install waits one day.
//   - The shipped engine stays in use until a list changes, so a profile that
//     never touches the settings starts with no extra work.
//
// UI thread. Not a singleton: the browser's main parts own it
// (chrome/browser/aerie_adblock); Get() is for the settings page and the
// Aerie Guard icon and is null outside that window.
class FilterListManager {
 public:
  // The text of the built-in list the build shipped, for |id|.
  using BuiltinListProvider = base::RepeatingCallback<std::string(std::string_view id)>;

  class Observer : public base::CheckedObserver {
   public:
    virtual void OnFilterListsChanged() = 0;
  };

  static FilterListManager* Get();

  static constexpr base::TimeDelta kUpdateInterval = base::Days(1);
  static constexpr base::TimeDelta kScheduleCheckInterval = base::Hours(1);
  // The time one list gets to parse: a download's check, and each list's
  // check in a rebuild (issue #333), inside the time the lists share
  // (FilterEngineService::kBuildBudget).
  static constexpr base::TimeDelta kCheckBudget = base::Seconds(10);

  // |dir| holds the files. |allow_loopback| is the Bench's switch.
  FilterListManager(base::FilePath dir,
                    base::WeakPtr<FilterEngineService> service,
                    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
                    BuiltinListProvider builtin_lists,
                    bool allow_loopback);
  ~FilterListManager();

  FilterListManager(const FilterListManager&) = delete;
  FilterListManager& operator=(const FilterListManager&) = delete;

  void SetAsProcessInstance();

  // Reads the saved state (on the file sequence), then gives the exceptions
  // and, if the lists differ from the shipped engine, the lists to the
  // service, and starts the schedule timer. Until the state is read the
  // service holds every request (HoldRequestsUntilSettingsLoaded), so the
  // exceptions are in force for the first request of a restored session.
  // busy() is true until then.
  void Init();

  const FilterListState& state() const { return state_; }

  void AddObserver(Observer* observer) { observers_.AddObserver(observer); }
  void RemoveObserver(Observer* observer) { observers_.RemoveObserver(observer); }

  // True while a download, a check or a rebuild is running.
  bool busy() const { return pending_ > 0; }

  // Adds a list and downloads it at once. Returns false, and adds nothing, for
  // an address that is not allowed (see IsAcceptableListUrl), a duplicate, or
  // when the table is full; |*error| says which.
  bool AddList(const GURL& url, std::string* error);
  void RemoveList(std::string_view id);

  // The saved text of a list the user added by address (issue #108), for the
  // read-only source page. Addressed by list id only: |id| must be exactly the
  // id of a list that has an address, is not built in and not from the
  // catalogue. Anything else, an unknown id, an address and the user's own
  // rules included, returns false and never runs |done|. Otherwise |done| runs
  // later with the text of the saved copy, or nullopt when there is none (the
  // list never downloaded). The text is untrusted: show it as text only.
  using ListSourceCallback =
      base::OnceCallback<void(std::optional<std::string>)>;
  bool ReadListSource(std::string_view id, ListSourceCallback done);
  // Whether ReadListSource() accepts |id|.
  bool CanViewListSource(std::string_view id) const;

  // Turns a catalogue list on or off (issue #105). |id| must be exactly an id
  // of the catalogue (catalogue.h): the address downloaded is the one the build
  // ships, and an address, a title or any other text is kUnknownId, with
  // nothing fetched and nothing changed. On: the list is added and downloaded
  // at once (the same fetcher and checks as any list); kTooMany when the
  // lists in use are at kMaxListsInUse. Off: the list, its file and its rules
  // are removed. Turning on a list that is already on does nothing. A list
  // that is listed but off and would take the total size over the cap when
  // turned back on stays off with an error: kTooLarge.
  enum class CatalogueResult { kOk, kUnknownId, kTooMany, kTooLarge };
  CatalogueResult SetCatalogueListEnabled(std::string_view id, bool enabled);

  // Turns a list on or off (issue #104). The list's file stays; only
  // RemoveList() deletes it. A list that is off is left out of the engine at
  // once (the engine is rebuilt) and is skipped by UpdateAll() and the
  // scheduled update. Turning EasyList off is refused (kRequired) whoever
  // asks: see CanBeDisabled(). Turning a list on that would take the total
  // size of the lists in use over kMaxTotalListBytes is refused (kTooLarge):
  // it stays off and shows the error.
  FilterListState::EnableResult SetListEnabled(std::string_view id,
                                               bool enabled);
  // Never fetches the user's own rules (kCustomRulesId): they have no address.
  void UpdateList(std::string_view id);
  // Downloads every list that is on and has an address.
  void UpdateAll();

  // The user's own rules (issue #107). |text| is bounded and parsed in the
  // browser process, off the UI thread (AnalyzeCustomRules()), before anything
  // is saved: over 256 KiB, over 10 000 lines or not UTF-8 is refused whole and
  // nothing changes. Otherwise the text is saved as the list kCustomRulesId (a
  // file in lists/), the lines that are dropped or ignored are recorded with
  // the reason (custom_rules()), and the engine is rebuilt. The saved text goes
  // through sanitize_list again when the engine is built, so a scriptlet line
  // never reaches the engine whatever the report says. A text of only
  // whitespace removes the rules. |done| runs on the UI thread, after the
  // change is in place, with the result; kSuperseded when a later call
  // replaced this one before it was saved. Never fetches anything.
  using CustomRulesCallback = base::OnceCallback<void(CustomRulesFailure)>;
  void SetCustomRules(std::string text, CustomRulesCallback done);
  // The saved text and what was found in it. Empty when nothing is saved, and
  // until the saved copy has been read at start-up.
  const CustomRules& custom_rules() const { return custom_rules_; }

  // Where one list's update stands, for the settings page.
  enum class UpdateStatus {
    kIdle,      // Nothing happened this session, or an update is not shown.
    kUpdating,  // A download, a check or a save is running.
    kUpdated,   // The last update of this session worked.
    kFailed,    // The list has an error (a failed update or a bad saved copy).
  };
  UpdateStatus UpdateStatusFor(std::string_view id) const;

  // |host| as in FilterListState::SetException. Takes effect at once.
  //
  // The session is SessionKeyFor(|context|). For the
  // regular profile it is saved to disk and holds for every profile. For an
  // off-the-record profile it is kept in memory only, holds for that session
  // only, and is gone when ClearSessionExceptions() runs (the profile's end).
  // It is never written to the state file, so nothing an incognito window does
  // shows in the regular profile.
  //
  // An off-the-record session cannot turn back on a host that has a saved
  // exception: the regular profile owns it (kSavedInRegularProfile, nothing
  // changes).
  //
  // The entry point for UI code: the session is SessionKeyFor(|context|), and
  // for an off-the-record |context| the manager also arranges for the
  // exception to go when the context is destroyed. Callers do nothing else.
  ExceptionResult SetException(std::string_view host,
                               bool excepted,
                               content::BrowserContext* context);
  // For tests that have no BrowserContext. Does not watch the session's end,
  // so UI code must not use it.
  ExceptionResult SetExceptionForTesting(std::string_view host,
                                         bool excepted,
                                         SessionKey session) {
    return SetExceptionForSession(host, excepted, session);
  }
  // True when blocking is off for |host| (saved, or for |session|).
  bool HasException(std::string_view host, SessionKey session) const;
  // True when |host| has a saved exception: one that an off-the-record window
  // cannot turn back on (the regular profile owns it).
  bool HasSavedException(std::string_view host) const;
  // True when |session| cannot change the exception for |host|: it is an
  // off-the-record session and the host has a saved exception. For a UI that
  // wants to show the control as disabled; SetException() refuses anyway.
  bool IsExceptionLocked(std::string_view host, SessionKey session) const;
  // The hosts excepted for |session| only (a copy).
  std::set<std::string> SessionExceptions(SessionKey session) const;
  // Every host blocking is off for as seen from |session|: the saved ones plus
  // the session's own, each once, sorted. What the filters page lists.
  std::vector<std::string> ExceptionsFor(SessionKey session) const;
  void ClearSessionExceptions(SessionKey session);

  // Per-site cosmetic hiding (issue #101): "Hide leftover ad boxes" off for a
  // site while network blocking stays on. Same shape as the exceptions: host
  // plus subdomains, saved for the regular profile, memory-only per session
  // for an off-the-record one (gone with ClearSessionExceptions()), and an
  // off-the-record session cannot turn hiding back on for a host the regular
  // profile saved (kSavedInRegularProfile). Takes effect for the next
  // stylesheet at once; sheets already in open pages stay until the next
  // navigation. |context| as in SetException().
  ExceptionResult SetCosmeticHidingOff(std::string_view host,
                                       bool off,
                                       content::BrowserContext* context);
  // For tests that have no BrowserContext. Does not watch the session's end.
  ExceptionResult SetCosmeticHidingOffForTesting(std::string_view host,
                                                 bool off,
                                                 SessionKey session) {
    return SetCosmeticHidingOffForSession(host, off, session);
  }
  // True when hiding is off for |host| (saved, or for |session|). Says nothing
  // about a blocking exception, which also stops hiding.
  bool IsCosmeticHidingOff(std::string_view host, SessionKey session) const;
  // True when |host| has a saved "hiding off" that |session| cannot undo.
  bool IsCosmeticHidingLocked(std::string_view host, SessionKey session) const;
  // The policy FilterEngineService asks (SetCosmeticFilteringPolicy()): false
  // for a page whose host has hiding off. Installed by Init().
  bool AllowsCosmeticHiding(const GURL& top_level_url, SessionKey session) const;

  // Blocking levels (issue #109): Aggressive or Standard, for the whole
  // browser (the default, saved) and per site. A site's own level covers its
  // subdomains too; the nearest host wins. Stored like the exceptions: saved
  // for the regular profile, in memory only for an off-the-record session (gone
  // with ClearSessionExceptions()). An off-the-record session's own choice wins
  // over a saved one, for that session only, so there is nothing to lock.
  // Takes effect for the next request at once. "Off" is not a level: it is
  // SetException(). |context| as in SetException().
  ExceptionResult SetBlockingLevel(std::string_view host,
                                   BlockingLevel level,
                                   content::BrowserContext* context);
  // For tests that have no BrowserContext. Does not watch the session's end.
  ExceptionResult SetBlockingLevelForTesting(std::string_view host,
                                             BlockingLevel level,
                                             SessionKey session) {
    return SetBlockingLevelForSession(host, level, session);
  }
  // The level for |host| as seen from |session|: the session's own choice for
  // the site, else the saved one, else the default level.
  BlockingLevel EffectiveBlockingLevel(std::string_view host,
                                       SessionKey session) const;
  // The level of sites that have none of their own. Saved.
  BlockingLevel DefaultBlockingLevel() const { return state_.default_level(); }
  void SetDefaultBlockingLevel(BlockingLevel level);

  void SetAutoUpdate(bool enabled);

  // Runs UpdateAll() if automatic updates are on and kUpdateInterval has
  // passed since the last check. A fresh install starts the clock instead.
  // Called by the timer; public for tests.
  void MaybeRunScheduledUpdate(base::Time now);

 private:
  // The rules of SetException(), for |session|. Does not watch the session's
  // end: only SetException(..., context) and the test hook call it.
  ExceptionResult SetExceptionForSession(std::string_view host,
                                         bool excepted,
                                         SessionKey session);
  // Calls ClearSessionExceptions() for an off-the-record |context| when it is
  // destroyed. Idempotent. Done by SetException(..., context).
  void WatchSession(content::BrowserContext* context);
  ExceptionResult SetCosmeticHidingOffForSession(std::string_view host,
                                                 bool off,
                                                 SessionKey session);
  ExceptionResult SetBlockingLevelForSession(std::string_view host,
                                             BlockingLevel level,
                                             SessionKey session);
  void OnStateLoaded(FilterListState state);
  void Save();
  void Notify();
  void FetchList(const std::string& id);
  void OnFetched(std::string id, FilterListFetcher::Result result);
  void OnChecked(std::string id, std::string text, ListCheck check);
  void OnWritten(std::string id, ListCheck check, size_t bytes, bool written);
  // What the copies on their way to disk hold, those of other lists than |id|.
  size_t ReservedBytesExcept(const std::string& id) const;
  // After a rebuild: the real sizes of the lists, and the error of those the
  // engine left out for the size cap.
  void ApplyBuiltSizes(const std::vector<std::string>& ids,
                       const BuildResult& result);
  // The end of one list's fetch chain: it is no longer updating.
  void FinishFetch(const std::string& id);
  // Counts the rules of the built-in lists the build shipped (a list with no
  // downloaded copy), on the thread pool.
  void MeasureShippedLists();
  void MeasureShippedList(const std::string& id);
  void OnShippedMeasured(std::string id, ListCheck check);
  using CustomAnalysis = std::pair<std::string, CustomRulesAnalysis>;
  // Reads and analyses the saved rules at start-up, for custom_rules().
  void LoadCustomRules();
  void OnCustomLoaded(CustomAnalysis loaded);
  void OnCustomAnalyzed(uint64_t save_id,
                        CustomRulesCallback done,
                        CustomAnalysis analyzed);
  void OnCustomWritten(CustomRulesCallback done,
                       CustomRules rules,
                       bool written);
  // Removes the entry, the file and the rules held in memory.
  void ClearCustomRules();
  void SetError(const std::string& id, ListFailure failure);
  // Gives the service every list in use. |retry| is true for the one
  // automatic retry after a cached copy failed to build. |more_time| makes
  // the time the lists share the larger of kBuildBudget and kCheckBudget times
  // the number of lists, for the one retry after they ran out of the time they
  // share (issue #333).
  void Rebuild(bool retry = true, bool more_time = false);
  void OnRebuilt(std::vector<std::string> ids,
                 bool retry,
                 bool more_time,
                 BuildResult result);
  // OnRebuilt() for a build that ran out of time (issue #333).
  void OnRebuildTimedOut(const std::vector<std::string>& ids,
                         bool retry,
                         bool more_time,
                         const BuildResult& result);
  void Begin() { ++pending_; }
  void End();

  const base::FilePath dir_;
  base::WeakPtr<FilterEngineService> service_;
  FilterListFetcher fetcher_;
  BuiltinListProvider builtin_lists_;
  const bool allow_loopback_;
  // Blocking work: the state file and the list files. Runs in order.
  scoped_refptr<base::SequencedTaskRunner> file_runner_;
  FilterListState state_;
  // Off-the-record exceptions, by session. Memory only.
  std::map<SessionKey, std::set<std::string>> session_exceptions_;
  // Off-the-record sessions' hosts with cosmetic hiding off. Memory only.
  std::map<SessionKey, std::set<std::string>> session_cosmetic_off_;
  // Ids whose update is running, and whose last update this session worked.
  std::set<std::string> updating_;
  std::set<std::string> updated_ok_;
  // Copies checked and on their way to disk: they count against the size cap
  // before they are saved, so two downloads that finish together cannot both
  // pass it.
  std::map<std::string, size_t> reserved_bytes_;
  // Lists the last rebuild left out for the size cap.
  std::set<std::string> over_budget_;
  // Lists whose saved copy is too slow to check on its own (issue #333). A
  // rebuild leaves them out (a built-in list uses the shipped text) until a
  // new copy is saved. The copy stays on disk. Memory only: after a restart
  // the copy is tried again.
  std::set<std::string> too_slow_;
  // Off-the-record sessions' own blocking levels. Memory only.
  std::map<SessionKey, std::map<std::string, BlockingLevel>> session_levels_;
  // The user's own rules. |custom_save_id_| counts the saves, so an analysis
  // that finishes after a later save began is dropped.
  CustomRules custom_rules_;
  uint64_t custom_save_id_ = 0;
  int pending_ = 0;
  bool loaded_ = false;
  base::RepeatingTimer schedule_timer_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<FilterListManager> weak_factory_{this};
};

}  // namespace aerie_adblock

#endif  // COMPONENTS_AERIE_ADBLOCK_BROWSER_FILTER_LIST_MANAGER_H_
