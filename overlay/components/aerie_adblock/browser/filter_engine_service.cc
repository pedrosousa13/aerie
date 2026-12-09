// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_adblock/browser/filter_engine_service.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/metrics/histogram_functions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/elapsed_timer.h"
#include "components/aerie_adblock/browser/adblock_engine.h"
#include "components/aerie_adblock/browser/filter_list_state.h"

namespace aerie_adblock {

namespace {
// A list file is never bigger than a download (5 MiB); 8 MiB leaves room.
constexpr size_t kMaxListFileBytes = 8 * 1024 * 1024;
}  // namespace

namespace {

// A finished build: the new engine, or null when a list failed.
struct BuiltEngine {
  std::unique_ptr<AdblockEngine> engine;
  BuildResult result;
};

// Reads the lists and compiles them into a new engine. Runs on the build
// sequence; touches nothing but its arguments.
BuiltEngine BuildEngine(std::vector<FilterEngineService::ListInput> inputs,
                        FilterEngineService::BuildBudget budget) {
  std::vector<std::string> texts;
  std::vector<bool> custom;
  std::vector<bool> own;
  std::vector<bool> built_in;
  // Which input each text came from: a list left out (below) moves the
  // others up.
  std::vector<size_t> source;
  std::vector<size_t> sizes(inputs.size(), 0);
  std::vector<size_t> skipped;
  size_t total = 0;
  texts.reserve(inputs.size());
  for (size_t i = 0; i < inputs.size(); ++i) {
    FilterEngineService::ListInput& input = inputs[i];
    if (input.text.empty() && !input.path.empty() &&
        !base::ReadFileToStringWithMaxSize(input.path, &input.text,
                                           kMaxListFileBytes)) {
      // A file over the cap comes back cut to it: that copy is bad. Anything
      // else is a read failure, which says nothing about the copy (issue
      // #333).
      const ListFailure failure = input.text.size() >= kMaxListFileBytes
                                      ? ListFailure::kTooLarge
                                      : ListFailure::kUnreadable;
      return {nullptr, BuildResult{failure, i}};
    }
    // The size cap holds on what is in hand, not on what the state file
    // says about it (issue #105). A list that is not essential and would
    // take the lists over the cap is left out; its size is still reported.
    const size_t size = input.text.size();
    sizes[i] = size;
    if (!input.essential &&
        (size > kMaxListBytes || total + size > kMaxTotalListBytes)) {
      skipped.push_back(i);
      continue;
    }
    total += size;
    source.push_back(i);
    texts.push_back(std::move(input.text));
    custom.push_back(input.custom);
    own.push_back(input.own);
    built_in.push_back(input.built_in);
  }
  auto engine = std::make_unique<AdblockEngine>();
  BuildResult result =
      engine->LoadListsWithListBudget(texts, budget.shared, budget.per_list,
                                      custom, own, built_in);
  if (result.failure != ListFailure::kNone) {
    result.failed_index = result.failed_index < source.size()
                              ? source[result.failed_index]
                              : result.failed_index;
    engine.reset();
  }
  result.sizes = std::move(sizes);
  result.skipped = std::move(skipped);
  if (result.failure == ListFailure::kNone && result.ignored_exceptions > 0) {
    LOG(WARNING) << "aerie_adblock: " << result.ignored_exceptions
                 << " exception rule(s) that match every address, or past "
                    "the probe cap, were ignored when the lists were compiled";
  }
  if (result.failure == ListFailure::kNone && result.dropped_regex_rules > 0) {
    LOG(WARNING) << "aerie_adblock: " << result.dropped_regex_rules
                 << " regex rule(s) that are too big or too many were "
                    "dropped when the lists were compiled";
  }
  return {std::move(engine), std::move(result)};
}

}  // namespace

// Lives on the service's sequence.
class FilterEngineService::Host {
 public:
  Host() : engine_(std::make_unique<AdblockEngine>()) {}

  struct LoadResult {
    bool ok = false;
    base::TimeDelta elapsed;
  };

  LoadResult Load(std::string_view data) {
    base::ElapsedTimer timer;
    LoadResult result;
    result.ok = engine_->LoadSerialized(base::as_byte_span(data));
    result.elapsed = timer.Elapsed();
    return result;
  }

  bool ShouldBlock(const ClassifiedRequest& request, BlockingLevel level) {
    return engine_->ShouldBlock(request, level);
  }

  std::string CosmeticStylesheet(const std::string& page_url) {
    return engine_->CosmeticStylesheet(page_url);
  }

  std::string GenericStylesheet(const std::string& page_url,
                                const std::string& classes,
                                const std::string& ids) {
    return engine_->GenericStylesheet(page_url, classes, ids);
  }

