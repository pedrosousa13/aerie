// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

use super::*;
use crate::{RequestInfo, RequestKind};
use std::time::Duration;

const BUDGET: Duration = Duration::from_secs(5);

const GOOD: &str = "\
[Adblock Plus 2.0]
! Title: Fixture list
! Version: 1
||custom-ads.test^
||tracker.test^$third-party
@@||tracker.test/ok.js
##.banner
";

#[test]
fn a_good_list_reports_its_rules_and_title() {
    let check = check_list(GOOD.as_bytes(), BUDGET, ListOrigin::BuiltIn).unwrap();
    assert_eq!(check.network_rules, 3);
    assert_eq!(check.title.as_deref(), Some("Fixture list"));
}

#[test]
fn a_list_with_no_network_rule_is_refused() {
    assert_eq!(
        check_list(b"! only comments\n! nothing else\n", BUDGET, ListOrigin::BuiltIn),
        Err(ListError::NoRules)
    );
    assert_eq!(check_list(b"", BUDGET, ListOrigin::BuiltIn), Err(ListError::NoRules));
    assert_eq!(
        check_list(b"##.cosmetic-only\n", BUDGET, ListOrigin::BuiltIn),
        Err(ListError::NoRules)
    );
}

#[test]
fn an_html_error_page_is_refused() {
    let page =
        b"<!DOCTYPE html>\n<html><body>404 Not Found</body></html>\n||looks-like-a-rule.test^\n";
    assert_eq!(check_list(page, BUDGET, ListOrigin::BuiltIn), Err(ListError::LooksLikeHtml));
    assert_eq!(
        check_list(b"  \n\n<html>\n||a.test^\n", BUDGET, ListOrigin::BuiltIn),
        Err(ListError::LooksLikeHtml)
    );
}

#[test]
fn binary_and_non_utf8_input_is_refused() {
    assert_eq!(
        check_list(b"||a.test^\n\0\n", BUDGET, ListOrigin::BuiltIn),
        Err(ListError::NotText)
    );
    assert_eq!(
        check_list(&[0xff, 0xfe, 0x7c, 0x7c], BUDGET, ListOrigin::BuiltIn),
        Err(ListError::NotText)
    );
    assert_eq!(
        check_list(&[0x1f, 0x8b, 0x08, 0x00, 0x00], BUDGET, ListOrigin::BuiltIn),
        Err(ListError::NotText)
    );
}

#[test]
fn an_oversize_list_is_refused_before_it_is_read() {
    let huge = vec![b'a'; MAX_LIST_BYTES + 1];
    assert_eq!(check_list(&huge, BUDGET, ListOrigin::BuiltIn), Err(ListError::TooLarge));
}

#[test]
fn a_spent_budget_times_the_parse_out() {
    let mut text = String::new();
    for i in 0..5000 {
        text.push_str(&format!("||host{i}.test^\n"));
    }
    assert_eq!(
        check_list(text.as_bytes(), Duration::ZERO, ListOrigin::BuiltIn),
        Err(ListError::Timeout)
    );
    assert!(check_list(text.as_bytes(), BUDGET, ListOrigin::BuiltIn).is_ok());
}

#[test]
fn over_long_lines_and_match_all_exceptions_do_not_count() {
    let mut text = String::from("||real.test^\n@@*\n@@$image\n");
    text.push_str(&"a".repeat(MAX_LINE_BYTES + 1));
    text.push('\n');
    assert_eq!(
        check_list(text.as_bytes(), BUDGET, ListOrigin::BuiltIn).unwrap().network_rules,
        1
    );
}

#[test]
fn building_from_checked_lists_blocks_what_each_list_says() {
    let a = "||one.test^\n";
    let b = "||two.test^\n";
    let (engine, checks) =
        FilterEngine::from_checked_lists([a.as_bytes(), b.as_bytes()], BUDGET).unwrap();
    assert_eq!(checks.len(), 2);
    for host in ["one.test", "two.test"] {
        let url = format!("https://{host}/x.js");
        let req = RequestInfo {
            url: &url,
            hostname: host,
            source_hostname: "page.test",
            kind: RequestKind::Script,
            third_party: true,
        };
        assert!(engine.should_block(&req), "{host}");
    }
}

#[test]
fn one_bad_list_stops_the_build_and_names_the_list() {
    let err = FilterEngine::from_checked_lists(
        [&b"||ok.test^\n"[..], &b"<html>"[..], &b"||ok2.test^\n"[..]],
        BUDGET,
    )
    .err()
    .unwrap();
    assert_eq!(err, (1, ListError::LooksLikeHtml));
}

#[test]
fn the_budget_is_shared_by_all_lists() {
    let err = FilterEngine::from_checked_lists([&b"||ok.test^\n"[..]], Duration::ZERO)
        .err()
        .unwrap();
    assert_eq!(err, (0, ListError::Timeout));
}

