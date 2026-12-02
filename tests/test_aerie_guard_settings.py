"""The Aerie Guard section of Settings (issue #103): a top-level Lit route, a handler that wraps
FilterListManager, the pref the Guard icon reads, and the redirect of chrome://filters.

These are source checks. The C++ and the TypeScript are built in the combined build."""

import json
import re
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
OVERLAY = REPO / "overlay"
HANDLER_DIR = OVERLAY / "chrome/browser/ui/webui/aerie_guard_settings"
PAGE_DIR = OVERLAY / "chrome/browser/resources/settings/aerie_guard_page"
VIEWS = OVERLAY / "chrome/browser/ui/views/aerie_adblock"
BROWSER = OVERLAY / "components/aerie_adblock/browser"
SERIES = [l.strip() for l in (REPO / "patches/series").read_text().splitlines()
          if l.strip() and not l.startswith("#")]

BACKEND = "adblock/0022-add-aerie-guard-settings-backend.patch"
PAGE = "adblock/0023-add-aerie-guard-settings-page.patch"
REDIRECT = "adblock/0024-redirect-filters-to-aerie-guard-settings.patch"
LIST_STRINGS = "adblock/0025-add-aerie-guard-list-strings.patch"
LEVEL_STRINGS = "adblock/0026-add-aerie-guard-level-settings-strings.patch"
CUSTOM_STRINGS = "adblock/0027-add-aerie-guard-custom-rules-strings.patch"
CATALOGUE_STRINGS = "adblock/0028-add-aerie-guard-catalogue-strings.patch"
SUBSCRIPTION_STRINGS = "adblock/0031-add-aerie-guard-subscription-strings.patch"
PREF = "aerie.guard.show_blocked_count"


def patch(name: str) -> str:
    return (REPO / "patches" / name).read_text(encoding="utf-8")


def added(name: str) -> str:
    return "\n".join(l[1:] for l in patch(name).splitlines() if l.startswith("+") and not l.startswith("+++"))


def removed(name: str) -> str:
    return "\n".join(l[1:] for l in patch(name).splitlines() if l.startswith("-") and not l.startswith("---"))


def code(path: Path) -> str:
    return re.sub(r"//[^\n]*", "", path.read_text(encoding="utf-8"))


HANDLER_CC = HANDLER_DIR / "aerie_guard_settings_handler.cc"
HANDLER_H = HANDLER_DIR / "aerie_guard_settings_handler.h"
STRINGS = HANDLER_DIR / "aerie_guard_settings_strings.grdp"


class SeriesTest(unittest.TestCase):
    def test_the_three_patches_follow_the_panel_patches_in_order(self):
        last = SERIES.index("adblock/0021-build-aerie-guard-browser-tests.patch")
        self.assertEqual(SERIES[last + 1:last + 4], [BACKEND, PAGE, REDIRECT])

    def test_every_patch_file_is_listed(self):
        for name in (BACKEND, PAGE, REDIRECT):
            self.assertTrue((REPO / "patches" / name).is_file(), name)


class HandlerTest(unittest.TestCase):
    def test_every_argument_is_checked_for_type_and_length(self):
        text = code(HANDLER_CC)
        self.assertIn("constexpr size_t kMaxArgLength = 4096;", text)
        self.assertRegex(text, r"is_string\(\)")
        self.assertRegex(text, r"size\(\)\s*<=\s*kMaxArgLength")
        self.assertRegex(text, r"is_bool\(\)")

    def test_a_bad_message_is_refused_not_ignored(self):
        text = code(HANDLER_CC)
        self.assertIn("RejectJavascriptCallback", text)
        self.assertNotIn("CHECK_EQ", text)  # a message is input: it must not crash the browser

    def test_every_message_is_a_promise_message(self):
        text = code(HANDLER_CC)
        names = re.findall(r'"(aerieGuard\.\w+)"', text)
        self.assertEqual(sorted(names), sorted([
            "aerieGuard.getState", "aerieGuard.addList", "aerieGuard.removeList", "aerieGuard.setListEnabled",
            "aerieGuard.updateList", "aerieGuard.setCatalogueList", "aerieGuard.dismissLanguageCard",
            "aerieGuard.updateAll", "aerieGuard.setException", "aerieGuard.setAutoUpdate",
            "aerieGuard.setDefaultLevel", "aerieGuard.setCustomRules", "aerieGuard.viewSource"]))
        self.assertGreaterEqual(text.count("ResolveJavascriptCallback"), 1)

    def test_settings_acts_on_the_regular_profile_and_never_shows_a_session(self):
        text = code(HANDLER_CC)
        self.assertIn("SessionKey::Regular()", text)
        self.assertIn("GetOriginalProfile()", text)
        self.assertNotIn("SessionKeyFor(", text)
        self.assertNotIn("SessionExceptions", text)

    def test_the_manager_keeps_the_rules(self):
        text = code(HANDLER_CC)
        for call in ("AddList(", "RemoveList(", "UpdateList(", "UpdateAll()", "SetException(", "SetAutoUpdate("):
            self.assertIn(call, text)
        self.assertNotIn("WatchSession", text)
        self.assertNotIn("HasSavedException", text)

    def test_the_handler_is_a_web_ui_message_handler_with_no_user_facing_literal(self):
        self.assertIn("content::WebUIMessageHandler", code(HANDLER_H))
        # Errors go to the page as codes, never as sentences: the page owns the words (grd).
        for literal in re.findall(r'"([^"]*)"', code(HANDLER_CC)):
            if literal.startswith("aerieGuard.") or literal.startswith("aerie-guard"):
                continue
            self.assertNotRegex(literal, r"[A-Za-z]+ [A-Za-z]+", literal)

    def test_it_is_registered_only_by_the_settings_ui(self):
        text = added(BACKEND)
        self.assertIn("settings_ui.cc", patch(BACKEND))
        self.assertIn("std::make_unique<aerie_guard::AerieGuardSettingsHandler>", text)
        for other in (OVERLAY / "chrome/browser/ui/webui").rglob("*.cc"):
            if other.parent == HANDLER_DIR:
                continue
            self.assertNotIn("AerieGuardSettingsHandler", other.read_text(encoding="utf-8"), other)
        for p in (PAGE, REDIRECT):
            self.assertNotIn("AerieGuardSettingsHandler", patch(p))

    def test_the_target_is_visible_to_settings_only(self):
        gn = (HANDLER_DIR / "BUILD.gn").read_text()
        self.assertIn('visibility = [ "//chrome/browser/ui/webui/settings:*" ]', gn)
        self.assertIn("aerie_guard_settings_handler.cc", gn)


