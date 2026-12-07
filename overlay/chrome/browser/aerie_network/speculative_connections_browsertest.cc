// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// "Allow speculative connections" (issue #281), seen from the browser. The
// profile pref reaches the profile's network context through the browser
// process only, and the request policy in the network service follows it: a
// preconnect is refused while it is off (the default), allowed while it is on,
// and refused again once it is off. The pref is out of reach of pages and
// extensions.

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/run_loop.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/aerie_network/speculative_connections_prefs.h"
#include "chrome/browser/extensions/pref_mapping.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/metrics/content/subprocess_metrics_provider.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_registry.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/histogram_fetcher.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/test/browser_test.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#include "extensions/common/features/feature.h"
#include "extensions/common/features/feature_provider.h"
#include "extensions/common/mojom/api_permission_id.mojom-shared.h"
#include "extensions/common/mojom/context_type.mojom.h"
#include "extensions/common/permissions/permissions_data.h"
#include "extensions/test/test_context_data.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/base/address_list.h"
#include "net/base/host_port_pair.h"
#include "net/base/net_errors.h"
#include "net/base/network_anonymization_key.h"
#include "net/dns/mock_host_resolver.h"
#include "net/dns/public/host_resolver_results.h"
#include "net/dns/public/resolve_error_info.h"
#include "net/socket/stream_socket.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/embedded_test_server_connection_listener.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/aerie/request_policy.h"
#include "services/network/public/cpp/constants.h"
#include "services/network/public/mojom/host_resolver.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "url/gurl.h"
#include "url/scheme_host_port.h"

namespace {

constexpr char kHistogram[] = "Aerie.Network.RequestPolicy.Refused";
const char* const kPref = aerie_network::prefs::kAllowSpeculativeConnections;

// Counts the connections the test server accepts. Called on the server's IO
// thread.
class ConnectionCounter
    : public net::test_server::EmbeddedTestServerConnectionListener {
 public:
  std::unique_ptr<net::StreamSocket> AcceptedSocket(
      std::unique_ptr<net::StreamSocket> socket) override {
    ++accepted_;
    return socket;
  }
  void ReadFromSocket(const net::StreamSocket&, int) override {}
  int accepted() const { return accepted_.load(); }

 private:
  std::atomic<int> accepted_{0};
};

// Collects the answer to NetworkContext::ResolveHost.
class LookupClient : public network::mojom::ResolveHostClient {
 public:
  mojo::PendingRemote<network::mojom::ResolveHostClient> BindAndGetRemote() {
    return receiver_.BindNewPipeAndPassRemote();
  }
  int Wait() {
    run_loop_.Run();
    return result_;
  }
  void OnComplete(int32_t error,
                  const net::ResolveErrorInfo&,
                  const net::AddressList&,
                  const net::HostResolverEndpointResults&) override {
    result_ = error;
    run_loop_.Quit();
  }
  void OnTextResults(const std::vector<std::string>&) override {}
  void OnHostnameResults(const std::vector<net::HostPortPair>&) override {}

 private:
  mojo::Receiver<network::mojom::ResolveHostClient> receiver_{this};
  base::RunLoop run_loop_;
  int result_ = net::ERR_UNEXPECTED;
};

class AerieSpeculativeConnectionsBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    // Every name goes to the test server; nothing leaves the machine.
    host_resolver()->AddRule("*", "127.0.0.1");
    server_.SetConnectionListener(&counter_);
    ASSERT_TRUE(server_.Start());
  }

  void TearDownOnMainThread() override {
    ASSERT_TRUE(server_.ShutdownAndWaitUntilComplete());
    InProcessBrowserTest::TearDownOnMainThread();
  }

  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  content::StoragePartition* partition() {
    return browser()->GetProfile()->GetDefaultStoragePartition();
  }

  // Sets the pref the way the Settings toggle does, and waits until the
  // network context has the new value: the update and a later preconnect
  // travel on the same pipe.
  void SetSwitch(bool on) {
    prefs()->SetBoolean(kPref, on);
    partition()->FlushNetworkInterfaceForTesting();
  }

  // A preconnect from the loading predictor, on the profile's network context.
  void Preconnect(const std::string& host) {
    const net::NetworkTrafficAnnotationTag predictive_preconnect =
        net::DefineNetworkTrafficAnnotation(
            "predictive_preconnect",
            "Test copy of the loading predictor's preconnect annotation.");
    partition()->GetNetworkContext()->PreconnectSockets(
        1, server_.GetURL(host, "/"), network::mojom::CredentialsMode::kOmit,
        net::NetworkAnonymizationKey::CreateTransient(),
        network::GetNoOpNetworkRestrictionsId(),
        net::MutableNetworkTrafficAnnotationTag(predictive_preconnect),
        std::nullopt, mojo::NullRemote());
    partition()->FlushNetworkInterfaceForTesting();
  }

  // A DNS prefetch: a lookup marked speculative. Returns the net error.
  int SpeculativeLookup(const std::string& host) {
    auto params = network::mojom::ResolveHostParameters::New();
    params->is_speculative = true;
    LookupClient client;
    partition()->GetNetworkContext()->ResolveHost(
        network::mojom::HostResolverHost::NewSchemeHostPort(
            url::SchemeHostPort(server_.GetURL(host, "/"))),
        net::NetworkAnonymizationKey::CreateTransient(), std::move(params),
        client.BindAndGetRemote());
    return client.Wait();
  }

  void MergeNetworkServiceHistograms() {
    base::RunLoop run_loop;
    content::FetchHistogramsAsynchronously(
        base::SingleThreadTaskRunner::GetCurrentDefault(),
        run_loop.QuitClosure(), base::Seconds(10));
    run_loop.Run();
    metrics::SubprocessMetricsProvider::MergeHistogramDeltasForTesting();
  }

  ConnectionCounter counter_;
  net::EmbeddedTestServer server_;
};

