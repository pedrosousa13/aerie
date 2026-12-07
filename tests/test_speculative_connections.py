"""Allow speculative connections (issue #281): one pref name everywhere, off by default, a Settings row that
says what it does and what it costs, and no road to it for a page or an extension.

The C++ side is tested in overlay/services/network/aerie/request_policy_unittest.cc (the policy) and
overlay/chrome/browser/aerie_network/speculative_connections_browsertest.cc (the browser, the pref's reach).
These tests hold the text that the build does not check: the patches, the control table and the docs.
"""

import re
import unittest
from pathlib import Path

from aerie_hardening import model, render

REPO = Path(__file__).resolve().parent.parent
PREFS_DIR = REPO / "overlay" / "chrome" / "browser" / "aerie_network"
NETWORK_PATCH = REPO / "patches" / "network" / \
    "0004-let-the-user-allow-speculative-connections-in-the-network-context.patch"
BROWSER_PATCH = REPO / "patches" / "network" / "0005-send-the-speculative-connections-pref-to-the-network-service.patch"


def pref_name() -> str:
    header = (PREFS_DIR / "speculative_connections_prefs.h").read_text(encoding="utf-8")
    return re.search(r'kAllowSpeculativeConnections\[\] =\s*"([^"]+)"', header).group(1)


def control() -> dict:
    return next(c for c in model.load()["controls"] if c["id"] == "speculative_connections")


def added_lines(patch: Path) -> str:
    return "\n".join(line[1:] for line in patch.read_text(encoding="utf-8").splitlines()
                     if line.startswith("+") and not line.startswith("+++"))


class PrefTest(unittest.TestCase):
    def test_the_name_is_one_string_everywhere(self):
        name = pref_name()
        self.assertEqual(name, "aerie.network.allow_speculative_connections")
        self.assertIn(f'(*s_allowlist)["{name}"] =\n      settings_api::PrefType::kBoolean;',
                      added_lines(BROWSER_PATCH))
        self.assertEqual(control()["pref"], {"name": name, "default": False})
        self.assertEqual(control()["ui"], {"kind": "toggle", "pref": name})

    def test_the_default_is_off_and_not_synced(self):
        cc = (PREFS_DIR / "speculative_connections_prefs.cc").read_text(encoding="utf-8")
        # RegisterBooleanPref with two arguments: no SYNCABLE_PREF flag.
        self.assertIn("registry->RegisterBooleanPref(kAllowSpeculativeConnections, false);", cc)
        self.assertNotIn("SYNCABLE", cc)

    def test_the_network_service_defaults_to_refusing(self):
        added = added_lines(NETWORK_PATCH)
        self.assertIn("bool aerie_allow_speculative_connections = false;", added)
        self.assertIn("bool aerie_allow_speculative_connections_ = false;", added)