class PrefTest(unittest.TestCase):
    def test_the_pref_is_registered_on_by_default_and_not_synced(self):
        text = code(BROWSER / "aerie_guard_prefs.cc")
        self.assertIn(f'kShowBlockedCount[] = "{PREF}"', code(BROWSER / "aerie_guard_prefs.h"))
        self.assertRegex(text, r"RegisterBooleanPref\(kShowBlockedCount,\s*true\)")
        self.assertIn("RegisterProfilePrefs", added(BACKEND))

    def test_settings_may_write_the_same_name(self):
        self.assertIn(f'(*s_allowlist)["{PREF}"] = settings_api::PrefType::kBoolean;',
                      re.sub(r"\s+", " ", added(BACKEND)))

    def test_the_icon_reads_the_pref_and_redraws_when_it_changes(self):
        text = code(VIEWS / "aerie_guard_page_action_controller.cc")
        self.assertIn("aerie_guard::kShowBlockedCount", text)
        self.assertIn("PrefChangeRegistrar", code(VIEWS / "aerie_guard_page_action_controller.h"))
        self.assertIn("GuardBadgeLabel(state.count, ShowsBlockedCount())", text)

    def test_the_tooltip_still_states_the_count_when_the_badge_is_hidden(self):
        text = code(VIEWS / "aerie_guard_page_action_controller.cc")
        self.assertIn("IDS_AERIE_GUARD_TOOLTIP_BLOCKED, state.count", re.sub(r"\s+", " ", text))
        label = (BROWSER / "guard_state.cc").read_text()
        self.assertRegex(label, r"if \(!show_count\)")

    def test_the_label_logic_has_unit_tests(self):
        text = (BROWSER / "guard_state_unittest.cc").read_text()
        self.assertIn("GuardBadgeLabel(7, false)", text)
        self.assertIn("aerie_guard_prefs_unittest.cc", (BROWSER / "BUILD.gn").read_text())


class StringsTest(unittest.TestCase):
    def messages(self):
        return {m.get("name"): m for m in ET.parse(STRINGS).getroot().iter("message")}

    def test_every_message_has_a_description_and_text(self):
        for name, msg in self.messages().items():
            with self.subTest(name=name):
                self.assertTrue((msg.get("desc") or "").strip())
                self.assertTrue("".join(msg.itertext()).strip())

    def test_the_count_switch_has_the_words_of_the_brief(self):
        text = "".join(self.messages()["IDS_SETTINGS_AERIE_GUARD_SHOW_COUNT"].itertext())
        self.assertEqual(text.strip(), "Show the number of blocked items on the Guard icon")

    def test_the_menu_entry_is_aerie_guard(self):
        text = "".join(self.messages()["IDS_SETTINGS_AERIE_GUARD_TITLE"].itertext())
        self.assertEqual(text.strip(), "Aerie Guard")

    def test_every_message_is_given_to_the_page_and_every_name_exists(self):
        used = set(re.findall(r"\bIDS_SETTINGS_AERIE_GUARD_\w+",
                              added(BACKEND) + added(LIST_STRINGS) + added(LEVEL_STRINGS) + added(CUSTOM_STRINGS)
                              + added(CATALOGUE_STRINGS) + added(SUBSCRIPTION_STRINGS)
                              # The two plural phrases of the own-rules summary are read by the handler (#204).
                              + (STRINGS.parent / "aerie_guard_settings_handler.cc").read_text()))
        self.assertEqual(used, set(self.messages()))

    def test_no_upstream_product_name(self):
        for word in ("Chrome", "Chromium", "Helium", "Brave"):
            self.assertNotRegex(STRINGS.read_text(encoding="utf-8"), rf"\b{word}\b")

    def test_the_part_is_included_by_the_grd_and_listed_in_the_gritdeps(self):
        text = patch(BACKEND)
        self.assertIn("aerie_guard_settings_strings.grdp", added(BACKEND))
        self.assertIn("generated_resources.grd.gritdeps", text)
        self.assertIn("chrome/browser/ui/webui/aerie_guard_settings/aerie_guard_settings_strings.grdp", added(BACKEND))

    def test_the_page_has_no_hard_coded_sentence(self):
        for path in PAGE_DIR.glob("*.html.ts"):
            text = path.read_text(encoding="utf-8")
            text = text[text.index("_html_template_start_"):]
            text = re.sub(r"\$\{[^{}]*\}", "", text)  # an expression is not text
            # Text nodes of the template (between > and <) must be an $i18n{}.
            for node in re.findall(r">([^<>$`]*[A-Za-z]{3,}[^<>$`]*)<", text):
                self.assertFalse(node.strip(), f"{path.name}: hard-coded text {node.strip()!r}")
            self.assertNotRegex(text, r'(label|sub-label|placeholder|aria-label)="[A-Za-z]')


