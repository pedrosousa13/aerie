// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_ADBLOCK_BROWSER_ADBLOCK_ENGINE_H_
#define COMPONENTS_AERIE_ADBLOCK_BROWSER_ADBLOCK_ENGINE_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/time/time.h"
#include "components/aerie_adblock/browser/blocking_level.h"
#include "components/aerie_adblock/browser/classified_request.h"
#include "components/aerie_adblock/browser/custom_rules.h"
#include "components/aerie_adblock/browser/list_failure.h"
#include "components/aerie_adblock/rust/ffi/src/lib.rs.h"
#include "third_party/rust/cxx/v1/cxx.h"

namespace aerie_adblock {

// What a good list contained (see CheckList()).
struct ListCheck {
  ListFailure failure = ListFailure::kNone;
  int rules = 0;       // Network rules, when |failure| is kNone.
  // Exception rules that match every address. The engine ignores them; the
  // caller should log a warning.
  int ignored_exceptions = 0;
  // /regex/ rules left out because they compile too big, or the list has too
  // many. The list works without them; the caller should log a warning.
  int dropped_regex_rules = 0;
  std::string title;   // The list's own "! Title:", cut short; may be empty.
};

// Decides whether |text| is a usable filter list: text, not an HTML page, at
// least one network rule, under the size limit, parsed within |budget|. Builds
// nothing and keeps nothing; safe on any thread. See aerie_adblock_core.
//
// |built_in| is true for a list Aerie ships (EasyList, EasyPrivacy), also when
// its publisher served the copy. Any other list may not hold `$badfilter`
// rules, or exception rules whose `||host` anchor or `$domain=` names a public
// suffix ("com", "co.uk", per //net's registry): they are ignored and counted
// in |ignored_exceptions| (issue #331).
ListCheck CheckList(base::span<const uint8_t> text,
                    base::TimeDelta budget,
                    bool built_in = false);

// What AnalyzeCustomRules() found.
struct CustomRulesAnalysis {
  CustomRulesFailure failure = CustomRulesFailure::kNone;
  // Counts and issues, when |failure| is kNone. |rules.text| is left empty: the
  // caller owns the text.
  CustomRules rules;
};

// Bounds and parses the user's own rules (issue #107): at most 256 KiB and
// 10 000 lines, a line over 4 KiB dropped, parsed within |budget|. Says which
// lines are dropped or ignored, and why. The rules are never built in (see
// CheckList()). Builds nothing and keeps nothing; safe on any thread. See
// aerie_adblock_core::custom.
CustomRulesAnalysis AnalyzeCustomRules(base::span<const uint8_t> text,
                                       base::TimeDelta budget);

struct BuildResult {
  ListFailure failure = ListFailure::kNone;
  // Which list failed, when |failure| is not kNone. With kTimeout that list,
  // measured alone, is too slow; with kSharedTimeout it was running when the
  // lists together ran out of time, and nothing is wrong with it (issue #333).
  size_t failed_index = 0;
  // Exception rules, over all the lists, that match every address and were
  // ignored. Set when |failure| is kNone.
  size_t ignored_exceptions = 0;
  // /regex/ rules, over all the lists, that were left out (too big, or too
  // many in one list). Set when |failure| is kNone.
  size_t dropped_regex_rules = 0;
  // Set by FilterEngineService::ReplaceLists(), which reads the lists: the size
  // of each list it was given (in the order given), and the indexes of the
  // lists it left out because they would take the lists over the size cap
  // (kMaxListBytes, kMaxTotalListBytes).
  std::vector<size_t> sizes;
  std::vector<size_t> skipped;
};

// C++ face of the Rust engine (adblock-rust, used unmodified). Not
// thread-safe: use it on one sequence only. FilterEngineService owns the
// browser's single instance and keeps it on its own sequence.
class AdblockEngine {
 public:
  // Starts with no rules; it blocks nothing until a list is loaded.
  AdblockEngine();
  ~AdblockEngine();

