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
//! rules for this count: the engine ignores them (see `is_ignored_exception`),
//! so a list made only of them has no rules, and a list with some of them
//! passes with `ListCheck::ignored_exceptions` set so the caller can warn.

use crate::custom::MAX_CUSTOM_LINE_BYTES;
use crate::{
    FilterEngine, MAX_LINE_BYTES, MAX_LIST_BYTES, LineFate, ListFilter, ListOrigin, parse_options,
    sanitize_list_report_until, SANITIZE_BUDGET,
};
use adblock::lists::{FilterSet, ParsedLine, parse_filter, read_list_metadata};
use std::time::{Duration, Instant};

/// Longest list title kept, in bytes.
const MAX_TITLE_BYTES: usize = 100;

#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub enum ListError {
    /// Bigger than `MAX_LIST_BYTES`.
    TooLarge,
    /// The parse used up its time budget.
    Timeout,
    /// Not UTF-8 text, or it has a NUL byte (gzip and images land here).
    NotText,
    /// Starts like an HTML page (usually a server's error page).
    LooksLikeHtml,
    /// Text, but not one network rule in it.
    NoRules,
}

impl std::fmt::Display for ListError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(match self {
            ListError::TooLarge => "the list is larger than the allowed limit",
            ListError::Timeout => "the list took too long to parse",
            ListError::NotText => "the list is not text",
            ListError::LooksLikeHtml => "the list looks like a web page, not a filter list",
            ListError::NoRules => "the list has no blocking rules",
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

fn looks_like_html(text: &str) -> bool {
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

/// `check_list` with an explicit `deadline` and line cap; the rebuild
/// (`from_checked_lists_within`) and the custom-rules report call it directly.
/// With `require_rules` false a text with no network rule passes too and a
/// line with a NUL byte is skipped, not fatal (the user's own rules). The
/// other refusals stay.
pub(crate) fn check_list_with(
    bytes: &[u8],
    deadline: Instant,
    require_rules: bool,
    max_line_bytes: usize,
    origin: ListOrigin<'_>,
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
    for line in text.lines() {
        // Every line: a regex line is compiled, so it is not cheap.
        if Instant::now() >= deadline {
            return Err(ListError::Timeout);
        }
        if line.len() > max_line_bytes || line.contains('\0') {
            continue;
        }
        match filter.fate(line) {
            LineFate::Keep => {}
            LineFate::DroppedRegex => continue,
            LineFate::IgnoredException => {
                ignored_exceptions += 1;
                continue;
            }
        }
        if let Ok(ParsedLine::Network(_)) = parse_filter(line, false, parse_options()) {
            network_rules += 1;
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
    /// gets for `sanitize_list` after its check. Running out is
    /// `ListError::Timeout`, so a list is never built from a truncated text.
    pub(crate) fn from_checked_lists_within<'a>(
        lists: impl IntoIterator<Item = ListInput<'a>>,
        budget: Duration,
        sanitize_budget: Duration,
    ) -> Result<(Self, Vec<ListCheck>), (usize, ListError)> {
        let deadline = Instant::now() + budget;
        let mut checks = Vec::new();
        let mut kept: Vec<(ListInput<'a>, usize)> = Vec::new();
        for (index, list) in lists.into_iter().enumerate() {
            let max_line = if list.own {
                MAX_CUSTOM_LINE_BYTES
            } else {
                MAX_LINE_BYTES
            };
            checks.push(
                check_list_with(list.bytes, deadline, !list.own, max_line, list.origin)
                    .map_err(|e| (index, e))?,
            );
            kept.push((list, max_line));
        }
        let mut set = FilterSet::new(false);
        for (index, (list, max_line)) in kept.into_iter().enumerate() {
            // Each list was checked above, so none is over `MAX_LIST_BYTES`.
            let report = sanitize_list_report_until(
                list.bytes,
                max_line,
                Instant::now() + sanitize_budget,
                list.origin,
            );
            if report.timed_out {
                return Err((index, ListError::Timeout));
            }
            set.add_filter_list(report.text, parse_options());
        }
        Ok((Self::from_filter_set(set), checks))
    }
}

#[cfg(test)]
#[path = "lists_tests.rs"]
mod lists_tests;