class PageTest(unittest.TestCase):
    TS = (PAGE_DIR / "aerie_guard_page.ts").read_text(encoding="utf-8")
    HTML = (PAGE_DIR / "aerie_guard_page.html.ts").read_text(encoding="utf-8")

    def test_it_is_a_lit_settings_view_and_a_plugin(self):
        self.assertIn("SettingsViewMixinLit(CrLitElement)", self.TS)
        self.assertIn("implements SettingsPlugin", self.TS)
        self.assertIn("searchContents(", self.TS)
        self.assertIn("'settings-aerie-guard-page'", self.TS)

    def test_the_default_level_menu_has_the_md_select_sheet(self):
        # Issue #206: the class does nothing without the sheet.
        self.assertIn('class="md-select"', self.HTML)
        self.assertIn(
            "import {getCss as getMdSelectLitCss} from "
            "'chrome://resources/cr_elements/md_select_lit.css.js';", self.TS)
        self.assertIn("getMdSelectLitCss(),", self.TS)
        self.assertIn('aria-labelledby="defaultLevelLabel"', self.HTML)

    def test_the_route_is_top_level_and_wired_like_the_hardening_page(self):
        text = added(PAGE)
        self.assertIn("r.AERIE_GUARD = r.BASIC.createSection(", text)
        self.assertIn("'/aerieGuard', 'aerieGuard'", text)
        self.assertIn("AERIE_GUARD: Route;", text)
        self.assertIn("import './aerie_guard_page/aerie_guard_page.js';", text)
        self.assertIn("export {SettingsAerieGuardPageElement}", text)
        for file in ("route.ts", "router.ts", "lazy_load.ts", "settings_menu.html", "settings_main.html",
                     "resources/settings/BUILD.gn"):
            self.assertIn(file, patch(PAGE), file)

    def test_the_menu_entry_is_a_string_from_the_grd(self):
        text = added(PAGE)
        self.assertIn('href="/aerieGuard"', text)
        self.assertIn("$i18n{aerieGuardPageTitle}", text)

    def test_the_count_switch_is_on_the_pref(self):
        self.assertIn(f'pref-key="{PREF}"', self.HTML)
        self.assertIn("$i18n{aerieGuardShowCount}", self.HTML)

    def test_the_page_lists_exceptions_and_has_the_update_switch(self):
        for needle in ("exceptions_", "onAutoUpdateChange_", "onAddSiteClick_", "onRemoveSiteClick_"):
            self.assertIn(needle, self.HTML)

    def test_the_page_shows_no_dead_link(self):
        # Lists, the catalogue, custom filters and subscriptions (#104 to #108) add their own rows.
        self.assertNotIn("navigateTo", self.TS)
        self.assertNotIn("cr-link-row", self.HTML)

    def test_the_proxy_uses_the_promise_messages_of_the_handler(self):
        proxy = (PAGE_DIR / "aerie_guard_browser_proxy.ts").read_text(encoding="utf-8")
        handler = set(re.findall(r'"(aerieGuard\.\w+)"', code(HANDLER_CC)))
        used = set(re.findall(r"sendWithPromise\('(aerieGuard\.\w+)'", proxy))
        self.assertEqual(used, handler)


class ListRowsTest(unittest.TestCase):
    """Issue #104: per-list status, on/off, rule count, ignored exception rules, update state."""
    TS = (PAGE_DIR / "aerie_guard_page.ts").read_text(encoding="utf-8")
    HTML = (PAGE_DIR / "aerie_guard_page.html.ts").read_text(encoding="utf-8")
    STATE_CC = code(BROWSER / "filter_list_state.cc")
    MANAGER_CC = code(BROWSER / "filter_list_manager.cc")

    def test_the_handler_turns_a_list_on_or_off_through_the_manager_and_names_the_refusal(self):
        text = code(HANDLER_CC)
        self.assertIn("manager->SetListEnabled(", text)
        self.assertIn('error = "required"', text)
        self.assertIn("is_bool()", text)

    def test_the_guard_against_turning_easylist_off_is_in_the_state_not_the_page(self):
        self.assertRegex(self.STATE_CC, r"bool CanBeDisabled\(const FilterListEntry& entry\)\s*\{\s*return entry\.id != kEasyListId;")
        self.assertRegex(self.STATE_CC, r"!enabled\s*&&\s*!CanBeDisabled\(\*entry\)")
        # A damaged file cannot turn it off either.
        self.assertIn("|| !CanBeDisabled(*entry)", self.STATE_CC)

    def test_an_off_list_is_left_out_of_the_engine_and_never_deleted_by_turning_it_off(self):
        rebuild = self.MANAGER_CC[self.MANAGER_CC.index("void FilterListManager::Rebuild("):]
        self.assertRegex(rebuild[:600], r"if \(!entry\.enabled\)")
        toggle = self.MANAGER_CC[self.MANAGER_CC.index("FilterListManager::SetListEnabled("):]
        toggle = toggle[:toggle.index("UpdateStatusFor")]
        self.assertNotIn("DeleteList", toggle)

    def test_the_scheduled_update_does_not_fetch_a_list_that_is_off(self):
        update_all = self.MANAGER_CC[self.MANAGER_CC.index("void FilterListManager::UpdateAll()"):]
        self.assertIn("if (entry.enabled && !entry.url.empty())", update_all[:500])

    def test_the_handler_reports_what_the_page_shows(self):
        text = code(HANDLER_CC)
        for key in ("enabled", "required", "ignoredExceptions", "status", "errorCode", "rules", "listError"):
            self.assertIn(f'"{key}"', text)

    def test_every_error_the_page_can_show_is_a_grd_string(self):
        failure = code(BROWSER / "list_failure.h")
        codes = re.findall(r'return "([a-z_]+)";', failure.split("ListFailureCode(")[1].split("ListFailureCodeForMessage")[0])
        codes = [c for c in codes if c]
        self.assertEqual(len(codes), 9)
        given = added(LIST_STRINGS)
        for c in codes:
            key = "aerieGuardListError" + "".join(w.capitalize() for w in c.split("_"))
            self.assertIn(f'"{key}"', given, c)

    def test_every_string_key_the_page_reads_is_given_to_the_page(self):
        given = set(re.findall(r'\{"(aerieGuard\w+)"',
                               re.sub(r"\s+", " ", added(BACKEND) + added(LIST_STRINGS) + added(LEVEL_STRINGS) + added(CUSTOM_STRINGS)
                               + added(CATALOGUE_STRINGS) + added(SUBSCRIPTION_STRINGS))))
        read = set(re.findall(r"\$i18n\{(aerieGuard\w+)\}", self.HTML))
        read |= set(re.findall(r"(?:getString|getStringF)\(\s*'(aerieGuard\w+)'", self.TS))
        self.assertTrue(read)
        self.assertEqual(read - given, set())

    def test_the_page_has_a_switch_and_an_update_button_per_list_and_a_retry(self):
        for needle in ("lists_", "onListToggleChange_", "onListUpdateClick_", "list-toggle", "list-update",
                       "?disabled=\"${list.required}\"", "listIgnoredText_",
                       "listRulesText_", "listStatusText_", "listFailureText_", "aerieGuardListRetry"):
            self.assertIn(needle, self.HTML + self.TS, needle)

    def test_the_page_never_shows_a_dash_for_a_missing_count(self):
        self.assertNotRegex(self.TS + self.HTML, r"['\"]-['\"]")
        self.assertIn("aerieGuardListRulesCounting", self.TS)

    def test_no_new_endpoint(self):
        text = "".join(p.read_text(errors="ignore") for p in
                        (list(PAGE_DIR.glob("*.ts")) + [HANDLER_CC, BROWSER / "filter_list_manager.cc"]))
        self.assertNotRegex(text, r"https?://(?!lists\.|easylist\.to)[a-z]")


