// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

//! Aerie's filter engine core: a thin, panic-free layer over `adblock`
//! (brave/adblock-rust, MPL-2.0, used unmodified).
//!
//! This crate has no C++ in it. `aerie_adblock_ffi` puts the cxx bridge on
//! top, and `aerie_adblock_compile` (the build-time tool) uses it directly.
//!
//! Rules for this crate:
//!
//! * Nothing here may panic on any input. In Chromium, Rust is built with
//!   `panic=abort`, so a panic would take the browser down. Lists and
//!   serialized engines are treated as untrusted bytes.
//! * Network rules and plain element-hiding rules (`##selector`, `#@#`)
//!   are loaded. Scriptlets (`+js`), procedural and style-injection
//!   cosmetic rules and redirect resources are not: `sanitize_list`
//!   drops those lines, so no list can make the engine produce script.
//! * The only cosmetic output is a stylesheet of `display:none` rules,
//!   one per selector, and every selector in it passed `is_safe_selector`.
//! * Requests are described by values the browser already computed
//!   (hostnames and the third-party flag), so network matching never
//!   asks `adblock` for a registrable domain. The cosmetic functions
//!   take a page URL and `adblock` has to find its domain (for
//!   `site.*##rule` entities). The embedded resolver is off, and
//!   `adblock` panics without one, so `AerieDomainResolver` is
//!   installed first. See its documentation for the limits.

pub mod custom;
pub mod protection;

use adblock::Engine;
use adblock::lists::{FilterSet, ParseOptions, RuleTypes};
use adblock::request::Request;
use std::collections::BTreeSet;
use std::fmt;
use std::sync::Once;
use std::time::{Duration, Instant};

/// Longest filter list text accepted, in bytes. EasyList and EasyPrivacy
/// together are well under 10 MiB. A bigger input is refused whole.
pub const MAX_LIST_BYTES: usize = 32 * 1024 * 1024;

/// Longest single line kept, in bytes. Longer lines are dropped before
/// parsing, so one hostile line cannot make the parser or a regex big.
pub const MAX_LINE_BYTES: usize = 8 * 1024;

/// Largest compiled size a `/regex/` rule may have, in bytes. A rule that
/// does not compile within it is dropped. `adblock` compiles each regex the
/// first time a request needs it, with the default 10 MiB limit, and keeps it:
/// a regex with no token runs on every request, so it is never discarded.
/// What the limit allows is therefore resident until the list is removed, plus
/// up to 2 MiB of lazy-DFA cache each. The gate measures the same program
/// (see `regex_is_bounded`). The biggest regex in the bundled lists,
/// EasyList's `/(https?:\/\/)142\.91\.159\..{100,}/`, needs 9 KB in ASCII
/// mode (the `\w{30,}` rule 6.6 KB), and a test keeps every bundled regex
/// under this limit. `/(?:a{1000}){500}/` needs 16 MB.
pub const MAX_REGEX_COMPILED_BYTES: usize = 1024 * 1024;

/// Most `/regex/` rules kept from one list. The rest are dropped. The bundled
/// lists carry 22 and 7. With the size limit above, one list holds at most
/// 128 x (1 MiB + 2 MiB DFA cache), a few hundred MiB, not GiB.
pub const MAX_REGEX_RULES: usize = 128;

/// Most exception rules of one list that are compiled and probed to learn
/// whether they match every address (`probe_exception`). Each
/// probe costs about 50 µs, so a list of 150 000 of them cost 8 s to check
/// (issue #332). Most exceptions are never probed: a host-anchored rule, and a
/// rule whose pattern is plain text that no probe address contains, cannot
/// match every address. The bundled lists need 5 and 1 probes. The exceptions
/// past the cap that would need a probe are ignored and counted, as if they
/// matched every address: a list loses an exception, never a block.
pub const MAX_PROBED_EXCEPTIONS: usize = 100;

/// How long `sanitize_list` may run before it stops and drops the rest of the
/// list.
pub const SANITIZE_BUDGET: Duration = Duration::from_secs(10);

/// How long one list's check may take in a rebuild, measured alone, from when
/// its own check starts (issue #333). The same time a new download gets to
/// pass its check (`FilterListManager::kCheckBudget`). A list that takes
/// longer is too slow (`ListError::Timeout`); the lists running out of the
/// budget they share is `ListError::SharedTimeout`.
pub const LIST_BUDGET: Duration = Duration::from_secs(10);

/// Longest selector kept, in bytes.
pub const MAX_SELECTOR_BYTES: usize = 2 * 1024;

/// Most selectors in one stylesheet.
pub const MAX_COSMETIC_SELECTORS: usize = 20_000;

/// Largest stylesheet returned, in bytes.
pub const MAX_COSMETIC_CSS_BYTES: usize = 1024 * 1024;

/// Most class names, and most ids, read from a page for generic hides. The
/// rest are ignored.
pub const MAX_PAGE_TOKENS: usize = 5_000;

/// Longest class name or id read from a page, in bytes.
pub const MAX_TOKEN_BYTES: usize = 256;

/// Longest page URL the cosmetic functions look at, in bytes.
pub const MAX_URL_BYTES: usize = 8 * 1024;

/// Largest serialized engine accepted, in bytes.
pub const MAX_SERIALIZED_BYTES: usize = 256 * 1024 * 1024;

