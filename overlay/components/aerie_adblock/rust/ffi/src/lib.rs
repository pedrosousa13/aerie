// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

//! The Rust/C++ bridge for Aerie's Filter Engine.
//!
//! Aerie's own design, in the same spirit as Brave's `adblock_cxx` crate
//! (brave-core, MPL-2.0), without any of its code. The surface is kept as
//! small as it can be: build or load an engine, ask one yes/no question.
//!
//! Conventions that the C++ side relies on:
//!
//! * No function returns `Result`. Chromium builds C++ without exceptions, so
//!   failure is a `bool`.
//! * No function panics (see `aerie_adblock_core`).
//! * Strings passed as `&str` must be valid UTF-8. The C++ caller only passes
//!   ASCII (`GURL` specs and hosts are always ASCII).
//! * An `Engine` is not thread-safe (`adblock`'s `single-thread` feature).
//!   The C++ owner keeps it on one sequence.

use aerie_adblock_core::custom::{CustomRulesError, RuleReason, analyze_custom_rules};
use aerie_adblock_core::{
    FilterEngine, ListCheck, ListError, ListInput, ListOrigin, PublicSuffixes, RequestInfo, RequestKind,
    check_list as core_check_list, exception_scope_names as core_exception_scope_names,
};
use std::time::Duration;

mod protection;

pub struct Engine(FilterEngine);

#[cxx::bridge(namespace = "aerie_adblock")]
mod ffi {
    /// Mirrors `aerie_adblock_core::RequestKind`. Keep the order in step with
    /// `kind_from_ffi` below; a test checks every variant.
    #[derive(Clone, Copy, Debug, PartialEq, Eq)]
    #[repr(u8)]
    enum RequestType {
        Other,
        Document,
        Subdocument,
        Script,
        Stylesheet,
        Image,
        Font,
        Media,
        XmlHttpRequest,
        Ping,
        Websocket,
        Object,
    }

    /// Why a list was refused. Mirrors `aerie_adblock_core::ListError`.
    #[derive(Clone, Copy, Debug, PartialEq, Eq)]
    #[repr(u8)]
    enum ListStatus {
        Ok,
        TooLarge,
        Timeout,
        NotText,
        LooksLikeHtml,
        NoRules,
        /// A build only: the lists together ran out of the time they share;
        /// the list named is not too slow on its own (issue #333).
        SharedTimeout,
    }

    /// The result of checking one list.
    struct ListReport {
        status: ListStatus,
        network_rules: u32,
        /// Exception rules left out because they match every address, and the
        /// rules a list that is not built in may not have (`$badfilter`,
        /// exceptions for a public suffix).
        ignored_exceptions: u32,
        /// `/regex/` rules left out because they compile too big or the list
        /// has too many.
        dropped_regex_rules: u32,
        /// The list's own title, or "".
        title: String,
    }

    /// The result of building an engine from the lists added to a builder.
    struct BuildReport {
        status: ListStatus,
        /// Position (0 based, in the order of `add_list`) of the list that failed.
        failed_index: u32,
        /// Exception rules left out of all the lists because they match
        /// every address.
        ignored_exceptions: u32,
        /// `/regex/` rules left out of all the lists (too big, or too many).
        dropped_regex_rules: u32,
    }

    /// Why the user's own rules were refused whole. Mirrors
    /// `aerie_adblock_core::custom::CustomRulesError`.
    #[derive(Clone, Copy, Debug, PartialEq, Eq)]
    #[repr(u8)]
    enum CustomStatus {
        Ok,
        TooLarge,
        TooManyLines,
        NotText,
        Timeout,
    }

    /// Why one line of the user's own rules is not in the engine. Mirrors
    /// `aerie_adblock_core::custom::RuleReason`.
    #[derive(Clone, Copy, Debug, PartialEq, Eq)]
    #[repr(u8)]
    enum CustomReason {
        Scriptlet,
        HtmlFilter,
        Procedural,
        StyleInjection,
        UnsafeSelector,
        TooLong,
        ContainsNul,
        MatchesEveryAddress,
        Unparseable,
    }