class CustomRulesTest(unittest.TestCase):
    """Issue #107: the user's own filter rules, saved as the list `custom`."""
    TS = (PAGE_DIR / "aerie_guard_page.ts").read_text(encoding="utf-8")
    HTML = (PAGE_DIR / "aerie_guard_page.html.ts").read_text(encoding="utf-8")
    PROXY = (PAGE_DIR / "aerie_guard_browser_proxy.ts").read_text(encoding="utf-8")
    MANAGER_CC = code(BROWSER / "filter_list_manager.cc")
    CORE = REPO / "overlay/components/aerie_adblock/rust/core/src"

    def test_the_series_puts_the_strings_patch_after_the_list_strings(self):
        self.assertIn(CUSTOM_STRINGS, SERIES)
        self.assertGreater(SERIES.index(CUSTOM_STRINGS), SERIES.index(LIST_STRINGS))

    def test_the_strings_patch_does_not_share_context_with_the_guard_table(self):
        # Other patches add names to the table of adblock/0022; this one has its own function.
        text = added(CUSTOM_STRINGS)
        self.assertIn("void AddAerieGuardCustomRulesStrings(", text)
        self.assertIn("AddAerieGuardCustomRulesStrings(html_source);", text)
        self.assertNotIn("aerieGuardErrorGeneric", patch(CUSTOM_STRINGS))

    def test_the_handler_gives_the_text_to_the_manager_and_checks_its_type_and_size(self):
        text = code(HANDLER_CC)
        self.assertIn("manager->SetCustomRules(", text)
        self.assertIn("kMaxCustomRulesArgLength", text)
        self.assertRegex(text, r"args\[1\]\.is_string\(\)")
        self.assertIn('"customRules"', text)
        self.assertIn('"customError"', text)
        # The handler never parses or sorts the text itself: the manager (Rust core) does.
        for word in ("AnalyzeCustomRules", "sanitize", "ParseRule"):
            self.assertNotIn(word, text)

    def test_the_manager_bounds_and_parses_before_it_saves_or_applies(self):
        text = self.MANAGER_CC
        body = text[text.index("void FilterListManager::SetCustomRules("):text.index("void FilterListManager::OnCustomWritten(")]
        self.assertLess(body.index("AnalyzeCustomRules("), body.index("WriteList("))
        self.assertIn("analysis.failure != CustomRulesFailure::kNone", body)
        self.assertNotIn("Rebuild(", body)  # only after the write
        rebuild = text[text.index("void FilterListManager::Rebuild("):]
        self.assertIn("input.own = entry.id == kCustomRulesId;", rebuild)

    def test_the_users_rules_are_never_fetched(self):
        fetch = self.MANAGER_CC[self.MANAGER_CC.index("void FilterListManager::FetchList("):]
        self.assertIn("entry->url.empty()", fetch[:300])
        self.assertIn("&& !entry.url.empty()", self.MANAGER_CC)

    def test_the_rust_caps_are_the_ones_of_the_brief(self):
        text = (self.CORE / "custom.rs").read_text()
        self.assertIn("MAX_CUSTOM_BYTES: usize = 256 * 1024;", text)
        self.assertIn("MAX_CUSTOM_LINES: usize = 10_000;", text)
        self.assertIn("MAX_CUSTOM_LINE_BYTES: usize = 4 * 1024;", text)

    def test_the_rust_files_are_in_the_gn_target(self):
        gn = (OVERLAY / "components/aerie_adblock/BUILD.gn").read_text()
        for name in ("custom.rs", "custom_tests.rs"):
            self.assertIn(f'"rust/core/src/{name}"', gn)
        browser_gn = (BROWSER / "BUILD.gn").read_text()
        self.assertIn('"custom_rules.h"', browser_gn)

    def test_the_text_is_shown_as_text_and_never_as_markup_or_script(self):
        page = self.TS + self.HTML
        for risky in ("innerHTML", "outerHTML", "unsafeHTML", "unsafeCSS", "insertAdjacentHTML", "eval(",
                      "new Function", "document.write", "srcdoc"):
            self.assertNotIn(risky, page)
        # The text box takes its text as a property, and a rule is a text node of a code element.
        self.assertIn('.value="${this.customDraft_}"', self.HTML)
        self.assertIn("<code class=\"issue-rule\">${issue.rule}</code>", self.HTML)
        self.assertNotRegex(self.HTML, r"<textarea[^>]*>\s*\$\{")

    def test_the_page_does_not_overwrite_what_the_user_is_typing(self):
        self.assertIn("if (!this.customDirty_)", self.TS)
        self.assertIn("setCustomRules(this.customDraft_)", self.TS)

    def test_the_proxy_has_the_message(self):
        self.assertIn("sendWithPromise('aerieGuard.setCustomRules', text)", self.PROXY)

    def test_every_reason_and_error_code_has_a_string_the_page_can_find(self):
        given = set(re.findall(r'\{"(aerieGuard\w+)"', re.sub(r"\s+", " ", added(CUSTOM_STRINGS))))
        rust = (self.CORE / "../../ffi/src/lib.rs").read_text()
        engine = code(BROWSER / "adblock_engine.cc")
        reasons = re.findall(r'return "([a-z_]+)";', engine[engine.index("CustomReasonCode("):])
        self.assertEqual(len(reasons), 10)  # nine reasons and the fallback
        self.assertEqual(len(set(reasons)), 9)
        for reason in set(reasons):
            key = "aerieGuardCustomReason" + "".join(w.capitalize() for w in reason.split("_"))
            self.assertIn(key, given, reason)
        custom = code(BROWSER / "custom_rules.h")
        codes = set(re.findall(r'return "([a-z_]+)";', custom))
        self.assertEqual(codes, {"too_large", "too_many_lines", "not_text", "timeout", "unwritable"})
        for c in codes:
            key = "aerieGuardCustomError" + "".join(w.capitalize() for w in c.split("_"))
            self.assertIn(key, given, c)
        self.assertIn("pub enum RuleReason", (self.CORE / "custom.rs").read_text())
        self.assertIn("enum CustomReason", rust)

    def test_the_summary_says_in_use_only_when_the_engine_uses_the_rules(self):
        body = self.TS[self.TS.index("protected customSummaryText_()"):self.TS.index("protected issueLineText_(")]
        # The same condition as the "saved and in use" message: the entry is on and the rebuild did not fail.
        self.assertIn("this.lists_.find(l => l.id === 'custom')", body)
        self.assertIn("entry.enabled && !entry.errorCode", body)
        self.assertIn("'aerieGuardCustomSummary'", body)
        self.assertIn("'aerieGuardCustomSummaryOff'", body)
        self.assertLess(body.index("entry.enabled"), body.index("'aerieGuardCustomSummary'"))
        given = re.sub(r"\s+", " ", added(CUSTOM_STRINGS))
        self.assertIn('{"aerieGuardCustomSummaryOff", IDS_SETTINGS_AERIE_GUARD_CUSTOM_SUMMARY_OFF}', given)
        text = STRINGS.read_text(encoding="utf-8")

        def message(name):
            return re.search(r'"IDS_SETTINGS_AERIE_GUARD_' + name + r'"[^>]*>\s*(.*?)\s*</message>', text, re.S).group(1)

        on = message("CUSTOM_SUMMARY")
        off = message("CUSTOM_SUMMARY_OFF")
        self.assertTrue(on.startswith("In use:"))
        self.assertTrue(off.startswith("Not in use:"))
        for m in (on, off):
            self.assertIn("$1", m)
            self.assertNotIn("$2", m)  # The counts are already words: no bare number is glued to "rules".
        # The empty state is a sentence of its own, not "0 blocking rules and 0 hiding rules".
        self.assertIn("no rules saved", message("CUSTOM_SUMMARY_NONE"))
        self.assertTrue(message("CUSTOM_SUMMARY_NONE_OFF").startswith("Not in use:"))
        self.assertIn("$2", message("CUSTOM_RULES_JOIN"))
        for kind, word in (("BLOCKING", "blocking"), ("HIDING", "hiding")):
            plural = message("CUSTOM_" + kind + "_RULES")
            self.assertIn("{COUNT, plural,", plural)
            self.assertRegex(plural, r"=1 \{# " + word + r" rule\}")
            self.assertRegex(plural, r"other \{# " + word + r" rules\}")
        for name in ("aerieGuardCustomSummaryNone", "aerieGuardCustomSummaryNoneOff", "aerieGuardCustomRulesJoin"):
            self.assertIn('"' + name + '"', given)

    def test_the_patch_hunk_counts_match_its_lines(self):
        lines = patch(CUSTOM_STRINGS).splitlines()
        i = next(n for n, l in enumerate(lines) if l.startswith("@@ -1679"))
        m = re.match(r"@@ -\d+,(\d+) \+\d+,(\d+) @@", lines[i])
        body = []
        for l in lines[i + 1:]:
            if l.startswith("@@"):
                break
            body.append(l)
        self.assertEqual(int(m.group(1)), sum(1 for l in body if l[:1] in " -"))
        self.assertEqual(int(m.group(2)), sum(1 for l in body if l[:1] in " +"))

    def test_the_words_never_promise_more_than_the_code_does(self):
        text = STRINGS.read_text(encoding="utf-8")
        desc = re.search(r'IDS_SETTINGS_AERIE_GUARD_CUSTOM_DESC"[^>]*>\s*(.*?)\s*</message>', text, re.S).group(1)
        self.assertIn("Scriptlet, procedural and HTML rules are always dropped", desc)
        self.assertIn("stay on this computer", desc)
        too_long = re.search(r'CUSTOM_REASON_TOO_LONG"[^>]*>\s*(.*?)\s*</message>', text, re.S).group(1)
        self.assertIn("4 KiB", too_long)
        large = re.search(r'CUSTOM_ERROR_TOO_LARGE"[^>]*>\s*(.*?)\s*</message>', text, re.S).group(1)
        self.assertIn("256 KiB", large)
        lines = re.search(r'CUSTOM_ERROR_TOO_MANY_LINES"[^>]*>\s*(.*?)\s*</message>', text, re.S).group(1)
        self.assertIn("10,000", lines)