class IsolationTest(unittest.TestCase):
    """Pages and extensions cannot read or set the pref; the network service hears it from the browser only."""

    def test_only_the_expected_files_name_the_pref(self):
        # A chrome.privacy mapping (pref_mapping.cc), a policy, a sync flag or a renderer-facing message would
        # each need the name in another file. Adding one must be a reviewed change to this list.
        name = pref_name()
        found = set()
        for root in ("patches", "overlay"):
            for path in (REPO / root).rglob("*"):
                if path.is_file() and path.suffix in {".patch", ".cc", ".h", ".ts", ".html", ".json", ".gn",
                                                      ".mojom", ".js"}:
                    if name in path.read_text(encoding="utf-8", errors="replace"):
                        found.add(path.relative_to(REPO).as_posix())
        self.assertEqual(found, {
            "overlay/chrome/browser/aerie_network/speculative_connections_prefs.h",
            "overlay/services/network/aerie/request_policy.h",
            "patches/network/0005-send-the-speculative-connections-pref-to-the-network-service.patch",
            "patches/hardening/0004-hardening-settings-page-markup.patch",
        })

    def test_no_extension_api_maps_the_pref(self):
        for patch in (REPO / "patches").rglob("*.patch"):
            text = patch.read_text(encoding="utf-8", errors="replace")
            if "pref_mapping.cc" in text:
                self.assertNotIn("kAllowSpeculativeConnections", text, patch)
                self.assertNotIn("speculative", added_lines(patch).lower(), patch)

    def test_the_value_travels_on_the_network_context_only(self):
        added = added_lines(NETWORK_PATCH)
        # A NetworkContext parameter and a NetworkContext method: only the browser process holds the remote.
        self.assertIn("SetAerieAllowSpeculativeConnections(bool allow);", added)
        self.assertNotIn("URLLoaderFactoryParams", added)
        self.assertNotIn("ResourceRequest", added)
        browser = added_lines(BROWSER_PATCH)
        self.assertIn("network_context_params->aerie_allow_speculative_connections =", browser)
        self.assertIn("->SetAerieAllowSpeculativeConnections(allow);", browser)
        self.assertIn("ForEachLoadedStoragePartition", browser)

    def test_only_dns_prefetch_and_the_four_annotations_open(self):
        # Review of #281: a preconnect with no annotation is not opened by the switch, and a lookup counts as
        # DNS prefetch only with is_speculative and the purpose kPreconnect (content::ResolveHostClientImpl).
        added = added_lines(NETWORK_PATCH)
        self.assertNotIn("is_speculative = true", added)
        self.assertIn("facts.is_dns_prefetch =", added)
        self.assertIn("optional_parameters->is_speculative &&", added)
        self.assertIn("mojom::ResolveHostParameters::Purpose::kPreconnect", added)
        self.assertIn("ResolveHostClientImpl", added)

    def test_the_network_context_builds_the_choices_in_one_place(self):
        added = added_lines(NETWORK_PATCH)
        self.assertIn("aerie_network::UserChoices GetAerieUserChoices() const;", added)
        self.assertEqual(added.count("GetAerieUserChoices()"), 5)  # declaration, definition, three calls
        self.assertEqual(added.count(".allow_speculative_connections ="), 1)
        self.assertNotIn("aerie_network::UserChoices choices;", added)

    def test_the_browser_side_names_follow_upstream(self):
        browser = added_lines(BROWSER_PATCH)
        self.assertIn("void UpdateAerieAllowSpeculativeConnections();", browser)
        self.assertNotIn("UpdateAerieSpeculativeConnections", browser)

    def test_the_pref_registration_does_not_lean_on_a_helium_patch(self):
        # CONTRIBUTING.md, Helium dependency ledger: no Helium-added line as hunk context.
        text = BROWSER_PATCH.read_text(encoding="utf-8")
        for helium_line in ("kHeliumNoiseEnabled", "kEnableHyperlinkAuditing"):
            self.assertNotIn(helium_line, text)

    def test_both_patches_are_in_the_series(self):
        series = (REPO / "patches" / "series").read_text(encoding="utf-8").splitlines()
        net = series.index("network/0004-let-the-user-allow-speculative-connections-in-the-network-context.patch")
        self.assertEqual(series[net - 1], "network/0003-judge-preconnect-and-name-lookups.patch")
        self.assertIn("network/0005-send-the-speculative-connections-pref-to-the-network-service.patch", series)


class SettingsRowTest(unittest.TestCase):
    def test_the_row_is_a_toggle_next_to_the_preloading_row(self):
        ids = [c["id"] for c in model.load()["controls"]]
        self.assertEqual(ids[ids.index("prefetch") + 1], "speculative_connections")
        markup = (REPO / "patches" / render.MARKUP_PATCH).read_text(encoding="utf-8")
        self.assertIn('pref-key="aerie.network.allow_speculative_connections"', markup)
        self.assertIn('label="Allow speculative connections"', markup)

    def test_the_row_says_what_it_does_and_what_it_costs_in_plain_words(self):
        c = control()
        self.assertEqual(c["default"], "Off.")
        self.assertIn("before you click", c["summary"])
        for word in ("connect", "address"):
            self.assertIn(word, c["summary"])
        # The privacy cost: sites and DNS servers hear earlier that you may visit them.
        self.assertIn("Sites and your DNS server learn earlier that you may visit them", c["cost"])

    def test_the_row_names_the_preloading_row_and_the_value_it_needs(self):
        summary = control()["summary"]
        preloading = next(c for c in model.load()["controls"] if c["id"] == "prefetch")
        self.assertIn(f'“{preloading["title"]}”', summary)
        on_labels = [o["label"] for o in preloading["ui"]["options"] if o["value"] != preloading["ui"]["default_value"]]
        for label in on_labels:
            self.assertIn(f'“{label}”', summary)
        self.assertNotIn("the row above", summary)

    def test_the_hardening_doc_lists_it_under_what_aerie_added(self):
        doc = (REPO / "docs" / "hardening.md").read_text(encoding="utf-8")
        added = doc.split("## What Aerie added")[1]
        self.assertIn("### Allow speculative connections", added)


if __name__ == "__main__":
    unittest.main()
