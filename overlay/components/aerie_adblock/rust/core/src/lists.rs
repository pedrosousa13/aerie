// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

//! Checking lists that came from outside the build (issue #10).
//!
//! A list the user adds, or a newer copy of a list that a publisher serves,
//! is untrusted bytes. `check_list` decides whether the bytes are a filter
//! list at all, inside a time budget, before anything is replaced. The caller
//! keeps its working copy when a check fails, so a bad download never
//! switches blocking off.
//!
//! `adblock` accepts any text as filter lines (an HTML error page is a pile of
//! patterns), so "does it parse" is not enough. A list passes when it is
//! text (UTF-8, no NUL), does not start like an HTML page, and has at least
//! one network rule. Exception rules that match every address are not network
//! rules for this count: the engine ignores them (see `ListFilter::fate`),
//! so a list made only of them has no rules, and a list with some of them
//! passes with `ListCheck::ignored_exceptions` set so the caller can warn.

use crate::custom::MAX_CUSTOM_LINE_BYTES;
use crate::{
    FilterEngine, MAX_LINE_BYTES, MAX_LIST_BYTES, LineOutcome, ListFilter, ListOrigin, line_outcome,
    parse_options, SANITIZE_BUDGET,
};
use adblock::lists::{FilterSet, ParsedLine, parse_filter, read_list_metadata};
use std::time::{Duration, Instant};

/// Longest list title kept, in bytes.
const MAX_TITLE_BYTES: usize = 100;

#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub enum ListError {
    /// Bigger than `MAX_LIST_BYTES`.
    TooLarge,
    /// The parse used up its time budget. In a rebuild: this list, measured
    /// alone, took longer than the time each list gets.
    Timeout,
    /// Not UTF-8 text, or it has a NUL byte (gzip and images land here).
    NotText,
    /// Starts like an HTML page (usually a server's error page).
    LooksLikeHtml,
    /// Text, but not one network rule in it.
    NoRules,
    /// A rebuild only (issue #333): the lists together used up the budget
    /// they share, while this list was within its own. Nothing is wrong with
    /// the list's text, and it is not too slow alone.
    SharedTimeout,
}

impl std::fmt::Display for ListError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(match self {
            ListError::TooLarge => "the list is larger than the allowed limit",
            ListError::Timeout => "the list took too long to parse",
            ListError::NotText => "the list is not text",
            ListError::LooksLikeHtml => "the list looks like a web page, not a filter list",
            ListError::NoRules => "the list has no blocking rules",
            ListError::SharedTimeout => "the lists together took too long to parse",
        })
    }
}

impl std::error::Error for ListError {}

/// What a good list contained.
#[derive(Debug, PartialEq, Eq, Clone)]
pub struct ListCheck {
    /// Lines that parsed as network (blocking or exception) rules.
    pub network_rules: usize,
    /// Exception rules left out because they match every address, and the
    /// rules a list that is not built in may not have (`ListOrigin`). The list
    /// still works without them; the caller should warn about it.
    pub ignored_exceptions: usize,
    /// `/regex/` rules left out because they compile too big, or because the
    /// list has more than `MAX_REGEX_RULES`. The list still works without them.
    pub dropped_regex_rules: usize,
    /// The list's own `! Title:` line, cut to a short length.
    pub title: Option<String>,
}

pub(crate) fn looks_like_html(text: &str) -> bool {
    text.lines()
        .map(str::trim)
        .find(|l| !l.is_empty())
        .is_some_and(|l| l.starts_with('<'))
}

fn cut_title(title: &str) -> String {
    let mut end = title.len().min(MAX_TITLE_BYTES);
    while !title.is_char_boundary(end) {
        end -= 1;
    }
    title[..end].trim().to_string()
}

/// Decide whether `bytes` is a usable filter list. Never panics. The parse
/// stops with `Timeout` once `budget` has passed; the clock is looked at on every
/// line. `origin` says which rules the list may not have (see `ListOrigin`).
pub fn check_list(
    bytes: &[u8],
    budget: Duration,
    origin: ListOrigin<'_>,
) -> Result<ListCheck, ListError> {
    check_list_with(bytes, Instant::now() + budget, true, MAX_LINE_BYTES, origin)
}

/// `check_list` with an explicit `deadline` and line cap. With `require_rules` false a text with no network
/// rule passes too and a line with a NUL byte is skipped, not fatal (the user's
/// own rules). The other refusals stay.
pub(crate) fn check_list_with(
    bytes: &[u8],
    deadline: Instant,
    require_rules: bool,
    max_line_bytes: usize,
    origin: ListOrigin<'_>,
) -> Result<ListCheck, ListError> {
    let deadlines = Deadlines { list: deadline, shared: deadline, now: &Instant::now };
    scan_list(bytes, &deadlines, require_rules, max_line_bytes, origin, None)
}