  AdblockEngine(const AdblockEngine&) = delete;
  AdblockEngine& operator=(const AdblockEngine&) = delete;

  // Replaces the rules with a serialized engine (what the build tool
  // aerie_adblock_compile writes). Returns false, and keeps the old rules,
  // when |data| is not a valid engine.
  bool LoadSerialized(base::span<const uint8_t> data);

  // Checks every list in |lists| (they share |budget|) and, only if all are
  // good, replaces the rules with all of them compiled together. On a failure
  // the old rules stay and the result names the list.
  //
  // |custom| says, per list, whether it is a custom list (one the user added
  // or subscribed to; missing entries mean built-in). The custom lists are
  // also compiled alone, into the engine that judges first-party requests in
  // Standard (see ShouldBlock()).
  //
  // |own| says, per list, whether it is the user's own rules (issue #107):
  // such a list may hold hide rules only, and is not compiled into the custom
  // engine. An index past the end of either vector is a list that is not.
  //
  // |built_in| says, per list, whether Aerie ships it (see CheckList()). An
  // index past its end is a list that is not built in.
  BuildResult LoadLists(const std::vector<std::string>& lists,
                        base::TimeDelta budget,
                        const std::vector<bool>& custom = {},
                        const std::vector<bool>& own = {},
                        const std::vector<bool>& built_in = {});
  // LoadLists(), and each list's check also gets |list_budget| of its own
  // (issue #333): a list past it is too slow (kTimeout); one that runs into
  // the shared |budget| within it is kSharedTimeout.
  BuildResult LoadListsWithListBudget(const std::vector<std::string>& lists,
                                      base::TimeDelta budget,
                                      base::TimeDelta list_budget,
                                      const std::vector<bool>& custom = {},
                                      const std::vector<bool>& own = {},
                                      const std::vector<bool>& built_in = {});

  // Replaces the rules with one built-in list and one custom list. For tests.
  // Returns the failure, kNone when the lists compiled.
  ListFailure LoadListsForTesting(const std::string& built_in,
                                  const std::string& custom);

  // Replaces the rules with one filter list in EasyList syntax. For tests.
  void LoadListForTesting(std::string_view list);

  // The rules in the form LoadSerialized() reads. For tests.
  std::vector<uint8_t> SerializeForTesting() const;

  // True if the request must be blocked. Requests with non-ASCII strings
  // (never produced by ClassifyRequest) are not blocked.
  //
  // |level| is the blocking level of the page's site (issue #109). In
  // kStandard a request that is first party to the page (|third_party| false)
  // gets no verdict from the built-in lists, `$important` rules included, and
  // is judged by the custom lists alone: this is what brave-core does outside
  // Aggressive (its second engine judges custom lists and subscriptions). A
  // third party request is judged by all lists in both levels. The default is
  // today's behaviour.
  bool ShouldBlock(const ClassifiedRequest& request,
                   BlockingLevel level = kDefaultBlockingLevel) const;

  // The CSS to inject when the page at |page_url| (a GURL spec) commits: one
  // `selector{display:none!important}` line per hide rule for the site. Every
  // selector passed the Rust core's safety check. Empty for a URL that is not
  // ASCII http(s) (GURL specs are always ASCII).
  std::string CosmeticStylesheet(std::string_view page_url) const;

  // The CSS for generic hide rules that match the class names and ids a page
  // uses (|classes| and |ids|: whitespace separated). Empty when the site
  // has a $generichide exception or an argument is not ASCII.
  std::string GenericStylesheet(std::string_view page_url,
                                std::string_view classes,
                                std::string_view ids) const;

 private:
  rust::Box<Engine> engine_;
  // The custom lists alone: judges first-party requests in Standard.
  rust::Box<Engine> first_party_engine_;
};

}  // namespace aerie_adblock

#endif  // COMPONENTS_AERIE_ADBLOCK_BROWSER_ADBLOCK_ENGINE_H_
