# Native ad blocking (the Filter Engine)

Aerie blocks ads and trackers in the browser itself. The engine is Brave's
adblock-rust (MPL-2.0, used unmodified). The lists are EasyList and EasyPrivacy.
Aerie wrote its own bridge, service and request proxy; it did not copy
brave-core. Decisions and reasons: [ADR 0001](adr/0001-native-adblock-engine.md).

## Status

The engine, the proxy (including redirect hops) and the build steps are written, and Helium's bundled
uBlock Origin is removed: `patches/helium-drop.txt` drops its six patches, `patches/helium-adapt.txt` replaces
two Helium patches whose hunks sat next to it, and the build does not download its assets. Manifest V2 support is
a different patch (`ungoogled-chromium/extensions-manifestv2.patch`) and stays, so users can install uBlock Origin
themselves. Aerie keeps MV2 only as long as Helium carries it. It does not patch MV2 back in or host MV2
extensions ([ADR 0001](adr/0001-native-adblock-engine.md#amendment-issue-76-2026-11-08-manifest-v2)). On a real
build, `./aerie bench --check ad_blocking --check mv2_extension` is the proof. The Patch Layer
feature and every dropped patch are explained in [helium-dependency-ledger.md](helium-dependency-ledger.md).

The two adapted Helium patches are pinned by sha256 to Helium's originals, so a Helium bump that touches them
fails `./aerie patches check` until they are re-cut. The method is in CONTRIBUTING.md ("Re-cutting an adapted
patch"). Helium's onboarding page, which offered a uBlock Origin toggle, is no longer downloaded: Aerie
has its own setup page ([onboarding.md](onboarding.md)).

## How a request is judged

```
renderer ──Mojo──> AdblockProxyingURLLoaderFactory ──> network service
                          │  (browser process, UI thread)
                          ▼
                   FilterEngineService ──posts──> its own sequence ──> AdblockEngine ──cxx──> adblock-rust
```

- `ChromeContentBrowserClient::WillCreateURLLoaderFactory` calls
  `aerie_adblock::MaybeProxyURLLoaderFactory` (one hook patch,
  `patches/adblock/0001-hook-url-loader-factory.patch`). It puts the proxy in the
  factory chain for document sub-resources, subframe navigations, workers, service
  workers, prefetch and early hints. Downloads and DevTools requests are not covered.
- The proxy runs in the browser process. The renderer holds the other end of a
  Mojo pipe. A compromised renderer cannot skip, read or change the verdict.
  The GN `visibility` of every Aerie target lists only `//chrome/browser:core`,
  so no renderer target can depend on them.
- `ClassifyRequest` (pure code, unit tested) turns a request into: URL, host,
  first party host, request type, third party or not. The first party is the
  top-level site: the request's trusted `IsolationInfo`, else the factory's (the
  hook passes it), else the initiator. So an ad iframe's own pixels are third
  party to the page, and a reload of an ad subframe knows its page. Third party
  uses Chromium's public suffix list (`SameDomainOrHost`), so adblock-rust's own
  domain resolver is never needed. It skips: non-http(s) URLs, main-frame
  documents, and first parties that are browser pages or extensions. Only
  beacons and `<a ping>` are pings; embed and object are `object`.
- `FilterEngineService` owns the one engine of the process. It is owned by a
  `ChromeBrowserMainExtraParts` (`chrome/browser/aerie_adblock`, hook patch
  `0004`): created before any profile, destroyed at shutdown. There is no
  singleton. Factories hold a `WeakPtr` and abort requests once it is gone. The
  engine lives on a thread pool sequence. The load and every query are posted to that
  sequence, so a query that comes before the load ends runs after it: requests
  are held until the engine is ready, never let through unchecked. A rebuild from
  lists (`ReplaceLists`) does not run there (issue #332): the lists are read,
  checked and compiled on a second thread pool sequence (`MayBlock`,
  `USER_VISIBLE`), one build at a time, and the new engine is swapped in by one
  short task on the engine's sequence. Queries during a build get the old engine;
  the last `ReplaceLists` call is the one whose engine stays; a build that ends
  after the service is gone is dropped.
- **Redirects.** A judged request that is allowed is wrapped in an
  `AdblockProxyingURLLoader` (one per request). It forwards every
  `URLLoaderClient` call and `SetPriority`, and when the client answers a
  redirect with `FollowRedirect()` it judges the target (the client's URL if it
  names one) with the same top-level-site context as the first URL. The request
  for the new URL only starts when `FollowRedirect()` reaches the network
  service, so a blocked hop never goes out: the client gets
  `ERR_BLOCKED_BY_CLIENT` and the network request is cancelled. Requests that are
  never judged (main frames, non-http, browser pages) skip the wrapper. This
  Chromium's `URLLoader` interface has only `FollowRedirect` and `SetPriority`
  (no pause or resume calls).
- A blocked request fails with `net::ERR_BLOCKED_BY_CLIENT`. Nothing else about a
  request changes.
- If the shipped engine cannot be loaded, the browser crashes with a `CHECK`
  (after recording `Aerie.Adblock.EngineLoadSuccess=false`). The engine ships
  inside the build, so a failure means the build is broken, and failing open is
  not allowed. The build makes this a "cannot happen" case (see below).
- Histograms (declared in `overlay/tools/metrics/histograms/metadata/aerie/`):
  `Aerie.Adblock.EngineLoadSuccess`, `EngineLoadTime`, `RequestBlocked`. The Bench
  reads them.

Phishing and malware domain lists are a second category of the Filter Engine, with their own interstitial:
see [phishing-protection.md](phishing-protection.md).

Not covered: WebSocket blocking and main-frame blocking (both out of scope in
the issue). User controls are in [the section below](#user-controls-issue-10).

## User controls (issue #10)

[ADR 0003](adr/0003-user-managed-filter-lists.md) has the decisions. The parts:

| Part | What |
| --- | --- |
| Aerie Guard section of Settings, `chrome://settings/aerieGuard` (issue #103) | A top-level Lit route (`settings-aerie-guard-page`, in `chrome/browser/resources/settings/aerie_guard_page`; patches `0022` to `0025` and `0027`), with an entry in the left menu. It has: the switch "Show the number of blocked items on the Guard icon" (the profile pref `aerie.guard.show_blocked_count`, on by default; when it is off the icon has no number and its tooltip still states the count), the switch for the automatic update, and the list of sites where blocking is off, with a field to add one. The Settings handler `AerieGuardSettingsHandler` (`chrome/browser/ui/webui/aerie_guard_settings`) wraps `FilterListManager`. It is added only to `chrome://settings`. Its messages are promises (`sendWithPromise`): `aerieGuard.getState`, `addList`, `removeList`, `updateList`, `updateAll`, `setListEnabled`, `setException`, `setAutoUpdate`, `setCustomRules`; each answers with the state or rejects for an argument of the wrong type or longer than 4096 characters (1 MiB for the text of `setCustomRules`). Since issue #104 the page lists every filter list with its rule count, the number of exception rules it ignores (rules that match every address), where its copy comes from, its update status ("Updating", "Updated", "Update failed" with a Retry button, which is the same call as "Update now") and the last error, and a switch to turn the list on or off. The rule count of a list that was never downloaded is counted from the copy the build shipped, when the browser starts (nothing is fetched). EasyPrivacy and custom lists can be turned off; EasyList cannot, because it carries most of the cosmetic hiding, and the manager refuses it whatever the page sends (`listError: "required"`). A list that is off keeps its file, is left out of the engine and is not fetched by "update all" or the daily update; only removing a custom list deletes its file. Since issue #107 the page has a text box for the user's own filter rules (below). Since issue #105 the page also has the catalogue (below); lists the user adds by address have their own section (issue #108, below). Settings always opens in the regular profile, so it never shows or sets an incognito exception. |
| Your own filter rules (issue #107) | A text box in the Guard section of Settings, saved as the list with id `custom` (the file `lists/custom.txt` next to the other lists; its entry in `state.json` has no address and is never fetched, so `updateAll`, the schedule and `updateList` skip it). The text goes through the message `aerieGuard.setCustomRules [text]` and is bounded and parsed in the browser process by the Rust core (`aerie_adblock_core::custom::analyze_custom_rules`) before anything is saved or applied: more than 256 KiB, more than 10 000 lines or text that is not UTF-8 is refused whole (`customError`: `too_large`, `too_many_lines`, `not_text`, also `timeout` and `unwritable`) and the saved rules keep blocking; a line over 4 KiB or with a NUL byte is dropped. The handler passes at most 1 MiB to the manager, which does the real bound. Every dropped or ignored line is reported with its line number, a fixed reason code and the line cut to 200 bytes (at most 100 are listed; the counts are complete): `scriptlet`, `html_filter`, `procedural`, `style_injection`, `unsafe_selector`, `too_long`, `contains_nul`, `unparseable` (dropped) and `matches_every_address` (an exception rule that would match every address; ignored). Scriptlets are dropped like in every other list (ADR 0002): Aerie has no trusted-scriptlet permission. The file holds the text as the user saved it, so the box shows it again after a restart; every build of the engine runs it through `sanitize_list` again and a restart analyses it again. A text of only hide rules is a valid list here (a downloaded list with no network rule is still refused). Saving rebuilds the engine at once, with no restart; a blank text removes the rules and the file; the list can be turned off like any other and a save keeps the switch where it is. The line under the box counts the rules of the saved text and says "In use" only while the entry is on and its last rebuild did not fail; otherwise it says "Not in use" with the same counts. Each count is an ICU plural string built by the handler ("1 blocking rule", "2 hiding rules"; issue #204); a kind with no rules is left out, and with no rules at all the line says "Nothing in use: no rules saved." or "Not in use: no rules saved." The page shows the text and every reported rule as text content only (a property of the text box and a text node of a `<code>` element), never as markup or script, and every sentence is a grd string. If the rebuild fails for a reason that is not the text (a timeout shared with the other lists), the file stays and saving again tries once more. Nothing here makes a request. |
| Regional suggestions (issue #106) | The handler's state carries `suggested`, the catalogue ids of the regional lists whose `langs` fit the browser: `SuggestCatalogueIds(locale, accept_languages, table)` in `browser/catalogue.cc` is a pure function of `g_browser_process->GetApplicationLocale()`, the `intl.accept_languages` pref (comma separated tags with optional `;q=` weights) and the table, with only the language subtag and no case. The page shows them in a group "Suggested for your languages" at the top of the catalogue (the same rows and the same switch as every category, so a list is on the page once) and, until it is dismissed, in a one-time card at the top of the Guard section. Dismissing is the profile pref `aerie.guard.language_card_dismissed` (message `aerieGuard.dismissLanguageCard`). A suggestion is never turned on by itself and nothing is fetched until the user turns a list on through the catalogue switch; there is no network lookup. Bench step: `regional_suggestions`, and `zero_traffic` in a German locale. |
| Subscriptions by address (issue #108) | Under the list of filter lists, the field "Address of the filter list" and the button Subscribe (`aerieGuard.addList`), with a note that the server that hosts a list learns the computer's IP address each time the browser downloads it. The handler refuses what the manager refuses and the page shows its own string for the code in `addErrorCode`: `insecure_url` (not https), `non_public_url` (https on the user's own network), `duplicate` and `too_many` (at most `kMaxCustomLists`, 20, lists by address; every list in use is also capped by `kMaxListsInUse`, 30). A list by address is one row of the list of lists: its title, address, rule count, when it was updated and its last error, with Update now (the existing `updateList`, through the fetcher), View source, Unsubscribe (both shown when the handler's `canViewSource` flag for the list is true; View source rejects the promise with `open_failed` when no tab opens and the page shows its generic error) (`removeList`, which deletes the file) and the on/off switch. The title is the `! Title:` line of the saved header (`ParseListTitle()` in `browser/list_title.*`: at most 50 lines and 4 KiB, never past the first rule, 100 bytes, no control characters, trimmed; markup stays text); with no title the row shows the address. View source (`aerieGuard.viewSource`, by list id only) opens `chrome://aerie-list-source/<id>` (`aerie://list-source/<id>`) in a new tab (patch `0030`, `AerieListSourceUI` next to the Settings handler). It is a `text/plain` document served from the saved copy (`FilterListManager::ReadListSource()`, which fails on any failed read, so a file over the size cap serves no text instead of a cut-short list), with `default-src 'none'` and no framing, so the list runs nothing and is never rendered as HTML; the manager accepts the id of a list added by address only (not an address, a built-in list, a catalogue list or the user's own rules) and the remote address is never opened. The page is a WebUI, so a web page cannot navigate to it or frame it, and its config is enabled for a regular profile only (`IsWebUIEnabled()`): an incognito or guest window cannot load it, because the saved lists are the regular profile's. It is served as `text/plain` with no charset: the data source API takes a mime type only, and `text/plain; charset=utf-8` ends up in `document.contentType` while the page still decodes as windows-1252 (tried in a browser test), so a non-ASCII character of a list shows in that encoding. Chromium's `URLDataManagerBackend::GetHeaders()` does not add `X-Content-Type-Options: nosniff` to a chrome:// data source response and the data source API has no hook for it, so the header is not sent; the type is explicit and the document has no resource to sniff. The strings are in patch `0031`. No new endpoint: a list is fetched from its own address by the existing fetcher. |
| Catalogue (issue #105) | A searchable set of lists from their publishers in the Guard section of Settings, grouped as Annoyances, Cookie notices, Social, Privacy and Regional. `components/aerie_adblock/catalogue.json` is the source; `generate_catalogue.py` turns it into the C++ table (`browser/catalogue.h`) and refuses an entry whose licence is not on the allow-list (`GPL-3.0`, `GPL-3.0-or-CC-BY-SA-3.0`, `CC-BY-3.0`, `CC-BY-SA-3.0`, `MPL-2.0`), whose address is not https or that is on by default. The page sends a catalogue id (`aerieGuard.setCatalogueList`), never an address, and the manager refuses any id that is not in the table. Nothing is bundled: a list is downloaded from its publisher when the user turns it on, then on the daily schedule. At most 30 lists and 32 MiB of copies are in use at once; the engine rebuild enforces the size cap on the text it reads, so a state file that lies about sizes does not get past it. Lists outside the EasyList family ship on the licence line of their own header: Liste FR (`CC-BY-SA-3.0`), the uBlock Origin and AdGuard lists (`GPL-3.0`) and the EasyList Cookie List (`CC-BY-3.0`). Not in the catalogue, on purpose: URLhaus (its CC0 licence could not be confirmed offline; it would also overlap the local phishing and malware lists of issue #11, see [phishing protection](phishing-protection.md)), AdGuard Tracking Protection (about 16 MB in the standard and in the optimized variant, for the uBlock and the Chromium flavour alike, so over the 5 MiB download cap; the optimized variant also has no licence line), EasyList Spanish, China and Hebrew (the rule for the EasyList family: the header's licence line must lead to a text that covers that list by name. Germany, Italy, Spanish and China all point to `https://easylist.to/pages/licence.html`, which names EasyList Germany and EasyList Italy as covered and says that "subscriptions other than EasyList, EasyPrivacy, EasyList Germany and EasyList Italy, may be available under other conditions"; the Hebrew list has no licence line) and RU AdList (the served file states no licence). |
| `chrome://filters` | Rewritten to `chrome://settings/aerieGuard` by `ChromeContentBrowserClient::HandleWebUI` (patch `0024`), as `chrome://help` is. The old page and its `aerieFilters.*` messages are gone (patch `0009` added them, `0024` removes them). |
| `FilterListManager` | `components/aerie_adblock/browser/filter_list_manager.*`. Owns the settings, downloads, checks, rebuilds the engine, runs the schedule. Owned by the main parts, next to the service. |
| Aerie Guard icon | The icon in the address bar, a page action (issue #99; it replaced the toolbar button). The controller and the icon art are in `chrome/browser/ui/views/aerie_adblock`; patches `0014` to `0017` register the action, add its action item, create a controller for each tab and add its strings. It shows on `http` and `https` pages only (not on `chrome://`, `aerie://`, `file://` or the new tab page): a shield for blocking on, another for blocking off on this site, with the blocked count drawn into the image (empty for 0, 1 to 99, then `99+`; the same number is in the tooltip and the accessible name; the Settings switch "Show the number of blocked items on the Guard icon" removes the number from the image and leaves it in the tooltip and the accessible name). What it shows comes from the browser process only: the committed URL of the tab's main frame, the `FilterListManager` exceptions and the `PageBlockCounter` (`components/aerie_adblock/browser/guard_state.*`, which has the unit tests). Pressing it opens the Guard panel (issue #100), a bubble that hosts `chrome://aerie-guard.top-chrome`, the first Aerie Lit WebUI (page in `chrome/browser/resources/aerie_guard`, controller, handler and Mojo interface in `chrome/browser/ui/webui/aerie_guard`; patches `0018` to `0021`). Pressing the icon again closes it. The panel shows the site host and favicon, the blocked count (live), and the "Guard on this site" switch, which turns blocking off for the site and its subdomains, or on again, and reloads the tab. In an incognito window the switch says the change is for this private session only and is not saved; when a regular window saved an exception, the switch is disabled and says why. The Advanced section (collapsed until the user opens it; the panel remembers whether it was open) holds the "Hide leftover ad boxes" row (issue #101, see "Cosmetic hiding off for one site" below) and the "Fingerprinting protection" row (issue #102): a switch that turns the fingerprinting protection on or off for the site and its subdomains (it calls `helium_noise::SetHeliumNoiseEnabledForOrigin`, so the scope is the one of that helper), the state behind it (on, off for this site, "Off in Settings" with an "Open Settings" link and no switch when protection is off for the whole browser, or "Not available"), a "Reload this page to apply the change." prompt with a Reload button (the noise tokens are fixed when a navigation commits, so the open page keeps its old values until it reloads), and a collapsed read-only list of what the protection changes (`aerie_fingerprint::ProtectedSurfaces()`). Under the blocked count an expandable list, "Show what was blocked", shows the addresses `PageBlockCounter` kept (at most 200, each at most 256 characters, with a line "Showing the first 200 of N blocked requests" when the page blocked more). They reach the page as plain strings in `PanelState.blocked_urls` and are rendered as text; the list has no allow or block actions. In an incognito window the row says the change is for this private session only; it writes to the incognito content-settings map, never to the regular profile or to disk. The handler refuses a change when the state has no switch or the host is not one `CanSetHeliumNoiseForOrigin` accepts. There is no per-surface switch. The footer link "Aerie Guard settings..." opens the Aerie Guard section of Settings (`chrome://settings/aerieGuard`, in the regular profile also from an incognito window). The panel is Mojo only (no `chrome.send`, no message handler). The handler acts only on the tab and host the browser captured when the bubble opened (`GuardTarget`); the page sends a bool or an enum, never a host or URL; on each call a tab that is gone or shows another host is refused and the bubble closes. The page is never preloaded. The Bench check `aerie_guard_panel` loads the page directly in a tab and proves it has no `chrome.send` and that a switch call and a fingerprinting call change nothing in `state.json` or in the `HELIUM_NOISE` settings, then presses the icon through UI DevTools to open, close, navigate and open the panel again with the browser alive; the browser tests check that an ordinary frame cannot bind `aerie_guard.mojom` and that a web page cannot navigate to the panel's URL, and the fingerprinting row turns the real canvas value back on for `a.localhost` only after a reload, refuses a stale or missing target and an off-in-Settings state, and in an incognito window writes to the incognito map only (they run in the combined build, not here). Helium's `helium-hide-page-actions` flag hides all page actions, this icon included (see the [Helium dependency ledger](helium-dependency-ledger.md)). |
| `PageBlockCounter` | One per tab. Counts what the engine blocked for the tab's page, from the frame id the factory got (patch `0008`). Resets when the tab commits another document. It also keeps the addresses of the first 200 blocked requests of the page, each cut to 256 characters (`BlockedUrlList`, issue #110), for the list in the Guard panel: memory only, never logged or saved, cleared with the count, kept the same way in an incognito tab and dropped with the tab; the count itself is not bounded. Recorded in `Aerie.Adblock.PageBlockedCount` when the page is left. |

How it works:

- **Files.** `<user data dir>/AerieFilterLists/state.json` and `lists/<id>.txt`. They are shared by
  all profiles, like the engine. Every write is atomic. A damaged or hostile `state.json` gives
  safe defaults: ids must be `[a-z0-9]{1,32}`, custom ids must be the hash of their address, only
  known error texts are kept.
- **Built-in lists** (EasyList, EasyPrivacy) cannot be removed. EasyPrivacy can be turned off
  (`enabled` in `state.json`; a missing or damaged value means on); EasyList cannot. Their text is also packed into
  `resources.pak`, because a serialized engine cannot be merged with another list. While the user
  changes nothing, the shipped serialized engine is used. After a list changes, the engine is
  compiled from text on its own build sequence (about 0.2 s), without a restart, while the old
  engine keeps answering.
- **A download** (`FilterListFetcher`) is https only, with no cookies, no referrer, no cache,
  a 5 MiB cap and a 60 s timeout. A redirect that leaves https stops it. Loopback http is allowed
  only with `--aerie-test-allow-loopback-filter-lists` (the Bench), like the extension proxy.
- **A check** (`check_list` in `aerie_adblock_core`) runs before a download replaces anything:
  UTF-8 text without NUL, not an HTML page, at least one network rule (an ignored exception rule does not count), 10 s to parse. A list that
  fails keeps the old copy; its error shows on the page. A saved copy whose text fails to build
  later (not text, a web page, no rules, a file over 8 MiB) is dropped and the built-in list goes
  back to the shipped text. A rebuild that runs out of time, or cannot read a file, drops no copy
  (issue #333). A file that cannot be read shows no error: the old rules keep blocking and the next
  rebuild reads it again. Each list's check gets 10 s
  of its own (`FilterListManager::kCheckBudget`, passed to the Rust core) inside the 30 s the
  lists' checks share (`FilterEngineService::kBuildBudget`; the sanitize step after each check
  has its own time and does not count). A list past its own 10 s is too slow: it shows the
  timeout error, keeps its file, and is left out (a built-in list uses the shipped text) until a
  new copy is saved or the browser restarts; its error clears when its copy builds in time again.
  When the shared 30 s runs out first, no list is blamed and the old rules keep blocking. The
  rebuild is tried once more with a shared time of 10 s times the number of lists, or 30 s if that
  is more, so the shared time cannot run out before one list is past its own: the retry either
  builds or names the list that is too slow. If that retry also runs out of shared time,
  nothing changes until the next rebuild.
- **Schedule.** With automatic updates on (the default), all lists are fetched once a day while the
  browser runs. A fresh install waits a day for the first check, so a new profile makes no request
  at all (the Bench check `zero_traffic` depends on this). The only servers contacted are the
  lists' own addresses (see [network-endpoints.md](network-endpoints.md)). The day counts from
  the check, not from a success: a list that fails to download or check keeps its old copy, shows
  its error, and is not tried again until the next check a day later. There is no retry. The user
  can click Update for one list or all at any time.
- **Exceptions** are hosts. A request is never blocked when its top-level site is the host or a
  subdomain of it. They are read before the first request: the service holds requests until the
  settings are loaded. A change works at once and survives restart. The Aerie Guard icon reloads the
  page after a change so the effect shows. Turning blocking off for a site also turns cosmetic
  hiding off there: `FilterEngineService::IsCosmeticFilteringEnabled` (which the two stylesheet
  calls use) is false for an excepted site, besides what the policy says. Cosmetic queries wait
  for the settings like requests do.
- **Cosmetic hiding off for one site** (issue #101) is a second host set, `cosmetic_off` in the state file, with
  the same rules as exceptions: host plus subdomains, normalised by `NormalizeExceptionHost`, at most 1000 hosts,
  checked in `FromValue` (wrong types, bad or huge hosts are dropped, extra entries are cut). It turns only the
  hide sheets and the late watch off; network blocking stays on. An incognito window keeps its choices in memory
  per session (`SessionKey`), never writes them to the state file and drops them with the window. A choice the
  regular profile saved holds in incognito and cannot be undone there. `FilterListManager::Init()` installs the
  policy that reads these sets with `SetCosmeticFilteringPolicy`. The switch is the "Hide leftover ad boxes" row
  in the Advanced section of the Guard panel; changing it reloads the tab. The Bench check `cosmetic_site_switch`
  proves it.
- **Blocking levels** (issue #109): Aggressive or Standard, for the whole browser and for one site. Aggressive is
  what Aerie always did, and the default: a request that a list rule matches is blocked, to the page's own site and
  to other sites. In Standard a request to the page's own site (the same registrable domain, `third_party` false in
  the classified request) gets no verdict from the built-in lists, whatever rule matches, `$important` rules included;
  only the custom lists (added or subscribed to by the user) still judge it. A request to another site is judged by all
  lists in both levels. "Off" is not a level: it is the per-site exception above, and the Guard panel's row
  shows the three together (Aggressive, Standard, Off).
  - The rule comes from brave-core, `AdBlockEngineWrapper::ShouldStartRequest` (read on 2026-11-09): outside Aggressive,
    a first-party request gets no verdict from the default engine, and its `$important` rules go with it; a third-party
    request keeps the verdict. Brave also keeps a second engine (custom lists, subscriptions and lists with no
    `first_party_protections`) that always judges first-party requests, and forces Aggressive for pages of youtube.com.
    Aerie copies the second engine for custom lists: `AdblockEngine::LoadLists` also compiles the custom lists alone
    (`first_party_engine_`), and Standard asks that engine for a first-party request. A custom list's `$important` rule
    therefore blocks first party in Standard, as in Brave. Not copied: Aerie's built-in lists are all treated as having
    first-party protections (it does not read the `first_party_protections` flag of Brave's catalog), and it has no
    youtube.com rule, because the Guard panel would show Standard on a page that blocks as Aggressive.
  - The level is a browser-side value. `AdblockEngine::ShouldBlock(request, level)` takes it as an argument and the
    request carries none; `FilterEngineService::ShouldBlock` asks the policy that `FilterListManager::Init()` installs
    (`SetBlockingLevelPolicy`) for the top-level site's level on the UI thread. No renderer can set it. With no policy
    the level is Aggressive.
  - Storage: `default_level` and `levels` (host to level) in the state file, like the exceptions: host plus
    subdomains (the nearest host wins), normalised by `NormalizeExceptionHost`, at most 1000 hosts, checked in
    `FromValue` (an unknown level name is dropped; an unknown default is Aggressive). An incognito window keeps its
    own levels in memory per session, never writes them and drops them with the window. Its own choice wins over a
    saved one for that session only, so nothing is locked.
  - The Guard panel's row calls the Mojo method `SetBlockingLevel(BlockingLevel)`: the argument is an enum, the browser
    acts only on the tab and host it captured when the panel opened, and the tab reloads. Choosing a level while
    blocking is off turns blocking on in the same step. Off calls the existing `SetGuardOn(false)`. The global
    default is a menu in the Guard section of Settings (the message `aerieGuard.setDefaultLevel`, which accepts only
    `aggressive` and `standard`). A site that was given a level keeps it when the default changes. The Bench check
    `blocking_levels` is written to check the Standard and Aggressive verdicts in a regular profile, for the seeded default level and
    one per-site level, with a built-in and a custom `$important` rule. The incognito in-memory levels, the Mojo
    `SetBlockingLevel` path and the Settings menu are covered by the C++ unit tests and by source checks in
    `tests/test_blocking_levels.py`, not by a Bench run. No UI removes or lists a per-site level yet:
    `FilterListState::ClearLevelOverride` is not called by the browser, and at the cap of 1000 sites
    `SetBlockingLevel` is refused without a message.
  - While the engine loads from the serialized cache at startup, the custom-list engine is empty until the manager's
    rebuild finishes, so in Standard custom lists, `$important` rules included, do not judge first-party requests
    for that short time. A profile with custom lists always rebuilds.
- **`/regex/` rules are bounded (issue #165).** A list can carry a hostile regex such as
  `/(?:a{1000}){500}/$script`, and `adblock` compiles each one lazily and runs it on every request.
  `sanitize_list` and `check_list` therefore compile each `/regex/` rule, `@@` ones too, with
  `regex::bytes::RegexBuilder::size_limit` of 1 MiB (`MAX_REGEX_COMPILED_BYTES`) before anything
  else does, and drop the rule when it does not compile. The gate builds the regex the way
  `adblock`'s `regex_manager.rs` does at match time (`unicode(false)`, default nest limit, no case
  folding), because `adblock` compiles each regex on first use, caches it, and never discards a
  regex without a token; the compiled size is what stays resident, plus up to 2 MiB of lazy-DFA
  cache each. The limit is set from the bundled lists: the biggest regex in them compiles to 9 KB
  (EasyList's `/(https?:\/\/)142\.91\.159\..{100,}/`; the `\w{30,}...\.me` rule needs 6.6 KB), and a
  test checks that every bundled regex rule passes. The hostile ones need far more
  (`(?:a{1000}){500}` 16 MB, `(?:(?:x{100}){100}){100}` 32 MB). They keep at most 128 regex rules
  per list (`MAX_REGEX_RULES`; the bundled lists have 22 and 7) and drop the rest, so one list
  holds a few hundred MiB at most. This runs for every list, built-in ones too, because a built-in list
  can be replaced by a copy the publisher serves. The regex probe of the exception test below only
  sees rules that passed this bound. `check_list` reads the clock on every line. `sanitize_list`
  has its own 10 s deadline per list (`SANITIZE_BUDGET`); a list that needs more is an error
  (`ListError::Timeout` when a list is checked and built, `LoadError::Timeout` in `from_lists`),
  never a shortened list. `ListCheck::dropped_regex_rules` counts the dropped rules and goes
  through the FFI (`ListReport` and `BuildReport`); the browser logs a `LOG(WARNING)`. The filter
  page does not show it. One side effect to know: `adblock` loses all regex rules of a list when
  one of them does not compile, so dropping the bad ones also revives the good ones.
- **Exception rules that match every address are ignored.** One `@@` rule with no scope can switch
  off every block for a type of request, for every site, with no error. The core drops a rule when
  it applies to arbitrary addresses. It tests the effect, not the text: the rule is compiled alone
  and asked about five reserved `.invalid` addresses (http, https, ws and wss), for each request type, as first party and
  third party, from a first party that no `$domain=` option names. A rule that applies to any of
  them is dropped. Examples: `@@http`, `@@|http`, `@@.`, `@@://`, `@@/./`, `@@||*`, `@@*$script`,
  `@@$image`. Host-anchored rules (`@@||host...`) are scoped by their host and are not tested.
  Rules scoped by host, path or `$domain=` (`@@||ads.example/ok`, `@@/safe/$domain=news.test`) work
  as before. The same test runs when a list is compiled (`sanitize_list`) and in `check_list`
  (the rebuild runs both in one pass). A
  list that has such rules still passes the check, because the engine ignores them, and
  `ListCheck::ignored_exceptions` counts them. A list made only of them has no network rules and
  fails with "no blocking rules". `aerie_adblock_compile` prints a warning on stderr for each
  ignored rule (the first 20 per list). The count also goes through the FFI (`ListReport` and
  `BuildReport`), and the browser logs a `LOG(WARNING)` when it checks a downloaded list
  (`FilterListManager`) and when it compiles the lists (`FilterEngineService`). The filter page
  does not show it yet. An exception with an
  empty pattern (`@@`, `@@$image`, `@@*`, `@@||`) is dropped, unless a `$domain=` option (or its
  `from=` alias) names at least one positive domain. Then the rule applies only to those sites and
  their subdomains, and it is kept: `@@$generichide,domain=a.example|...` (EasyList has these)
  turns generic cosmetic hiding off there. `@@$generichide`, `@@$generichide,domain=~a.example`
  (only negated, so it applies everywhere else) and `@@*$image` are dropped. Option names are
  matched exactly and in lower case, as `adblock` does.

  The probe costs about 50 µs per rule, so its use is bounded (issue #332). It is skipped where it
  cannot say yes: for a host-anchored rule, and for a rule whose pattern (the text before the last
  `$`) is plain text, with no `*`, `^` or `|` and not a `/regex/`, that none of the five probe
  addresses contains. `adblock` matches such a pattern as a substring of the URL and options only
  narrow it, so skipping gives the same answer. `@@x123` is not probed; `@@http`, `@@.` and `@@e`
  are, and are dropped. A list may probe at most 100 rules (`MAX_PROBED_EXCEPTIONS`); the rules
  past the cap that would need a probe are ignored and counted in `ignored_exceptions`, so a list
  loses an exception, never a block. The bundled lists need 5 (EasyList) and 1 (EasyPrivacy);
  a test fails when either needs more than half the cap, so a list that grows is caught before it
  loses a real exception.
  A rebuild judges each line once: the check keeps the lines, and the sanitize step only joins
  them, so no line is probed twice. The checks get the rebuild's budgets (each list's own 10 s inside
  the time the lists share; see **A check** above); the sanitize step of each list keeps its own
  `SANITIZE_BUDGET`, as before. The
  first-party engine (custom lists alone) is compiled from that same checked text. A list of
  150 000 `@@x<N>` lines (1.4 MB) took 8 s to check and 16 s per rebuild before; it now checks and
  builds in about 0.2 s. The custom-rules report applies the cap too, to the same lines in the same
  order, so it says a rule past the cap is ignored, as the engine does.

  Known limit: the probe set is fixed and public, so a rule written to dodge it gets through. A
  rule that matches every address except those five probes (for example `@@.com^`, or a regex
  that excludes `.invalid`) is not caught. The check stops mistakes and lazy abuse, not a list
  author who has read this page. Lists are reviewed before they are pinned, and custom lists are
  the user's own choice.
- **A list Aerie does not ship cannot switch off the others (issue #331).** The core knows where
  each list came from (`ListOrigin`): `BuiltIn` for EasyList and EasyPrivacy (the copy in the
  build and the copy their publisher serves), `Downloaded` for a catalogue list, a list the user
  added and the user's own rules. A `Downloaded` list loses two more kinds of rule, at the check
  (`check_list`), at the build (`sanitize_list`) and in the custom-rules report, and each counts in
  `ignored_exceptions` (reason `matches_every_address` for the user's own rules):
  - `$badfilter` rules. `adblock` cancels the identical rule in every list of the engine, so one
    list could cancel all of EasyList. `badfilter` counts in any `,`-separated option after any
    `$`, also when another option holds a `/` (`$removeparam=/re/,badfilter`). A built-in list's
    own `$badfilter` rules still work. The shipped copies (7 Nov 2026) have none; on 9 Dec 2026 EasyList had 0 and EasyPrivacy 1.
  - Exception rules whose `||host` anchor, or any positive `$domain=` (or `from=`) entry, is a
    public suffix: `@@||com^`, `@@||co.uk^`, `@@$domain=com|net|org`, `@@$script,domain=com`,
    `@@$domain=uk`. A leading `*` or dot on the host adds nothing (`@@||*.com^` and `@@||.com^`
    count as `@@||com^`). A `*` inside the host scopes it to the dotted part after the last `*`
    (`@@||ads*.example.com^` is `example.com`, so it is kept). The `$domain=` entries are found
    after any `$` too, also when another option holds a `/`
    (`@@||x^$removeparam=/re/,domain=com` is ignored). A name with no dot always counts. The core has no suffix list: it lists the
    names with a dot (`exception_scope_names`), the browser asks `//net`'s registry
    (`HostIsRegistryIdentifier`, private registries included, so `github.io` counts too; an IP
    address does not), and passes back the suffixes. Entity entries (`domain=site.*`) are not
    looked at. Scoped rules (`@@||cdn.example.com^`, `@@$domain=news.example.com`) work as before.
- **Incognito.** An exception set from an off-the-record profile (the Aerie Guard icon in an
  incognito window) is kept in memory only, for that profile only
  (`FilterEngineService::SetSessionExceptions`, keyed by the profile). It is never written to
  `state.json`, it does not apply to the regular profile or to another incognito session, and it
  is dropped when the profile is destroyed. A saved exception also holds in incognito, and
  incognito cannot undo it. The Settings section lists the saved exceptions only: it runs in the regular profile and never shows an incognito exception.
  The session is a `SessionKey` (`session_key.h`), never a bare pointer, and
  `FilterListManager::SetException` owns both rules (it watches the profile's end and refuses
  the undo), so the Aerie Guard icon and the Settings handler only pass the `BrowserContext` (the handler
  always passes the regular profile). The manager's unit tests (`filter_list_manager_session_unittest.cc`)
  cover the incognito rules; the `filter_lists` Bench check no longer has an incognito step, because
  `chrome://settings` does not open in a DevTools incognito context.
- **Count.** Workers and requests with no frame are not counted. Another blocker's blocks are not
  counted either.

### MV2 extensions and the hook (issue #40)

`mv2_extension` failed on every real build from train 2 to train 4: the extension loaded and its
content script ran, but its blocking `webRequest` listener never saw `/mv2/ext-block-me.js`.
The first guess, that Aerie's proxy hides requests from the extensions' proxy, does not fit the
code. In `ChromeContentBrowserClient::WillCreateURLLoaderFactory` the extensions' proxy is
appended first, Aerie's after it, so a request reaches the extension before the Filter Engine.

What the evidence shows (train 2, 3 and 4 results; the NetLog of train 4):

* the whole check took 24 to 82 ms, and the NetLog has the page request and its two scripts
  within 10 ms of each other;
* the extension's persistent background page existed in the target list at the end;
* the check navigated to the fixture page right after `Extensions.loadUnpacked` returned.

A persistent background page starts in its own process and registers its listener some time
after the extension loads, and the browser learns of the listener later still. So the most
likely cause is a race in the check: the page loaded before the listener was live. This is
not proven without a real build. Aerie's hook and the extensions' proxy are not changed.

The check now waits first: it fetches a probe URL from the extension's own background page until
the extension cancels it, and only then loads the page. The result data has `listener_probe`
(`ready`, `attempts`, `seconds`). If the probe is never cancelled, the failure says the listener
never took effect, which points at MV2 `webRequestBlocking` gating or how the extension was
loaded. If the probe is cancelled but the page request still loads, the cause is in the
proxying of that request, and the hook is the place to look. For that case, run with
`--enable-logging=stderr --vmodule=aerie_adblock_hook=1` to log which factories get Aerie's proxy.

## Cosmetic filtering (hiding leftover ad containers)

Blocking a request leaves an empty box where the ad would have been. The Filter Engine
also reads EasyList's plain hide rules (`##.ad-slot`, `site.com##.x`, `#@#` exceptions)
and hides those elements. [ADR 0002](adr/0002-cosmetic-filtering-in-the-browser-process.md) put it in
the browser process; [ADR 0005](adr/0005-renderer-side-cosmetic-piece.md) (issue #68) added one small
renderer piece, with Brave Shields as the reference, so that a page cannot remove the hide and late
elements are hidden too.

```
browser process                                                      renderer (one agent per frame)
tab ──> AerieCosmeticTabHelper ──> FilterEngineService ──> engine    AerieCosmeticAgent
  │     decides everything                                  │          │  InsertStyleSheet(kUser)
  ├── SetRules(kind, css, append) ───── Mojo ───────────────┼──────────>  one page sheet, one generic sheet
  │                                                          │          │
  ├── isolated world: collect script ─ class/id lookup keys ─┘          │
  └── isolated world: late-watch script (MutationObserver)              │
        └─ __aerieCosmeticNotify(classes, ids) ──> agent ──> LateTokens(classes, ids) ──> helper
```

- `chrome/browser/aerie_adblock/aerie_cosmetic_tab_helper.*` is a `WebContentsObserver`, one
  per tab (hook patch `0007`, two `CreateForWebContents` calls in `TabFeatures`). When a
  frame commits it asks the service for the stylesheet for that URL (rules for the site, and
  the generic rules that do not start with a class or id) and sends it to the frame's agent. At
  `DOMContentLoaded` it starts the late watch, then reads the frame's class names and ids, asks
  for the generic rules that match, and sends those; it does it again at load. Rules for a page are keyed by
  the document (`WeakDocumentPtr`), so rules asked for one document never land on a later one of the same origin,
  and only active frames (not in the back-forward cache, not being deleted) are touched.
- **The agent** (`components/aerie_adblock/renderer`, hook patch `0012`: one `Create()` call in
  `ChromeContentRendererClient::RenderFrameCreated`) inserts the text as a **user-origin** sheet
  (`WebDocument::InsertStyleSheet(..., kUser)`). The page cannot see it (it is not in
  `document.adoptedStyleSheets` or `document.styleSheets`), cannot remove it, and cannot override
  it: a user-origin `!important` rule beats an author `!important` rule, so the inline
  `display:block !important` that anti-adblock scripts use loses. A frame has one page sheet
  (replaced whole on each navigation; a page with no rules clears it) and one generic sheet. The generic calls all
  append, and a line that is already in the sheet is not added again (`CosmeticSheetState`), so the passes at
  DOM ready, at load and for late elements can come in any order. Because an append removes and inserts the
  sheet again (Blink restyles), the agent paces it (`GenericInsertPacer`): the first insertion at once, later
  ones 250 ms apart at the soonest, 64 per document at most; rules that arrive in between wait and go in with
  the next one. There is always exactly one generic sheet.
- **Late elements.** The late-watch script (fixed text in `cosmetic_scripts.cc`, run in the Aerie
  isolated world) is a `MutationObserver` on the document. For inserted subtrees and for changed
  `class` or `id` attributes it collects the class names and ids it has not reported before (ASCII only: the
  engine takes no other, and skips such a token alone) and, `kLateFlushDelayMs` (250 ms) after the last mutation,
  calls `__aerieCosmeticNotify(classes, ids)`. Mutation records wait in a bounded queue and are read 200 records /
  2000 elements at a time, and a token leaves its queue only when the renderer accepted the report (the native
  function returns true), so the cost is bounded, and fair only under those limits: junk classes delay an ad's class, but a hostile page can exhaust them. The
  agent installs that one native function in the Aerie world only (`DidCreateScriptContext`); the
  page's world has no such function. The agent checks its two string arguments and sends
  `CosmeticHost::LateTokens(classes, ids)`. The helper asks the engine for the rules for those
  tokens and sends them with `append = true`. The patch that lets the report reach the helper is `0013`
  (one binder call in `chrome_content_browser_client_receiver_bindings.cc`).
- **The limits** are all in `components/aerie_adblock/common/cosmetic_limits.h`: the token limits
  of #44 (5000 class names, 5000 ids, 256 bytes each, 50 000 elements scanned: the Rust core's
  `MAX_PAGE_TOKENS`, `MAX_TOKEN_BYTES`), the sheet cap (1 MiB, the core's `MAX_COSMETIC_CSS_BYTES`) and the late
  watch's: per turn 200 records and 2000 elements, 5000 queued records, per document 200 000 elements and
  200 reports, one report per 200 ms from the renderer, at most 16 KiB per list, 32 classes read
  per element. The browser gates the reports per frame (half the renderer's interval) and for the whole tab
  with a token bucket (a burst of 64, then one per 25 ms, no lifetime cap; checked before the frame gate and taken
  from after it). The frame gate is `common/late_report_gate.h`, the same code the renderer uses. `tests/test_cosmetic_limits.py` fails if the shared ones disagree with the Rust core.
- **What the renderer piece may and may not do** (the terms of ADR 0005, enforced by
  `tests/test_cosmetic_renderer.py`): apply only CSS the browser sends; no network and no URL; read no
  filter list; two Mojo calls (`SetRules` in, `LateTokens` out, both in `cosmetic.mojom`); every input
  bounded. A compromised renderer can send token lists, and the browser treats them as untrusted: it
  refuses a list over the cap (and reports a bad message), gates the rate per frame, re-reads the policy
  and the per-site exception on every report, and only uses the tokens as lookup keys. Its visible effect
  is that it can ask the browser for generic hide rules, which are public list data.
- Per-site switch and off-switch: no sheet and no watch are started where cosmetic filtering is off (the
  policy, or a per-site exception, issue #10). Every late report is checked again, so turning blocking off
  stops the reports at once; sheets already inserted stay until the next navigation.
- The hook for issue #10: `FilterEngineService::SetCosmeticFilteringPolicy(callback)`. The
  callback gets the top-level page URL and the page's `SessionKey` and says whether cosmetic filtering is on.
  The default is on; `FilterListManager` installs the per-site policy of issue #101. Besides the policy, a site with a per-site "blocking off" exception (issue #10, see
  "Exceptions" above) gets no hide sheet: `IsCosmeticFilteringEnabled` checks both. A frame answers to its top-level page, so an ad iframe is not judged by its own
  host. A policy change reaches a page on its next navigation (stylesheets already
  injected stay).
- Output size is bounded: `Aerie.Adblock.CosmeticRuleCount` records the rules of each
  stylesheet; the core crate stops at 20 000 rules and 1 MiB, and reads at most 5 000 classes
  and 5 000 ids from a page.

### Security: what a list or a page can make the engine do

- Only `##` and `#@#` rules survive `sanitize_list`. Scriptlets (`##+js(`), HTML filters
  (`##^`), procedural rules (`#?#`), style injection (`#$#`) and `:style(` / `:remove(`
  actions are dropped when the lists are compiled, so the engine has no script to hand out.
- A selector is kept only if `is_safe_selector` accepts it: no `{ } ;`, no comments, no
  backslash escapes, no `<`, no `@`, no `url(`, balanced brackets, parentheses and
  quotes, at most 2 KiB. This runs when the lists are compiled and again on every stylesheet
  that leaves the engine, because adblock-rust is built without its `css-validation` feature
  (no extra crates to vet).
- One rule per selector: a selector a browser cannot parse voids only itself.
- The stylesheet goes into a script as a JSON string literal (`base::GetQuotedJSONString`).
  The only page-controlled text the browser reads is the class and id list, as engine lookup
  keys; it never reaches a script. The script that reads them only reads the DOM.
- The engine is the build's, from pinned lists: a page cannot add a rule.

### Limits

- A late element is hidden only for rules that match its class or id (or a selector the generic
  rules cover); a rule that needs a procedural filter is dropped like before.
- A page that makes more than the bounded number of late insertions (200 000 elements, 200 reports)
  stops being watched until it navigates.
- A hide arrives after the first paint of the element: a short flash is possible, as before.
- `site.*##rule` entity rules use a heuristic registrable domain (`AerieDomainResolver` in the
  core crate), because the embedded public suffix list is not compiled in and adblock-rust
  panics in cosmetic matching without a resolver. An unusual public suffix can miss an
  entity rule; it cannot apply a hide to a site it should not.
- Procedural cosmetic rules (`:has-text`, `:xpath`) and scriptlets are not supported.
- The engine grew from 4.7 MB to 6.0 MB with the cosmetic rules.

## What is built

`overlay/components/aerie_adblock/`:

| Path | What |
| --- | --- |
| `rust/core` | `aerie_adblock_core`: engine over adblock-rust. No C++, no panics, size and line limits. |
| `rust/ffi` | `aerie_adblock_ffi`: the cxx bridge. Four functions. No `Result` (Chromium has no C++ exceptions). |
| `rust/tool` | `aerie_adblock_compile`: host tool, lists in, serialized engine out, with self-checks. |
| `browser/` | C++: classifier, engine wrapper, service, proxying factory, hook, cosmetic scripts, unit tests. |
| `common/` | The limits of cosmetic filtering, the report gate and the two-call Mojo interface to the renderer piece (ADR 0005). The only targets besides `renderer/` that a renderer may depend on. |
| `renderer/` | The renderer piece: `AerieCosmeticAgent` (user-origin sheets, the native function for late tokens) and `CosmeticSheetState` (pure code, unit tested). |
| `selfcheck.json`, `compile_engine.py` | Build-time checks of the compiled engine against the real lists. |
| `resources/*.grd` | Packs the engine into `resources.pak` (hook patch `0002`). |

`overlay/third_party/filter_lists/`: the list lock, `README.chromium`,
GPL-3.0 text. The lists themselves are downloaded at build time.

The engine is compiled at build time (about 0.2 s, 4.7 MB for both lists) and
loaded at startup, so the delay before the first request is short.

## The build, step by step

`./aerie build` runs these after Helium's steps. Each step stops the build on
any problem.

1. **Overlay.** `overlay/` is an Aerie layer (`OverlayLayer` in
   `tools/aerie_build/overlay.py`). It runs after the patch series and before the
   Helium to Aerie substitution, on every build, with the same pristine and
   restore rules as the other layers (CONTRIBUTING.md, "Changing the Aerie layers
   of an existing tree"). It only adds files; a file that exists upstream is an
   error.
2. **Filter lists.** EasyList and EasyPrivacy are committed in the repo
   (`overlay/third_party/filter_lists/`, with the lock and the credits files) and
   arrive with the overlay. After the layers, `prepare_adblock` in
   `tools/aerie_build/pipeline.py` checks the copies in the tree against
   `filter_lists.lock.json` (sha256, size, the list's own `! Version:` line) and
   fetches nothing. Later, GN runs `compile_engine.py`, which checks the hashes
   again, compiles the lists, loads the result back and runs the self-checks in
   `selfcheck.json` (known ad hosts blocked, first-party allowed). An empty,
   truncated or wrongly parsed list fails there.
3. **Crates.** `prepare_adblock` runs `gnrt vendor` and `gnrt gen` under the crate lock
   `rust/crates.lock.toml`. See below.

### Refreshing the lists

easylist.to stays the recorded source, but it always serves the newest list, so
the lists change only through a reviewed commit:

```
./aerie lists update      # downloads both over https only (a redirect to http is refused), checks title and version, writes the files and the lock (with the final URL)
git diff --stat overlay/third_party/filter_lists/
```

Review it, update the versions in `README.chromium`, commit. The lists expire after
4 days upstream. The build never fetches. The browser fetches only when the user
asks, or on the daily schedule (see "User controls").

### The crates

Chromium keeps third-party crates in `third_party/rust`, made by `gnrt` from
`chromium_crates_io/Cargo.toml` and `Cargo.lock`. Patch `0003` declares two
dependencies and fixes the gnrt settings they need: `adblock = "=0.13.4"` (no default features;
`full-regex-handling`, `single-thread`), and `regex = "1"` (no default features; `std`, `unicode`),
which `aerie_adblock_core` uses to bound the `/regex/` rules of a list (issue #165). gnrt makes a
crate visible to first-party code only when it is declared there. `regex` resolves to the version
adblock already needs, so it adds no crate. Together they bring in 12 new crates (arrayvec, flatbuffers, idna,
idna_adapter, percent-encoding, rustc-hash, rustc_version, seahash, semver,
thiserror 1.x and its macro) and changes 5 lock entries.

`rust/crates.lock.toml` records those packages, the crates.io sha256 of each added crate, and
the hashes of the `Cargo.toml` and `Cargo.lock` it was resolved against. The
build:

1. stops if Chromium's two files differ from those hashes (stale lock);
2. writes the locked entries into `Cargo.lock`, so `gnrt vendor` cannot choose other versions;
3. checks the gnrt settings Aerie's patch sets (adblock and regex in group `safe`, regex open to first-party code with `allow_first_party_usage = true`, flatbuffers without its `build.rs`, thiserror v1 and v2 apart, aho-corasick allowed `unsafe`) and runs `gnrt vendor` and `gnrt gen`;
4. checks that the final `Cargo.lock` is the original plus the locked entries and nothing else;
5. downloads each added `.crate` from crates.io, checks its sha256, and checks that
   every file in it is in `chromium_crates_io/vendor` byte for byte;
6. checks that `third_party/rust/adblock/v0_13/README.chromium` says
   `License: MPL-2.0` and `Shipped: yes`, with a licence file that exists. That is
   what puts adblock-rust on `chrome://credits`.

Two added crates publish no licence text: flatbuffers (Apache-2.0) and seahash
(MIT). gnrt will not write a `README.chromium` without one, and Chromium credits
every shipped crate. The overlay adds Chromium-style crate patches,
`third_party/rust/chromium_crates_io/patches/{flatbuffers-v25,seahash-v4}/`, that
add each project's upstream `LICENSE` file. `gnrt vendor` applies them when it
downloads the crate. The flatbuffers text is the repository's `LICENSE` at the
commit the crate was published from (the same bytes as Chromium's
`//third_party/flatbuffers/src/LICENSE`). The seahash text was added upstream after
4.1.0 (redox-os/seahash `3088c5c`). gnrt skips a crate that is already vendored, so
the vendor step removes an added crate that has crate patches before it runs gnrt,
and the crate patches are part of the step's stamp. Drop a patch when a release of
its crate ships the file.

Chromium removes the `checksum` lines from its lock and empties the checksum
files of vendored crates, so cargo cannot do step 5 for us.

After a Chromium bump the lock is stale on purpose. Run `./aerie crates resolve`
(reads the tree, needs crates.io, writes only `rust/crates.lock.toml`), review
the diff, commit it.

**Advisories.** The workflow `.github/workflows/rust-audit.yml` checks every
crate in the lock against the RustSec advisory database each day, and on every
change to the lock. To run it locally:
`./aerie crates audit-lock /tmp/Cargo.lock && cargo audit --file /tmp/Cargo.lock`.
The command writes the lock without its dependency edges, because the lock
lists only what adblock adds to Chromium's crates and cargo-audit refuses a
graph with holes. Advisories match on name and version, so nothing is lost.

## Run the tests

| What | Command |
| --- | --- |
| Python (build steps, Bench check logic) | `python3 -m unittest discover -s tests -t . -v` |
| Rust, FFI from C++, build tool (needs cargo, a C++ compiler, crates.io) | `AERIE_TEST_CARGO=1 python3 -m unittest tests.test_adblock_rust -v` |
| Rust only | `cd overlay/components/aerie_adblock/rust && cargo test` |
| Patches apply | `./aerie patches check` |
| C++ syntax against the real headers of a built tree (read-only, needs cargo) | `tools/check-overlay-syntax.sh` |
| C++ unit tests (in the train) | `autoninja -C out/Default aerie_adblock_unittests` |
| Blocking, for real (in the train) | `./aerie bench --check ad_blocking` |
| Blocking score on a list of real ad and tracker hosts (in the train) | `./aerie bench --check adblock_score` (see [bench.md](bench.md)) |
| Hiding, for real (in the train) | `./aerie bench --check cosmetic_filtering` (also proves the user-origin sheet and the late elements, see [bench.md](bench.md)) |
| Renderer piece and gate unit tests (in the train) | `./aerie test-cpp --target aerie_adblock_renderer_unittests --target aerie_adblock_common_unittests` |

## Credits

- adblock-rust: MPL-2.0, through the gnrt `README.chromium` (step 6 above).
- EasyList, EasyPrivacy: dual GPL-3.0-or-later / CC BY-SA 3.0, used under the GPL
  option. `overlay/third_party/filter_lists/README.chromium` and `LICENSE`,
  reached by the `filter_lists` GN group so that `licenses.py` finds them.