  // The short task that swaps a finished build in. Null (a failed build)
  // keeps the old engine; it still comes here, so callbacks keep their order.
  // Freeing the old compiled engine takes time, so it is handed to
  // |free_on| (the build sequence) instead of being freed here.
  void Install(std::unique_ptr<AdblockEngine> engine,
               scoped_refptr<base::SequencedTaskRunner> free_on) {
    if (engine) {
      std::swap(engine_, engine);
      free_on->DeleteSoon(FROM_HERE, std::move(engine));
    }
  }

 private:
  std::unique_ptr<AdblockEngine> engine_;
};

namespace {
FilterEngineService* g_process_instance = nullptr;

// Records how many rules the engine gave for one stylesheet, then passes it
// on. The Bench reads the histogram to tell the engine's rules from any other
// CSS on the page.
void ReportStylesheet(FilterEngineService::StylesheetCallback callback,
                      std::string stylesheet) {
  base::UmaHistogramCounts10000(
      "Aerie.Adblock.CosmeticRuleCount",
      static_cast<int>(std::ranges::count(stylesheet, '\n')));
  std::move(callback).Run(std::move(stylesheet));
}
}  // namespace

// static
FilterEngineService* FilterEngineService::Get() {
  return g_process_instance;
}

// static
void FilterEngineService::CrashOnLoadFailure() {
  CHECK(false) << "aerie_adblock: the filter engine shipped in this build "
                  "could not be loaded. The build is broken.";
}

FilterEngineService::FilterEngineService(
    scoped_refptr<base::SequencedTaskRunner> task_runner,
    base::OnceClosure on_load_failure)
    : host_(std::move(task_runner)),
      build_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})),
      on_load_failure_(std::move(on_load_failure)) {}

FilterEngineService::~FilterEngineService() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (g_process_instance == this) {
    g_process_instance = nullptr;
  }
}

void FilterEngineService::SetAsProcessInstance() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!g_process_instance || g_process_instance == this);
  g_process_instance = this;
}


void FilterEngineService::Start(std::string_view data) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (started_) {
    return;
  }
  started_ = true;
  host_.AsyncCall(&Host::Load)
      .WithArgs(data)
      .Then(base::BindOnce(
          [](base::WeakPtr<FilterEngineService> self, Host::LoadResult result) {
            if (self) {
              self->OnLoaded(result.ok, result.elapsed);
            }
          },
          weak_factory_.GetWeakPtr()));
}

void FilterEngineService::ReplaceLists(std::vector<ListInput> lists,
                                       BuildBudget budget,
                                       ReplaceCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (replace_lists_observer_) {
    replace_lists_observer_.Run(budget);
  }
  base::OnceCallback<BuiltEngine()> build =
      base::BindOnce(&BuildEngine, std::move(lists), budget);
  if (!fail_next_builds_.empty()) {
    build = base::BindOnce(
        [](BuildResult result) { return BuiltEngine{nullptr, result}; },
        std::move(fail_next_builds_.front()));
    fail_next_builds_.pop_front();
  }
  build_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, std::move(build),
      base::BindOnce(
          [](base::WeakPtr<FilterEngineService> self,
             scoped_refptr<base::SequencedTaskRunner> build_task_runner,
             ReplaceCallback callback, BuiltEngine built) {
            if (self) {
              self->OnBuilt(std::move(callback), std::move(built.engine),
                            std::move(built.result));
              return;
            }
            // The service is gone. Freeing a compiled engine takes time:
            // not on the UI thread.
            if (built.engine) {
              build_task_runner->DeleteSoon(FROM_HERE, std::move(built.engine));
            }
          },
          weak_factory_.GetWeakPtr(), build_task_runner_,
          std::move(callback)));
}

void FilterEngineService::OnBuilt(ReplaceCallback callback,
                                  std::unique_ptr<AdblockEngine> engine,
                                  BuildResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  host_.AsyncCall(&Host::Install)
      .WithArgs(std::move(engine), build_task_runner_)
      .Then(base::BindOnce(
          [](base::WeakPtr<FilterEngineService> self, ReplaceCallback callback,
             BuildResult result) {
            if (self) {
              std::move(callback).Run(std::move(result));
            }
          },
          weak_factory_.GetWeakPtr(), std::move(callback), std::move(result)));
}

void FilterEngineService::SetExceptions(std::set<std::string> hosts) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  exceptions_ = std::move(hosts);
  ReleaseHeldRequests();
}

void FilterEngineService::SetSessionExceptions(SessionKey session,
                                               std::set<std::string> hosts) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (session.is_regular()) {
    return;  // Regular profiles use SetExceptions().
  }
  if (hosts.empty()) {
    session_exceptions_.erase(session);
  } else {
    session_exceptions_[session] = std::move(hosts);
  }
}