    /// One line that was dropped or ignored.
    struct CustomIssue {
        /// 1-based.
        line: u32,
        reason: CustomReason,
        /// The line, cut short. Untrusted text.
        rule: String,
    }

    /// The result of checking the user's own rules.
    struct CustomReport {
        status: CustomStatus,
        network_rules: u32,
        hide_rules: u32,
        /// Exception rules left out because they match every address.
        ignored_exceptions: u32,
        /// Lines dropped for any other reason.
        dropped: u32,
        /// All issues, also those not in `issues`.
        issue_count: u32,
        /// The first issues, in line order (a bounded number).
        issues: Vec<CustomIssue>,
    }

    extern "Rust" {
        type Engine;
        type EngineBuilder;

        /// The names in `list` that scope its exception rules and have a dot
        /// (issue #331). The caller passes back, as `public_suffixes` below,
        /// those that its registry says are public suffixes. A name with no
        /// dot counts as one without asking.
        fn exception_scope_names(list: &[u8]) -> Vec<String>;

        /// Decide whether `list` is a usable filter list, within `budget_ms`
        /// milliseconds. Nothing is built or kept. Never panics. `built_in` is
        /// true for a list Aerie ships (EasyList, EasyPrivacy); for any other,
        /// `$badfilter` rules and exceptions for a public suffix are ignored
        /// and counted. `public_suffixes` is not read for a built-in list.
        fn check_list(
            list: &[u8],
            budget_ms: u32,
            built_in: bool,
            public_suffixes: Vec<String>,
        ) -> ListReport;

        /// Bound and parse the user's own rules (issue #107) within
        /// `budget_ms`. Nothing is built or kept. Never panics. The rules are
        /// never built in (see `check_list`).
        fn check_custom_rules(
            text: &[u8],
            budget_ms: u32,
            public_suffixes: Vec<String>,
        ) -> CustomReport;

        /// A builder that collects lists (copying them).
        fn new_engine_builder() -> Box<EngineBuilder>;
        /// Add a list that Aerie does not ship (catalogue or user-added).
        fn add_list(self: &mut EngineBuilder, list: &[u8], public_suffixes: Vec<String>);
        /// Add a list that Aerie ships (EasyList, EasyPrivacy).
        fn add_built_in_list(self: &mut EngineBuilder, list: &[u8]);
        /// Add the user's own rules: like `add_list`, but a text with hide
        /// rules and no network rule is accepted.
        fn add_own_list(self: &mut EngineBuilder, list: &[u8], public_suffixes: Vec<String>);
        /// Add a list the user added or subscribed to: like `add_list`, and
        /// `build_pair_into` also compiles it into the first-party engine.
        fn add_custom_list(self: &mut EngineBuilder, list: &[u8], public_suffixes: Vec<String>);

        /// Check every added list, then replace the rules of `engine` with all
        /// of them compiled together, and the rules of `first_party` with the
        /// lists from `add_custom_list` alone, compiled from the same checked
        /// text: no list is checked twice (issue #332). The lists share
        /// `budget_ms`, and each list's check gets `list_budget_ms` of its
        /// own (issue #333). When any list fails, both engines keep their old
        /// rules and the report names the list.
        fn build_pair_into(
            self: &EngineBuilder,
            budget_ms: u32,
            list_budget_ms: u32,
            engine: &mut Engine,
            first_party: &mut Engine,
        ) -> BuildReport;

        /// An engine with no rules. It blocks nothing.
        fn new_empty_engine() -> Box<Engine>;

        /// Compile one filter list (EasyList syntax) into a new engine. Bad
        /// lines are skipped. A list that is too large gives an empty engine.
        /// For tests, fuzzers and tools; the browser loads a serialized engine.
        fn new_engine_from_list(list: &[u8]) -> Box<Engine>;

        /// Replace the rules with a serialized engine. Returns false, and
        /// keeps the old rules, when `data` is not a valid engine.
        fn load_serialized(self: &mut Engine, data: &[u8]) -> bool;

        /// The engine in the form `load_serialized` reads. Tests and fuzzers
        /// use it; the browser only loads engines the build made.
        fn serialize(self: &Engine) -> Vec<u8>;

        /// Should this request be blocked?
        fn should_block(
            self: &Engine,
            url: &str,
            hostname: &str,
            source_hostname: &str,
            request_type: RequestType,
            third_party: bool,
        ) -> bool;

        /// The CSS to inject when the page at `page_url` commits: one
        /// `selector{display:none!important}` line per hide rule that applies
        /// to the site. Every selector passed the core's safety check. Empty
        /// for a URL that is not http(s).
        fn cosmetic_stylesheet(self: &Engine, page_url: &str) -> String;

        /// The CSS for generic hide rules that match the classes and ids a
        /// page uses (each a whitespace-separated list). Empty when the site
        /// has a `$generichide` exception.
        fn generic_stylesheet(self: &Engine, page_url: &str, classes: &str, ids: &str) -> String;
    }
}

