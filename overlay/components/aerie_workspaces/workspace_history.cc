// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_workspaces/workspace_history.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/barrier_closure.h"
#include "base/supports_user_data.h"
#include "base/task/thread_pool.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/history/content/browser/content_visit_delegate.h"
#include "components/history/content/browser/history_database_helper.h"
#include "components/history/core/browser/history_backend_client.h"
#include "components/history/core/browser/history_client.h"
#include "components/history/core/browser/history_database_params.h"
#include "components/history/core/browser/history_service.h"
#include "components/version_info/channel.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/child_process_security_policy.h"
#include "url/gurl.h"

namespace aerie_workspaces {

namespace {

// The files of a history service that live in the Workspace's directory. Each
// one can have SQLite side files next to it.
constexpr const char* kHistoryFiles[] = {"History", "Favicons", "Top Sites",
                                         "Visited Links", "Shortcuts"};
constexpr const char* kSideFileSuffixes[] = {"", "-journal", "-wal", "-shm"};

const int kUserDataKey = 0;

WorkspaceHistoryServiceFactory::ConsumersMaker& ConsumersMakerRef() {
  static base::NoDestructor<WorkspaceHistoryServiceFactory::ConsumersMaker>
      maker;
  return *maker;
}

history::CanAddURLCallback& CanAddUrlCallback() {
  static base::NoDestructor<history::CanAddURLCallback> callback;
  return *callback;
}

bool DefaultCanAddUrl(const GURL& url) {
  return url.is_valid() && (url.SchemeIsHTTPOrHTTPS() ||
                            url.SchemeIs("ftp") || url.SchemeIsFile());
}

// What a service of a Workspace needs of its embedder: nothing about
// bookmarks (a Workspace's history is its own) and no profile error dialog.
class WorkspaceHistoryClient : public history::HistoryClient {
 public:
  WorkspaceHistoryClient() = default;
  ~WorkspaceHistoryClient() override = default;

  void OnHistoryServiceCreated(history::HistoryService* service) override {
    // The backend opens its databases now: the service is made on a visit.
    service->EnsureBackendInitScheduled();
  }
  void Shutdown() override {}
  history::CanAddURLCallback GetThreadSafeCanAddURLCallback() const override {
    return CanAddUrlCallback() ? CanAddUrlCallback()
                               : base::BindRepeating(&DefaultCanAddUrl);
  }
  void NotifyProfileError(sql::InitStatus init_status,
                          const std::string& diagnostics) override {
    // Nothing is logged about a Workspace: its id is private.
  }
  std::unique_ptr<history::HistoryBackendClient> CreateBackendClient()
      override {
    return std::make_unique<NoBookmarksBackendClient>();
  }
  void UpdateBookmarkLastUsedTime(int64_t bookmark_node_id,
                                  base::Time time) override {}

 private:
  class NoBookmarksBackendClient : public history::HistoryBackendClient {
   public:
    bool IsPinnedURL(const GURL& url) override { return false; }
    std::vector<history::URLAndTitle> GetPinnedURLs() override { return {}; }
    // The same answer as Chrome's own history backend client.
    bool IsWebSafe(const GURL& url) override {
      return content::ChildProcessSecurityPolicy::GetInstance()
          ->IsWebSafeScheme(std::string(url.scheme()));
    }
  };
};

// Removes the history files in `directory`, on the thread pool. The directory
// itself stays: the partition keeps its other data there.
void RemoveHistoryFiles(const base::FilePath& directory) {
  for (const char* file : kHistoryFiles) {
    for (const char* suffix : kSideFileSuffixes) {
      base::DeleteFile(directory.AppendASCII(std::string(file) + suffix));
    }
  }
}

void RemoveHistoryFilesThenReply(const base::FilePath& directory,
                                 base::OnceClosure reply) {
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(&RemoveHistoryFiles, directory), std::move(reply));
}

// The services of one browser context, held as user data of the context.
class Services : public base::SupportsUserData::Data {
 public:
  explicit Services(content::BrowserContext* context) : context_(context) {}
  ~Services() override { ShutdownAll(); }