/// The kind of resource a request fetches, as the filter syntax names it.
///
/// `Websocket` exists so the mapping is complete. Aerie does not block
/// WebSockets in the first Filter Engine, so the browser never asks about it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RequestKind {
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

impl RequestKind {
    /// The name `adblock` expects for the `$type` options.
    pub fn as_filter_type(self) -> &'static str {
        match self {
            RequestKind::Other => "other",
            RequestKind::Document => "document",
            RequestKind::Subdocument => "subdocument",
            RequestKind::Script => "script",
            RequestKind::Stylesheet => "stylesheet",
            RequestKind::Image => "image",
            RequestKind::Font => "font",
            RequestKind::Media => "media",
            RequestKind::XmlHttpRequest => "xmlhttprequest",
            RequestKind::Ping => "ping",
            RequestKind::Websocket => "websocket",
            RequestKind::Object => "object",
        }
    }
}

/// What the engine needs to know about one request.
#[derive(Clone, Copy, Debug)]
pub struct RequestInfo<'a> {
    /// The full request URL, as `GURL::spec()` gives it.
    pub url: &'a str,
    /// Lowercase host of `url`.
    pub hostname: &'a str,
    /// Lowercase host of the first party (the initiator), or "" if unknown.
    pub source_hostname: &'a str,
    pub kind: RequestKind,
    /// True when the request and the first party are on different sites.
    /// The browser decides this with its own public suffix list.
    pub third_party: bool,
}

#[derive(Debug, PartialEq, Eq)]
pub enum LoadError {
    /// The input is bigger than the limit for its kind.
    TooLarge,
    /// The bytes are not a serialized engine this build can read.
    BadEngine,
    /// `sanitize_list` ran out of time (`SANITIZE_BUDGET`).
    Timeout,
    /// A protection list has fewer domains than the floor: an empty or
    /// truncated list that would protect (almost) nothing.
    TooFewEntries { found: usize, required: usize },
}

impl fmt::Display for LoadError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            LoadError::TooLarge => f.write_str("input is larger than the allowed limit"),
            LoadError::BadEngine => f.write_str("not a valid serialized engine"),
            LoadError::Timeout => f.write_str("the list took too long to sanitize"),
            LoadError::TooFewEntries { found, required } => write!(
                f,
                "the protection list holds {found} domain(s), at least {required} are required (empty or truncated list?)"
            ),
        }
    }
}

impl std::error::Error for LoadError {}

/// One engine: all lists compiled together.
pub struct FilterEngine {
    engine: Engine,
}

pub(crate) fn parse_options() -> ParseOptions {
    ParseOptions {
        rule_types: RuleTypes::All,
        ..ParseOptions::default()
    }
}

/// An exception rule with no pattern (`@@`, `@@$image`, `@@*`, `@@||`)
/// matches every URL, so one such line would switch off all blocking.
/// No real list needs one, and a malformed list must not get that power.
///
/// One empty-pattern form is real: `@@$generichide,domain=a.example|...`
/// (EasyList has these). A `$domain=` option with at least one positive
/// domain scopes the rule to those sites and their subdomains, so it is
/// kept. A `$domain=` that only negates (`~a.example`) applies everywhere
/// else and counts as unscoped.
///
/// This only knows the empty forms. `ListFilter::fate` also catches
/// the rules that match every URL by another pattern.
pub(crate) fn is_match_all_exception(line: &str) -> bool {
    let Some(rule) = line.strip_prefix("@@") else {
        return false;
    };
    let pattern = rule.split('$').next().unwrap_or("").trim();
    matches!(pattern, "" | "*" | "|" | "||" | "^") && !has_positive_domain_option(rule)
}

/// True when the option list has a `domain=` option (or its `from=` alias)
/// that names at least one domain without a leading `~`. `adblock` matches
/// option names exactly and in lower case only, so this does too.
fn has_positive_domain_option(line: &str) -> bool {
    let (_, Some(options)) = split_options(line) else {
        return false;
    };
    options
        .split(',')
        .filter_map(|option| {
            option
                .strip_prefix("domain=")
                .or_else(|| option.strip_prefix("from="))
        })
        .any(|domains| {
            domains
                .split('|')
                .any(|d| !d.is_empty() && !d.starts_with('~'))
        })
}

/// Splits a network rule (the `@@` already cut off) into its pattern and its
/// `$options`, the text after the last `$`. When that text holds a `/`, it is
/// taken as part of the pattern (a `/regex/` may hold a `$`), and the line has
/// no options: an option value with a `/` (`$removeparam=/re/`) hides them
/// all. `option_tokens` is the scan that does not miss them.
fn split_options(line: &str) -> (&str, Option<&str>) {
    match line.rfind('$') {
        Some(i) if !line[i + 1..].contains('/') => (&line[..i], Some(&line[i + 1..])),
        _ => (line, None),
    }
}

/// Addresses that no real exception rule should cover: the `.invalid` top
/// level domain is reserved (RFC 2606), so no real site lives there. One
/// has a path, one has a port and a query, one has no path at all.
const PROBE_URLS: [(&str, &str); 5] = [
    (
        "https://aerie-probe-1.invalid/aerie-probe/0f3a9c71",
        "aerie-probe-1.invalid",
    ),
    (
        "http://aerie-probe-2.invalid:8080/x/y.z?q=1",
        "aerie-probe-2.invalid",
    ),
    ("https://aerie-probe-3.invalid/", "aerie-probe-3.invalid"),
    (
        "ws://aerie-probe-4.invalid/aerie-probe/socket",
        "aerie-probe-4.invalid",
    ),
    (
        "wss://aerie-probe-5.invalid/aerie-probe/socket",
        "aerie-probe-5.invalid",
    ),
];