class RedirectTest(unittest.TestCase):
    def test_the_old_page_is_gone(self):
        self.assertFalse((OVERLAY / "chrome/browser/ui/webui/aerie_filters").exists())
        gone = removed(REDIRECT)
        for needle in ("aerie_filters_ui.h", "AerieFiltersUIConfig", "aerie_filters_resources.pak",
                       "aerie_filters/aerie_filters_resources.grd", ":resources"):
            self.assertIn(needle, gone)
        self.assertNotIn("aerieFilters", "".join(p.read_text(errors="ignore") for p in
                                                (OVERLAY / "chrome").rglob("*") if p.is_file()))

    def test_chrome_filters_is_rewritten_into_the_section(self):
        text = added(REDIRECT)
        self.assertIn("kLegacyAerieFiltersHost[] = \"filters\"", text)
        self.assertIn("aerieGuard", text)
        self.assertIn("chrome_content_browser_client.cc", patch(REDIRECT))

    def test_the_panels_footer_opens_the_section(self):
        handler = (OVERLAY / "chrome/browser/ui/webui/aerie_guard/aerie_guard_handler.cc").read_text()
        self.assertIn('kAerieGuardSubPage[] = "aerieGuard"', handler)
        self.assertNotIn("chrome://filters", handler)
        self.assertIn("kAerieGuardSettings", (OVERLAY / "chrome/browser/ui/webui/aerie_guard/aerie_guard.mojom").read_text())

    def test_the_ledger_names_the_helium_patch_the_menu_hunk_sits_next_to(self):
        ledger = (REPO / "docs/helium-dependency-ledger.md").read_text()
        row = next(l for l in ledger.splitlines() if "adblock/0023-add-aerie-guard-settings-page.patch" in l)
        self.assertIn("helium-chromium/patches/helium/settings/reorder-settings-menu.patch", row)


if __name__ == "__main__":
    unittest.main()