use ffi::{
    BuildReport, CustomIssue, CustomReason, CustomReport, CustomStatus, ListReport, ListStatus,
    RequestType,
};

/// One list of a builder. `public_suffixes` is `None` for a built-in list.
struct BuilderList {
    bytes: Vec<u8>,
    own: bool,
    /// Also compiled into the first-party engine (`add_custom_list`).
    custom: bool,
    public_suffixes: Option<PublicSuffixes>,
}

impl BuilderList {
    fn input(&self) -> ListInput<'_> {
        ListInput {
            bytes: &self.bytes,
            own: self.own,
            origin: match &self.public_suffixes {
                Some(suffixes) => ListOrigin::Downloaded(suffixes),
                None => ListOrigin::BuiltIn,
            },
        }
    }
}

/// The lists, in the order they were added.
pub struct EngineBuilder(Vec<BuilderList>);

fn status_from_error(e: ListError) -> ListStatus {
    match e {
        ListError::TooLarge => ListStatus::TooLarge,
        ListError::Timeout => ListStatus::Timeout,
        ListError::NotText => ListStatus::NotText,
        ListError::LooksLikeHtml => ListStatus::LooksLikeHtml,
        ListError::NoRules => ListStatus::NoRules,
        ListError::SharedTimeout => ListStatus::SharedTimeout,
    }
}

fn exception_scope_names(list: &[u8]) -> Vec<String> {
    core_exception_scope_names(list).into_iter().collect()
}

fn check_list(list: &[u8], budget_ms: u32, built_in: bool, public_suffixes: Vec<String>) -> ListReport {
    let suffixes = PublicSuffixes::from_iter(public_suffixes);
    let origin = if built_in {
        ListOrigin::BuiltIn
    } else {
        ListOrigin::Downloaded(&suffixes)
    };
    match core_check_list(list, Duration::from_millis(budget_ms.into()), origin) {
        Ok(check) => ListReport {
            status: ListStatus::Ok,
            network_rules: u32::try_from(check.network_rules).unwrap_or(u32::MAX),
            ignored_exceptions: u32::try_from(check.ignored_exceptions).unwrap_or(u32::MAX),
            dropped_regex_rules: count(check.dropped_regex_rules),
            title: check.title.unwrap_or_default(),
        },
        Err(e) => ListReport {
            status: status_from_error(e),
            network_rules: 0,
            ignored_exceptions: 0,
            dropped_regex_rules: 0,
            title: String::new(),
        },
    }
}

fn custom_status(e: CustomRulesError) -> CustomStatus {
    match e {
        CustomRulesError::TooLarge => CustomStatus::TooLarge,
        CustomRulesError::TooManyLines => CustomStatus::TooManyLines,
        CustomRulesError::NotText => CustomStatus::NotText,
        CustomRulesError::Timeout => CustomStatus::Timeout,
    }
}