/// The first party for the third-party probes.
const PROBE_SOURCE: &str = "aerie-probe-source.invalid";

const PROBE_KINDS: [RequestKind; 12] = [
    RequestKind::Other,
    RequestKind::Document,
    RequestKind::Subdocument,
    RequestKind::Script,
    RequestKind::Stylesheet,
    RequestKind::Image,
    RequestKind::Font,
    RequestKind::Media,
    RequestKind::XmlHttpRequest,
    RequestKind::Ping,
    RequestKind::Websocket,
    RequestKind::Object,
];

/// The pattern of a `/regex/` network rule (the `@@` and the `$options` cut
/// off, the slashes too), or `None` for any other line.
fn regex_pattern(line: &str) -> Option<&str> {
    let line = line.trim();
    let line = line.strip_prefix("@@").unwrap_or(line);
    let (body, _) = split_options(line);
    let inner = body.strip_prefix('/')?.strip_suffix('/')?;
    (!inner.is_empty()).then_some(inner)
}

/// Does the regex compile within `MAX_REGEX_COMPILED_BYTES`? It is built the
/// way `adblock`'s `regex_manager.rs` builds it at match time (a bytes regex,
/// `unicode(false)`, the default nest limit, no case folding), so the size
/// measured here is the size of the program that stays resident. Keep the
/// two in step when `adblock` is bumped.
fn regex_is_bounded(pattern: &str) -> bool {
    regex::bytes::RegexBuilder::new(pattern)
        .unicode(false)
        .size_limit(MAX_REGEX_COMPILED_BYTES)
        .build()
        .is_ok()
}

/// The names that are public suffixes (`co.uk`, `github.io`), as the browser's
/// registry says. This crate has no suffix list: the browser asks its own
/// registry about the names `exception_scope_names` finds, and passes back
/// those that are suffixes. A name with no dot is always a suffix (`com`, `uk`,
/// `localhost`), whether it is in the set or not.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct PublicSuffixes(BTreeSet<String>);

impl PublicSuffixes {
    fn covers(&self, name: &str) -> bool {
        !name.contains('.') || self.0.contains(name)
    }
}

impl<S: Into<String>> FromIterator<S> for PublicSuffixes {
    fn from_iter<I: IntoIterator<Item = S>>(names: I) -> Self {
        PublicSuffixes(names.into_iter().map(Into::into).collect())
    }
}

/// Where a list came from. It decides what the list may switch off
/// (issue #331).
#[derive(Clone, Copy, Debug)]
pub enum ListOrigin<'a> {
    /// A list Aerie ships (EasyList, EasyPrivacy), from the build or from its
    /// publisher's update. Its `$badfilter` rules, and its exceptions for a
    /// whole public suffix, are kept.
    BuiltIn,
    /// Any other list: a catalogue list, a list the user added, the user's own
    /// rules. A `$badfilter` rule would cancel the same rule in every list
    /// (EasyList's too), and an exception whose host anchor or `$domain=`
    /// names a public suffix switches blocking off for most of the web. Both
    /// are ignored and counted as ignored exceptions.
    Downloaded(&'a PublicSuffixes),
}

impl ListOrigin<'_> {
    /// Does this list lose `line`, on top of what every list loses?
    fn refuses(self, line: &str) -> bool {
        let ListOrigin::Downloaded(suffixes) = self else {
            return false;
        };
        is_badfilter_rule(line) || line_scope_names(line).any(|name| suffixes.covers(&name))
    }
}

/// Every `,`-separated token after any `$` of a network rule: its options,
/// and maybe some text that is not one. Not `split_options`: an option value
/// may hold a `/` (`$removeparam=/re/,badfilter`,
/// `$csp=... https://x,domain=com`), and then that finds no options at all.
/// Only for `ListOrigin::refuses`, where a false match only drops a rule from
/// a list Aerie does not ship.
fn option_tokens(line: &str) -> impl Iterator<Item = &str> {
    line.split('$').skip(1).flat_map(|tail| tail.split(','))
}

/// Is this a network rule with the `$badfilter` option?
fn is_badfilter_rule(line: &str) -> bool {
    let line = line.trim();
    if line.starts_with('!') || !matches!(classify_line(line), LineKind::Network) {
        return false;
    }
    option_tokens(line).any(|option| option.trim().eq_ignore_ascii_case("badfilter"))
}