class CatalogueRowsTest(unittest.TestCase):
    """Issue #105: the catalogue rows of the page, and the one door to them: a catalogue id."""
    TS = (PAGE_DIR / "aerie_guard_page.ts").read_text(encoding="utf-8")
    HTML = (PAGE_DIR / "aerie_guard_page.html.ts").read_text(encoding="utf-8")
    PROXY = (PAGE_DIR / "aerie_guard_browser_proxy.ts").read_text(encoding="utf-8")
    CATALOGUE = json.loads((OVERLAY / "components/aerie_adblock/catalogue.json").read_text(encoding="utf-8"))

    def messages(self):
        return {m.get("name"): "".join(m.itertext()).strip() for m in ET.parse(STRINGS).getroot().iter("message")}

    def test_the_series_puts_the_strings_patch_after_the_custom_rules_strings(self):
        self.assertGreater(SERIES.index(CATALOGUE_STRINGS), SERIES.index(CUSTOM_STRINGS))
        self.assertTrue((REPO / "patches" / CATALOGUE_STRINGS).is_file())

    def test_every_list_has_its_name_and_description_in_the_grd_and_given_to_the_page(self):
        given = re.sub(r"\s+", " ", added(CATALOGUE_STRINGS))
        messages = self.messages()
        for entry in self.CATALOGUE:
            for kind, field in (("Title", "title"), ("Desc", "description")):
                with self.subTest(id=entry["id"], kind=kind):
                    ids = f"IDS_SETTINGS_AERIE_GUARD_CAT_{entry['id'].upper()}_{field.upper() if kind == 'Title' else 'DESC'}"
                    self.assertIn(f'{{"aerieGuardCat{kind}_{entry["id"]}", {ids}}}', given)
                    # The words of the catalogue file and of the grd are one text.
                    self.assertEqual(messages[ids], entry[field])

    def test_the_grd_has_no_list_string_the_catalogue_does_not_name(self):
        # The other direction: a list taken out of catalogue.json takes its strings with it, in the grdp and in
        # the table handed to the page.
        ids = {e["id"].upper() for e in self.CATALOGUE}
        found = {m.group(1) for name in self.messages()
                 for m in [re.fullmatch(r"IDS_SETTINGS_AERIE_GUARD_CAT_([A-Z0-9]+)_(?:TITLE|DESC)", name)] if m}
        self.assertEqual(found, ids)
        handed = set(re.findall(r'\{"aerieGuardCat(?:Title|Desc)_([a-z0-9]+)"', added(CATALOGUE_STRINGS)))
        self.assertEqual(handed, {e["id"] for e in self.CATALOGUE})
        for name in self.messages():
            if re.fullmatch(r"IDS_SETTINGS_AERIE_GUARD_CAT_[A-Z0-9]+_(?:TITLE|DESC)", name):
                self.assertEqual(len(re.findall(f'"{name}"|{name}[,}}]', added(CATALOGUE_STRINGS))), 1, name)

    def test_the_page_looks_a_list_up_by_its_id_and_the_search_covers_what_it_shows(self):
        self.assertIn("'aerieGuardCatTitle_'", self.TS)
        self.assertIn("'aerieGuardCatDesc_'", self.TS)
        self.assertIn("visibleCatalogue_", self.TS)
        for word in ("catalogueTitle_(list)", "catalogueDesc_(list)", "list.licence", "list.langs"):
            self.assertIn(word, self.TS)

    def test_the_page_sends_an_id_and_never_an_address(self):
        self.assertIn("setCatalogueList(id, toggle.checked)", self.TS)
        self.assertIn("sendWithPromise('aerieGuard.setCatalogueList', id, on)", self.PROXY)
        # An address in a row is only ever shown as a link to the publisher's website.
        rows = self.HTML[self.HTML.index('id="catalogue"'):self.HTML.index('id="customHeading"')]
        self.assertNotIn(".url", rows)
        self.assertIn("startsWith('https://')", self.TS)

    def test_a_row_shows_title_description_licence_homepage_and_a_switch(self):
        for needle in ("catalogueTitle_(list)", "catalogueDesc_(list)", "catalogueLicenceText_(list)",
                       "catalogue-homepage", "catalogue-toggle", "category-${section.category}"):
            self.assertIn(needle, self.HTML)

    def test_the_handler_takes_a_catalogue_id_and_never_builds_an_address(self):
        text = code(HANDLER_CC)
        body = text[text.index("void AerieGuardSettingsHandler::HandleSetCatalogueList("):]
        body = body[:body.index("void AerieGuardSettingsHandler::HandleUpdateList(")]
        self.assertIn("StringArg(args, 1)", body)
        self.assertIn("manager->SetCatalogueListEnabled(", body)
        self.assertIn("is_bool()", body)
        self.assertNotIn("GURL", body)
        self.assertIn('Reject(args, "unknown_list")', body)

    def test_the_handler_groups_the_rows_by_category_and_keeps_them_out_of_the_custom_lists(self):
        text = code(HANDLER_CC)
        self.assertIn("CatalogueCategories()", text)
        self.assertIn('out.Set("catalogue"', text)
        self.assertIn("if (entry.catalogue)", text)

    def test_the_manager_looks_the_id_up_before_anything_else(self):
        text = code(BROWSER / "filter_list_manager.cc")
        body = text[text.index("FilterListManager::SetCatalogueListEnabled("):]
        body = body[:body.index("FilterListManager::SetListEnabled(")]
        self.assertLess(body.index("FindCatalogueEntry(id)"), body.index("AddCatalogueList"))
        self.assertLess(body.index("FindCatalogueEntry(id)"), body.index("FetchList"))
        self.assertIn("CatalogueResult::kUnknownId", body)

    def test_the_state_takes_the_address_from_the_build_not_from_the_file(self):
        text = code(BROWSER / "filter_list_state.cc")
        self.assertIn("FromCatalogue(*catalogue)", text)
        body = text[text.index("FindCatalogueEntry(*id)"):]
        body = body[:body.index("GURL gurl(*url)")]
        self.assertNotIn('FindString("url")', body)
        self.assertNotIn("GURL", body)

    def test_the_catalogue_download_has_its_own_annotation(self):
        text = (BROWSER / "filter_list_fetcher.cc").read_text(encoding="utf-8")
        self.assertIn('"aerie_catalogue_filter_list_download"', text)
        self.assertIn("kCatalogue", (BROWSER / "filter_list_manager.cc").read_text(encoding="utf-8"))

    def test_the_table_is_generated_from_the_catalogue_file(self):
        gn = (BROWSER / "BUILD.gn").read_text(encoding="utf-8")
        self.assertIn('script = "//components/aerie_adblock/generate_catalogue.py"', gn)
        self.assertIn("catalogue_unittest.cc", gn)
        self.assertNotIn("kCatalogueTable[] = {", (BROWSER / "catalogue.cc").read_text(encoding="utf-8"))