/// When `scan_list` stops. Past `list` the list is too slow on its own
/// (`ListError::Timeout`); past `shared`, while within `list`, the lists
/// together ran out of time (`ListError::SharedTimeout`). `now` reads the
/// clock (a fake one in the tests).
struct Deadlines<'c> {
    list: Instant,
    shared: Instant,
    now: &'c dyn Fn() -> Instant,
}

impl Deadlines<'_> {
    fn check(&self) -> Result<(), ListError> {
        let now = (self.now)();
        if now >= self.list {
            Err(ListError::Timeout)
        } else if now >= self.shared {
            Err(ListError::SharedTimeout)
        } else {
            Ok(())
        }
    }
}

/// `check_list_with` that, when `sanitized` is given, also puts there the
/// lines `sanitize_list_report_with` would keep. The rebuild uses it, so each
/// line is judged once, and probed at most once (issue #332): the check and
/// the text cannot disagree, and the costly part of a list runs once, not
/// twice. A list that passes the check is UTF-8 with no NUL (or, for the user's
/// own rules, its NUL lines are skipped by both), so the lines are those the
/// sanitize pass keeps.
fn scan_list<'t>(
    bytes: &'t [u8],
    deadlines: &Deadlines<'_>,
    require_rules: bool,
    max_line_bytes: usize,
    origin: ListOrigin<'_>,
    mut sanitized: Option<&mut Vec<&'t str>>,
) -> Result<ListCheck, ListError> {
    if bytes.len() > MAX_LIST_BYTES {
        return Err(ListError::TooLarge);
    }
    let text = std::str::from_utf8(bytes).map_err(|_| ListError::NotText)?;
    // A downloaded list with a NUL is refused whole. The user's own rules
    // (`require_rules` false) drop only the line, as the report says.
    if require_rules && text.contains('\0') {
        return Err(ListError::NotText);
    }
    if looks_like_html(text) {
        return Err(ListError::LooksLikeHtml);
    }
    let mut network_rules = 0;
    let mut ignored_exceptions = 0;
    let mut filter = ListFilter::new(origin);
    // As `sanitize_list_report_until` splits: every `\r` at a line end goes.
    for line in text.split('\n') {
        // Every line: a regex line is compiled, so it is not cheap.
        deadlines.check()?;
        let line = line.trim_end_matches('\r');
        let outcome = line_outcome(line, max_line_bytes, &mut filter);
        match outcome {
            LineOutcome::Kept | LineOutcome::NotKept => {}
            LineOutcome::IgnoredException => {
                ignored_exceptions += 1;
                continue;
            }
            LineOutcome::Skipped | LineOutcome::DroppedRegex => continue,
        }
        if let Ok(ParsedLine::Network(_)) = parse_filter(line, false, parse_options()) {
            network_rules += 1;
        }
        if let Some(kept) = sanitized.as_deref_mut() {
            if outcome == LineOutcome::Kept {
                kept.push(line);
            }
        }
    }
    if require_rules && network_rules == 0 {
        return Err(ListError::NoRules);
    }
    let title = read_list_metadata(text)
        .title
        .map(|t| cut_title(&t))
        .filter(|t| !t.is_empty());
    Ok(ListCheck {
        network_rules,
        ignored_exceptions,
        dropped_regex_rules: filter.dropped_regex_rules,
        title,
    })
}

/// One list for `FilterEngine::from_checked_lists_with`.
#[derive(Clone, Copy, Debug)]
pub struct ListInput<'a> {
    pub bytes: &'a [u8],
    /// The user's own rules (issue #107): the list passes the check with no
    /// network rule, because hide rules alone are a fair list. Every other
    /// check, and `sanitize_list` at the build, apply to it as to any list.
    pub own: bool,
    pub origin: ListOrigin<'a>,
}