  history::HistoryService* Find(const WorkspaceId& id) const {
    auto it = services_.find(id);
    return it == services_.end() ? nullptr : it->second.get();
  }

  // The consumers of `id`, made now if the Workspace has a service and no
  // consumers yet.
  WorkspaceHistoryConsumers* ConsumersFor(const WorkspaceId& id) {
    history::HistoryService* history = Find(id);
    if (!history || !ConsumersMakerRef()) {
      return nullptr;
    }
    auto it = consumers_.find(id);
    if (it == consumers_.end()) {
      std::unique_ptr<WorkspaceHistoryConsumers> made =
          ConsumersMakerRef().Run(context_, id, history);
      if (!made) {
        return nullptr;
      }
      it = consumers_.emplace(id, std::move(made)).first;
    }
    return it->second.get();
  }

  history::HistoryService* GetOrCreate(const WorkspaceId& id) {
    if (history::HistoryService* existing = Find(id)) {
      return existing;
    }
    if (shut_down_ || erasing_.contains(id)) {
      return nullptr;
    }
    const base::FilePath directory =
        AerieWorkspacePartition::DirectoryFor(context_->GetPath(), id);
    // A mkdir of one directory, once for each Workspace and run, before the
    // backend (which needs the directory) opens its databases on its own
    // sequence.
    if (!base::CreateDirectory(directory)) {
      return nullptr;
    }
    auto delegate =
        std::make_unique<history::ContentVisitDelegate>(context_, id);
    // The service owns the delegate; the pointer is only used until the
    // service is reset, on the erase path.
    delegates_[id] = delegate.get();
    auto service = std::make_unique<history::HistoryService>(
        std::make_unique<WorkspaceHistoryClient>(), std::move(delegate),
        /*device_info_tracker=*/nullptr,
        /*local_device_info_provider=*/nullptr);
    service->Init(history::HistoryDatabaseParamsForPath(
        directory, version_info::Channel::UNKNOWN));
    history::HistoryService* raw = service.get();
    services_[id] = std::move(service);
    return raw;
  }

  void Erase(const WorkspaceId& id, base::OnceClosure done) {
    erasing_.insert(id);
    base::OnceClosure finished =
        base::BindOnce(&Services::OnErased, weak_factory_.GetWeakPtr(), id,
                       std::move(done));
    const base::FilePath directory =
        AerieWorkspacePartition::DirectoryFor(context_->GetPath(), id);
    // The consumers use the service: they end first.
    EndConsumers(id);
    auto it = services_.find(id);
    if (it == services_.end()) {
      delegates_.erase(id);
      RemoveHistoryFilesThenReply(directory, std::move(finished));
      return;
    }
    std::unique_ptr<history::HistoryService> service = std::move(it->second);
    services_.erase(it);
    // Two things must be over before the erase is: the backend closing its
    // databases on its own sequence (then the files go), and the visited-link
    // writer's own file sequence, which may still be writing the table file
    // and removes that file after its last write.
    base::RepeatingClosure both =
        base::BarrierClosure(2, std::move(finished));
    auto delegate = delegates_.find(id);
    if (delegate != delegates_.end() && delegate->second) {
      delegate->second->DeleteTableFileOnDestruction(both);
    } else {
      both.Run();
    }
    delegates_.erase(id);
    service->SetOnBackendDestroyTask(
        base::BindOnce(&RemoveHistoryFilesThenReply, directory, both));
    service->Shutdown();
    service.reset();
  }

  void ShutdownAll() {
    shut_down_ = true;
    // Every consumer ends before any service does.
    while (!consumers_.empty()) {
      EndConsumers(consumers_.begin()->first);
    }
    for (auto& [id, service] : services_) {
      service->Shutdown();
    }
    // The delegates are owned by the services: forget them before freeing.
    delegates_.clear();
    services_.clear();
  }