class SuggestionsTest(unittest.TestCase):
    """Issue #106: the regional suggestions and the one-time card. A suggestion is only a suggestion."""
    TS = (PAGE_DIR / "aerie_guard_page.ts").read_text(encoding="utf-8")
    HTML = (PAGE_DIR / "aerie_guard_page.html.ts").read_text(encoding="utf-8")
    PROXY = (PAGE_DIR / "aerie_guard_browser_proxy.ts").read_text(encoding="utf-8")
    KEYS = ("aerieGuardSuggestedHeading", "aerieGuardSuggestedDesc", "aerieGuardLanguageCardTitle",
            "aerieGuardLanguageCardBody", "aerieGuardLanguageCardDismiss", "aerieGuardLanguageCardReview")

    def test_every_string_is_in_the_grd_and_given_to_the_page(self):
        names = {m.get("name") for m in ET.parse(STRINGS).getroot().iter("message")}
        given = re.sub(r"\s+", " ", added(CATALOGUE_STRINGS))
        for key in self.KEYS:
            with self.subTest(key=key):
                ids = "IDS_SETTINGS_AERIE_GUARD_" + re.sub(r"(?<!^)(?=[A-Z])", "_", key[len("aerieGuard"):]).upper()
                self.assertIn(ids, names)
                self.assertIn(f'{{"{key}", {ids}}}', given)
                self.assertIn(key, self.HTML)

    def test_the_suggested_group_is_at_the_top_of_the_catalogue_and_the_card_is_in_the_section(self):
        body = self.TS[self.TS.index("catalogueSections_(): CatalogueSection[]"):]
        body = body[:body.index("// The card shows once")]
        # The group is pushed before the categories.
        self.assertLess(body.index("category: SUGGESTED_SECTION"), body.index("category: group.category"))
        # The search filters first, so a suggested list is still found, in the suggested group.
        self.assertIn("this.visibleCatalogue_()", body)
        self.assertEqual(self.TS.count("'suggested'"), 1)
        self.assertIn("catalogueSections_().map(", self.HTML)
        self.assertNotIn("'suggested'", self.HTML)
        section = self.HTML[self.HTML.index("<settings-section"):]
        self.assertLess(section.index('id="languageCard"'), section.index('id="showCount"'))

    def test_accepting_a_suggestion_is_the_catalogue_switch_and_sends_an_id_only(self):
        # Every section draws the same row, so the one enable path is the one of issue #105.
        self.assertEqual(self.HTML.count("onCatalogueToggleChange_"), 1)
        self.assertEqual(self.HTML.count("section.lists.map("), 1)
        self.assertEqual(self.TS.count("setCatalogueList("), 1)
        self.assertNotIn("setCatalogueList", self.HTML)

    def test_a_list_is_on_the_page_once(self):
        self.assertIn("!this.suggested_.has(l.id)", self.TS)
        self.assertNotIn("suggested_.includes", self.TS)

    def test_dismissing_is_a_profile_pref_and_the_page_asks_the_handler(self):
        self.assertIn("sendWithPromise('aerieGuard.dismissLanguageCard')", self.PROXY)
        self.assertIn("this.browserProxy_.dismissLanguageCard()", self.TS)
        text = code(HANDLER_CC)
        body = text[text.index("void AerieGuardSettingsHandler::HandleDismissLanguageCard("):]
        body = body[:body.index("void AerieGuardSettingsHandler::HandleUpdateList(")]
        self.assertIn("SetBoolean(aerie_guard::kLanguageCardDismissed, true)", body)
        for forbidden in ("SetCatalogueListEnabled", "AddList", "UpdateAll", "UpdateList"):
            self.assertNotIn(forbidden, body)
        pref = code(BROWSER / "aerie_guard_prefs.h")
        self.assertIn('kLanguageCardDismissed[] =\n    "aerie.guard.language_card_dismissed";', pref.replace("\n\n", "\n"))
        self.assertRegex(code(BROWSER / "aerie_guard_prefs.cc"), r"RegisterBooleanPref\(kLanguageCardDismissed,\s*false\)")

    def test_the_handler_only_reports_the_match_and_never_acts_on_it(self):
        text = code(HANDLER_CC)
        body = text[text.index("AerieGuardSettingsHandler::PageState("):]
        body = body[:body.index("void AerieGuardSettingsHandler::RegisterMessages(")]
        self.assertIn("SuggestCatalogueIds(", body)
        for forbidden in ("SetCatalogueListEnabled", "AddList", "UpdateAll", "UpdateList", "SetBoolean", "SetString"):
            self.assertNotIn(forbidden, body)

    def test_the_match_is_pure_and_reads_no_global(self):
        text = code(BROWSER / "catalogue.cc")
        body = text[text.index("SuggestCatalogueIds("):]
        for forbidden in ("g_browser_process", "PrefService", "FilterListManager", "GURL", "Profile"):
            self.assertNotIn(forbidden, body)