fn custom_reason(r: RuleReason) -> CustomReason {
    match r {
        RuleReason::Scriptlet => CustomReason::Scriptlet,
        RuleReason::HtmlFilter => CustomReason::HtmlFilter,
        RuleReason::Procedural => CustomReason::Procedural,
        RuleReason::StyleInjection => CustomReason::StyleInjection,
        RuleReason::UnsafeSelector => CustomReason::UnsafeSelector,
        RuleReason::TooLong => CustomReason::TooLong,
        RuleReason::ContainsNul => CustomReason::ContainsNul,
        RuleReason::MatchesEveryAddress => CustomReason::MatchesEveryAddress,
        RuleReason::Unparseable => CustomReason::Unparseable,
    }
}

fn count(n: usize) -> u32 {
    u32::try_from(n).unwrap_or(u32::MAX)
}

fn check_custom_rules(text: &[u8], budget_ms: u32, public_suffixes: Vec<String>) -> CustomReport {
    let suffixes = PublicSuffixes::from_iter(public_suffixes);
    match analyze_custom_rules(text, Duration::from_millis(budget_ms.into()), &suffixes) {
        Ok(rules) => CustomReport {
            status: CustomStatus::Ok,
            network_rules: count(rules.network_rules),
            hide_rules: count(rules.hide_rules),
            ignored_exceptions: count(rules.ignored_exceptions),
            dropped: count(rules.dropped),
            issue_count: count(rules.issue_count),
            issues: rules
                .issues
                .into_iter()
                .map(|i| CustomIssue {
                    line: count(i.line),
                    reason: custom_reason(i.reason),
                    rule: i.rule,
                })
                .collect(),
        },
        Err(e) => CustomReport {
            status: custom_status(e),
            network_rules: 0,
            hide_rules: 0,
            ignored_exceptions: 0,
            dropped: 0,
            issue_count: 0,
            issues: Vec::new(),
        },
    }
}

fn new_engine_builder() -> Box<EngineBuilder> {
    Box::new(EngineBuilder(Vec::new()))
}

impl EngineBuilder {
    fn add_list(&mut self, list: &[u8], public_suffixes: Vec<String>) {
        self.0.push(BuilderList {
            bytes: list.to_vec(),
            own: false,
            custom: false,
            public_suffixes: Some(PublicSuffixes::from_iter(public_suffixes)),
        });
    }

    fn add_custom_list(&mut self, list: &[u8], public_suffixes: Vec<String>) {
        self.0.push(BuilderList {
            bytes: list.to_vec(),
            own: false,
            custom: true,
            public_suffixes: Some(PublicSuffixes::from_iter(public_suffixes)),
        });
    }

    fn add_built_in_list(&mut self, list: &[u8]) {
        self.0.push(BuilderList {
            bytes: list.to_vec(),
            own: false,
            custom: false,
            public_suffixes: None,
        });
    }

    fn add_own_list(&mut self, list: &[u8], public_suffixes: Vec<String>) {
        self.0.push(BuilderList {
            bytes: list.to_vec(),
            own: true,
            custom: false,
            public_suffixes: Some(PublicSuffixes::from_iter(public_suffixes)),
        });
    }

    fn build_pair_into(
        &self,
        budget_ms: u32,
        list_budget_ms: u32,
        engine: &mut Engine,
        first_party: &mut Engine,
    ) -> BuildReport {
        let lists = self.0.iter().map(|list| (list.input(), list.custom));
        let built = FilterEngine::from_checked_lists_split(
            lists,
            Duration::from_millis(budget_ms.into()),
            Duration::from_millis(list_budget_ms.into()),
        );
        build_report(built.map(|(all, custom, checks)| {
            engine.0 = all;
            first_party.0 = custom;
            checks
        }))
    }
}

/// The report of a build, from the checks of its lists or the failure.
fn build_report(built: Result<Vec<ListCheck>, (usize, ListError)>) -> BuildReport {
    match built {
        Ok(checks) => {
            let ignored: usize = checks.iter().map(|c| c.ignored_exceptions).sum();
            let dropped_regex: usize = checks.iter().map(|c| c.dropped_regex_rules).sum();
            BuildReport {
                status: ListStatus::Ok,
                failed_index: 0,
                ignored_exceptions: count(ignored),
                dropped_regex_rules: count(dropped_regex),
            }
        }
        Err((index, e)) => BuildReport {
            status: status_from_error(e),
            failed_index: count(index),
            ignored_exceptions: 0,
            dropped_regex_rules: 0,
        },
    }
}