 private:
  void EndConsumers(const WorkspaceId& id) {
    auto it = consumers_.find(id);
    if (it == consumers_.end()) {
      return;
    }
    std::unique_ptr<WorkspaceHistoryConsumers> consumers = std::move(it->second);
    consumers_.erase(it);
    consumers->Shutdown();
  }

  void OnErased(const WorkspaceId& id, base::OnceClosure done) {
    erasing_.erase(id);
    std::move(done).Run();
  }

  const raw_ptr<content::BrowserContext> context_;
  std::map<WorkspaceId, std::unique_ptr<history::HistoryService>> services_;
  // The consumers of each service, made on the first ask (issue #346).
  std::map<WorkspaceId, std::unique_ptr<WorkspaceHistoryConsumers>> consumers_;
  // The visit delegate of each service, which the service owns.
  std::map<WorkspaceId, raw_ptr<history::ContentVisitDelegate>> delegates_;
  // Workspaces whose files are being removed: no service is made for them
  // until the removal is done.
  std::set<WorkspaceId> erasing_;
  // The profile is shutting down: no service is made any more.
  bool shut_down_ = false;
  base::WeakPtrFactory<Services> weak_factory_{this};
};

Services* ServicesOf(content::BrowserContext* context, bool create) {
  auto* services = static_cast<Services*>(context->GetUserData(&kUserDataKey));
  if (!services && create) {
    auto owned = std::make_unique<Services>(context);
    services = owned.get();
    context->SetUserData(&kUserDataKey, std::move(owned));
  }
  return services;
}

}  // namespace

// static
history::HistoryService* WorkspaceHistoryServiceFactory::GetForWorkspace(
    content::BrowserContext* context,
    const WorkspaceId& workspace_id) {
  if (!context || context->IsOffTheRecord()) {
    return nullptr;
  }
  return ServicesOf(context, /*create=*/true)->GetOrCreate(workspace_id);
}

// static
history::HistoryService*
WorkspaceHistoryServiceFactory::GetForWorkspaceIfExists(
    content::BrowserContext* context,
    const WorkspaceId& workspace_id) {
  Services* services = context ? ServicesOf(context, /*create=*/false) : nullptr;
  return services ? services->Find(workspace_id) : nullptr;
}

// static
void WorkspaceHistoryServiceFactory::SetConsumersMaker(ConsumersMaker maker) {
  ConsumersMakerRef() = std::move(maker);
}

// static
WorkspaceHistoryConsumers*
WorkspaceHistoryServiceFactory::GetConsumersIfHistoryExists(
    content::BrowserContext* context,
    const WorkspaceId& workspace_id) {
  if (!context || context->IsOffTheRecord()) {
    return nullptr;
  }
  Services* services = ServicesOf(context, /*create=*/false);
  return services ? services->ConsumersFor(workspace_id) : nullptr;
}

// static
base::ScopedClosureRunner WorkspaceHistoryServiceFactory::RegisterEraser(
    content::BrowserContext* context,
    WorkspaceEraserRegistry* registry) {
  return registry->Register(base::BindRepeating(
      [](content::BrowserContext* context, const WorkspaceId& workspace_id,
         base::OnceClosure done) {
        ServicesOf(context, /*create=*/true)
            ->Erase(workspace_id, std::move(done));
      },
      base::Unretained(context)));
}

// static
void WorkspaceHistoryServiceFactory::ShutdownForContext(
    content::BrowserContext* context) {
  if (Services* services = ServicesOf(context, /*create=*/false)) {
    services->ShutdownAll();
  }
}

// static
void WorkspaceHistoryServiceFactory::SetCanAddUrlCallback(
    history::CanAddURLCallback callback) {
  CanAddUrlCallback() = std::move(callback);
}

}  // namespace aerie_workspaces