/// The names that scope an exception rule: the host of its `||host` anchor and
/// each positive `$domain=` (or `from=`) entry, in lower case, without a
/// trailing dot. The host is the dotted part after its last `*`
/// (`||ads*.example.com^` is `example.com`), without a leading dot; when no
/// dot is left there, it is the part before the first `*`. Entity entries
/// (`site.*`) are left out: they name a site on every suffix, not a suffix.
/// Nothing for a line that is not an exception.
fn line_scope_names(line: &str) -> impl Iterator<Item = String> + '_ {
    let rule = line.trim().strip_prefix("@@").unwrap_or("");
    let pattern = rule.split('$').next().unwrap_or("");
    let options = option_tokens(rule);
    let host = pattern.strip_prefix("||").and_then(|rest| {
        // `||*.com^`, `||.com^` and `||*com^` reach every host on `com`: a
        // leading wildcard or dot adds nothing to the scope.
        let rest = rest.trim_start_matches(['*', '.']);
        let token_end = rest
            .find(['^', '/', '|', ':', '?', '$'])
            .unwrap_or(rest.len());
        // `||ads*.example.com^` reaches only hosts on `example.com`.
        if let Some((_, tail)) = rest[..token_end].rsplit_once('*') {
            let tail = tail.trim_start_matches('.');
            if tail.contains('.') {
                return Some(tail);
            }
        }
        let end = rest[..token_end].find('*').unwrap_or(token_end);
        let host = &rest[..end];
        // `||ads.*` is a label prefix (`ads.` then anything), not a suffix.
        if host.ends_with('.') && rest[end..].starts_with('*') {
            return None;
        }
        Some(host)
    });
    let domains = options
        .filter_map(|option| {
            option
                .strip_prefix("domain=")
                .or_else(|| option.strip_prefix("from="))
        })
        .flat_map(|domains| domains.split('|'))
        .filter(|d| !d.starts_with('~') && !d.ends_with(".*"));
    host.into_iter()
        .chain(domains)
        .map(|name| name.trim_end_matches('.').to_ascii_lowercase())
        .filter(|name| !name.is_empty())
}

/// The names in `bytes` that the browser must look up for
/// `ListOrigin::Downloaded`: those that scope an exception rule and have a
/// dot (a name with none is a suffix without asking). Each once.
pub fn exception_scope_names(bytes: &[u8]) -> BTreeSet<String> {
    String::from_utf8_lossy(bytes)
        .lines()
        .flat_map(|line| line_scope_names(line).collect::<Vec<_>>())
        .filter(|name| name.contains('.'))
        .collect()
}

/// What the list filter does with one line.
#[derive(Debug, PartialEq, Eq)]
pub(crate) enum LineFate {
    /// Goes on to parsing.
    Keep,
    /// A `/regex/` rule that compiles too big, or past `MAX_REGEX_RULES`.
    DroppedRegex,
    /// An exception rule that matches every address, or a rule that
    /// `ListOrigin::refuses`.
    IgnoredException,
}

/// The line filter that `sanitize_list_report_until` and `check_list` share,
/// so the report and the engine cannot disagree: it keeps the `/regex/` rules
/// of one list inside bounds (each compiles small, at most `MAX_REGEX_RULES`)
/// and finds the exception rules that match every address. The regex check
/// runs before any code compiles the line, the exception probe included.
/// What else a list loses depends on its origin (`ListOrigin`).
pub(crate) struct ListFilter<'a> {
    origin: ListOrigin<'a>,
    regex_rules: usize,
    /// How many exception rules `fate` probed (`MAX_PROBED_EXCEPTIONS`).
    probed_exceptions: usize,
    /// How many `/regex/` rules `fate` dropped.
    pub(crate) dropped_regex_rules: usize,
}

impl<'a> ListFilter<'a> {
    pub(crate) fn new(origin: ListOrigin<'a>) -> Self {
        ListFilter {
            origin,
            regex_rules: 0,
            probed_exceptions: 0,
            dropped_regex_rules: 0,
        }
    }

    fn keeps_regex(&mut self, line: &str) -> bool {
        let Some(pattern) = regex_pattern(line) else {
            return true;
        };
        if self.regex_rules >= MAX_REGEX_RULES || !regex_is_bounded(pattern) {
            return false;
        }
        self.regex_rules += 1;
        true
    }

    pub(crate) fn fate(&mut self, line: &str) -> LineFate {
        if !self.keeps_regex(line) {
            self.dropped_regex_rules += 1;
            return LineFate::DroppedRegex;
        }
        if self.origin.refuses(line) || is_match_all_exception(line) {
            return LineFate::IgnoredException;
        }
        if !exception_needs_probe(line) {
            return LineFate::Keep;
        }
        if self.probed_exceptions >= MAX_PROBED_EXCEPTIONS {
            return LineFate::IgnoredException;
        }
        self.probed_exceptions += 1;
        if probe_exception(line) {
            return LineFate::IgnoredException;
        }
        LineFate::Keep
    }
}

/// Can only a probe tell whether this exception rule matches every address?
/// False for a line that is not an exception, and for two kinds that cannot
/// match a probe address, so the probe would say no:
///
/// * a host-anchored rule (`@@||host...`, a literal first character);
/// * a rule whose pattern (`rule_pattern`: the text before the last `$`, as
///   `adblock` splits it) is plain text: no `*` or `^`, no `|` anchor, not a `/regex/`. `adblock`
///   matches such a pattern as a substring of the lower-case URL, and options
///   only narrow it, so it matches a probe address only when the address
///   contains it. `@@x123` is not probed; `@@http`, `@@.` and `@@e` are, and
///   they match.
///
/// The probe is exact for these, not a guess: skipping it gives the same
/// answer, only faster.
fn exception_needs_probe(line: &str) -> bool {
    let Some(rest) = line.trim().strip_prefix("@@") else {
        return false;
    };
    let pattern = rule_pattern(rest);
    if pattern
        .strip_prefix("||")
        .and_then(|p| p.chars().next())
        .is_some_and(|c| c.is_ascii_alphanumeric())
    {
        return false;
    }
    let plain = !pattern.contains(['*', '^', '|'])
        && !(pattern.len() > 1 && pattern.starts_with('/') && pattern.ends_with('/'));
    if !plain {
        return true;
    }
    let pattern = pattern.to_ascii_lowercase();
    PROBE_URLS.iter().any(|(url, _)| url.contains(pattern.as_str()))
}