fn kind_from_ffi(t: RequestType) -> RequestKind {
    match t {
        RequestType::Document => RequestKind::Document,
        RequestType::Subdocument => RequestKind::Subdocument,
        RequestType::Script => RequestKind::Script,
        RequestType::Stylesheet => RequestKind::Stylesheet,
        RequestType::Image => RequestKind::Image,
        RequestType::Font => RequestKind::Font,
        RequestType::Media => RequestKind::Media,
        RequestType::XmlHttpRequest => RequestKind::XmlHttpRequest,
        RequestType::Ping => RequestKind::Ping,
        RequestType::Websocket => RequestKind::Websocket,
        RequestType::Object => RequestKind::Object,
        // `Other`, and any value a newer C++ side might add.
        _ => RequestKind::Other,
    }
}

fn new_empty_engine() -> Box<Engine> {
    Box::new(Engine(FilterEngine::empty()))
}

fn new_engine_from_list(list: &[u8]) -> Box<Engine> {
    let engine = FilterEngine::from_lists([list]).unwrap_or_else(|_| FilterEngine::empty());
    Box::new(Engine(engine))
}

impl Engine {
    fn load_serialized(&mut self, data: &[u8]) -> bool {
        self.0.load_serialized(data).is_ok()
    }

    fn serialize(&self) -> Vec<u8> {
        self.0.serialize()
    }

    fn cosmetic_stylesheet(&self, page_url: &str) -> String {
        self.0.cosmetic_stylesheet(page_url)
    }

    fn generic_stylesheet(&self, page_url: &str, classes: &str, ids: &str) -> String {
        self.0.generic_stylesheet(page_url, classes, ids)
    }