#[test]
fn a_list_with_a_broad_exception_passes_with_a_warning_count() {
    let list = "||real.test^\n@@http\n@@|http\n@@||real.test/ok\n";
    let check = check_list(list.as_bytes(), BUDGET, ListOrigin::BuiltIn).unwrap();
    assert_eq!(check.network_rules, 2);
    assert_eq!(check.ignored_exceptions, 2);
    assert_eq!(
        check_list(GOOD.as_bytes(), BUDGET, ListOrigin::BuiltIn)
            .unwrap()
            .ignored_exceptions,
        0
    );
}

#[test]
fn a_list_of_only_broad_exceptions_fails_the_check() {
    for bad in [
        "@@http",
        "@@|http",
        "@@.",
        "@@://",
        "@@/./",
        "@@||*",
        "@@*$third-party",
    ] {
        let list = format!("! Title: bad\n{bad}\n");
        assert_eq!(
            check_list(list.as_bytes(), BUDGET, ListOrigin::BuiltIn),
            Err(ListError::NoRules),
            "{bad}"
        );
        assert!(
            FilterEngine::from_checked_lists([list.as_bytes()], BUDGET).is_err(),
            "{bad}"
        );
    }
}

#[test]
fn a_domain_scoped_empty_pattern_exception_is_kept_and_an_unscoped_one_is_counted() {
    let scoped = "||real.test^\n@@$generichide,domain=a.example\n";
    let check = check_list(scoped.as_bytes(), BUDGET, ListOrigin::BuiltIn).unwrap();
    assert_eq!(check.ignored_exceptions, 0);
    let unscoped = "||real.test^\n@@$generichide\n";
    let check = check_list(unscoped.as_bytes(), BUDGET, ListOrigin::BuiltIn).unwrap();
    assert_eq!(check.ignored_exceptions, 1);
}

// ---- A rebuild that runs out of time (issue #333) ----

/// A clock that moves on one millisecond each time it is read, so a list's
/// time is its number of lines, not the speed of the machine.
fn ticking_clock() -> impl Fn() -> Instant {
    let start = Instant::now();
    let ticks = std::cell::Cell::new(0u64);
    move || {
        ticks.set(ticks.get() + 1);
        start + Duration::from_millis(ticks.get())
    }
}

fn rules(prefix: &str, count: usize) -> String {
    (0..count).map(|i| format!("||{prefix}{i}.test^\n")).collect()
}

fn input(bytes: &[u8]) -> ListInput<'_> {
    ListInput { bytes, own: false, origin: ListOrigin::BuiltIn }
}

fn build_on(
    lists: &[&str],
    budget_ms: u64,
    list_budget_ms: u64,
) -> Result<(), (usize, ListError)> {
    let clock = ticking_clock();
    checked_texts_on(
        lists.iter().map(|l| input(l.as_bytes())),
        Duration::from_millis(budget_ms),
        Duration::from_millis(list_budget_ms),
        Duration::from_secs(60),
        &clock,
    )
    .map(|_| ())
}

#[test]
fn a_good_list_after_a_slow_one_is_not_blamed_for_the_shared_budget() {
    // A list of n rules reads the clock about n times to check (and n times
    // to sanitize, which the shared time does not count). The slow list's
    // check ends near tick 81, within its own 90; the good list starts with
    // about 19 of the shared 100 left and needs 21.
    let slow = rules("slow", 80);
    let good = rules("good", 20);
    assert_eq!(build_on(&[&slow, &good], 100, 90), Err((1, ListError::SharedTimeout)));
}

#[test]
fn a_list_too_slow_on_its_own_is_a_timeout_of_that_list() {
    let fast = rules("fast", 2);
    let slow = rules("slow", 100);
    // Far from the shared budget, past the list's own.
    assert_eq!(build_on(&[&fast, &slow], 10_000, 50), Err((1, ListError::Timeout)));
}

#[test]
fn the_first_list_that_spends_the_whole_shared_budget_is_too_slow_alone() {
    // Its own time is all the time spent, so it is to blame.
    let slow = rules("slow", 100);
    assert_eq!(build_on(&[&slow], 50, 10_000), Err((0, ListError::Timeout)));
}

#[test]
fn lists_within_their_budgets_build() {
    let a = rules("a", 10);
    let b = rules("b", 10);
    assert_eq!(build_on(&[&a, &b], 10_000, 10_000), Ok(()));
}

#[test]
fn with_a_shared_budget_of_each_lists_budget_times_the_lists_no_list_is_blamed_for_it() {
    // The retry of a rebuild that ran out of the shared time (issue #333):
    // two lists that each take just under their own budget, then a good one,
    // all build. The sanitize steps do not count against the shared time.
    let list_budget_ms = 100;
    let slow_a = rules("a", 90);
    let slow_b = rules("b", 90);
    let good = rules("good", 5);
    let lists = [slow_a.as_str(), slow_b.as_str(), good.as_str()];
    assert_eq!(build_on(&lists, list_budget_ms * 3, list_budget_ms), Ok(()));
    // Each of the slow lists is within its own budget.
    assert_eq!(build_on(&[&slow_a], 10_000, list_budget_ms), Ok(()));
}