/// The URL pattern of a network rule (the `@@` already cut off): the text
/// before the last `$`, where `adblock` cuts the options off
/// (`AbstractNetworkFilter::parse`). `exception_needs_probe` must split as the
/// engine does, or skipping the probe would not be exact. The other splits
/// here each err to their own safe side: `split_options` keeps a `$` with a `/`
/// after it in the pattern (a longer regex to bound), and `option_tokens` reads
/// after every `$` (more options to refuse).
fn rule_pattern(rule: &str) -> &str {
    rule.rfind('$').map_or(rule, |i| &rule[..i])
}

#[cfg(test)]
thread_local! {
    static PROBES: std::cell::Cell<usize> = const { std::cell::Cell::new(0) };
}

/// How many exception probes this thread has run. For tests: a line must be
/// probed once per rebuild, not once per pass (issue #332).
#[cfg(test)]
pub(crate) fn probe_count() -> usize {
    PROBES.with(std::cell::Cell::get)
}

/// Does this exception rule apply to arbitrary addresses? Only for a line
/// that `exception_needs_probe`.
///
/// It tests the effect, not the pattern text: the rule is compiled alone,
/// and asked about the probe addresses above, for every request type, as
/// first party and as third party, from a first party that no `$domain=`
/// option names. A rule that applies to any of them is not scoped to a
/// site or a path, so it would switch off blocking for that type of
/// request everywhere (`@@http`, `@@.`, `@@/./`, `@@||*`, `@@*$script`).
///
/// A host-anchored rule (`@@||host...`) needs a literal first character
/// and is not tested: it is scoped by its host (`exception_needs_probe`). A host that is a whole public
/// suffix (`@@||com^`) is caught by `ListOrigin::refuses`, for the lists Aerie
/// does not ship.
///
/// The caller passes a `/regex/` exception through `ListFilter` first, so the
/// compile here is of a regex that is already known to be small.
///
/// It compiles an engine and runs 120 requests: about 50 µs. `ListFilter`
/// caps how many a list may run (`MAX_PROBED_EXCEPTIONS`).
fn probe_exception(line: &str) -> bool {
    #[cfg(test)]
    PROBES.with(|n| n.set(n.get() + 1));
    let mut set = FilterSet::new(false);
    set.add_filter_list(line.to_string(), parse_options());
    let engine = Engine::new_with_filter_set(set);
    for (url, host) in PROBE_URLS {
        for kind in PROBE_KINDS {
            for source in [host, PROBE_SOURCE] {
                let req = Request::preparsed(
                    url,
                    host,
                    source,
                    kind.as_filter_type(),
                    source != host,
                    "",
                );
                if engine
                    .check_network_request_subset(&req, false, true)
                    .exception
                    .is_some()
                {
                    return true;
                }
            }
        }
    }
    false
}

/// Finds the registrable domain of a host for `adblock`'s cosmetic
/// matching. The embedded public suffix list is not compiled in (no extra
/// crate to vet), so this is a heuristic: the last two labels, or the last
/// three when the second last is a common generic label (`co`, `com`,
/// `org`...) and the last is a two letter country code (`example.co.uk`).
/// IP addresses and single labels are kept whole. The only effect of a
/// wrong answer is on entity rules (`site.*##rule`) for unusual suffixes:
/// a hide that should apply may not. It cannot make a hide apply to a site
/// it should not, because `domain##rule` matching uses the full host.
pub struct AerieDomainResolver;

impl adblock::url_parser::ResolvesDomain for AerieDomainResolver {
    fn get_host_domain(&self, host: &str) -> (usize, usize) {
        let whole = (0, host.len());
        if host.contains(':') || host.chars().all(|c| c.is_ascii_digit() || c == '.') {
            return whole;
        }
        let dots: Vec<usize> = host.match_indices('.').map(|(i, _)| i).collect();
        let Some(&last_dot) = dots.last() else {
            return whole;
        };
        let tld = &host[last_dot + 1..];
        let keep = match dots.len() {
            0 | 1 => return whole,
            n => {
                let second = &host[dots[n - 2] + 1..last_dot];
                let generic = matches!(
                    second,
                    "co" | "com" | "org" | "net" | "gov" | "edu" | "ac" | "or" | "ne" | "go"
                );
                if generic && tld.len() == 2 { 3 } else { 2 }
            }
        };
        if dots.len() < keep {
            return whole;
        }
        (dots[dots.len() - keep] + 1, host.len())
    }
}

static INSTALL_RESOLVER: Once = Once::new();

/// Install `AerieDomainResolver` for `adblock`, once per process. A
/// resolver set by someone else stays.
fn install_domain_resolver() {
    INSTALL_RESOLVER.call_once(|| {
        let _ = adblock::url_parser::set_domain_resolver(Box::new(AerieDomainResolver));
    });
}