// Seam 2: refused by default, allowed after turning the switch on, refused
// again after turning it off. Each step uses its own host, so a socket from an
// earlier step cannot stand in for a new one.
IN_PROC_BROWSER_TEST_F(AerieSpeculativeConnectionsBrowserTest,
                       APreconnectFollowsTheSwitch) {
  base::HistogramTester histograms;
  ASSERT_FALSE(prefs()->GetBoolean(kPref));

  Preconnect("before.example");
  MergeNetworkServiceHistograms();
  histograms.ExpectBucketCount(
      kHistogram, aerie_network::Verdict::kRefusedUnlistedHost, 1);
  EXPECT_EQ(0, counter_.accepted());

  SetSwitch(true);
  Preconnect("allowed.example");
  ASSERT_TRUE(base::test::RunUntil([&] { return counter_.accepted() == 1; }))
      << "the allowed preconnect never reached the server";
  MergeNetworkServiceHistograms();
  histograms.ExpectTotalCount(kHistogram, 1);

  SetSwitch(false);
  Preconnect("after.example");
  MergeNetworkServiceHistograms();
  histograms.ExpectBucketCount(
      kHistogram, aerie_network::Verdict::kRefusedUnlistedHost, 2);
  histograms.ExpectTotalCount(kHistogram, 2);
  EXPECT_EQ(1, counter_.accepted());
}

// DNS prefetch follows the same switch.
IN_PROC_BROWSER_TEST_F(AerieSpeculativeConnectionsBrowserTest,
                       ADnsPrefetchFollowsTheSwitch) {
  EXPECT_EQ(net::ERR_BLOCKED_BY_ADMINISTRATOR,
            SpeculativeLookup("before.example"));
  SetSwitch(true);
  EXPECT_EQ(net::OK, SpeculativeLookup("allowed.example"));
  SetSwitch(false);
  EXPECT_EQ(net::ERR_BLOCKED_BY_ADMINISTRATOR,
            SpeculativeLookup("after.example"));
}

// Seam 3: no page and no extension can read or set the pref.
IN_PROC_BROWSER_TEST_F(AerieSpeculativeConnectionsBrowserTest,
                       ThePrefIsOutOfReachOfPagesAndExtensions) {
  // Registered, off by default, set by nobody but the user, and not synced.
  const PrefService::Preference* pref = prefs()->FindPreference(kPref);
  ASSERT_TRUE(pref);
  EXPECT_TRUE(pref->IsDefaultValue());
  EXPECT_FALSE(pref->IsManaged());
  EXPECT_FALSE(pref->IsExtensionControlled());
  const uint32_t flags =
      prefs()->DeprecatedGetPrefRegistry()->GetRegistrationFlags(kPref);
  EXPECT_EQ(0u, flags & (user_prefs::PrefRegistrySyncable::SYNCABLE_PREF |
                         user_prefs::PrefRegistrySyncable::SYNCABLE_PRIORITY_PREF));

  // No chrome.privacy (or other extension pref API) entry maps to it.
  std::string event;
  extensions::mojom::APIPermissionID permission;
  EXPECT_FALSE(extensions::PrefMapping::GetInstance()->FindEventForBrowserPref(
      kPref, &event, &permission));

  // chrome.settingsPrivate, the only API that reads and writes it, is not
  // available to a web page...
  const extensions::Feature* api =
      extensions::FeatureProvider::GetAPIFeature("settingsPrivate");
  ASSERT_TRUE(api);
  EXPECT_FALSE(api->IsAvailableToContext(
                      nullptr, extensions::mojom::ContextType::kWebPage,
                      GURL("https://site.example/"),
                      extensions::kUnspecifiedContextId,
                      extensions::TestContextData())
                   .is_available());
  // ...and an extension the user installs cannot get its permission.
  scoped_refptr<const extensions::Extension> extension =
      extensions::ExtensionBuilder("asks for settingsPrivate")
          .AddAPIPermission("settingsPrivate")
          .SetLocation(extensions::mojom::ManifestLocation::kInternal)
          .Build();
  EXPECT_FALSE(extension->permissions_data()->HasAPIPermission(
      extensions::mojom::APIPermissionID::kSettingsPrivate));
  const extensions::Feature* permission_feature =
      extensions::FeatureProvider::GetPermissionFeature("settingsPrivate");
  ASSERT_TRUE(permission_feature);
  EXPECT_FALSE(
      permission_feature->IsAvailableToExtension(extension.get()).is_available());

  // Nothing above changed it.
  EXPECT_FALSE(prefs()->GetBoolean(kPref));
}

}  // namespace
