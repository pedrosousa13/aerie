// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

use super::*;

const LIST: &str = "\
! Title: test list
||ads.example^$script
||tracker.example^
||img-only.example^$image
@@||tracker.example/allowed/
||everything.example^$important
@@||everything.example^
/banner-[0-9]+\\.gif/
||third.example^$third-party
";

fn engine() -> FilterEngine {
    FilterEngine::from_lists([LIST.as_bytes()]).unwrap()
}

fn req<'a>(
    url: &'a str,
    host: &'a str,
    source: &'a str,
    kind: RequestKind,
    third: bool,
) -> RequestInfo<'a> {
    RequestInfo {
        url,
        hostname: host,
        source_hostname: source,
        kind,
        third_party: third,
    }
}

#[test]
fn blocks_listed_url_with_matching_type() {
    let e = engine();
    assert!(e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn type_option_is_respected() {
    let e = engine();
    // `||ads.example^$script` does not cover images.
    assert!(!e.should_block(&req(
        "https://ads.example/a.png",
        "ads.example",
        "news.test",
        RequestKind::Image,
        true
    )));
    assert!(e.should_block(&req(
        "https://img-only.example/a.png",
        "img-only.example",
        "news.test",
        RequestKind::Image,
        true
    )));
    assert!(!e.should_block(&req(
        "https://img-only.example/a.js",
        "img-only.example",
        "news.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn first_party_content_is_allowed() {
    let e = engine();
    assert!(!e.should_block(&req(
        "https://news.test/app.js",
        "news.test",
        "news.test",
        RequestKind::Script,
        false
    )));
}

#[test]
fn third_party_option_uses_the_flag_the_caller_gives() {
    let e = engine();
    let url = "https://third.example/x";
    assert!(e.should_block(&req(
        url,
        "third.example",
        "news.test",
        RequestKind::Script,
        true
    )));
    assert!(!e.should_block(&req(
        url,
        "third.example",
        "third.example",
        RequestKind::Script,
        false
    )));
}

#[test]
fn exception_rules_win() {
    let e = engine();
    assert!(e.should_block(&req(
        "https://tracker.example/t.gif",
        "tracker.example",
        "news.test",
        RequestKind::Image,
        true
    )));
    assert!(!e.should_block(&req(
        "https://tracker.example/allowed/t.gif",
        "tracker.example",
        "news.test",
        RequestKind::Image,
        true
    )));
}

#[test]
fn important_beats_exception() {
    let e = engine();
    assert!(e.should_block(&req(
        "https://everything.example/x",
        "everything.example",
        "news.test",
        RequestKind::Other,
        true
    )));
}

#[test]
fn regex_rules_work() {
    let e = engine();
    assert!(e.should_block(&req(
        "https://cdn.test/banner-42.gif",
        "cdn.test",
        "news.test",
        RequestKind::Image,
        true
    )));
    assert!(!e.should_block(&req(
        "https://cdn.test/banner-x.gif",
        "cdn.test",
        "news.test",
        RequestKind::Image,
        true
    )));
}

#[test]
fn empty_engine_blocks_nothing() {
    let e = FilterEngine::empty();
    assert!(!e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn empty_url_or_host_is_not_blocked_and_does_not_panic() {
    let e = engine();
    assert!(!e.should_block(&req("", "", "", RequestKind::Other, false)));
    assert!(!e.should_block(&req(
        "https://ads.example/a.js",
        "",
        "",
        RequestKind::Script,
        true
    )));
}

#[test]
fn odd_urls_do_not_panic() {
    let e = engine();
    for url in [
        "data:text/plain,hi",
        "blob:https://a.test/uuid",
        "javascript:void(0)",
        ":",
        "\u{1F600}:x",
        "https://\u{FFFD}/",
    ] {
        let _ = e.should_block(&req(url, "x.test", "y.test", RequestKind::Other, true));
    }
}

#[test]
fn serialize_round_trip_keeps_behaviour() {
    let bytes = engine().serialize();
    assert!(!bytes.is_empty());
    let mut loaded = FilterEngine::empty();
    loaded.load_serialized(&bytes).unwrap();
    assert!(loaded.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true
    )));
    assert!(!loaded.should_block(&req(
        "https://news.test/app.js",
        "news.test",
        "news.test",
        RequestKind::Script,
        false
    )));
}

#[test]
fn bad_serialized_engine_is_an_error_and_keeps_the_old_engine() {
    let mut e = engine();
    for bad in [&b""[..], b"garbage", &[0u8; 64][..], &[0xffu8; 4096][..]] {
        assert_eq!(e.load_serialized(bad), Err(LoadError::BadEngine));
    }
    // A truncated real engine fails the checksum.
    let good = engine().serialize();
    assert_eq!(
        e.load_serialized(&good[..good.len() / 2]),
        Err(LoadError::BadEngine)
    );
    // A flipped byte fails too.
    let mut flipped = good.clone();
    let mid = flipped.len() / 2;
    flipped[mid] ^= 0x55;
    assert_eq!(e.load_serialized(&flipped), Err(LoadError::BadEngine));
    // The engine that was there before still works.
    assert!(e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn oversize_inputs_are_refused() {
    let huge = vec![b'a'; MAX_LIST_BYTES + 1];
    assert_eq!(
        FilterEngine::from_lists([&huge[..]]).err(),
        Some(LoadError::TooLarge)
    );
    let mut e = FilterEngine::empty();
    let huge = vec![0u8; MAX_SERIALIZED_BYTES + 1];
    assert_eq!(e.load_serialized(&huge), Err(LoadError::TooLarge));
}

// Malformed lists: the engine must build, never panic, and still honour the
// good lines around the bad ones.

#[test]
fn malformed_lines_are_skipped_and_good_rules_survive() {
    let list = "\
||ads.example^$script
$$$$
||
@@
||x^$unknownoption=1,script
/(((((/
/[/
||bad.example^$domain=
||tracker.example^
";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "n.test",
        RequestKind::Script,
        true
    )));
    assert!(e.should_block(&req(
        "https://tracker.example/x",
        "tracker.example",
        "n.test",
        RequestKind::Other,
        true
    )));
}

#[test]
fn binary_garbage_list_does_not_panic() {
    let mut garbage = Vec::new();
    let mut x: u32 = 0x1234_5678;
    for _ in 0..200_000 {
        x = x.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        garbage.push((x >> 24) as u8);
    }
    let e = FilterEngine::from_lists([&garbage[..]]).unwrap();
    let _ = e.should_block(&req(
        "https://a.test/x",
        "a.test",
        "b.test",
        RequestKind::Other,
        true,
    ));
}

#[test]
fn invalid_utf8_nul_and_crlf_are_handled() {
    let mut list = b"||ads.example^$script\r\n".to_vec();
    list.extend_from_slice(&[0xff, 0xfe, 0x00, b'\n']);
    list.extend_from_slice(b"||tracker.example^\r\n");
    let e = FilterEngine::from_lists([&list[..]]).unwrap();
    assert!(e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "n.test",
        RequestKind::Script,
        true
    )));
    assert!(e.should_block(&req(
        "https://tracker.example/x",
        "tracker.example",
        "n.test",
        RequestKind::Other,
        true
    )));
}

#[test]
fn overlong_lines_are_dropped_not_parsed() {
    let mut list = String::from("||ads.example^$script\n");
    list.push_str("||");
    list.push_str(&"a".repeat(MAX_LINE_BYTES + 1));
    list.push_str("^\n/");
    list.push_str(&"(a|b)*".repeat(MAX_LINE_BYTES));
    list.push_str("/\n||tracker.example^\n");
    assert!(sanitize_list(list.as_bytes()).len() < 100);
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "n.test",
        RequestKind::Script,
        true
    )));
    assert!(e.should_block(&req(
        "https://tracker.example/x",
        "tracker.example",
        "n.test",
        RequestKind::Other,
        true
    )));
}

#[test]
fn regex_bomb_rule_does_not_hang_matching() {
    // Nested quantifiers: catastrophic in a backtracking engine. The regex
    // crate is linear time, so this must return promptly.
    let list = "/^(a+)+$/\n/(x+x+)+y/\n";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    let url = format!("https://a.test/{}", "a".repeat(5000));
    let _ = e.should_block(&req(&url, "a.test", "b.test", RequestKind::Other, true));
}

#[test]
fn a_huge_number_of_rules_builds() {
    let mut list = String::new();
    for i in 0..50_000 {
        list.push_str(&format!("||host{i}.example^$script\n"));
    }
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(e.should_block(&req(
        "https://host49999.example/a.js",
        "host49999.example",
        "n.test",
        RequestKind::Script,
        true
    )));
    assert!(!e.should_block(&req(
        "https://host50000.example/a.js",
        "host50000.example",
        "n.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn multiple_lists_combine() {
    let a = b"||one.example^\n";
    let b = b"||two.example^\n";
    let e = FilterEngine::from_lists([&a[..], &b[..]]).unwrap();
    assert!(e.should_block(&req(
        "https://one.example/",
        "one.example",
        "n.test",
        RequestKind::Other,
        true
    )));
    assert!(e.should_block(&req(
        "https://two.example/",
        "two.example",
        "n.test",
        RequestKind::Other,
        true
    )));
}

#[test]
fn request_kind_names_match_the_filter_syntax() {
    use RequestKind::*;
    let names: Vec<_> = [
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
    ]
    .iter()
    .map(|k| k.as_filter_type())
    .collect();
    assert_eq!(
        names,
        [
            "other",
            "document",
            "subdocument",
            "script",
            "stylesheet",
            "image",
            "font",
            "media",
            "xmlhttprequest",
            "ping",
            "websocket",
            "object"
        ]
    );
}

#[test]
fn a_match_all_exception_line_cannot_switch_blocking_off() {
    for bad in ["@@", "@@$image", "@@*", "@@||", "@@|$script", "@@^"] {
        let list = format!("||ads.example^$script\n{bad}\n");
        let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
        assert!(
            e.should_block(&req(
                "https://ads.example/a.js",
                "ads.example",
                "n.test",
                RequestKind::Script,
                true
            )),
            "{bad:?} switched blocking off"
        );
    }
    // A real exception is untouched.
    let list = "||ads.example^\n@@||ads.example/ok$script\n";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(!e.should_block(&req(
        "https://ads.example/ok",
        "ads.example",
        "n.test",
        RequestKind::Script,
        true
    )));
}

/// Exception rules that match every address without being one of the
/// five empty forms (issue #64).
const BROAD_EXCEPTIONS: [&str; 14] = [
    "@@http",
    "@@|http",
    "@@.",
    "@@/./",
    "@@://",
    "@@||*",
    "@@|https://",
    "@@/",
    "@@*$third-party",
    "@@*$script",
    "@@||*$domain=~never.test",
    "@@$~third-party",
    "@@e",
    "@@/.*/$image",
];

#[test]
fn a_broad_exception_rule_cannot_switch_blocking_off() {
    for bad in BROAD_EXCEPTIONS {
        let list = format!("||ads.example^\n{bad}\n");
        let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
        for kind in [RequestKind::Script, RequestKind::Image] {
            for third in [true, false] {
                assert!(
                    e.should_block(&req(
                        "https://ads.example/a.js",
                        "ads.example",
                        "news.test",
                        kind,
                        third
                    )),
                    "{bad:?} switched blocking off ({kind:?}, third_party={third})"
                );
            }
        }
    }
}

#[test]
fn narrow_exception_rules_still_work() {
    let list = "\
||ads.example^
@@||ads.example/ok$script
@@/safe-path/$domain=news.test
@@|https://ads.example/exact.js|
@@||ads.example^$domain=partner.test|~bad.partner.test
@@.js$domain=news.test
";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(!e.should_block(&req(
        "https://ads.example/ok",
        "ads.example",
        "x.test",
        RequestKind::Script,
        true
    )));
    assert!(!e.should_block(&req(
        "https://ads.example/safe-path/a",
        "ads.example",
        "news.test",
        RequestKind::Image,
        true
    )));
    assert!(e.should_block(&req(
        "https://ads.example/safe-path/a",
        "ads.example",
        "other.test",
        RequestKind::Image,
        true
    )));
    assert!(!e.should_block(&req(
        "https://ads.example/exact.js",
        "ads.example",
        "x.test",
        RequestKind::Script,
        true
    )));
    assert!(!e.should_block(&req(
        "https://ads.example/a",
        "ads.example",
        "partner.test",
        RequestKind::Image,
        true
    )));
    assert!(e.should_block(&req(
        "https://ads.example/a",
        "ads.example",
        "x.test",
        RequestKind::Image,
        true
    )));
    assert!(!e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn websocket_only_match_all_exceptions_are_ignored() {
    for bad in [
        "@@|ws",
        "@@|wss",
        "@@|ws://",
        "@@|wss://",
        "@@ws",
        "@@wss://",
    ] {
        let report = sanitize_list_report(format!("||ads.example^\n{bad}\n").as_bytes());
        assert_eq!(report.ignored_exceptions, [bad], "{bad}");
    }
    let list = "||ads.example^\n@@|ws\n";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(e.should_block(&req(
        "wss://ads.example/s",
        "ads.example",
        "news.test",
        RequestKind::Websocket,
        true
    )));
}

#[test]
fn ignored_exceptions_are_reported_for_logging() {
    let list = "||ads.example^\n@@http\n@@||ads.example/ok\n@@.\n";
    let report = sanitize_list_report(list.as_bytes());
    assert_eq!(report.ignored_exceptions, ["@@http", "@@."]);
    assert!(report.text.contains("@@||ads.example/ok"));
    assert!(!report.text.contains("@@http"));
}

// ---- Exceptions for a whole public suffix, and `$badfilter` (issue #331) ----

/// What the browser's registry says for the names in these tests. The core
/// also treats every name with no dot as a public suffix.
fn suffixes() -> PublicSuffixes {
    PublicSuffixes::from_iter(["co.uk"])
}

/// A list Aerie does not ship, through the download check and the rebuild:
/// how many rules the check ignored, which lines the rebuild left out, and the
/// engine built from what the rebuild kept.
fn downloaded(list: &str) -> (usize, Vec<String>, FilterEngine) {
    let suffixes = suffixes();
    let origin = ListOrigin::Downloaded(&suffixes);
    let deadline = std::time::Instant::now() + std::time::Duration::from_secs(5);
    let check = lists::check_list_with(list.as_bytes(), deadline, true, MAX_LINE_BYTES, origin)
        .unwrap();
    let report = sanitize_list_report_until(list.as_bytes(), MAX_LINE_BYTES, deadline, origin);
    let engine = FilterEngine::from_lists([report.text.as_bytes()]).unwrap();
    (check.ignored_exceptions, report.ignored_exceptions, engine)
}

/// Blocked on a `.com` and a `.co.uk` page, as a third party, for a script and
/// an image.
fn blocked_everywhere(e: &FilterEngine, url: &str, host: &str) -> bool {
    ["news.com", "www.bbc.co.uk"].iter().all(|source| {
        [RequestKind::Script, RequestKind::Image]
            .iter()
            .all(|kind| e.should_block(&req(url, host, source, *kind, true)))
    })
}

#[test]
fn a_downloaded_exception_for_a_whole_public_suffix_is_ignored_and_counted() {
    let list_for = |bad: &str| {
        format!("||ads.example^\n||ads.example.com^\n||ads.example.co.uk^\n{bad}\n")
    };
    for bad in [
        "@@||com^",
        "@@||co.uk^",
        "@@$domain=com|net|org",
        "@@*$domain=com",
        "@@|$domain=com",
        "@@$script,domain=com",
        "@@$domain=uk",
        "@@||*.com^",
        "@@||.com^",
        "@@||*.co.uk^",
        "@@||.co.uk^",
        "@@||*com^",
    ] {
        let (ignored, reported, e) = downloaded(&list_for(bad));
        assert_eq!(ignored, 1, "{bad}: check count");
        assert_eq!(reported, [bad], "{bad}: rebuild report");
        for (url, host) in [
            ("https://ads.example/a.js", "ads.example"),
            ("https://ads.example.com/a.js", "ads.example.com"),
            ("https://ads.example.co.uk/a.js", "ads.example.co.uk"),
        ] {
            assert!(blocked_everywhere(&e, url, host), "{bad} unblocked {host}");
        }
    }
}

#[test]
fn scoped_exceptions_in_a_downloaded_list_are_still_honoured() {
    let list = "\
||ads.example^
||cdn.example.com^
||ads1.example.com^
||cdn-1.example.net^
@@||cdn.example.com^
@@||ads.example^$domain=news.example.com
@@||ads*.example.com^
@@||cdn-*.example.net^
@@$domain=shop.example.org
";
    let (ignored, reported, e) = downloaded(list);
    assert_eq!(ignored, 0);
    assert!(reported.is_empty(), "{reported:?}");
    let blocked = |url, host, source| e.should_block(&req(url, host, source, RequestKind::Script, true));
    assert!(!blocked("https://cdn.example.com/a.js", "cdn.example.com", "news.com"));
    assert!(!blocked("https://ads.example/a.js", "ads.example", "news.example.com"));
    assert!(!blocked("https://ads.example/a.js", "ads.example", "www.news.example.com"));
    assert!(blocked("https://ads.example/a.js", "ads.example", "news.com"));
    assert!(blocked("https://ads.example/a.js", "ads.example", "other.example.com"));
    assert!(!blocked("https://ads1.example.com/a.js", "ads1.example.com", "news.com"));
    assert!(!blocked("https://cdn-1.example.net/a.js", "cdn-1.example.net", "news.com"));
    assert!(!blocked("https://ads.example/a.js", "ads.example", "shop.example.org"));
}

#[test]
fn a_public_suffix_domain_after_an_option_with_a_slash_is_still_ignored_in_a_downloaded_list() {
    for bad in [
        "@@||x.example^$removeparam=/a/,domain=com",
        "@@||x.example^$csp=default-src https://x,domain=com",
        "@@||x.example^$removeparam=/a/,domain=co.uk",
    ] {
        let list = format!("||ads.example^\n{bad}\n");
        let (ignored, reported, _) = downloaded(&list);
        assert_eq!(ignored, 1, "{bad}: check count");
        assert_eq!(reported, [bad], "{bad}: rebuild report");
    }
}

#[test]
fn a_built_in_list_keeps_its_exceptions_for_a_public_suffix() {
    let list = "||ads.example.com^\n@@||com^\n";
    let deadline = std::time::Instant::now() + std::time::Duration::from_secs(5);
    let check = lists::check_list_with(list.as_bytes(), deadline, true, MAX_LINE_BYTES, ListOrigin::BuiltIn)
        .unwrap();
    assert_eq!(check.ignored_exceptions, 0);
    let report = sanitize_list_report_until(list.as_bytes(), MAX_LINE_BYTES, deadline, ListOrigin::BuiltIn);
    assert!(report.ignored_exceptions.is_empty());
    let e = FilterEngine::from_lists([report.text.as_bytes()]).unwrap();
    assert!(!blocked_everywhere(&e, "https://ads.example.com/a.js", "ads.example.com"));
}

const LIST_A: &str = "||ads.example^\n||tracker.test^$third-party\n";
const LIST_B: &str = "||b-own-rule.example^\n||ads.example^$badfilter\n||tracker.test^$third-party,badfilter\n";

/// List A built in, and list B as given, through the rebuild.
fn built_in_a_with(b: ListInput<'_>) -> (FilterEngine, Vec<ListCheck>) {
    let a = ListInput {
        bytes: LIST_A.as_bytes(),
        own: false,
        origin: ListOrigin::BuiltIn,
    };
    FilterEngine::from_checked_lists_with([a, b], std::time::Duration::from_secs(5)).unwrap()
}

fn a_blocks(e: &FilterEngine) -> [bool; 2] {
    [
        e.should_block(&req("https://ads.example/x.js", "ads.example", "news.com", RequestKind::Script, true)),
        e.should_block(&req("https://tracker.test/p", "tracker.test", "news.com", RequestKind::Image, true)),
    ]
}

#[test]
fn badfilter_in_a_downloaded_list_cannot_cancel_a_built_in_lists_rules() {
    let suffixes = suffixes();
    // A catalogue list or a list the user added, then the user's own rules.
    for own in [false, true] {
        let b = ListInput {
            bytes: LIST_B.as_bytes(),
            own,
            origin: ListOrigin::Downloaded(&suffixes),
        };
        let (e, checks) = built_in_a_with(b);
        assert_eq!(a_blocks(&e), [true, true], "own={own}");
        assert_eq!(checks[1].ignored_exceptions, 2, "own={own}");
        let report = sanitize_list_report_until(
            LIST_B.as_bytes(),
            MAX_LINE_BYTES,
            std::time::Instant::now() + std::time::Duration::from_secs(5),
            ListOrigin::Downloaded(&suffixes),
        );
        assert_eq!(report.ignored_exceptions.len(), 2);
        assert!(!report.text.contains("badfilter"), "{}", report.text);
    }
}

#[test]
fn badfilter_after_an_option_with_a_slash_is_still_ignored_in_a_downloaded_list() {
    for bad in [
        "||ads.example^$removeparam=/^utm_/,badfilter",
        "||ads.example^$csp=script-src https://cdn.example,badfilter",
    ] {
        let list = format!("||ads.example^\n{bad}\n");
        let (ignored, reported, _) = downloaded(&list);
        assert_eq!(ignored, 1, "{bad}: check count");
        assert_eq!(reported, [bad], "{bad}: rebuild report");
    }
}

#[test]
fn badfilter_in_a_built_in_list_still_cancels_its_target() {
    let b = ListInput {
        bytes: LIST_B.as_bytes(),
        own: false,
        origin: ListOrigin::BuiltIn,
    };
    let (e, checks) = built_in_a_with(b);
    assert_eq!(a_blocks(&e), [false, false]);
    assert_eq!(checks[1].ignored_exceptions, 0);
}

#[test]
fn exception_scope_names_lists_the_names_the_browser_must_look_up() {
    let list = "\
||ads.example^$domain=skip.example
@@||co.uk^
@@||cdn.Example.com^$script
@@$domain=News.example.org|~not.example|com|google.*
@@||ads.*.example^
@@||ads.example^$from=a.example
@@||*.Wild.example.net^
@@||.dot.example.net^
";
    let names: Vec<String> = exception_scope_names(list.as_bytes()).into_iter().collect();
    assert_eq!(
        names,
        [
            "a.example",
            "ads.example",
            "cdn.example.com",
            "co.uk",
            "dot.example.net",
            "news.example.org",
            "wild.example.net",
        ]
    );
}

#[test]
fn object_type_rules_apply_to_object_requests_only() {
    let e = FilterEngine::from_lists([&b"||plugin.example^$object\n"[..]]).unwrap();
    assert!(e.should_block(&req(
        "https://plugin.example/x.swf",
        "plugin.example",
        "n.test",
        RequestKind::Object,
        true
    )));
    assert!(!e.should_block(&req(
        "https://plugin.example/x.swf",
        "plugin.example",
        "n.test",
        RequestKind::Other,
        true
    )));
    assert!(!e.should_block(&req(
        "https://plugin.example/x.js",
        "plugin.example",
        "n.test",
        RequestKind::Script,
        true
    )));
}

// ---- Cosmetic filtering (issue #9) ----

const COSMETIC_LIST: &str = "\
! Title: cosmetic test list
##.ad-banner
###ad-slot
##.promo > .sponsored
##div[class*=\"Ads\"]
news.test##.news-only
other.test##.other-only
##.keep-me
news.test#@#.keep-me
##.always-except
#@#.always-except
||ads.example^
@@||nogeneric.test^$generichide
";

fn cosmetic_engine() -> FilterEngine {
    FilterEngine::from_lists([COSMETIC_LIST.as_bytes()]).unwrap()
}

fn lines(css: &str) -> Vec<&str> {
    css.lines().collect()
}

#[test]
fn page_stylesheet_has_domain_specific_and_complex_generic_hides() {
    let css = cosmetic_engine().cosmetic_stylesheet("https://news.test/article");
    let l = lines(&css);
    assert!(l.contains(&".news-only{display:none!important}"), "{css}");
    assert!(
        l.contains(&"div[class*=\"Ads\"]{display:none!important}"),
        "{css}"
    );
}

#[test]
fn domain_specific_rules_do_not_leak_to_other_sites() {
    let css = cosmetic_engine().cosmetic_stylesheet("https://news.test/");
    assert!(!css.contains(".other-only"), "{css}");
    let css = cosmetic_engine().cosmetic_stylesheet("https://elsewhere.test/");
    assert!(!css.contains(".news-only"), "{css}");
}

#[test]
fn exception_rules_remove_a_hide() {
    let e = cosmetic_engine();
    let generic = e.generic_stylesheet("https://news.test/", "keep-me ad-banner", "");
    assert!(
        generic.contains(".ad-banner{display:none!important}"),
        "{generic}"
    );
    assert!(
        !generic.contains(".keep-me"),
        "exception on news.test: {generic}"
    );
    let other = e.generic_stylesheet("https://elsewhere.test/", "keep-me", "");
    assert!(
        other.contains(".keep-me{display:none!important}"),
        "{other}"
    );
}

#[test]
fn generic_hides_apply_to_classes_and_ids_on_the_page() {
    let e = cosmetic_engine();
    let css = e.generic_stylesheet("https://news.test/", "ad-banner plain", "ad-slot content");
    assert!(css.contains(".ad-banner{display:none!important}"), "{css}");
    assert!(css.contains("#ad-slot{display:none!important}"), "{css}");
    // A rule that starts with a class is keyed by that class.
    let complex = e.generic_stylesheet("https://news.test/", "promo", "");
    assert!(
        complex.contains(".promo > .sponsored{display:none!important}"),
        "{complex}"
    );
    assert!(!css.contains("plain"), "{css}");
    assert!(!css.contains("content"), "{css}");
}

#[test]
fn generic_hides_need_a_matching_class_or_id() {
    let css =
        cosmetic_engine().generic_stylesheet("https://news.test/", "something-else", "other-id");
    assert!(css.is_empty(), "{css}");
}

#[test]
fn generichide_exception_switches_generic_hides_off_for_the_site() {
    let e = cosmetic_engine();
    let page = e.cosmetic_stylesheet("https://nogeneric.test/");
    assert!(!page.contains("div[class*"), "{page}");
    let generic = e.generic_stylesheet("https://nogeneric.test/", "ad-banner", "ad-slot");
    assert!(generic.is_empty(), "{generic}");
}

#[test]
fn first_party_content_selectors_are_not_hidden() {
    let e = cosmetic_engine();
    let css = format!(
        "{}{}",
        e.cosmetic_stylesheet("https://news.test/"),
        e.generic_stylesheet("https://news.test/", "article headline", "content main")
    );
    assert!(
        !css.contains("article") && !css.contains("headline") && !css.contains("#main"),
        "{css}"
    );
}

#[test]
fn stylesheet_survives_serialization() {
    let mut fresh = FilterEngine::empty();
    fresh
        .load_serialized(&cosmetic_engine().serialize())
        .unwrap();
    assert!(
        fresh
            .cosmetic_stylesheet("https://news.test/")
            .contains(".news-only")
    );
    assert!(
        fresh
            .generic_stylesheet("https://news.test/", "ad-banner", "")
            .contains(".ad-banner")
    );
}

#[test]
fn network_blocking_still_works_with_cosmetic_rules_loaded() {
    let e = cosmetic_engine();
    assert!(e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true
    )));
}

#[test]
fn each_selector_is_its_own_rule() {
    // One bad selector in a comma list would void the whole rule in CSS.
    let css = cosmetic_engine().cosmetic_stylesheet("https://news.test/");
    for line in css.lines() {
        assert!(line.ends_with("{display:none!important}"), "{line}");
        let sel = line.trim_end_matches("{display:none!important}");
        assert!(!sel.contains("{") && !sel.contains("}"), "{line}");
    }
}

#[test]
fn unsafe_selectors_never_reach_the_stylesheet() {
    let hostile = "\
##.ok-one
##.a{background:url(https://evil.example/x)}
##.b;color:red
##.c } body { display:none
##.d/*
##.e*/
##.f\\
##.g<script>
##a[href=\"x
##.h:style(background:red)
##.i:remove()
##@import url(x)
##.url(x)
##^script:has-text(x)
##+js(abort-on-property-read, x)
news.test##+js(set-constant, a, b)
news.test##.ok-two
";
    let e = FilterEngine::from_lists([hostile.as_bytes()]).unwrap();
    let css = e.cosmetic_stylesheet("https://news.test/");
    let generic = e.generic_stylesheet("https://news.test/", "ok-one a b c d e f g h i url", "");
    let all = format!("{css}\n{generic}");
    assert!(all.contains(".ok-two{display:none!important}"), "{all}");
    assert!(all.contains(".ok-one{display:none!important}"), "{all}");
    for bad in [
        "evil",
        "background",
        "color:red",
        "body",
        "script",
        "@import",
        ":style",
        ":remove",
        "url(",
        "\\",
        "/*",
        "*/",
    ] {
        assert!(!all.contains(bad), "{bad:?} leaked: {all}");
    }
    assert_eq!(all.lines().filter(|l| !l.is_empty()).count(), 2, "{all}");
}

#[test]
fn selector_safety_rules() {
    for ok in [
        ".ad",
        "#ad",
        "div.ad > p + span ~ b",
        "a[href^=\"https://x.test/\"]",
        "ins[data-ad='1']",
        ".a:not(.b)",
        ".a, .b",
    ] {
        // A comma list is split before it gets here; the checker still accepts plain CSS.
        assert!(is_safe_selector(ok), "{ok}");
    }
    for bad in [
        "",
        " ",
        "a{",
        "a}",
        "a;b",
        "a<b",
        "a\\b",
        "a/*b",
        "a*/b",
        "a\"b",
        "a[b='c",
        "a(b",
        "a)b(",
        "a[b",
        "@media",
        "^script",
        "+js(x)",
        "a\nb",
        "a\0b",
        ".x:style(a:b)",
        ".x:remove()",
    ] {
        assert!(!is_safe_selector(bad), "{bad:?}");
    }
    assert!(!is_safe_selector(&format!(
        ".{}",
        "a".repeat(MAX_SELECTOR_BYTES)
    )));
}

#[test]
fn hide_stylesheet_skips_unsafe_and_caps_size() {
    assert_eq!(
        hide_stylesheet([".b", "a{", ".a"]),
        ".a{display:none!important}\n.b{display:none!important}\n"
    );
    let many: Vec<String> = (0..MAX_COSMETIC_SELECTORS + 50)
        .map(|i| format!(".c{i}"))
        .collect();
    assert!(hide_stylesheet(many).lines().count() <= MAX_COSMETIC_SELECTORS);
    let big: Vec<String> = (0..2000)
        .map(|i| format!(".{}{i}", "x".repeat(1500)))
        .collect();
    assert!(hide_stylesheet(big).len() <= MAX_COSMETIC_CSS_BYTES);
}

#[test]
fn page_tokens_are_limited_and_hostile_tokens_ignored() {
    let e = cosmetic_engine();
    let classes = format!("{} ad-banner", "z ".repeat(MAX_PAGE_TOKENS * 2));
    // Past the cap the tail is ignored, never a panic.
    let _ = e.generic_stylesheet("https://news.test/", &classes, "");
    let long = "q".repeat(MAX_TOKEN_BYTES + 1);
    let css = e.generic_stylesheet("https://news.test/", &long, "ad-slot\u{0}x");
    assert!(css.is_empty(), "{css}");
}

#[test]
fn odd_urls_do_not_panic_for_cosmetics() {
    let e = cosmetic_engine();
    for url in [
        "",
        "not a url",
        "https://",
        "data:text/html,x",
        "https://[::1]/",
        "https://%00/",
        &"a".repeat(100_000),
    ] {
        let _ = e.cosmetic_stylesheet(url);
        let _ = e.generic_stylesheet(url, "ad-banner", "ad-slot");
    }
}

#[test]
fn scriptlet_and_procedural_rules_are_not_kept_in_the_engine() {
    let list = "news.test##+js(abort-on-property-read, x)\nnews.test#?#div:has-text(Ad)\nnews.test#$#body { x: y }\n";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    assert!(e.cosmetic_stylesheet("https://news.test/").is_empty());
    assert!(
        sanitize_list(list.as_bytes()).trim().is_empty(),
        "{}",
        sanitize_list(list.as_bytes())
    );
}

#[test]
fn sanitize_keeps_plain_hide_rules_and_exceptions() {
    let kept = sanitize_list(b"##.a\nx.test##.b\nx.test#@#.b\n! comment\n||net.example^\n");
    for want in ["##.a", "x.test##.b", "x.test#@#.b", "||net.example^"] {
        assert!(kept.lines().any(|l| l == want), "{want}: {kept}");
    }
}

#[test]
fn domain_resolver_finds_the_registrable_domain() {
    use adblock::url_parser::ResolvesDomain;
    let dom = |h: &str| {
        let (a, b) = AerieDomainResolver.get_host_domain(h);
        h[a..b].to_string()
    };
    assert_eq!(dom("news.test"), "news.test");
    assert_eq!(dom("a.b.news.test"), "news.test");
    assert_eq!(dom("www.example.co.uk"), "example.co.uk");
    assert_eq!(dom("example.co.uk"), "example.co.uk");
    assert_eq!(dom("localhost"), "localhost");
    assert_eq!(dom("127.0.0.1"), "127.0.0.1");
    assert_eq!(dom("[::1]"), "[::1]");
    assert_eq!(dom(""), "");
}

#[test]
fn entity_rules_match_every_tld_of_a_site() {
    let e = FilterEngine::from_lists(["shop.*##.entity-ad\n".as_bytes()]).unwrap();
    assert!(
        e.cosmetic_stylesheet("https://shop.com/")
            .contains(".entity-ad")
    );
    assert!(
        e.cosmetic_stylesheet("https://www.shop.co.uk/")
            .contains(".entity-ad")
    );
    assert!(
        !e.cosmetic_stylesheet("https://other.com/")
            .contains(".entity-ad")
    );
}

#[test]
fn real_lists_give_safe_cosmetic_output() {
    let dir = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../../../third_party/filter_lists");
    let (Ok(easylist), Ok(privacy)) = (
        std::fs::read(dir.join("easylist.txt")),
        std::fs::read(dir.join("easyprivacy.txt")),
    ) else {
        return; // lists are not in this checkout
    };
    let e = FilterEngine::from_lists([easylist.as_slice(), privacy.as_slice()]).unwrap();
    let mut fresh = FilterEngine::empty();
    fresh.load_serialized(&e.serialize()).unwrap();
    let page = fresh.cosmetic_stylesheet("https://news.example.test/story");
    let generic = fresh.generic_stylesheet(
        "https://news.example.test/story",
        "sponsored-ad article-body",
        "content",
    );
    assert!(
        generic.contains(".sponsored-ad{display:none!important}"),
        "{generic}"
    );
    assert!(
        !generic.contains("article-body") && !generic.contains("#content{"),
        "{generic}"
    );
    for line in page.lines().chain(generic.lines()) {
        let sel = line.strip_suffix("{display:none!important}").expect(line);
        assert!(is_safe_selector(sel), "{line}");
    }
    assert!(
        page.lines().count() < 5_000,
        "page-wide rules should stay a small set: {}",
        page.lines().count()
    );
}

fn hostile_regex_list(lines: usize) -> String {
    let bodies = [
        "(?:a{1000}){500}",
        "(?:(?:(?:y{50}){50}){50}){50}",
        "(?:(?:x{100}){100}){100}",
        "[a-z]{1000}[0-9]{1000}.{20000}",
    ];
    let options = ["", "$script", "$image,third-party", "$xmlhttprequest,~third-party"];
    let mut list = String::from("||ads.example^\n");
    for i in 0..lines {
        let exception = if i % 5 == 0 { "@@" } else { "" };
        list.push_str(&format!(
            "{exception}/{}{i}/{}\n",
            bodies[i % bodies.len()],
            options[i % options.len()]
        ));
    }
    list
}

#[test]
fn a_hostile_regex_list_builds_fast_and_the_rules_are_counted() {
    let list = hostile_regex_list(200);
    let start = std::time::Instant::now();
    let report = sanitize_list_report(list.as_bytes());
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    let blocked = e.should_block(&req(
        "https://ads.example/a.js",
        "ads.example",
        "news.test",
        RequestKind::Script,
        true,
    ));
    let elapsed = start.elapsed();
    assert!(elapsed < std::time::Duration::from_secs(30), "{elapsed:?}");
    assert_eq!(report.dropped_regex_rules, 200);
    assert_eq!(report.text.trim_end(), "||ads.example^");
    assert!(blocked);
    let check = check_list(list.as_bytes(), std::time::Duration::from_secs(5), ListOrigin::BuiltIn).unwrap();
    assert_eq!(check.dropped_regex_rules, 200);
    assert_eq!(check.network_rules, 1);
}

#[test]
fn a_normal_regex_rule_in_a_list_is_kept() {
    let list = "||ads.example^\n/banner-[0-9]+\\.gif/$image\n@@/safe-[a-z]+\\.gif/\n";
    let report = sanitize_list_report(list.as_bytes());
    assert_eq!(report.dropped_regex_rules, 0);
    assert_eq!(report.text.trim_end(), list.trim_end());
}

#[test]
fn regex_rules_past_the_cap_are_dropped_and_counted() {
    let extra = 7;
    let mut list = String::from("||ads.example^\n");
    for i in 0..MAX_REGEX_RULES + extra {
        list.push_str(&format!("/banner-{i}-[0-9]+\\.gif/\n"));
    }
    let report = sanitize_list_report(list.as_bytes());
    assert_eq!(report.dropped_regex_rules, extra);
    assert_eq!(report.text.trim_end().lines().count(), 1 + MAX_REGEX_RULES);
}

#[test]
fn a_regex_exception_that_matches_everything_is_still_ignored() {
    let report = sanitize_list_report(b"||ads.example^\n@@/./\n");
    assert_eq!(report.ignored_exceptions, ["@@/./"]);
    assert_eq!(report.dropped_regex_rules, 0);
}

#[test]
fn sanitize_stops_at_its_deadline() {
    let list = "||ads.example^\n".repeat(1000);
    let report = sanitize_list_report_until(
        list.as_bytes(),
        MAX_LINE_BYTES,
        std::time::Instant::now(),
        ListOrigin::BuiltIn,
    );
    assert!(report.timed_out);
    assert!(report.text.is_empty());
}

/// The bundled lists, when the crate is built by cargo (it needs the repo
/// files; under GN `CARGO_MANIFEST_DIR` is not set and the test is skipped).
fn bundled_list(name: &str) -> Option<String> {
    let dir = option_env!("CARGO_MANIFEST_DIR")?;
    let path = format!("{dir}/../../../../third_party/filter_lists/{name}");
    Some(std::fs::read_to_string(&path).unwrap_or_else(|e| panic!("{path}: {e}")))
}

#[test]
fn every_regex_rule_of_the_bundled_lists_passes_the_bound() {
    for name in ["easylist.txt", "easyprivacy.txt"] {
        let Some(text) = bundled_list(name) else { return };
        let regexes: Vec<&str> = text.lines().filter(|l| regex_pattern(l).is_some()).collect();
        assert!(!regexes.is_empty(), "{name} has no regex rule: is the test still looking at it?");
        let mut filter = ListFilter::new(ListOrigin::BuiltIn);
        for line in &regexes {
            assert_eq!(filter.fate(line), LineFate::Keep, "{name}: {line}");
        }
        assert_eq!(sanitize_list_report(text.as_bytes()).dropped_regex_rules, 0, "{name}");
    }
}

#[test]
fn a_list_that_sanitize_cannot_finish_in_time_is_an_error_not_a_short_list() {
    let list = "||ads.example^\n||b.example^\n";
    let zero = std::time::Duration::ZERO;
    assert_eq!(
        FilterEngine::from_lists_within([list.as_bytes()], zero).err(),
        Some(LoadError::Timeout)
    );
    let checked = FilterEngine::from_checked_lists_within(
        [ListInput { bytes: list.as_bytes(), own: false, origin: ListOrigin::BuiltIn }],
        std::time::Duration::from_secs(5),
        zero,
    );
    assert_eq!(checked.err(), Some((0, ListError::Timeout)));
    assert!(FilterEngine::from_lists([list.as_bytes()]).is_ok());
}

// ---- Scoped exceptions with no URL pattern (issue #74) ----

#[test]
fn domain_scoped_empty_pattern_exceptions_are_kept_and_unscoped_ones_dropped() {
    for kept in [
        "@@$generichide,domain=a.example",
        "@@$domain=a.example,generichide",
        "@@$generichide,domain=~b.example|a.example",
        "@@$script,domain=a.example",
        "@@*$image,domain=a.example",
        "@@||$script,domain=a.example",
        // `adblock` reads `from=` as `domain=`; it matches option names in lower case only.
        "@@$generichide,from=a.example",
    ] {
        let report = sanitize_list_report(format!("||ads.example^\n{kept}\n").as_bytes());
        assert!(report.ignored_exceptions.is_empty(), "{kept} was dropped");
    }
    for dropped in [
        "@@$generichide",
        "@@$generichide,domain=~a.example",
        "@@$generichide,domain=~a.example|~b.example",
        "@@$generichide,domain=",
        "@@*$image",
        "@@*$image,domain=~a.example",
        "@@$generichide,from=~a.example",
        "@@$generichide,DOMAIN=a.example",
    ] {
        let report = sanitize_list_report(format!("||ads.example^\n{dropped}\n").as_bytes());
        assert_eq!(report.ignored_exceptions, [dropped], "{dropped}");
    }
}

#[test]
fn scoped_generichide_exception_turns_generic_hiding_off_on_listed_sites_only() {
    let list = "##.ad\n@@$generichide,domain=a.example\n";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    for off in ["https://a.example/", "https://x.a.example/p"] {
        assert!(e.generic_stylesheet(off, "ad", "").is_empty(), "{off}");
    }
    let on = e.generic_stylesheet("https://b.example/", "ad", "");
    assert!(on.contains(".ad{display:none!important}"), "{on}");
}

#[test]
fn scoped_network_exception_applies_only_on_its_site_and_is_not_match_all() {
    let list = "||ads.example^$script\n@@$script,domain=a.example\n";
    let e = FilterEngine::from_lists([list.as_bytes()]).unwrap();
    let script = |source| {
        e.should_block(&req(
            "https://ads.example/a.js",
            "ads.example",
            source,
            RequestKind::Script,
            true,
        ))
    };
    assert!(!script("a.example"), "exception ignored on a.example");
    assert!(!script("x.a.example"), "exception ignored on x.a.example");
    assert!(script("b.example"), "exception leaked to b.example");
}

// ---- The cost of the exception probe (issue #332) ----

/// A list Aerie does not ship, with no public suffix known.
fn downloaded_input<'a>(list: &'a str, suffixes: &'a PublicSuffixes) -> ListInput<'a> {
    ListInput {
        bytes: list.as_bytes(),
        own: false,
        origin: ListOrigin::Downloaded(suffixes),
    }
}

/// The download check and the rebuild of one downloaded list, and how many
/// exception probes the rebuild ran.
fn rebuild_counting_probes(list: &str) -> (FilterEngine, ListCheck, usize) {
    let suffixes = suffixes();
    let before = probe_count();
    let (e, mut checks) = FilterEngine::from_checked_lists_with(
        [downloaded_input(list, &suffixes)],
        std::time::Duration::from_secs(60),
    )
    .unwrap();
    (e, checks.remove(0), probe_count() - before)
}

/// 150 000 short exceptions such as `@@x123`: 1.4 MB, under the download cap.
fn short_exception_list(lines: usize) -> String {
    let mut list = String::from("||ads.example^\n");
    for i in 0..lines {
        list.push_str(&format!("@@x{i}\n"));
    }
    list
}

#[test]
fn a_list_of_150_000_short_exceptions_checks_and_builds_without_a_probe() {
    let list = short_exception_list(150_000);
    let suffixes = suffixes();
    let start = std::time::Instant::now();
    let check = check_list(list.as_bytes(), std::time::Duration::from_secs(60), ListOrigin::Downloaded(&suffixes))
        .unwrap();
    let (e, built, probes) = rebuild_counting_probes(&list);
    let elapsed = start.elapsed();
    // No `@@x<N>` is in a probe address, so none can match every address.
    assert_eq!(probes, 0);
    assert_eq!(check.ignored_exceptions, 0);
    assert_eq!(check.network_rules, 150_001);
    assert_eq!(built, check);
    assert!(e.should_block(&req("https://ads.example/a.js", "ads.example", "news.test", RequestKind::Script, true)));
    assert!(!e.should_block(&req("https://ads.example/x123.js", "ads.example", "news.test", RequestKind::Script, true)));
    // Before issue #332 the check took 8 s and the rebuild 16 s (release).
    #[cfg(not(debug_assertions))]
    assert!(elapsed < std::time::Duration::from_secs(1), "{elapsed:?}");
    let _ = elapsed;
}

/// Exceptions that cannot be told apart from a broad one by their text (they
/// have a wildcard), but match none of the probe addresses.
fn probed_exception_list(lines: usize) -> String {
    let mut list = String::from("||ads.example^\n");
    for i in 0..lines {
        list.push_str(&format!("@@/zz{i}q*.js\n"));
    }
    list
}

#[test]
fn each_line_is_probed_once_per_rebuild() {
    let (e, check, probes) = rebuild_counting_probes(&probed_exception_list(10));
    assert_eq!(probes, 10);
    assert_eq!(check.ignored_exceptions, 0);
    assert!(!e.should_block(&req("https://ads.example/zz3q-a.js", "ads.example", "news.test", RequestKind::Script, true)));
}

#[test]
fn exceptions_past_the_probe_cap_are_ignored_and_counted() {
    let extra = 7;
    let (e, check, probes) = rebuild_counting_probes(&probed_exception_list(MAX_PROBED_EXCEPTIONS + extra));
    assert_eq!(probes, MAX_PROBED_EXCEPTIONS);
    assert_eq!(check.ignored_exceptions, extra);
    let blocked = |i: usize| {
        let url = format!("https://ads.example/zz{i}q-a.js");
        e.should_block(&req(&url, "ads.example", "news.test", RequestKind::Script, true))
    };
    assert!(!blocked(0));
    assert!(!blocked(MAX_PROBED_EXCEPTIONS - 1));
    assert!(blocked(MAX_PROBED_EXCEPTIONS));
    assert!(blocked(MAX_PROBED_EXCEPTIONS + extra - 1));
}

/// The broad exceptions of issue #64, and the five empty forms, through the
/// rebuild: alone, and after the probe cap is used up.
#[test]
fn match_all_exceptions_are_still_caught_by_the_rebuild() {
    let empty_forms = ["@@", "@@$image", "@@*", "@@||", "@@|$script", "@@^"];
    for bad in BROAD_EXCEPTIONS.iter().chain(empty_forms.iter()) {
        for filler in [0, MAX_PROBED_EXCEPTIONS] {
            let list = format!("{}{bad}\n", probed_exception_list(filler));
            let (e, check, _) = rebuild_counting_probes(&list);
            assert_eq!(check.ignored_exceptions, 1, "{bad} after {filler}");
            for kind in [RequestKind::Script, RequestKind::Image] {
                for third in [true, false] {
                    assert!(
                        e.should_block(&req("https://ads.example/a.js", "ads.example", "news.test", kind, third)),
                        "{bad:?} after {filler} switched blocking off ({kind:?}, third_party={third})"
                    );
                }
            }
        }
    }
}

/// The public-suffix exceptions and `$badfilter` of issue #331, through the
/// rebuild that now checks and sanitizes in one pass.
#[test]
fn public_suffix_exceptions_and_badfilter_are_still_caught_by_the_rebuild() {
    for bad in ["@@||com^", "@@||co.uk^", "@@*$domain=com", "@@||*.co.uk^", "||ads.example^$badfilter"] {
        let list = format!("||ads.example^\n||ads.example.com^\n||ads.example.co.uk^\n{bad}\n");
        let (e, check, _) = rebuild_counting_probes(&list);
        assert_eq!(check.ignored_exceptions, 1, "{bad}");
        for (url, host) in [
            ("https://ads.example/a.js", "ads.example"),
            ("https://ads.example.com/a.js", "ads.example.com"),
            ("https://ads.example.co.uk/a.js", "ads.example.co.uk"),
        ] {
            assert!(blocked_everywhere(&e, url, host), "{bad} unblocked {host}");
        }
    }
}

/// A list that is also built alone for first-party requests (a custom list)
/// is probed once, not once per engine.
#[test]
fn the_first_party_engine_shares_the_probes_of_the_rebuild() {
    let suffixes = suffixes();
    let list = format!("{}@@http\n", probed_exception_list(10));
    let before = probe_count();
    let (all, first_party, checks) = FilterEngine::from_checked_lists_split(
        [
            (ListInput { bytes: LIST_A.as_bytes(), own: false, origin: ListOrigin::BuiltIn }, false),
            (downloaded_input(&list, &suffixes), true),
        ],
        std::time::Duration::from_secs(5),
        std::time::Duration::from_secs(5),
    )
    .unwrap();
    assert_eq!(probe_count() - before, 11);
    assert_eq!(checks[1].ignored_exceptions, 1);
    let ads = req("https://ads.example/x.js", "ads.example", "news.com", RequestKind::Script, false);
    assert!(all.should_block(&ads));
    assert!(first_party.should_block(&ads));
    let built_in_only = req("https://tracker.test/p", "tracker.test", "news.com", RequestKind::Image, true);
    assert!(all.should_block(&built_in_only));
    assert!(!first_party.should_block(&built_in_only));
}

/// The check of every list shares the rebuild's `budget`; `sanitize_budget`
/// bounds only the sanitize step after it, as before issue #332. A list whose
/// check takes longer than `sanitize_budget` still builds.
#[test]
fn a_check_longer_than_the_sanitize_budget_still_builds() {
    let mut list = probed_exception_list(MAX_PROBED_EXCEPTIONS);
    for i in 0..20_000 {
        list.push_str(&format!("||ads{i}.example^\n"));
    }
    let input = ListInput { bytes: list.as_bytes(), own: false, origin: ListOrigin::BuiltIn };
    let start = std::time::Instant::now();
    check_list(list.as_bytes(), std::time::Duration::from_secs(60), ListOrigin::BuiltIn).unwrap();
    let check_time = start.elapsed();
    let built = FilterEngine::from_checked_lists_within(
        [input],
        std::time::Duration::from_secs(60),
        check_time / 4,
    );
    let (e, checks) = built.unwrap_or_else(|e| panic!("{e:?} (check took {check_time:?})"));
    assert_eq!(checks[0].network_rules, 20_001 + MAX_PROBED_EXCEPTIONS);
    assert!(e.should_block(&req("https://ads7.example/a.js", "ads7.example", "news.test", RequestKind::Script, true)));
}

/// The bundled lists must stay far from `MAX_PROBED_EXCEPTIONS`: past it a
/// real exception of theirs would be ignored without a word.
#[test]
fn the_bundled_lists_need_well_under_the_probe_cap() {
    for name in ["easylist.txt", "easyprivacy.txt"] {
        let Some(text) = bundled_list(name) else { return };
        let before = probe_count();
        let check = check_list(text.as_bytes(), std::time::Duration::from_secs(600), ListOrigin::BuiltIn).unwrap();
        let probes = probe_count() - before;
        assert!(check.network_rules > 10_000, "{name}: is the test still looking at it?");
        assert!(probes <= MAX_PROBED_EXCEPTIONS / 2, "{name} needs {probes} probes");
    }
}

/// Skipping the probe is exact: wherever `exception_needs_probe` says no, the
/// probe says the rule does not match every address. The lines have more than
/// one `$`, or a `$` inside what looks like a regex, where the pattern and the
/// options are easy to split in the wrong place.
#[test]
fn skipping_the_probe_never_changes_the_answer() {
    for line in [
        "@@||$a$script",
        "@@||ads.example$x$script",
        "@@e$x$script",
        "@@x1$domain=a.example$script",
        "@@http$x$script",
        "@@.$third-party$script",
        "@@/.$/",
        "@@/x$/$script",
        "@@aerie$csp=a$b",
        "@@probe$domain=a/b",
        "@@x1$removeparam=/q/",
    ] {
        if !exception_needs_probe(line) {
            assert!(!probe_exception(line), "{line} skips the probe but matches every address");
        }
    }
    assert!(!exception_needs_probe("@@||ads.example$x$script"));
    assert!(!exception_needs_probe("@@e$x$script"));
    // `adblock` cuts the options at the last `$`: the pattern is `http$x`.
    assert!(!exception_needs_probe("@@http$x$script"));
    assert!(exception_needs_probe("@@http$script"));
}