/// Cosmetic rule markers that are not plain element hiding: HTML filtering,
/// scriptlets, procedural cosmetics and style injection, and their
/// exceptions. Lines with one of these are dropped.
const NON_PLAIN_COSMETIC_MARKERS: [&str; 6] = ["#?#", "#@?#", "#$#", "#@$#", "#%#", "#@%#"];

/// What a list line is, as far as Aerie cares.
enum LineKind<'a> {
    Network,
    /// `##` or `#@#` with the selector text that follows.
    PlainHide(&'a str),
    /// A cosmetic rule Aerie does not keep.
    OtherCosmetic,
}

fn classify_line(line: &str) -> LineKind<'_> {
    if line.starts_with('!') {
        return LineKind::Network; // a comment; the parser ignores it
    }
    let plain = [
        line.find("##").map(|i| (i, 2)),
        line.find("#@#").map(|i| (i, 3)),
    ]
    .into_iter()
    .flatten()
    .min_by_key(|(i, _)| *i);
    let other = NON_PLAIN_COSMETIC_MARKERS
        .iter()
        .filter_map(|m| line.find(m))
        .min();
    match (plain, other) {
        (Some((i, len)), None) => LineKind::PlainHide(&line[i + len..]),
        (Some((i, len)), Some(o)) => {
            if i < o {
                LineKind::PlainHide(&line[i + len..])
            } else {
                LineKind::OtherCosmetic
            }
        }
        (None, Some(_)) => LineKind::OtherCosmetic,
        (None, None) => LineKind::Network,
    }
}

/// Procedural selector syntax. Aerie builds plain stylesheets, so a selector
/// with one of these would do nothing at best; `is_safe_selector` refuses it.
pub(crate) const PROCEDURAL_MARKERS: [&str; 15] = [
    ":has-text(",
    ":-abp-has(",
    ":-abp-contains(",
    ":contains(",
    ":xpath(",
    ":matches-css",
    ":matches-attr(",
    ":matches-media(",
    ":matches-path(",
    ":min-text-length(",
    ":upward(",
    ":nth-ancestor(",
    ":watch-attr(",
    ":others(",
    ":style(",
];

/// Is this CSS selector text fit to put in a stylesheet that Aerie writes?
///
/// Strict on purpose. The text comes from a filter list, and a stylesheet
/// is built from it. Allowed: plain selector text with balanced brackets,
/// parentheses and quotes (quotes only inside them). Refused: anything
/// that could end the rule or start another (`{`, `}`, `;`), comments,
/// backslash escapes, `<`, `@`-rules, `url(`, control characters, the
/// scriptlet and HTML-filter prefixes (`+js(`, `^`), the action pseudos
/// `:style(` and `:remove(`, and anything over `MAX_SELECTOR_BYTES`.
pub fn is_safe_selector(selector: &str) -> bool {
    if selector.is_empty() || selector.len() > MAX_SELECTOR_BYTES || selector.trim().is_empty() {
        return false;
    }
    if selector.starts_with(['+', '^', '@']) {
        return false;
    }
    if PROCEDURAL_MARKERS.iter().any(|m| selector.contains(m)) {
        return false;
    }
    let lower = selector.to_ascii_lowercase();
    if lower.contains("url(")
        || lower.contains(":style(")
        || lower.contains(":remove(")
        || lower.contains("/*")
        || lower.contains("*/")
    {
        return false;
    }
    let mut quote: Option<char> = None;
    let mut brackets = 0usize;
    let mut parens = 0usize;
    for c in selector.chars() {
        if c.is_control() || matches!(c, '{' | '}' | ';' | '<' | '\\') {
            return false;
        }
        if let Some(q) = quote {
            if c == q {
                quote = None;
            }
            continue;
        }
        match c {
            '"' | '\'' => {
                if brackets == 0 && parens == 0 {
                    return false;
                }
                quote = Some(c);
            }
            '@' => return false,
            '[' => brackets += 1,
            ']' => match brackets.checked_sub(1) {
                Some(n) => brackets = n,
                None => return false,
            },
            '(' => parens += 1,
            ')' => match parens.checked_sub(1) {
                Some(n) => parens = n,
                None => return false,
            },
            _ => {}
        }
    }
    quote.is_none() && brackets == 0 && parens == 0
}

/// The stylesheet that hides `selectors`: one `selector{display:none!important}`
/// line each, sorted, without duplicates. A selector that fails
/// `is_safe_selector` is skipped. Stops at `MAX_COSMETIC_SELECTORS` rules
/// or `MAX_COSMETIC_CSS_BYTES` bytes. One rule per selector, because a
/// selector that a browser cannot parse voids a whole comma list.
pub fn hide_stylesheet<S: AsRef<str>>(selectors: impl IntoIterator<Item = S>) -> String {
    const TAIL: &str = "{display:none!important}\n";
    let safe: BTreeSet<String> = selectors
        .into_iter()
        .filter(|s| is_safe_selector(s.as_ref()))
        .map(|s| s.as_ref().to_string())
        .collect();
    let mut css = String::new();
    for (count, selector) in safe.iter().enumerate() {
        if count >= MAX_COSMETIC_SELECTORS
            || css.len() + selector.len() + TAIL.len() > MAX_COSMETIC_CSS_BYTES
        {
            break;
        }
        css.push_str(selector);
        css.push_str(TAIL);
    }
    css
}