bool FilterEngineService::IsExcepted(std::string_view host,
                                     SessionKey session) const {
  if (HostHasException(host, exceptions_)) {
    return true;
  }
  if (session.is_regular()) {
    return false;
  }
  auto it = session_exceptions_.find(session);
  return it != session_exceptions_.end() && HostHasException(host, it->second);
}

void FilterEngineService::ReleaseHeldRequests() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  holding_ = false;
  auto held = std::move(held_);
  held_.clear();
  auto held_cosmetic = std::move(held_cosmetic_);
  held_cosmetic_.clear();
  for (auto& [request, callback] : held) {
    ShouldBlock(std::move(request), std::move(callback));
  }
  for (base::OnceClosure& query : held_cosmetic) {
    std::move(query).Run();
  }
}

void FilterEngineService::SetBlockedRequestCallback(BlockedCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  blocked_callback_ = std::move(callback);
}

void FilterEngineService::RecordBlocked(
    content::GlobalRenderFrameHostId frame_id,
    const GURL& url) {
  if (blocked_callback_) {
    blocked_callback_.Run(frame_id, url);
  }
}

void FilterEngineService::ShouldBlock(ClassifiedRequest request,
                                      VerdictCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (holding_) {
    held_.emplace_back(std::move(request), std::move(callback));
    return;
  }
  if (!started_ || IsExcepted(request.source_hostname, request.session)) {
    std::move(callback).Run(false);
    return;
  }
  // The level is read here, on the UI thread, from the browser's own state.
  const BlockingLevel level =
      BlockingLevelFor(request.source_hostname, request.session);
  host_.AsyncCall(&Host::ShouldBlock)
      .WithArgs(std::move(request), level)
      .Then(std::move(callback));
}

void FilterEngineService::GetCosmeticStylesheet(const GURL& top_level_url,
                                                const GURL& page_url,
                                                StylesheetCallback callback,
                                                SessionKey session) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (holding_) {
    held_cosmetic_.push_back(base::BindOnce(
        &FilterEngineService::GetCosmeticStylesheet, base::Unretained(this),
        top_level_url, page_url, std::move(callback), session));
    return;
  }
  if (!started_ || !page_url.SchemeIsHTTPOrHTTPS() ||
      !IsCosmeticFilteringEnabled(top_level_url, session)) {
    std::move(callback).Run(std::string());
    return;
  }
  host_.AsyncCall(&Host::CosmeticStylesheet)
      .WithArgs(page_url.spec())
      .Then(base::BindOnce(&ReportStylesheet, std::move(callback)));
}

void FilterEngineService::GetGenericStylesheet(const GURL& top_level_url,
                                               const GURL& page_url,
                                               std::string classes,
                                               std::string ids,
                                               StylesheetCallback callback,
                                               SessionKey session) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (holding_) {
    held_cosmetic_.push_back(base::BindOnce(
        &FilterEngineService::GetGenericStylesheet, base::Unretained(this),
        top_level_url, page_url, std::move(classes), std::move(ids),
        std::move(callback), session));
    return;
  }
  if (!started_ || !page_url.SchemeIsHTTPOrHTTPS() ||
      !IsCosmeticFilteringEnabled(top_level_url, session)) {
    std::move(callback).Run(std::string());
    return;
  }
  host_.AsyncCall(&Host::GenericStylesheet)
      .WithArgs(page_url.spec(), std::move(classes), std::move(ids))
      .Then(base::BindOnce(&ReportStylesheet, std::move(callback)));
}

void FilterEngineService::SetCosmeticFilteringPolicy(
    CosmeticPolicyCallback policy) {
  cosmetic_policy_ = std::move(policy);
}

void FilterEngineService::SetBlockingLevelPolicy(
    BlockingLevelPolicyCallback policy) {
  level_policy_ = std::move(policy);
}

BlockingLevel FilterEngineService::BlockingLevelFor(
    const std::string& top_level_host,
    SessionKey session) const {
  return level_policy_.is_null() ? kDefaultBlockingLevel
                                 : level_policy_.Run(top_level_host, session);
}

bool FilterEngineService::IsCosmeticFilteringEnabled(
    const GURL& top_level_url,
    SessionKey session) const {
  if (IsExcepted(NormalizeExceptionHost(top_level_url.host()), session)) {
    return false;  // Blocking is off for this site: no hiding either.
  }
  return cosmetic_policy_.is_null() || cosmetic_policy_.Run(top_level_url, session);
}

void FilterEngineService::OnLoaded(bool ok, base::TimeDelta elapsed) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  base::UmaHistogramBoolean("Aerie.Adblock.EngineLoadSuccess", ok);
  if (!ok) {
    LOG(ERROR) << "aerie_adblock: the filter engine could not be loaded";
    std::move(on_load_failure_).Run();
    return;
  }
  base::UmaHistogramTimes("Aerie.Adblock.EngineLoadTime", elapsed);
}

}  // namespace aerie_adblock