impl FilterEngine {
    /// Check every list, then compile them all into one engine, as lists
    /// Aerie ships (`ListOrigin::BuiltIn`). One `budget` is shared by all the
    /// lists. On a failure nothing is built and the error carries the index of
    /// the list that failed.
    pub fn from_checked_lists<'a>(
        lists: impl IntoIterator<Item = &'a [u8]>,
        budget: Duration,
    ) -> Result<(Self, Vec<ListCheck>), (usize, ListError)> {
        let lists = lists.into_iter().map(|bytes| ListInput {
            bytes,
            own: false,
            origin: ListOrigin::BuiltIn,
        });
        Self::from_checked_lists_with(lists, budget)
    }

    /// Like `from_checked_lists`, and each list says whether it is the user's
    /// own rules and where it came from.
    pub fn from_checked_lists_with<'a>(
        lists: impl IntoIterator<Item = ListInput<'a>>,
        budget: Duration,
    ) -> Result<(Self, Vec<ListCheck>), (usize, ListError)> {
        Self::from_checked_lists_within(lists, budget, SANITIZE_BUDGET)
    }

    /// `from_checked_lists_with`, and `sanitize_budget` is the time each list
    /// gets for its sanitize step after its check. The checks of all the lists
    /// share `budget`; the sanitize steps do not count against it. Running out
    /// of either is `ListError::Timeout`, so a list is never built from a
    /// truncated text.
    pub(crate) fn from_checked_lists_within<'a>(
        lists: impl IntoIterator<Item = ListInput<'a>>,
        budget: Duration,
        sanitize_budget: Duration,
    ) -> Result<(Self, Vec<ListCheck>), (usize, ListError)> {
        let lists = lists.into_iter().map(|list| (list, false));
        // No list has a limit of its own: the shared one is the only one.
        let (all, _, checks) =
            Self::from_checked_lists_split_within(lists, budget, budget, sanitize_budget)?;
        Ok((all, checks))
    }

    /// Like `from_checked_lists_with`, and also builds, from the same checked
    /// text, a second engine of the lists marked `true` alone (the engine that
    /// judges first-party requests in Standard). No line is checked or probed
    /// twice (issue #332). Each list's check also gets `list_budget` of its
    /// own (issue #333): a list past it is too slow (`ListError::Timeout`),
    /// and one that runs into the shared `budget` within it is
    /// `ListError::SharedTimeout`. A shared `budget` of `list_budget` times
    /// the number of lists never runs out first.
    pub fn from_checked_lists_split<'a>(
        lists: impl IntoIterator<Item = (ListInput<'a>, bool)>,
        budget: Duration,
        list_budget: Duration,
    ) -> Result<(Self, Self, Vec<ListCheck>), (usize, ListError)> {
        Self::from_checked_lists_split_within(lists, budget, list_budget, SANITIZE_BUDGET)
    }

    /// `from_checked_lists_split` with the sanitize budget of
    /// `from_checked_lists_within`.
    fn from_checked_lists_split_within<'a>(
        lists: impl IntoIterator<Item = (ListInput<'a>, bool)>,
        budget: Duration,
        list_budget: Duration,
        sanitize_budget: Duration,
    ) -> Result<(Self, Self, Vec<ListCheck>), (usize, ListError)> {
        let (inputs, marked): (Vec<ListInput<'a>>, Vec<bool>) = lists.into_iter().unzip();
        let (texts, checks) = checked_texts_on(inputs, budget, list_budget, sanitize_budget, &Instant::now)?;
        let mut all = FilterSet::new(false);
        let mut second = FilterSet::new(false);
        for (text, also_second) in texts.into_iter().zip(marked) {
            if also_second {
                second.add_filter_list(text.clone(), parse_options());
            }
            all.add_filter_list(text, parse_options());
        }
        Ok((Self::from_filter_set(all), Self::from_filter_set(second), checks))
    }
}

/// Check every list, then sanitize it, as `check_list_with` and
/// `sanitize_list_report_until` would, but with each line judged (and probed)
/// once: the check keeps the lines (`scan_list`), and the sanitize step joins
/// them into the text. The checks share `budget`, one deadline for all the
/// lists; each sanitize step gets `sanitize_budget` of its own, from when its
/// check ends, and its time does not count against `budget`. On a failure the
/// error carries the index of the list.
///
/// A list's check also stops at `list_budget` from when it starts, or at
/// `budget` if that is shorter: measured alone, a list that takes longer is
/// too slow (`ListError::Timeout`). A list whose check runs into the shared
/// deadline while within its own limit is `ListError::SharedTimeout`: the
/// lists before it used the time, so it is not to blame (issue #333). The
/// first list's time is all the time spent, so it never gets that error.
/// `now` reads the clock (a fake one in the tests).
fn checked_texts_on<'a>(
    lists: impl IntoIterator<Item = ListInput<'a>>,
    budget: Duration,
    list_budget: Duration,
    sanitize_budget: Duration,
    now: &dyn Fn() -> Instant,
) -> Result<(Vec<String>, Vec<ListCheck>), (usize, ListError)> {
    // A list's time starts where the one before it ended, the first's where
    // the build began.
    let mut list_start = now();
    let mut shared = list_start + budget;
    let list_budget = list_budget.min(budget);
    let mut texts = Vec::new();
    let mut checks = Vec::new();
    for (index, list) in lists.into_iter().enumerate() {
        let max_line = if list.own {
            MAX_CUSTOM_LINE_BYTES
        } else {
            MAX_LINE_BYTES
        };
        let deadlines = Deadlines { list: list_start + list_budget, shared, now };
        let mut kept = Vec::new();
        let check = scan_list(list.bytes, &deadlines, !list.own, max_line, list.origin, Some(&mut kept))
            .map_err(|e| (index, e))?;
        let sanitize_start = now();
        let sanitize_deadline = sanitize_start + sanitize_budget;
        let mut text = String::with_capacity(list.bytes.len());
        for line in kept {
            if now() >= sanitize_deadline {
                return Err((index, ListError::Timeout));
            }
            text.push_str(line);
            text.push('\n');
        }
        texts.push(text);
        checks.push(check);
        list_start = now();
        // The sanitize step has its own budget: its time does not count
        // against the shared one, so the checks alone share `budget`.
        shared += list_start - sanitize_start;
    }
    Ok((texts, checks))
}

#[cfg(test)]
#[path = "lists_tests.rs"]
mod lists_tests;