/// Whitespace-separated class names or ids from a page, as a set: no
/// control characters, none over `MAX_TOKEN_BYTES`, at most `MAX_PAGE_TOKENS`.
fn page_tokens(text: &str) -> BTreeSet<&str> {
    text.split_ascii_whitespace()
        .filter(|t| t.len() <= MAX_TOKEN_BYTES && !t.chars().any(char::is_control))
        .take(MAX_PAGE_TOKENS)
        .collect()
}

fn is_web_url(url: &str) -> bool {
    url.len() <= MAX_URL_BYTES
        && ["http://", "https://"].iter().any(|p| {
            url.get(..p.len())
                .is_some_and(|s| s.eq_ignore_ascii_case(p))
        })
}

/// The result of `sanitize_list_report`.
#[derive(Debug, PartialEq, Eq)]
pub struct SanitizedList {
    /// The list text that is safe to parse.
    pub text: String,
    /// The exception rules that were left out because they match every
    /// address (at most `MAX_REPORTED_RULES`, each cut to `MAX_LINE_BYTES`).
    pub ignored_exceptions: Vec<String>,
    /// How many `/regex/` rules were dropped: too big to compile within
    /// `MAX_REGEX_COMPILED_BYTES`, or past `MAX_REGEX_RULES`.
    pub dropped_regex_rules: usize,
    /// True when the deadline ran out and the rest of the text was dropped.
    /// A caller that builds an engine must treat this as `Timeout`.
    pub timed_out: bool,
}

/// Most ignored rules kept in a report, so a hostile list cannot make the
/// report big.
pub const MAX_REPORTED_RULES: usize = 20;

/// Make list bytes safe to parse: lossy UTF-8, NULs and carriage returns
/// gone, over-long lines and exception rules that match every address
/// dropped, and every cosmetic rule that is not a plain hide with a safe
/// selector dropped. Never fails and never panics. For a list Aerie ships
/// (`ListOrigin::BuiltIn`); any other list goes through
/// `sanitize_list_report_with`.
pub fn sanitize_list(bytes: &[u8]) -> String {
    sanitize_list_report(bytes).text
}

/// `sanitize_list` with a smaller line limit. The user's own rules (issue
/// #107) use it with `custom::MAX_CUSTOM_LINE_BYTES`, and the report of
/// `custom::analyze_custom_rules` is built from this same function, so what
/// the report says is dropped is what the engine drops.
pub fn sanitize_list_with_line_limit(
    bytes: &[u8],
    max_line_bytes: usize,
    origin: ListOrigin<'_>,
) -> String {
    sanitize_list_report_with(bytes, max_line_bytes, origin).text
}

/// Like `sanitize_list`, and also says which exception rules were ignored,
/// so the caller can log them. For a list Aerie ships, as `sanitize_list`.
pub fn sanitize_list_report(bytes: &[u8]) -> SanitizedList {
    sanitize_list_report_with(bytes, MAX_LINE_BYTES, ListOrigin::BuiltIn)
}

/// `sanitize_list_report` with the line limit and the list's origin given by
/// the caller.
pub fn sanitize_list_report_with(
    bytes: &[u8],
    max_line_bytes: usize,
    origin: ListOrigin<'_>,
) -> SanitizedList {
    sanitize_list_report_until(bytes, max_line_bytes, Instant::now() + SANITIZE_BUDGET, origin)
}

/// `sanitize_list_report_with` that stops at `deadline`: the lines after it
/// are dropped. The clock is read on every line, because one line can be a
/// regex.
pub(crate) fn sanitize_list_report_until(
    bytes: &[u8],
    max_line_bytes: usize,
    deadline: Instant,
    origin: ListOrigin<'_>,
) -> SanitizedList {
    let text = String::from_utf8_lossy(bytes);
    let mut out = String::with_capacity(text.len());
    let mut ignored_exceptions = Vec::new();
    let mut filter = ListFilter::new(origin);
    let mut timed_out = false;
    for line in text.split('\n') {
        if Instant::now() >= deadline {
            timed_out = true;
            break;
        }
        let line = line.trim_end_matches('\r');
        match line_outcome(line, max_line_bytes, &mut filter) {
            LineOutcome::Kept => {}
            LineOutcome::IgnoredException => {
                if ignored_exceptions.len() < MAX_REPORTED_RULES {
                    ignored_exceptions.push(line.to_string());
                }
                continue;
            }
            LineOutcome::Skipped | LineOutcome::DroppedRegex | LineOutcome::NotKept => continue,
        }
        out.push_str(line);
        out.push('\n');
    }
    SanitizedList {
        text: out,
        ignored_exceptions,
        dropped_regex_rules: filter.dropped_regex_rules,
        timed_out,
    }
}

/// What the per-line steps that every list goes through make of one line.
#[derive(Debug, PartialEq, Eq)]
pub(crate) enum LineOutcome {
    /// Longer than the line cap, or holds a NUL: skipped before the filter
    /// sees it.
    Skipped,
    /// `LineFate::DroppedRegex`.
    DroppedRegex,
    /// `LineFate::IgnoredException`.
    IgnoredException,
    /// The filter kept it, but `keeps_line` drops it from the sanitized text.
    NotKept,
    /// Goes into the sanitized text, and so to the engine.
    Kept,
}

