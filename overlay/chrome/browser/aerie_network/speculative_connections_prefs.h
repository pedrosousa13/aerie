// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_AERIE_NETWORK_SPECULATIVE_CONNECTIONS_PREFS_H_
#define CHROME_BROWSER_AERIE_NETWORK_SPECULATIVE_CONNECTIONS_PREFS_H_

class PrefRegistrySimple;

namespace aerie_network::prefs {

// "Allow speculative connections" (issue #281), a profile pref. Off, the
// default, the request policy in the network service refuses speculative
// connections: preconnects, DNS prefetch and predictive prefetch. On, it
// allows them for any host (docs/network-endpoints.md, "(c) Speculative").
//
// Only Settings changes it (chrome.settingsPrivate, which no web page and no
// ordinary extension can call). It has no chrome.privacy mapping and no
// policy, and it is not synced. ProfileNetworkContextService sends it to the
// profile's network contexts (patches/network/0004).
//
// The name is repeated as a string literal in the settingsPrivate allowlist
// (prefs_util.cc) and in tools/aerie_hardening/controls.json; a test compares
// them.
inline constexpr char kAllowSpeculativeConnections[] =
    "aerie.network.allow_speculative_connections";

// Registers the pref, default false, with no sync flag.
void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace aerie_network::prefs

#endif  // CHROME_BROWSER_AERIE_NETWORK_SPECULATIVE_CONNECTIONS_PREFS_H_