class SubscriptionTest(unittest.TestCase):
    """Issue #108: custom list subscriptions in Settings, with View source and Unsubscribe."""
    TS = (PAGE_DIR / "aerie_guard_page.ts").read_text(encoding="utf-8")
    HTML = (PAGE_DIR / "aerie_guard_page.html.ts").read_text(encoding="utf-8")
    PROXY = (PAGE_DIR / "aerie_guard_browser_proxy.ts").read_text(encoding="utf-8")
    SOURCE_CC = code(HANDLER_DIR / "aerie_list_source_ui.cc")
    SOURCE = "adblock/0030-register-aerie-list-source-page.patch"
    STRINGS_PATCH = "adblock/0031-add-aerie-guard-subscription-strings.patch"

    def test_the_series_lists_the_source_page_and_its_strings_in_order(self):
        self.assertEqual(SERIES.index(self.SOURCE), SERIES.index("adblock/0029-build-aerie-guard-settings-browser-tests.patch") + 1)
        self.assertGreater(SERIES.index(self.STRINGS_PATCH), SERIES.index(self.SOURCE))
        for name in (self.SOURCE, self.STRINGS_PATCH):
            self.assertTrue((REPO / "patches" / name).is_file(), name)

    def test_the_caps_are_the_ones_of_the_brief_and_defined_once(self):
        state_h = (BROWSER / "filter_list_state.h").read_text(encoding="utf-8")
        self.assertIn("inline constexpr size_t kMaxCustomLists = 20;", state_h)
        self.assertIn("inline constexpr size_t kMaxListsInUse = 30;", state_h)
        for path in list(BROWSER.glob("*.cc")) + list(HANDLER_DIR.glob("*.cc")) + list(PAGE_DIR.glob("*.ts")):
            if path.name.endswith("unittest.cc") or path.name.endswith("browsertest.cc"):
                continue
            self.assertNotRegex(path.read_text(encoding="utf-8"), r"\b(kMaxCustomLists|kMaxListsInUse)\s*=", path.name)

    def test_the_source_page_is_plain_text_and_cannot_be_framed(self):
        text = self.SOURCE_CC
        self.assertIn('kMimeType[] = "text/plain";', text)
        self.assertIn("return kMimeType;", text)
        # Only a regular profile gets the page: the saved lists are its own.
        self.assertIn("IsWebUIEnabled(", text)
        self.assertIn("profile->IsRegularProfile()", text)
        self.assertIn("ShouldServeMimeTypeAsContentTypeHeader() override { return true; }", text)
        self.assertIn("default-src 'none';", text)
        self.assertIn("frame-ancestors 'none';", text)
        self.assertIn("ShouldDenyXFrameOptions() override { return true; }", text)
        self.assertNotIn("text/html", text)
        self.assertNotIn("WebUIDataSource", text)  # one source, one type, no HTML shell

    def test_the_source_page_reads_the_saved_text_by_id_and_never_fetches(self):
        text = self.SOURCE_CC
        self.assertIn("CanViewListSource(id)", text)
        self.assertIn("ReadListSource(", text)
        for forbidden in ("GURL(entry", "->url", "SimpleURLLoader", "FilterListFetcher", "FetchList"):
            self.assertNotIn(forbidden, text)
        manager = code(BROWSER / "filter_list_manager.cc")
        body = manager[manager.index("bool FilterListManager::CanViewListSource("):]
        body = body[:body.index("void FilterListManager::UpdateList(")]
        self.assertIn("!entry->builtin && !entry->catalogue", body)
        self.assertIn("ListPath(dir_, id)", body)
        for forbidden in ("fetcher_", "FetchList", "GURL("):
            self.assertNotIn(forbidden, body)

    def test_the_handler_opens_the_page_by_list_id_only(self):
        text = code(HANDLER_CC)
        body = text[text.index("void AerieGuardSettingsHandler::HandleViewSource("):]
        body = body[:body.index("void AerieGuardSettingsHandler::HandleSetListEnabled(")]
        self.assertIn("CanViewListSource(*id)", body)
        self.assertIn("ListSourceUrl(*id)", body)
        self.assertIn('Reject(args, "unknown_list")', body)
        self.assertNotIn("GURL(", body)
        self.assertIn("kNewForegroundTab", body)

    def test_the_source_page_is_registered_with_the_web_ui_config_map_only(self):
        text = added(self.SOURCE)
        self.assertIn("AerieListSourceUIConfig", text)
        self.assertIn("aerie_guard_settings:list_source", text)
        header = (HANDLER_DIR / "aerie_list_source_ui.h").read_text(encoding="utf-8")
        self.assertIn('kListSourceHost[] = "aerie-list-source";', header)

    def test_the_add_flow_warns_about_the_ip_address_and_names_errors_by_code(self):
        self.assertIn("aerieGuardAddListIpWarning", self.HTML)
        self.assertIn('role="note"', self.HTML)
        self.assertIn("addErrorCode", self.PROXY)
        self.assertIn("AddListErrorCode(", code(HANDLER_CC))
        for key in ("aerieGuardAddListErrorDuplicate", "aerieGuardAddListErrorTooMany",
                    "aerieGuardListErrorInsecureUrl", "aerieGuardListErrorNonPublicUrl"):
            self.assertIn(key, self.TS)
        words = STRINGS.read_text(encoding="utf-8")
        warning = re.search(r'ADD_LIST_IP_WARNING"[^>]*>\s*(.*?)\s*</message>', words, re.S).group(1)
        self.assertIn("IP address", warning)

    def test_each_subscription_has_update_view_source_and_unsubscribe(self):
        for needle in ("list-update", "list-view-source", "list-unsubscribe", "onListViewSourceClick_",
                       "onListUnsubscribeClick_", "isSubscription_(list)", "list-address"):
            self.assertIn(needle, self.HTML + self.TS, needle)
        # The page does not guess which lists are subscriptions: the handler says so per list, from the manager.
        self.assertIn("canViewSource", self.PROXY)
        self.assertIn("return list.canViewSource", self.TS)
        self.assertNotIn("!list.builtin", self.TS)
        self.assertIn('item.Set("canViewSource"', code(HANDLER_CC))
        self.assertIn("CanViewListSource(entry.id)", code(HANDLER_CC))
        self.assertIn("viewSource(id)", self.TS)
        self.assertIn("removeList(id)", self.TS)
        self.assertIn("'aerieGuard.viewSource', id", self.PROXY)

    def test_the_title_falls_back_to_the_address(self):
        self.assertRegex(self.TS, r"list\.title \|\| list\.url")

    def test_the_title_is_parsed_from_the_saved_header_by_a_bounded_pure_function(self):
        header = (BROWSER / "list_title.h").read_text(encoding="utf-8")
        for name in ("kMaxListTitleBytes", "kMaxListHeaderLines", "kMaxListHeaderBytes", "ParseListTitle"):
            self.assertIn(name, header)
        self.assertIn("check.title = ParseListTitle(text);", code(BROWSER / "filter_list_manager.cc"))
        self.assertIn("list_title_unittest.cc", (BROWSER / "BUILD.gn").read_text(encoding="utf-8"))

    def test_the_address_and_the_title_are_shown_as_text_never_as_markup(self):
        for needle in ("innerHTML", "unsafeHTML", "unsafeStatic", "insertAdjacentHTML"):
            self.assertNotIn(needle, self.TS + self.HTML)