/// The per-line steps that `sanitize_list_report_until`, `lists::scan_list`
/// and the custom-rules report (`custom::judge`) share, so the report and the
/// engine cannot drift: skip a line over `max_line_bytes` or with a NUL, then
/// `ListFilter::fate`, then `keeps_line`. |line| has its `\r` trimmed.
pub(crate) fn line_outcome(line: &str, max_line_bytes: usize, filter: &mut ListFilter<'_>) -> LineOutcome {
    if line.len() > max_line_bytes || line.contains('\0') {
        return LineOutcome::Skipped;
    }
    match filter.fate(line) {
        LineFate::Keep => {}
        LineFate::DroppedRegex => return LineOutcome::DroppedRegex,
        LineFate::IgnoredException => return LineOutcome::IgnoredException,
    }
    if keeps_line(line) {
        LineOutcome::Kept
    } else {
        LineOutcome::NotKept
    }
}

/// After `ListFilter::fate` kept it: does the sanitized text keep this line?
/// Network rules and comments, and plain hides with a safe selector.
pub(crate) fn keeps_line(line: &str) -> bool {
    match classify_line(line) {
        LineKind::Network => true,
        LineKind::PlainHide(selector) => is_safe_selector(selector),
        LineKind::OtherCosmetic => false,
    }
}

impl FilterEngine {
    /// An engine with no rules. It blocks nothing.
    pub fn empty() -> Self {
        Self::from_filter_set(FilterSet::new(false))
    }

    fn from_filter_set(set: FilterSet) -> Self {
        install_domain_resolver();
        FilterEngine {
            engine: Engine::new_with_filter_set(set),
        }
    }

    /// Compile filter lists (EasyList syntax) into one engine, as lists Aerie
    /// ships (`ListOrigin::BuiltIn`): the build tool's path. Lines that
    /// do not parse are skipped, as `adblock` does. A list over
    /// `MAX_LIST_BYTES` is an error and nothing is built.
    pub fn from_lists<'a>(lists: impl IntoIterator<Item = &'a [u8]>) -> Result<Self, LoadError> {
        Self::from_lists_within(lists, SANITIZE_BUDGET)
    }

    /// `from_lists` with the time `sanitize_list` gets for each list. A list
    /// that needs more is `LoadError::Timeout`, not a shortened list.
    pub(crate) fn from_lists_within<'a>(
        lists: impl IntoIterator<Item = &'a [u8]>,
        sanitize_budget: Duration,
    ) -> Result<Self, LoadError> {
        let mut set = FilterSet::new(false);
        for list in lists {
            if list.len() > MAX_LIST_BYTES {
                return Err(LoadError::TooLarge);
            }
            let report = sanitize_list_report_until(
                list,
                MAX_LINE_BYTES,
                Instant::now() + sanitize_budget,
                ListOrigin::BuiltIn,
            );
            if report.timed_out {
                return Err(LoadError::Timeout);
            }
            set.add_filter_list(report.text, parse_options());
        }
        Ok(Self::from_filter_set(set))
    }

    /// Load a serialized engine, as `serialize` wrote it. On error the
    /// receiver is left as it was.
    pub fn load_serialized(&mut self, bytes: &[u8]) -> Result<(), LoadError> {
        if bytes.len() > MAX_SERIALIZED_BYTES {
            return Err(LoadError::TooLarge);
        }
        let mut next = Engine::default();
        next.deserialize(bytes).map_err(|_| LoadError::BadEngine)?;
        self.engine = next;
        Ok(())
    }

    /// The compact form that `load_serialized` reads. Only valid for the
    /// same version of this crate and of `adblock`.
    pub fn serialize(&self) -> Vec<u8> {
        self.engine.serialize()
    }

    /// Should this request be blocked? Exception rules (`@@`) win over
    /// ordinary block rules, and `$important` rules win over exceptions.
    pub fn should_block(&self, request: &RequestInfo<'_>) -> bool {
        if request.url.is_empty() || request.hostname.is_empty() {
            return false;
        }
        let req = Request::preparsed(
            request.url,
            request.hostname,
            request.source_hostname,
            request.kind.as_filter_type(),
            request.third_party,
            "",
        );
        self.engine.check_network_request(&req).should_block()
    }

    /// The stylesheet to inject into a page as soon as it commits: rules
    /// for this site, and the generic rules that do not start with a class
    /// or id. Empty for a URL that is not http(s). See `hide_stylesheet`.
    pub fn cosmetic_stylesheet(&self, page_url: &str) -> String {
        if !is_web_url(page_url) {
            return String::new();
        }
        install_domain_resolver();
        let resources = self.engine.url_cosmetic_resources(page_url);
        hide_stylesheet(resources.hide_selectors)
    }

    /// The generic rules for the classes and ids that a page uses (each a
    /// whitespace-separated list). Empty when the site has a `$generichide`
    /// exception or the URL is not http(s). Pass the page's classes and ids
    /// when it has loaded, and again when more appear.
    pub fn generic_stylesheet(&self, page_url: &str, classes: &str, ids: &str) -> String {
        if !is_web_url(page_url) {
            return String::new();
        }
        install_domain_resolver();
        let resources = self.engine.url_cosmetic_resources(page_url);
        if resources.generichide {
            return String::new();
        }
        let selectors = self.engine.hidden_class_id_selectors(
            page_tokens(classes),
            page_tokens(ids),
            &resources.exceptions,
        );
        hide_stylesheet(selectors)
    }
}

mod lists;
pub use lists::{ListCheck, ListError, ListInput, check_list};

#[cfg(test)]
mod tests;