    fn should_block(
        &self,
        url: &str,
        hostname: &str,
        source_hostname: &str,
        request_type: RequestType,
        third_party: bool,
    ) -> bool {
        self.0.should_block(&RequestInfo {
            url,
            hostname,
            source_hostname,
            kind: kind_from_ffi(request_type),
            third_party,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const ALL: [(RequestType, RequestKind); 12] = [
        (RequestType::Other, RequestKind::Other),
        (RequestType::Document, RequestKind::Document),
        (RequestType::Subdocument, RequestKind::Subdocument),
        (RequestType::Script, RequestKind::Script),
        (RequestType::Stylesheet, RequestKind::Stylesheet),
        (RequestType::Image, RequestKind::Image),
        (RequestType::Font, RequestKind::Font),
        (RequestType::Media, RequestKind::Media),
        (RequestType::XmlHttpRequest, RequestKind::XmlHttpRequest),
        (RequestType::Ping, RequestKind::Ping),
        (RequestType::Websocket, RequestKind::Websocket),
        (RequestType::Object, RequestKind::Object),
    ];

    /// `build_pair_into`, for the tests that look at one engine only.
    fn build(b: &EngineBuilder, budget_ms: u32, engine: &mut Engine) -> BuildReport {
        let mut first_party = new_empty_engine();
        b.build_pair_into(budget_ms, budget_ms, engine, &mut first_party)
    }

    #[test]
    fn every_request_type_maps_to_its_kind() {
        for (ffi_type, kind) in ALL {
            assert_eq!(kind_from_ffi(ffi_type), kind);
        }
    }

    #[test]
    fn bridge_blocks_and_allows() {
        let e = new_engine_from_list(b"||ads.example^$script\n@@||ads.example/ok.js\n");
        assert!(e.should_block("https://ads.example/a.js", "ads.example", "news.test", RequestType::Script, true));
        assert!(!e.should_block("https://ads.example/ok.js", "ads.example", "news.test", RequestType::Script, true));
        assert!(!e.should_block("https://ads.example/a.png", "ads.example", "news.test", RequestType::Image, true));
        assert!(!e.should_block("https://news.test/a.js", "news.test", "news.test", RequestType::Script, false));
    }

    #[test]
    fn check_list_reports_ignored_exceptions() {
        let r = check_list(b"||ads.example^\n@@http\n@@|ws\n@@||ads.example/ok\n", 1000, false, Vec::new());
        assert_eq!(r.status, ListStatus::Ok);
        assert_eq!(r.ignored_exceptions, 2);
        assert_eq!(check_list(b"||ads.example^\n", 1000, false, Vec::new()).ignored_exceptions, 0);
    }

    #[test]
    fn check_list_and_build_report_dropped_regex_rules() {
        let list = b"||ads.example^\n/(?:a{1000}){500}/$script\n@@/(x+){1000}{1000}/\n/ok-[0-9]+/\n";
        let r = check_list(list, 5000, false, Vec::new());
        assert_eq!((r.status, r.dropped_regex_rules), (ListStatus::Ok, 2));
        let mut b = new_engine_builder();
        b.add_list(list, Vec::new());
        b.add_list(list, Vec::new());
        let mut engine = new_empty_engine();
        let r = build(&b, 5000, &mut engine);
        assert_eq!((r.status, r.dropped_regex_rules), (ListStatus::Ok, 4));
    }

    #[test]
    fn build_reports_ignored_exceptions_across_lists() {
        let mut builder = EngineBuilder(Vec::new());
        builder.add_list(b"||ads.example^\n@@http\n", Vec::new());
        builder.add_list(b"||tracker.example^\n@@.\n@@|wss\n", Vec::new());
        let mut engine = new_empty_engine();
        let r = build(&builder, 1000, &mut engine);
        assert_eq!(r.status, ListStatus::Ok);
        assert_eq!(r.ignored_exceptions, 3);
    }

    #[test]
    fn bridge_load_serialized_reports_failure_and_keeps_rules() {
        let mut e = new_engine_from_list(b"||ads.example^\n");
        assert!(!e.load_serialized(b"not an engine"));
        assert!(e.should_block("https://ads.example/", "ads.example", "n.test", RequestType::Other, true));
        let bytes = e.serialize();
        let mut fresh = new_empty_engine();
        assert!(!fresh.should_block("https://ads.example/", "ads.example", "n.test", RequestType::Other, true));
        assert!(fresh.load_serialized(&bytes));
        assert!(fresh.should_block("https://ads.example/", "ads.example", "n.test", RequestType::Other, true));
    }

    #[test]
    fn bridge_oversize_list_gives_an_empty_engine() {
        let huge = vec![b'a'; aerie_adblock_core::MAX_LIST_BYTES + 1];
        let e = new_engine_from_list(&huge);
        assert!(!e.should_block("https://a.test/", "a.test", "b.test", RequestType::Other, true));
    }

    #[test]
    fn bridge_cosmetic_stylesheets() {
        let e = new_engine_from_list(b"news.test##.site-ad\n##.ad-banner\n##div[class*=\"Ads\"]\n");
        let page = e.cosmetic_stylesheet("https://news.test/a");
        assert!(page.contains(".site-ad{display:none!important}"), "{page}");
        assert!(page.contains("div[class*=\"Ads\"]{display:none!important}"), "{page}");
        assert!(!e.cosmetic_stylesheet("https://other.test/").contains(".site-ad"));
        assert!(e.cosmetic_stylesheet("chrome://settings/").is_empty());
        let generic = e.generic_stylesheet("https://news.test/a", "ad-banner x", "");
        assert!(generic.contains(".ad-banner{display:none!important}"), "{generic}");
        assert!(e.generic_stylesheet("https://news.test/a", "x", "y").is_empty());
    }

    #[test]
    fn bridge_checks_the_users_own_rules() {
        let r = check_custom_rules(b"||a.test^\n##.x\nb.test##+js(y)\n@@http\n", 5000, Vec::new());
        assert_eq!(r.status, CustomStatus::Ok);
        assert_eq!((r.network_rules, r.hide_rules, r.ignored_exceptions, r.dropped), (1, 1, 1, 1));
        assert_eq!(r.issue_count, 2);
        assert_eq!(
            r.issues.iter().map(|i| (i.line, i.reason)).collect::<Vec<_>>(),
            [(3, CustomReason::Scriptlet), (4, CustomReason::MatchesEveryAddress)]
        );
        assert_eq!(r.issues[0].rule, "b.test##+js(y)");
        assert_eq!(check_custom_rules(&vec![b'a'; 300 * 1024], 5000, Vec::new()).status, CustomStatus::TooLarge);
        assert_eq!(check_custom_rules("!\n".repeat(10_001).as_bytes(), 5000, Vec::new()).status, CustomStatus::TooManyLines);
        assert_eq!(check_custom_rules(b"\xff", 5000, Vec::new()).status, CustomStatus::NotText);
        assert_eq!(check_custom_rules(b"||a.test^\n", 0, Vec::new()).status, CustomStatus::Timeout);
    }

    #[test]
    fn the_users_own_hide_rules_build_where_a_downloaded_list_of_them_does_not() {
        let mut engine = new_empty_engine();
        let mut b = new_engine_builder();
        b.add_list(b"##.x\n", Vec::new());
        assert_eq!(build(&b, 5000, &mut engine).status, ListStatus::NoRules);
        let mut own = new_engine_builder();
        own.add_own_list(b"##.x\n", Vec::new());
        assert_eq!(build(&own, 5000, &mut engine).status, ListStatus::Ok);
        let mut html = new_engine_builder();
        html.add_own_list(b"<html>", Vec::new());
        assert_eq!(build(&html, 5000, &mut engine).status, ListStatus::LooksLikeHtml);
    }

    #[test]
    fn only_a_built_in_list_keeps_badfilter_and_public_suffix_exceptions() {
        let list = b"||ads.example^\n@@||cdn.co.uk^\n@@||co.uk^\n||ads.example^$badfilter\n";
        assert_eq!(exception_scope_names(list), ["cdn.co.uk", "co.uk"]);
        let suffixes = || vec!["co.uk".to_string()];
        assert_eq!(check_list(list, 5000, false, suffixes()).ignored_exceptions, 2);
        assert_eq!(check_list(list, 5000, true, suffixes()).ignored_exceptions, 0);
        assert_eq!(check_custom_rules(list, 5000, suffixes()).ignored_exceptions, 2);

        let blocked = |e: &Engine| {
            e.should_block("https://ads.example/", "ads.example", "news.co.uk", RequestType::Other, true)
        };
        let mut engine = new_empty_engine();
        let mut b = new_engine_builder();
        b.add_built_in_list(b"||ads.example^\n");
        b.add_list(list, suffixes());
        let r = build(&b, 5000, &mut engine);
        assert_eq!((r.status, r.ignored_exceptions), (ListStatus::Ok, 2));
        assert!(blocked(&engine));
        let mut b = new_engine_builder();
        b.add_built_in_list(list);
        assert_eq!(build(&b, 5000, &mut engine).ignored_exceptions, 0);
        assert!(!blocked(&engine));
    }

    #[test]
    fn bridge_checks_a_list() {
        let ok = check_list(b"! Title: T\n||a.test^\n", 5000, false, Vec::new());
        assert_eq!((ok.status, ok.network_rules, ok.title.as_str()), (ListStatus::Ok, 1, "T"));
        assert_eq!(check_list(b"<html>", 5000, false, Vec::new()).status, ListStatus::LooksLikeHtml);
        assert_eq!(check_list(b"! x\n", 5000, false, Vec::new()).status, ListStatus::NoRules);
        assert_eq!(check_list(b"||a.test^\n", 0, false, Vec::new()).status, ListStatus::Timeout);
    }

    #[test]
    fn builder_replaces_the_rules_only_when_every_list_is_good() {
        let mut engine = new_engine_from_list(b"||old.test^\n");
        let blocked = |e: &Engine, h: &str| {
            e.should_block(&format!("https://{h}/"), h, "p.test", RequestType::Other, true)
        };
        let mut b = new_engine_builder();
        b.add_list(b"||one.test^\n", Vec::new());
        b.add_list(b"||two.test^\n", Vec::new());
        assert_eq!(build(&b, 5000, &mut engine).status, ListStatus::Ok);
        assert!(blocked(&engine, "one.test") && blocked(&engine, "two.test") && !blocked(&engine, "old.test"));

        let mut bad = new_engine_builder();
        bad.add_list(b"||new.test^\n", Vec::new());
        bad.add_list(b"<html>", Vec::new());
        let report = build(&bad, 5000, &mut engine);
        assert_eq!((report.status, report.failed_index), (ListStatus::LooksLikeHtml, 1));
        assert!(blocked(&engine, "one.test") && !blocked(&engine, "new.test"));
    }

    #[test]
    fn a_custom_list_goes_into_both_engines_and_a_failure_keeps_both() {
        let first = |e: &Engine, host: &str| {
            e.should_block(&format!("https://{host}/a.js"), host, host, RequestType::Script, false)
        };
        let mut b = new_engine_builder();
        b.add_built_in_list(b"||built-in.test^\n");
        b.add_custom_list(b"||custom.test^\n@@http\n", Vec::new());
        b.add_list(b"||catalogue.test^\n", Vec::new());
        let mut all = new_empty_engine();
        let mut first_party = new_empty_engine();
        let r = b.build_pair_into(5000, 5000, &mut all, &mut first_party);
        assert_eq!((r.status, r.ignored_exceptions), (ListStatus::Ok, 1));
        for host in ["built-in.test", "custom.test", "catalogue.test"] {
            assert!(first(&all, host), "{host}");
        }
        assert!(first(&first_party, "custom.test"));
        assert!(!first(&first_party, "built-in.test"));
        assert!(!first(&first_party, "catalogue.test"));

        let mut bad = new_engine_builder();
        bad.add_custom_list(b"||new.test^\n", Vec::new());
        bad.add_list(b"<html>", Vec::new());
        let r = bad.build_pair_into(5000, 5000, &mut all, &mut first_party);
        assert_eq!((r.status, r.failed_index), (ListStatus::LooksLikeHtml, 1));
        assert!(first(&first_party, "custom.test") && !first(&first_party, "new.test"));
        assert!(first(&all, "catalogue.test") && !first(&all, "new.test"));
    }

    /// The broad exceptions of issue #64 and the public-suffix exceptions and
    /// `$badfilter` of issue #331, in a list the user added: the first-party
    /// engine ignores and counts them, as the main engine does.
    #[test]
    fn a_custom_list_cannot_switch_blocking_off_in_the_first_party_engine() {
        let bad = [
            "@@http", "@@|http", "@@.", "@@/./", "@@||*", "@@*$script", "@@", "@@$image", "@@*", "@@^",
            "@@||com^", "@@||co.uk^", "@@*$domain=com", "@@||*.co.uk^", "||ads.example^$badfilter",
        ];
        let mut list = String::from("||ads.example^\n||ads.example.com^\n||ads.example.co.uk^\n");
        for line in bad {
            list.push_str(line);
            list.push('\n');
        }
        let mut b = new_engine_builder();
        b.add_custom_list(list.as_bytes(), vec!["co.uk".to_string()]);
        let mut all = new_empty_engine();
        let mut first_party = new_empty_engine();
        let r = b.build_pair_into(5000, 5000, &mut all, &mut first_party);
        assert_eq!((r.status, r.ignored_exceptions), (ListStatus::Ok, count(bad.len())));
        for host in ["ads.example", "ads.example.com", "ads.example.co.uk"] {
            for (source, third) in [(host, false), ("news.co.uk", true)] {
                for kind in [RequestType::Script, RequestType::Image] {
                    let url = format!("https://{host}/a.js");
                    assert!(first_party.should_block(&url, host, source, kind, third), "{host} from {source}");
                    assert!(all.should_block(&url, host, source, kind, third), "{host} from {source}");
                }
            }
        }
    }
}
