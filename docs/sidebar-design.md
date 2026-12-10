# Sidebar and Workspaces design

This is the approved design for Aerie's sidebar, Workspaces, themes, horizontal tabs and motion (issue #142). The maintainer approved the mockups and token values on 2026-11-09. Build the native Views sidebar and the Lit WebUI Workspace editor from this page. The mockup shows the same things as pictures and running code.

Decisions in this page come from the #142 decision-log and approval comments, spec #1 (stories 50 to 63, 74 and 91 to 96) and the folder and tab-name issues (#139, #140, #141, #145, #146, #147). Where the sources do not decide something, it is listed in "Open points" and not decided here.

## Scope and references

| Reference | What Aerie takes from it |
| --- | --- |
| Arc | The main reference for look and feel: the vertical sidebar, Favorites, Pinned, Today, Spaces, per-Space theme, motion. Arc is the only UI reference. |
| Zen Browser | Refinements: the auto-hide peek state machine, folder timings and depth, the Workspace strip and swipe, the pinned-tab close behaviour, the colour wheel. See `prototypes/sidebar/reference/zen.md`. Zen code is MPL-2.0, so Aerie reads it for behaviour and numbers and writes its own. |
| Brave | Guard (blocking features and flows follow Brave Shields). The Guard panel itself is designed elsewhere; the mockup shows a stub. |

No asset, icon, string or code from Arc, Zen or Brave is copied. Dia is not a reference.

### Where to look

| What | Where |
| --- | --- |
| Sidebar mockup | `prototypes/sidebar/index.html` |
| Horizontal tabs | `prototypes/sidebar/horizontal.html` |
| Workspace editor | `prototypes/sidebar/workspace-editor.html` |
| Motion spec, one card per interaction with live demos | `prototypes/sidebar/motion.html` |
| Token spec, themes and the contrast matrix | `prototypes/sidebar/tokens.html` |
| Tokens (source of truth) | `prototypes/sidebar/tokens.json` |
| Screenshots in light and dark | The Tailscale gallery, feature "Sidebar design" (train `design4`) |
| URL parameters, keyboard table, peek machine | `prototypes/sidebar/README.md` |

Decisions: [ADR 0006](adr/0006-workspace-isolation.md) (one storage partition per Workspace) and [ADR 0007](adr/0007-single-design-token-source.md) (one token source) and [ADR 0008](adr/0008-lock-helium-layout-in-the-command-line-pref-layer.md) (the locked layout pref). Terms: [GLOSSARY.md](../GLOSSARY.md).

### Native or WebUI

The sidebar, tab strip, command bar and window frame are native Views (spec #1, "Views-first hybrid"). WebUI (Lit) is for settings-like surfaces. In this design that means the Workspace editor. The mockup is HTML only because it is a mockup.

## Layout

### Window frame and page card

The window is a frame with the page in a rounded card on top of it.

- The frame is drawn with the Workspace colour at the theme's tint strength: a gradient at `tint-angle`, a shade layer and a soft glow at the top corner nearest the sidebar. The frame base colour is `color-frame-base`.
- The page card uses `color-content-surface`, radius `radius-xl`, `shadow-card`, and a hairline border where the theme asks for one (`theme-card-border`).
- The sidebar sits on the frame, not on a card. It is `size-sidebar-width` (260 px) wide. The user can drag its inner edge to resize between `size-sidebar-min` (200) and `size-sidebar-max` (400).
- The sidebar goes on the left or right (`data-side`). Everything below mirrors with the side.
- When the sidebar hides or shows, the page card box takes its new size in one step and then slides to it with a transform, together with the sidebar column (issue #219). Only the transform of the card's layer animates: no bounds, no opacity. Nothing lays out per frame. Under reduced motion (the OS flag or `aerie.motion.reduce`) the card snaps and the column fades.

### Sidebar regions, top to bottom

| Region | Content |
| --- | --- |
| Top row | Window controls (macOS style dots, `size-window-control`), the sidebar toggle button (Ctrl+S), then Back, Forward and Reload. |
| Address pill | The address field with the Guard icon and blocked count at its end. It opens the command bar surface. |
| Favorites | A grid of icon tiles, `size-favorites-columns` (4) columns. Per Workspace (spec story 52). |
| Pinned | A tree of pinned tabs and folders. Persists across restarts (story 53). |
| Divider and "New Tab" row | A row that opens the command bar (Ctrl+T). |
| Today | A tree of unpinned tabs and folders. Auto-archive applies here. The header shows the sleeping count and an estimate of memory freed on hover. A "Clear" button at the end of the header archives every unpinned tab of Today (see "Clear, as built (#266)"); Alt+click or "Close all" in its menu closes them instead. |
| Media card | Above the Workspace switcher, only while a tab of the Workspace plays audio or video (see "Media card, as built (#263)"). |
| Workspace switcher | A row of its own just above the bottom bar: one icon per Workspace, then "New workspace" (maintainer, 2026-12-07; see "Many Workspaces, as built (#349)"). |
| Bottom bar | The Archive button and the toolbar's buttons. |

The tab area scrolls. The top row, address pill, Workspace switcher and bottom bar stay fixed.

### Rows and tiles

| Item | Detail |
| --- | --- |
| Tab row | Favicon, title, then trailing items: audio indicator, a pencil when the tab has a manual name, a "back to pinned page" button when a pinned tab has left its pinned URL, and the close button. A moon badge on the favicon marks a sleeping tab. |
| Folder row | Chevron, folder glyph, name. Auto-filing folders add a funnel glyph at the end. Smart folders use a dashed glyph with a sparkle and an italic count. |
| Favorites tile | The favicon on a rounded tile. A sleeping tile carries the moon badge. |
| Indent | `size-indent` (14 px) per folder level. |
| Selected tab | A tinted row (`color-row-selected`), a Workspace-coloured marker and the theme's selected ring. |
| Focus ring | `size-focus-ring-width` (2 px) with `size-focus-ring-offset` (2 px). |

## Favorites, Pinned, folders and Today

### Favorites

Icons at the top of the sidebar, per Workspace. They are always visible and sit above Pinned. A tab can be dragged between Favorites, Pinned, Today and folders (story 59). Whether Favorites has a cap is not decided (see Open points).

### Pinned tabs

- A pinned tab keeps its original URL. When the user navigates away, a "Back to pinned page" button shows on the row (story 55).
- Pinned tabs persist across restarts and never auto-archive.
- Ctrl+W or the close button on a pinned tab does not close it. See "Pinned tab close".

### Folders

A folder lives in Pinned or in Today. Folders nest up to 5 levels. A folder has one kind, set in the folder editor sheet.

| Kind | What it does |
| --- | --- |
| Manual | Holds what the user drags in. |
| Auto-filing (#139) | URL rules. A new tab that matches a rule is filed into the folder. |
| Smart (#140) | A live view of every open Pinned and Today tab that matches its rules. It moves nothing. |

Each folder also has Folder behaviour (#141), except smart folders.

**Decided rules**

| Rule | Decision |
| --- | --- |
| When rules apply | New tabs only. Navigating inside a tab never moves it, so rows do not jump while the user reads. |
| Two folders match | The first one wins, top to bottom, Pinned before Today. |
| Smart folders and Workspaces | Per Workspace. Workspaces have separate cookies and identities, so a view across them would show one Workspace's titles in another, and closing from the view would have no single owner. |
| Nesting depth | 5 levels. A drop that would go deeper is refused (see below). Tabs can still go into a level-5 folder. |
| Auto-archive in Pinned folders | None. Pinned tabs never archive, so the setting is disabled for folders in Pinned. |
| Auto-archive in Today folders | Still applies to the unpinned tabs inside the folder. |
| Smart folders and behaviour | No behaviour section. They own no tabs, so each tab keeps the behaviour of where it lives. |
| Switching a folder with tabs to Smart | Its tabs move out, next to the folder, and a toast says so. |
| Rules on and off | Each rule has an on switch. A folder has an "All" switch. A global switch ("Folder rules everywhere") sits in the sheet footer. |

**Auto-filing flow.** A new tab that matches (within 10 s of its creation) lands at the top of Today as usual. After `motion-timing-autofile-delay` it flies into the folder, the folder row pulses, and a toast says "Filed into Trips" with "Undo" and "Don't file this site" (the toast stays `motion-timing-toast-action`, 6 s). Dragging a filed tab out offers "Stop this rule matching this tab". The same action is in the tab's context menu.

**Smart folder rows.** A row shows a quiet "Today" or "Pinned" hint on hover. Its close button closes the real tab, and its tooltip says so. Rows cannot be dragged. Nothing can be dropped into a smart folder.

**Rule grammar** (shared by auto-filing, smart folders and later Workspace link routing, #172): Domain is (the host or any subdomain), URL starts with, URL contains, Title contains (the page title, case-insensitive). No regular expressions in M2 (decided; #139, #146).

**Folder behaviour** (#141). Each behaviour has its own switch. When it is off, the row says "Inherits global" and shows the global value.

| Behaviour | Values |
| --- | --- |
| Auto-archive | Never, or the folder's own timeout. Disabled in Pinned. |
| Sleep tabs after | N minutes or hours. |
| Links open | In a new tab, or in place. |

**Folder editor sheet.** A popover sheet anchored to the sidebar edge with an arrow at the folder row, `size-sheet-width` (372 px). It opens from the folder context menu ("Edit folder..."), a double-click on the folder icon, or the funnel glyph. It holds the name and icon, the kind (Manual, Auto-filing, Smart), rules as chips, exceptions and behaviours. Edits apply live. Esc or Done closes it.

**Drag rules over a folder row.** The top 20% and bottom 20% of the row mean "before" and "after" (an expanded folder's bottom edge means "first child"). The middle 60% means "into the folder" (`motion-ratio-folder-edge`). A drop that would nest deeper than 5 levels shows a red outline, a `not-allowed` cursor and the hint "Can't nest deeper than 5 levels". Nothing moves.

**Folders as built (#181).** The sidebar shows manual folders in Pinned and Today, nested up to 5 levels with a `size-indent` (14 px) step. A tab can enter a level-5 folder; a folder cannot go deeper (`CanNest`). The open or shut state is stored in the folder record (`expanded`). The rows are a depth-first walk of the Tab Model (`BuildVisibleRows`): a folder row, then its children while it is open.

- **Menus.** A folder row offers New folder (inside it), Rename folder and Delete folder. A tab row offers New folder, Move to new folder, Move out of folder and a Move to folder list. New folder is disabled at level 5, with the tooltip "Can't nest deeper than 5 levels". The heading of a section offers New folder. An empty folder is deleted with no question; a folder with items asks first, and its items move out next to it.
- **Rename.** Double-click, F2 and the menu rename a folder in place, like a tab row (#145). An empty name keeps the old one.
- **Selected tab in a shut folder.** The selection stays. The folder row shows a small dot (`size-folder-dot`) and its accessible name adds that it holds the selected tab. Nothing opens by itself and nothing scrolls. If keyboard focus was inside the folder, it moves to the folder row.
- **Restart.** Folder records, their order, names, open or shut state and the contents of Pinned folders come back. An awake Today tab comes back in its Today folder, at its place in it (#223, see "Tab rename", "Restarts"): session restore brings the tab back with the id of its record, and the tab re-attaches to that record. A Today folder that no tab claims stays, empty, and keeps its open or shut state.
- **Drag.** Rows and folders drag between Today, Pinned, folders and Favorites (#182, see "Dragging, as built").
- **Code layout (#228).** `AerieSidebarView` owns the rows and the Tab Model. `AerieSidebarFolderController` owns what a folder toggle needs: the hand-off to the sync that follows it (`aerie_sidebar::FolderToggle`, in `components/aerie_sidebar`, with unit tests), the rows that still slide away, and the `AerieSidebarFolderGroup` that plays the motion. A folder row is an `AerieSidebarFolderRowView`, a subclass of `AerieSidebarRowView`. The row menu takes typed `AerieSidebarContextMenu::Command` ids and an `ItemState` per optional item.
- **Motion as built.** Reveal fades each child in with a stagger while one height animation grows the group, both inside `motion-duration-folder-reveal` (200 ms). Collapse runs in sequence inside `motion-duration-folder-collapse` (180 ms): the children fade out together over `motion-duration-xfast` (90 ms), then the height shrinks for the rest (180 minus 90 = 90 ms). The split comes from the tokens; nothing is added to the 180 ms. The chevron turns 90 degrees with a transform (`motion-ratio-chevron-turn`, a quarter turn). Under reduced motion only opacity changes, within 90 ms; the height and the chevron snap. A second toggle of the same folder turns the motion around from where it is; if reduced motion changed in between, the rows go to the end state at once. Frame trace (browser test, 300 tabs in 20 folders, expanding a folder of 15): the toggle costs about 4 ms on the main thread, with 19 main frames, 0 missed and a longest gap of 17 ms. Expanding one folder that holds all 300 tabs now costs about 11 ms on the main thread, with 0 missed frames and a longest gap of 18 ms. Before #227 the same test on the tree of that day measured 236 ms and 3 missed frames (longest gap 72 ms); the 175 ms and 2 missed frames in the issue came from an earlier tree. The test asserts 0 missed frames and only reports the time of the toggle, because a wall-time limit flakes on a busy machine.
- **Long Today lists (#227).**
  - *Threshold.* Above 100 rows, the Today list makes row views only for the rows near the viewport. At 100 rows or fewer every row has a view, as before. The Pinned list is a scroll view of six rows and keeps all its views.
  - *Band.* The band is the viewport plus a margin, and it moves in quarter-screen steps as the list scrolls (the idea is Crest's), so a scroll of a few rows changes nothing. Views are made and destroyed as the band moves; they are not pooled.
  - *Spacers.* A row outside the band is an entry with no view. Each run of them is one blank spacer as high as the rows and the room between them, so the scroll bar, the order and the drop targets do not change. A drop on a row with no view still has a target, from the spacer's rectangle. The spacers follow a change of density. They do not animate when a folder opens or shuts: those rows are off screen, and the rows in view animate as before.
  - *Keep rules.* A row keeps its view while keyboard focus is on it or inside it (a button, the rename field), while it is the Tab stop, the open tab, being renamed, being dragged, or playing a motion. No view is dropped while a folder motion runs.
  - *Screen reader.* Every tree row sets `pos-in-set` and `set-size` among the rows that share its folder, so a folder of 300 says "3 of 300". A row with no view is not in the accessibility tree. A screen reader reaches such a row the same way a keyboard does: moving focus (arrows, Home, End) makes its view first, and then it is in the tree with its place. Actions that need a row (rename, the folder sheet) make it and scroll to it.

**Folder motion.** Collapse takes `motion-duration-folder-collapse` (180 ms) and reveal takes `motion-duration-folder-reveal` (200 ms). Reveal staggers the first 6 children 15 ms apart. Collapse does not stagger. See "Motion".

### Folders as built (#139)

Auto-filing folders are built as the brief says. What the brief left open, and what was chosen:

- **The window.** A tab can be auto-filed for 10 s after it is created (`kAutoFileWindow`). Ten, not five: the first
  navigation of a tab can wait several seconds on a cold DNS lookup, and a shorter window let the filing miss it. The
  first committed address of a real page fixes the page the rules are asked about (the New Tab page that Ctrl+T shows,
  and a blank page, do not count, so typing an address into a new tab still files it); a title that arrives later is matched against that
  address. A later navigation never files the tab. A tab that the user moves by hand before the pause ends is left
  where it is. The controller watches only the tabs its owner hands it (`Watch`): a tab that session restore, Reopen
  closed tab or Duplicate made is never handed over, and nothing is watched while session restore runs, so no
  auto-filing work runs at startup. An entry goes when its tab closes or leaves Today, when the window ends, or (for a
  matched tab whose move never ran) a few seconds after its pause.
- **Domain rules and IP addresses.** A Domain rule matches the host and its subdomains; an IP address (v4 or v6) matches
  only that exact address, so `3.4` and `2.3.4` do not match `1.2.3.4`. A Domain value is normalised once, when the rule
  is saved or loaded; the matcher compares it as it is.
- **The pause.** A matched tab waits `motion-timing-autofile-delay` (280 ms; 120 ms under reduced motion) in Today and
  then moves to the top of its folder. The folder row pulses with an accent wash on `autofile-pulse` (700 ms, 300 ms
  under reduced motion; opacity only, peak `motion-opacity-autofile-pulse`, 0.3). A toast says "Filed into <folder>"
  with Undo and "Don't file this site" and holds for `motion-timing-toast-action` (6 s).
- **Order.** Pinned folders first, then Today folders, each from the top down. The first rule that matches wins.
- **Where it lives.** Rules are in the folder's own record (`rules`: `enabled`, `rules`, `excluded_hosts`,
  `excluded_tabs`), so they survive a restart with the Tab Model. A filed tab keeps `filed_by` (folder and rule) so that
  Undo and "Stop this rule matching this tab" know where it came from; moving the tab by hand clears it. "Stop this rule
  matching this tab" adds the tab to the folder's exceptions and also moves it out of the folder.
- **Switches.** Rule, folder ("All rules in this folder") and global ("Folder rules everywhere", the pref
  `aerie.folders.rules_enabled`, also a row in Settings, Sidebar). Each one stops filing; none removes a rule.
- **The sheet.** One native panel (`AerieSidebarFolderSheet`) next to the sidebar; three ways in: "Edit folder..." in the
  folder menu, a double-click on the folder icon, and the funnel on an auto-filing row. Edits apply at once. It opens on
  `sheet-enter` (slides `motion-distance-sheet-slide`, 10 px, and fades) and closes on `sheet-exit` (fades). Reduced
  motion: opacity only, 90 ms. Kinds come from a table, and the sheet has a slot for the Smart body (#140) and one for the Behaviour section (#141). The Behaviour section is built (see "Folder behaviour, as built (#141)").
- **Limits.** 50 rules and 200 exceptions per folder, 512 bytes per rule text. No regex.

### Folders as built (#140)

Smart folders are built as the brief says: a folder of kind Smart lists every tab that matches its rules, and holds
none. What the brief left open, and what was chosen:

- **What is listed.** A tab in Today or Pinned, not archived, in the folder's workspace, that the folder's rules match
  (a Domain rule, a Title contains rule, or a URL contains rule; the first that matches is enough). Favorites tiles are
  not listed. A sleeping tab is listed: it is a real tab. The address matched is the last committed one (or the visible
  one before the first commit), and the title is the page title, not the name the user gave the row.
- **Rows.** A member row is a synthetic row (`smart:<folder>:<tab>`, `MakeSmartRowId`) so that one tab can be on screen
  twice. It selects, closes and offers the context menu of the real tab; it has no rename, no drag, no Alt+Arrow move
  and no way back to a pinned page. The real tab keeps its own row where it is. The folder row has a dashed folder glyph
  with a sparkle, an italic count after the name and no funnel.
- **Cost.** The lists are an index (`SmartFolderIndex`), not stored. A title or address change matches that one tab
  against each smart folder (O(folders)); a folder is matched against all tabs only when it is new, its rules or kind
  change, or the model loads. Nothing runs at startup for a profile with no smart folder.
- **Switching a folder to Smart.** The tabs it held, and its subfolders, move out to the place of the folder, and the
  toast says "Moved N tabs out of <folder>". N counts the tabs inside subfolders too. Switching back to Manual leaves it
  empty. A smart folder takes no drops, no new folder inside it and no Move to choice; the hint is "Smart folders show
  tabs. They don't hold them."
- **Switches.** The rule, "All rules in this folder" and "Folder rules everywhere" each empty the folder. Exceptions
  (by site and by tab) apply as they do to auto-filing.
- **Motion.** A member row fades in and out on `fast` and nothing else moves; reduced motion is the existing 90 ms. The
  list height animates as for any folder.
- **Names.** The folder row reads "Docs, smart folder, 4 items"; open or shut is the tree role's expanded state, not a
  word in the name. A member row reads "<title>, shown from Today" and its menu has no Rename or Reset name.
- **Ids.** A member row id is `smart:<folder>:<tab>`; a colon or backslash in the folder id is escaped with a backslash,
  so the first unescaped colon ends the folder id whatever a loaded record id holds.
- **Re-matching.** A folder change that is not about rules, switches, kind or workspace (open, shut, rename, move)
  matches no tab. A stored rule value over 512 bytes is dropped when the rules are read.
- **Close.** The close button of a member row closes the real tab, and its tooltip says so and where the tab is. For a
  Pinned tab it follows the pinned-close setting, so it may sleep the tab.

### Today, auto-archive and the archive panel

Today holds every unpinned tab. Tabs that stay unused for the archive timeout move to the archive (story 56).

- The timeout is a setting: 12 hours (default), 24 hours, 7 days, or never (story 57).
- Tabs inside a Pinned folder never archive. The selected tab and a tab that plays audio never archive (decided, see "Archive, as built (#183)").
- Archived tabs are not lost. The Archive button in the bottom bar opens the archive panel (story 58).

**Archive panel.** A popover with a header that shows the auto-archive setting ("Archive Today tabs after 12 hours", a menu of the four values), a search field, and rows grouped by Today, Yesterday and Last week. Each row shows its Workspace. Clicking a row restores it. The tab goes back to the Workspace it came from, and the sidebar switches there first if needed. A restored tab lands at the top of Today. The command bar also searches and restores archived tabs (story 58, behaviour is M3).

**Clear.** The Clear button on the Today heading moves every unpinned Today tab to the Archive, where it can be restored. See "Clear, as built (#266)".

**Archive moment.** A copy of the row shrinks and flies to the Archive button while the real row collapses. The button pulses once when the copy lands.

### Sleeping tabs

An inactive tab sleeps and frees its memory (story 61). The sidebar shows it as follows.

- The favicon fades to `motion-opacity-sleeping` (0.55) and is then desaturated. The desaturate is a static filter that is never animated.
- A moon badge sits on the favicon. The row's accessible name ends with ", asleep".
- The tooltip on a sleeping Favorites tile says "Asleep, frees memory".
- The Today header shows how many tabs sleep and an estimate of memory freed. The tooltip says it is an estimate. The mockup numbers are made up. A native build reads the memory report.
- Selecting a sleeping tab wakes it.

When a tab goes to sleep: after an idle timeout, after a pinned tab is closed (see below), or from "Sleep tab" in the context menu. The idle timeout is 1 hour by default (Settings, Sidebar: 15 minutes to 8 hours, or never). One timer serves all tabs, and it is armed lazily by the first sleeping-tab need. The selected tab and a tab that plays audio never sleep. A tab that Chromium refuses to discard keeps its row, and its "Sleep tab" menu item is disabled with the reason in a tooltip. The Favorites tooltip is for #180.

### Pinned tab close

Ctrl+W or the close button on a pinned tab does not close it by default. A setting offers three actions.

| Setting | First press | Second press (already asleep) |
| --- | --- | --- |
| Reset, sleep, switch (default) | Reset to the pinned URL, put the tab to sleep, select the next tab. The row stays in Pinned. | If asleep and at the pinned URL: unpin and close (it goes to the archive). |
| Sleep only | Put the tab to sleep and select the next tab. The URL stays. | Unpin and close. |
| Close | Unpin and close. | |

The tooltip on the close button names the current action: "Reset and sleep", "Sleep" or "Close".

### Tab rename and title precedence

(#145, #146, #147.) Only the sidebar changes. The page's real `document.title` and the command bar's titles do not change.

- Any tab can be renamed: Pinned, Today, in a folder. Rename with a double-click on the title, F2, the context menu, or a command bar action (M3).
- Enter keeps the name. Esc cancels. An empty name resets. Typing the real page title back resets too. A two-line caption under the field says so ("Enter keeps, Esc cancels. Empty or the page title resets."); the row grows by what the wrapped caption needs.
- A manual name survives navigation and restarts. It is stored in the Tab Model with the tab, so it syncs later.
- A renamed tab shows a small pencil after the title. Clicking it, or "Reset name" in the context menu, resets the name. Its tooltip shows the real page title and the precedence list.

Which title the sidebar shows, first match wins:

| Order | Source | Notes |
| --- | --- | --- |
| 1 | Manual name | #145. |
| 2 | Rename rule | #146. Match by URL or title, rewrite with a pattern. Editable, orderable, can be switched off one by one or all at once. |
| 3 | Built-in tidy | #146. On by default, switchable globally and per site. Drops a site suffix such as " - Gmail", unread counts such as "(3)", and repeated separators. On the device only. |
| 4 | On-device AI title | #147. Opt-in, off by default, never cloud. Falls back to the lines below it while it works. |
| 5 | Page title | |

A tidied, rule-renamed or AI-titled tab has a tooltip with the original title and the reason ("Tidied, original: ...", "Renamed by rule <name>, original: ..."). The pencil tooltip of a manual name lists the order; its line for AI titles reads "off" until #147.

**What #145 built.** The decisions that the issue left open:

- **Where it lives.** `TitleResolver` is in `components/aerie_tab_model/title_resolver.h`: an ordered list of `TitleProvider`s. A provider reads a `TitleInput` (the tab's record, the page title and the address) and answers with a `ProvidedTitle` (text, and for a rule the rule's name) or nothing. `ResolveTitle(record, page_title, url)` asks them in order and the first non-empty answer wins; with no answer the page title is shown. `TitleResolver::CreateDefault(&settings)` lists manual, rule, tidy and page (#146 added `rule` and `tidy`); `ai` is named in `TitleSource` already and #147 adds its provider to that list and nothing else. Without settings, `CreateDefault()` gives only manual and page.
- **What is stored.** `NormalizeManualName` trims whitespace, cuts the name at **200 UTF-16 characters** (`kMaxManualNameLength`, never inside a surrogate pair) and returns "reset" for an empty name and for a name equal to the page title (case-sensitive; a long page title cut at 200 counts as equal, so Enter on an untouched field never turns a long title into a name). `ApplyManualName` writes it, and writes nothing when the value does not change. Only `TabRecord.manual_name` changes: not the section, the parent, `last_title`, the page, its history entry or the window title. A navigation never writes `manual_name`; Archive keeps it.
- **Starting.** Double-click on a row's title, F2 on a row or tile, and "Rename" in the one context menu (`AerieSidebarContextMenu`; "Reset name" is in it only when a name is set). A row edits in place; a Favorites tile has no title, so it opens `AerieSidebarRenamePopover` beside the tile (the same field and caption; a double-click on the tile also opens it). A tab in a folder has no row yet (the sidebar draws no folder rows), so for it only the commit (`AerieSidebarView::CommitRename`) exists.
- **Ending.** Enter keeps the name and Esc cancels; **focus loss keeps the name** (a click elsewhere should not lose what was typed); after Enter and Esc focus goes back to the row or tile, after a focus loss it stays where the user put it. While the field is open the row handles no key: Backspace (the "back to pinned page" key of #180), Delete and Ctrl+Backspace edit the text and nothing else, with text in the field and with the field empty. The field swallows Enter, Esc and F2 before browser accelerators (`SkipDefaultKeyEventProcessing`).
- **Look.** The row grows by one caption line (`type-line-caption` plus `space-4`) while the field is open; the caption is the field's accessible description. The field is a `views::Textfield` (role `textbox`, name "Tab name"). The pencil is a `size-pencil-button` (20 px) vector button among the trailing items, before "back to pinned page" and close; it has no focus stop (the keyboard way is the context menu or F2 and an empty name). Its tooltip is "Page title: <real title>. Shown: your name." and a line with the order.
- **Motion.** The field fades in and the title view goes away on `xfast` (90 ms), and the pencil fades in with the same `aerie_sidebar::RenameFade`; both change `opacity` only (`aerie_sidebar_rename_uitest.cc` asserts that no transform animates). This is already the reduced-motion form, so reduced motion changes nothing.
- **Accessible name of a row or tile.** The shown title, then ", asleep" when the tab sleeps, then ", renamed" when it has a name.
- **Restarts.** A Pinned or Favorite tab comes back from the Tab Model with its name. A Today tab keeps its record too (#223), so its manual name, folder and place in the folder survive. How: the record id of every Today tab is saved with the tab in Chromium's session file, as per-tab extra data under the key `aerie.tab_record_id` (`TabStripAdapter::SaveRecordIdSoon` for a live tab; patch `sidebar/0039` for a rebuilt session). When session restore creates the tab, patch `sidebar/0040` keeps the id on the tab, and `TabStripAdapter::TabInserted` joins it to the record: `TabModel::ClaimRestoredTab`. A tab that comes in before the Tab Model has read `state.json` gets a fresh record first and swaps it for the stored one when the read is merged. The id comes from a file on disk, so it is untrusted: it must be 1 to 64 characters of `A-Z a-z 0-9 - _` (`ParseSessionRecordId`), and it is only looked up, never used as an index; a malformed value counts as no id. A tab with no id (an old session file), an unknown id, an id that a record of this run or a Pinned or sleeping record holds, or an id that another tab claimed already, gets a fresh record: no crash, no mismatch. Two windows restore without crossing records, because each id is claimed once. Nothing is matched by address, title or position. Records that no restored tab claims when the restore pass ends are removed (the pass ends once the Tab Model is read, session restore is not running and a window exists, or when session restore reports that it is done: `RestorePass`). Empty Today folders are kept: a folder is the user's own, and its open or shut state is unchanged. A sleeping Today tab is kept by the Tab Model as before. A tab keeps its awake Today record when it goes away only if session restore will bring it back: the browser is quitting (`browser_shutdown::IsTryingToQuit()`), or its window is the last normal window of the profile (the test `SessionService::WindowClosing` makes with `has_open_trackable_browsers_`; this also covers the last window closed with its X button, which does not set `IsTryingToQuit()` until the window is gone). In every other case the record is removed with the tab, as before: a window closed while the browser keeps running is not restored, so it leaves no records, and a sleeping Today record goes with its tab as it always did. A kept record waits for a claim like a stored one (`TabModel::MarkAwaitingRestore`) and has no tab, so no row and no count shows it (rows are listed only for records that have a live tab; only awake records are kept, so the sleeping count does not see them). If the browser quits, the record is saved and the next launch claims it. If the process lives on (macOS always, Linux when a background app holds it), `RestorePass::Rearm` starts the restore pass again, and the next window that opens ends it by the usual rule (never while the browser is quitting): a window that comes from "Reopen closed tab or window" or from a session restore carries the old record ids (patch `sidebar/0041` saves them in the tab restore service) and claims the kept records with their names and folders; any other window ends the pass, and the records that no tab claimed are removed. If a quit is cancelled (a beforeunload prompt, a download), the windows stay open and the records that waited are looked at again: `RestorePass` listens for `chrome::OnClosingAllBrowsers(false)`, which `UnloadController` sends when it cancels the quit (`chrome/browser/ui/unload_controller.cc`), and ends the pass by the usual rule, so no ghost record stays and none is saved. On macOS a click on the Dock icon opens a new window when the last one is closed. That window is not a restore, so it ends the pass and removes the kept records; a later Cmd+Shift+T then gives its tabs fresh records and their names are lost. This is by design: only a window that carries the old record ids (a reopen made before another window opens, or a session restore) gets its records back. Records that wait for a tab are not counted as folder content: a folder that holds only such records counts as empty (`FolderIsEmpty`) and the delete-folder prompt does not count them. A tab that is restored after the pass (for example "Restore" in the crash bubble long after startup) gets a fresh record.

### What #146 built

Tidy and rename rules are built as the brief says. The matcher is the one #139 built (`rule_matcher.h`); this issue only added `MatchInput`, which folds an address and a title once so that a list of up to 50 rules can ask about the same page without folding it 50 times. The decisions that the brief left open:

- **Where they live.** Four profile prefs: `aerie.tabs.tidy_titles` (on), `aerie.tabs.tidy_off_sites` (a list of hosts), `aerie.tabs.rename_rules_enabled` (on, the "All rename rules" switch) and `aerie.tabs.rename_rules` (an ordered list). They are prefs, not Tab Model records, because they are settings of the profile, not of a Workspace, and the Settings page already writes prefs. Everything read from them is untrusted: `GetTitleSettings` checks each rule (`RenameRuleFromValue`: id, types, lengths, a Domain value made canonical, no empty match or template) and drops the bad ones, repeated ids and everything past 50.
- **Resolver.** `TitleResolver::CreateDefault(&settings)` is manual, rule, tidy, page. The rule and tidy providers read the settings by pointer on every call, so a change needs no new resolver. A provider reads a `TitleInput` (record, page title, address) and nothing else; it cannot reach the page, so `document.title` is never written. The sidebar caches the answer per tab (keyed by the bounded page title and the address; a tab with a manual name skips the cache) and drops the cache when a pref changes. The cache holds the answer as the sidebar shows it, keyed by the first 2,048 UTF-16 units of the page title and the address, and keeps at most 2,000 tabs. A tab with a manual name never reaches the cache or the resolver: `ShownTitleFor` answers first, before converting a string. A cache hit compares what it holds and builds nothing. The original title in a tooltip is cut at the same bound (`BoundTitleUtf16`).
- **Tidy.** `TidyTitle(title, host)` splits a title into words on spaces, treats a word that is alone `-`, `|`, `—` or `·` as a separator, and: removes a leading count (`(3)`, `[12]`, `(99+)`, up to three digits, so `(1982)` stays); removes a last part that is the host's name (`NameMatchesHost`: a label of the host without the TLD, or a name that starts with one such as "BBC News" for bbc.co.uk, or a name in a short table such as Gmail for mail.google.com); removes a count left at the end; and joins the parts with the first separator of each run. Nothing remains: the title stays as it was. A title is read to 2048 bytes, cut on a character boundary. No regular expression and no ICU. The tidy applies to every site unless it is off globally or for a host (the host and its subdomains).
- **Rule grammar.** A rule is `{id, name, match: {type, value}, mode, text, enabled}`. The four types are the shared ones. The rewrite has two modes: a template with `{title}` and `{host}` (unknown braces stay as typed, `$1` is just text), or "Remove text". `{title}` is the page title; for a Title contains rule it is the title without the first match. Remove text deletes every copy (up to 16) of its text, in any case; an empty text means the rule's own value, and only a Title contains rule may leave it empty. The result is cleaned like the tidy cleans a title (spaces and separators), trimmed and cut at 200 UTF-16 characters. A rule that makes nothing, or the same title, passes to the next rule. Limits: 50 rules, 100 bytes of name, 512 bytes of value or text.
- **Order.** Rules are asked in list order and the first that makes a new title wins. "All rename rules" off or one rule off passes to the tidy.
- **Tooltips.** A rule-renamed row says "Renamed by rule <name>, original: <title>" (a rule with no name shows its match text), a tidied row "Tidied, original: <title>". It is the standard tooltip of the row (`SetTitleNote`); there is no pencil and no motion of its own. A row with a manual name keeps the pencil of #145. The rename field of a row that shows a tidied or rule title starts from the page title, so Enter on it does not turn a tidied title into a manual name.
- **Settings.** `settings-aerie-title-rules-row` (Lit, last in the Sidebar section, patch `sidebar/0050`): the tidy switch and its per-site list, the "All rename rules" switch, the rule list, the editor and "Try a title". The list is a `listbox` with one tab stop; Up, Down, Home and End move, Alt+Up and Alt+Down move the rule (a live region says where it went), Enter edits and Space switches. Rows can be dragged to reorder them with the mouse. Each rule also has Up, Down, Edit and Remove buttons; the Up and Down buttons and Alt+Up and Alt+Down are the button and keyboard ways to reorder. The switches have the `switch` role. "Try a title" runs the real resolver through `AerieTitleRulesHandler` (a plain message handler on `chrome://settings`, `aerieTitleRules.try`) on the saved settings and shows the result and its source in a live region.
- **Make a rule from this tab.** The tab menu item opens `chrome://settings/appearance?aerieRuleHost=<host>&aerieRuleTitle=<title>` in a new tab; the editor then opens with the Domain rule for the host, the template `{title}`, and the test box filled in. Both values are page text: escaped in the query, and only ever set as the value of two fields.
- **Motion.** None. Row text swaps without animation, and the Settings page has no transition (a test says so).
- **Not done.** A per-site tidy switch in the tab menu; rules for Favorites tiles' tooltips (a tile shows no title).

## Densities, side and auto-hide

### Densities

| Density | Width | Row height | Favorites tile | Notes |
| --- | --- | --- | --- | --- |
| Comfortable (default) | `size-sidebar-width` (260), resizable | `size-row-height-comfortable` (34) | `size-tile-comfortable` (44) | Favicon `size-favicon-comfortable` (20), inset `size-inset-comfortable` (8). |
| Compact | Same | `size-row-height-compact` (28) | `size-tile-compact` (36) | Favicon 18, inset `size-inset-compact` (4). |
| Collapsed rail | `size-rail-width` (56) | `size-rail-tile` (34) square | One column | Icons only. Titles, trailing items, section labels and the resizer are hidden. The address pill becomes a square Guard button. The Workspace switcher stacks vertically. Tooltips carry the titles. Popovers open to the side. |
| Auto-hide | Hidden at rest | As the chosen density | As the chosen density | The sidebar floats over the page when peeking. See below. |

Collapsed rail and auto-hide are different. The rail keeps a thin strip of icons on screen. Auto-hide shows nothing at rest.

### Left and right

The sidebar can sit on either side. Layout, the hot zone, slide direction, popover placement and the Workspace swipe direction mirror.

### Show, hide and docking

Ctrl+S shows or hides the sidebar. The sidebar slides by its width plus `motion-distance-sidebar-hide-offset` (24 px) so it is fully off screen at rest. Docking an auto-hide sidebar returns it to the layout and resets the peek state.

### Auto-hide peek

One state machine owns the peek. It has one owner for all timers. Every timing is a motion token. The same machine is in `Peek` in `prototypes/sidebar/sidebar.js`, with a test hook `window.__peek`.

**States**

| State | Meaning |
| --- | --- |
| hidden | Off screen, docked away. |
| arming | The pointer is in the hot zone and the dwell timer runs. |
| showing | Sliding in. |
| shown | Visible and settled. |
| pinned | Visible and kept open by Ctrl+Alt+S. |
| leaving | The pointer left and the keep-open timer runs. |
| hiding | Sliding out. |

**Transitions**

| From | Event | To |
| --- | --- | --- |
| hidden | Pointer enters the hot zone (`size-hot-zone`, 6 px) | arming |
| arming | Dwell `motion-timing-peek-delay` (150 ms) passes and the pointer is still in the zone | showing |
| arming | Pointer leaves the zone or window | hidden |
| hidden | F6 or Ctrl+Alt+S | showing |
| showing | Slide settles (`motion-duration-peek-show`, 250 ms, spring) | shown |
| showing | Settled while Ctrl+Alt+S is on | pinned |
| shown and pinned | Ctrl+Alt+S | each other |
| shown | Pointer away, not busy, beyond the grace distance | leaving |
| leaving | Pointer re-enters | shown |
| leaving | Keep-open `motion-timing-peek-leave` (150 ms) ends, still away, not busy | hiding |
| leaving | Timer ends but the state is busy, the pointer is back inside, or it is within the grace distance | shown |
| hiding | Slide ends (`motion-duration-peek-hide`, 150 ms, accelerate) | hidden |
| hiding | Pointer re-enters | showing (reverses from the current offset) |
| any | Ctrl+S (dock) | hidden or docked, reset |

**Busy.** The sidebar never hides while any of these is true: a popover, menu or submenu is open, a tab drag is running, a rename is open, the command bar is open, the sidebar is being resized, the address field has focus, or it was opened with F6 and focus is still inside. A leave that happens while busy is remembered and checked again the moment the busy state ends.

**Grace distance.** When the pointer leaves the window, the peek stays open while the pointer is within `motion-distance-peek-grace-x` (200 px) horizontally and `motion-distance-peek-grace-y` (100 px) vertically of the sidebar. A web page only sees the exit point, so the mockup ends the grace after `motion-timing-peek-outside-max` (3 s). A native build tracks the OS cursor and does not need that timer.

**Known Zen bugs and how this machine avoids them**

| Zen bug | Avoidance |
| --- | --- |
| Shaking at the edge (#12856) | Test the pointer against a layout footprint, never the moving element. The 6 px zone only starts arming. The dwell and keep-open timers swallow boundary jitter. |
| Stuck open (#8643) | One owner for every timer, cleared on every transition. Every busy state ends with a re-check. Window exit has an expiry. |
| Early retract (#15995) | A leave during the slide-in waits until it settles. The 150 ms keep-open covers the gap between the hot zone, the 8 px inset and the sidebar. Busy states and the grace distance protect popovers and close buttons. A reversing hide starts from the current offset. |

Ctrl+Alt+S toggles "keep peek open" and shows a toast. It applies only when the sidebar is auto-hidden.

## Workspaces

A Workspace has its own name, icon, colour, theme and mode override, Favorites, Pinned tabs and Today tabs (spec stories 74, 91 and 52). It also has its own cookies and site storage ([ADR 0006](adr/0006-workspace-isolation.md)). Workspaces ship in M5. The M2 sidebar is built so the switcher and the per-Workspace data fit in.

### Switcher

One icon per Workspace in a row of its own just above the bottom bar, as a radio group. The row is not in the bottom bar because nine icons, the Archive button and the toolbar's buttons do not fit in the 260 px sidebar (maintainer, 2026-12-07). The selected icon has a ring in the Workspace accent. "New workspace" follows the icons. In the collapsed rail the switcher is a column instead: one icon per row, then "New workspace", inside the 56 px sidebar; Up and Down move between the icons there, as Left and Right do in the row. The mockup has a Workspace menu on the icon (see `horizontal.html?open=wsmenu`). Its items are not specified here beyond Edit.

**Single-Workspace rule.** With one Workspace, the switcher icons are hidden. Only "New workspace" shows, and "Move to workspace" is hidden from tab menus.

### Switching

| Way | Detail |
| --- | --- |
| Click an icon | Switches. |
| Ctrl+Shift+1 to 9 | Switches to that Workspace by order. |
| Ctrl+Shift+[ and Ctrl+Shift+] | Previous and next Workspace. |
| Horizontal swipe or Shift+wheel on the sidebar | Drags the strip live (see below). |
| Command bar | Behaviour is M3. |
| Drag a tab onto an icon | See below. |
| Mouse back and forward buttons (3 and 4), Alt+Left, Alt+Right | Never switch Workspace. They are page back and forward (Zen #12491). The one exception to the keys: while a sidebar row has keyboard focus, Alt+Left and Alt+Right outdent and indent the row (#182); everywhere else they stay Back and Forward. |

**Slide.** The outgoing and incoming tab-list panes sit side by side as a strip. Both move one pane width over `motion-duration-workspace-switch` (250 ms) on `motion-easing-spring-settle` (critically damped, no bounce). Direction follows Workspace order. Only the two panes involved animate. The frame and theme crossfade runs in parallel. Reduced motion uses a 140 ms crossfade and nothing moves.

**Swipe with rubber band.** The strip follows the fingers 1:1 and the neighbouring pane follows. Past the first or last Workspace only the current pane moves, with displacement `x * (1 - |x| / (4.5 * width))` (`motion-ratio-rubber-band`). On release it commits when the swipe passes `motion-distance-swipe-commit` (80 px), or goes faster than `motion-ratio-swipe-velocity` (0.5 px/ms) after at least 20 px. Otherwise both panes spring back. Under reduced motion nothing moves during the swipe, and a release past the thresholds switches with the crossfade.

**Drag a tab onto a Workspace icon.** The icon gets a ring that shrinks from `motion-scale-ws-ring-start` (1.25) and grows in opacity from `motion-opacity-ws-ring-start` (0.15) on a linear curve for the whole dwell. After `motion-timing-ws-drag-hover` (500 ms) the Workspace switches and the drag carries on in the new Workspace, so the tab can be dropped anywhere there. Release over empty space lands it at the end of Today. Dropping directly on an icon moves the tab to that Workspace's Today without switching. The drag ghost says "Moves to Work. Uses Work's logins", because Workspaces have separate cookies (story 95). Reduced motion shows a static ring at `motion-opacity-ws-ring-static` (0.6). The dwell stays 500 ms.

## Themes

Two independent axes.

- **Theme** is how the chrome is drawn: surfaces, tint strength, shadows and materials.
- **Workspace colour** is the hue that every theme uses in its own way.

Mode (System, Light, Dark) is a third, separate choice. Mode is always explicit. The Workspace colour never switches light or dark on its own.

### Theme catalogue

| Theme | Modes | Tint strength (light / dark) | Notes |
| --- | --- | --- | --- |
| Vivid (default) | Light, dark | 0.60 / 0.50 | Strong tint. The accent is the Workspace hue mixed toward the theme base, so it stays at 3:1 or better. |
| Soft | Light, dark | 0.32 / 0.26 | Quieter tint. |
| Clean | Light, dark | 0.08 / 0.08 | Almost no tint. A 3 px colour strip marks the Workspace. |
| OLED | Dark only | 0 | True black surfaces. In light mode it shows Clean. Grain is off. |
| High contrast | Light, dark | 0 | Text and muted text at 7:1. A 4 px strip and a wider focus ring. Grain is off. Switches on under `prefers-contrast: more`. |
| Mono | Light, dark | 0 | Grey surfaces, no hue in the chrome. |

Values are in `tokens.json` under `theme`. A theme can override `color`, `shadow` and `size` tokens while it is active.

### The three levels

| Level | Where it lives | Values |
| --- | --- | --- |
| Global default | A user setting | A theme plus a mode (System, Light, Dark). Default: Vivid, System. |
| Workspace override | On the Workspace record in the Tab Model | `{ colour, theme: default or a theme id, mode: default, light, dark or system }`. |
| Effective look | Computed | Effective theme is the Workspace theme, or the global default when the Workspace says `default`. Effective mode is the same: the Workspace mode (`system` follows the OS), or the global one. |

This is data, not tokens. It is stored in the Tab Model so it syncs later (story 96). In the sample data, Personal uses the default, Work uses Clean, and Side project uses OLED in dark mode.

Switching between Workspaces with different looks crossfades the whole chrome over `motion-duration-xslow` (380 ms, 140 ms under reduced motion). The crossfade uses two complete layers so text is never half-faded on the wrong surface. A theme or mode change from settings crossfades the same way and is instant under reduced motion. A theme set at launch or from settings on startup applies with no animation.

### OLED, High contrast and Mono rules

| Rule | OLED | High contrast | Mono |
| --- | --- | --- | --- |
| Tint | None | None | None |
| Grain | Off | Off | Allowed |
| Intensity slider in the editor | No effect | No effect | No effect |
| Text contrast | 4.5:1 | 7:1 | 4.5:1 |
| Mode | Dark only | Light and dark | Light and dark |

The editor shows a note when a control has no effect in the chosen theme.

### prefers-contrast

Under `prefers-contrast: more`, the effective theme is High contrast, unless the user chose a theme explicitly. Under `forced-colors`, the chrome falls back to system colours. Both paths are untested in a native build (see Open points).

### Workspace colour

Eight presets: dusk, tide, moss, ember, lilac, slate, sand, mint. Each has one to three gradient stops and an accent per mode. A custom colour is up to three dots on a wheel, a harmony mode, and sliders (see the editor).

Text and accent stay readable on every preset. The accent is the Workspace hue mixed toward a theme base colour (`theme-accent-hue-share`, `theme-accent-base`). Vivid keeps its accent darkened to hold 3:1.

## Workspace editor

A WebUI page in Lit, shown as a modal sheet over the window (mockup `workspace-editor.html`). It is a settings-like surface, so it is not native Views.

| Part | Detail |
| --- | --- |
| Header | "Edit Workspace" and the Workspace name. |
| Preview | A small picture of the sidebar and page card in the chosen colour, theme and mode (`size-editor-preview-width` and `-height`). |
| Name | Text field, 24 characters at most. An empty name shows an inline error and blocks Save. |
| Icon | A radio group of icons. |
| Mode | A segmented control: Default (follow global), System, Light, Dark. A note says what Default means now. |
| Link routing | A disabled placeholder, "Open links from these sites here", tagged "Later". Routing is #172 (M5). |
| Cookies note | "This Workspace has its own cookies and logins." |
| Colour | The 8 presets as a radio group, plus "Custom". |
| Custom colour | A wheel with up to 3 dots, a harmony mode (analogous, complementary, triad), and sliders for Lightness (10 to 90), Intensity (0 to 100) and Grain (optional, 0 to 100). |
| Theme | A radio group: Default (follow global) and the six themes. |
| Footer | Save, Cancel and Delete. Delete opens a confirmation (`alertdialog`) with "Keep workspace" focused first. |

**Behaviour.** The wheel works with a pointer and the keyboard: focus a dot, left and right change hue, up and down change saturation, Shift moves faster. A chip shows the contrast result for the chosen colour, for example "Contrast AA 5.1:1". When a custom colour falls below the minimum, the editor adjusts it and the chip says "Adjusted for contrast". Grain is off and the slider is disabled in OLED and High contrast, with a note. Intensity has no effect in OLED, High contrast and Mono, with a note. The Lightness slider stays. The sheet traps focus. Esc cancels, or closes the delete confirmation first.

The editor reads and writes the Workspace record through a Mojo handler. It does not change tokens. Presets are token values. A custom colour is data on the Workspace record.

## Horizontal tabs

For users who prefer the classic layout (story 51). Mockup `horizontal.html`. It uses the same Workspaces, themes and densities.

| Option | Layout |
| --- | --- |
| Two rows (default) | Row 1 is the tab strip: Workspace chip, pinned tabs and Today tabs. Row 2 is the toolbar: navigation, address pill with Guard, and Favorites tiles. The toolbar is drawn at the top of the page card so the selected tab joins it. |
| One row (dense option) | Everything in one strip. |

Sizes are `size-hz-*` tokens: strip and toolbar heights, tab height, `size-hz-tab-max` (180), `size-hz-tab-min` (36), `size-hz-tab-selected-min` (120), `size-hz-tab-pinned` (32), tile sizes, address pill width (240, min 160), scroll fade (28), flare radius (10). Comfortable and compact variants exist for each.

**Overflow.** Tabs shrink from `size-hz-tab-max` toward `size-hz-tab-min`. A tab narrower than `size-hz-tab-icon-only` (72 px) shows its favicon only. The selected tab never shrinks below `size-hz-tab-selected-min`. If even icon-only tabs do not fit, the Today tab group scrolls with fading edges (`size-hz-scroll-fade`) and chevron buttons.

**Motion.** Open: the tab width grows from 0 and the tab scales in over `motion-duration-tab-open` (200 ms). Close: the tab slides 8 px down and fades over `motion-duration-xfast`, then its width collapses over `motion-duration-tab-close` (140 ms). Reordering uses FLIP: neighbours shift on the standard ease and the dragged tab settles on the spring.

**Container query.** CSS container queries cannot read variables, so `horizontal.css` repeats `size-hz-tab-icon-only`. The token generator fails if the two drift apart. A native build reads the token directly.

Horizontal drag between groups (Pinned and Today) is not final (see Open points).

## Command bar surface

Visual only here. Behaviour (search, actions, Workspace and archive commands) is M3.

- Opens with Ctrl+T, Ctrl+L or Ctrl+K. Ctrl+K is the fallback if the browser keeps Ctrl+T.
- A centred dialog over a scrim. A search field with placeholder "Search tabs, workspaces, or type a URL", a result list, and a footer with key hints (Enter open, Up and Down move, Esc close).
- The field is a combobox and the list is a listbox. Esc closes it and focus returns to where it was.
- Motion: the scrim fades and the bar scales from `motion-scale-cmdbar-enter` (0.98) with start opacity `motion-opacity-cmdbar-start` (0.5) over `motion-duration-fast`. Dismiss takes `motion-duration-xfast`.

## Keyboard and screen reader

### Roles and names

| Element | Role and name |
| --- | --- |
| Sidebar | `navigation`, "Sidebar". |
| Favorites | `grid`, "Favorites". Tiles are buttons named by the tab title. |
| Pinned and Today | `tree`, "Pinned tabs" and "Today". |
| Tab row | `treeitem`, `aria-level`, `aria-selected`. The name is the shown title plus ", asleep" for a sleeping tab and ", shown from Today" for a smart folder row. |
| Folder row | `treeitem` with `aria-expanded`. The name includes the kind. |
| Workspace switcher | `radiogroup`, "Workspaces". Icons are `radio` with `aria-checked`. |
| Page card | `main`, "Page". |
| Command bar | `dialog`, "Command bar". Field is a `combobox`, list a `listbox`. |
| Menus | `menu`, with `menuitem` and `menuitemradio`. |
| Switches in sheets | `switch` with `aria-checked`. |
| Toasts | `status`, polite live region. |
| Workspace editor | `dialog` with `aria-modal`. Delete confirmation is `alertdialog`. Presets, icons, modes and themes are radio groups. |
| Resizer | `separator`, vertical, "Resize sidebar". |

The Guard button's name reads "Guard: N blocked on this page".

### Focus order

Top row buttons, address pill, Favorites, Pinned, New Tab, Today, Workspace switcher (the icons, then New workspace), bottom bar (Archive and the toolbar's buttons), then the page card. Each tree and the switcher is one tab stop with a roving tabindex. Arrow keys move inside. In the switcher the stop is the selected icon, and the arrows go round the icons. The mockup shows the order with `?focus=1`.

F6 moves focus between the sidebar and the page. With the sidebar auto-hidden, F6 peeks it open, and it stays open while focus is inside.

### Shortcuts

| Keys | Action |
| --- | --- |
| Ctrl+S | Show or hide the sidebar. |
| Ctrl+Shift+S | Save page (Windows and Linux). Save page also stays in the menu and, with M3, in the command bar. The macOS map is an open point. |
| Ctrl+Alt+S | Auto-hide only: keep the peek open (toggle). |
| Alt+Left, Alt+Right | Page back and forward. While a sidebar row has focus: outdent and indent the row (#182). |
| Ctrl+T, Ctrl+L, Ctrl+K | Command bar. |
| Ctrl+Shift+1 to 9 | Switch Workspace. |
| Ctrl+Shift+[ and ] | Previous and next Workspace. |
| Ctrl+Tab, Ctrl+Shift+Tab | Go to the tab used before, with a card overlay of the recent tabs (#269). While Ctrl is held, Tab steps along and Ctrl+Shift+Tab steps back; releasing Ctrl switches; Esc cancels. The setting "Ctrl+Tab cycles recent tabs" turns it off and Ctrl+Tab goes along the tab order. Ctrl+PageDown and Ctrl+PageUp always go along the tab order. All of them stay among the tabs of the Workspace the window shows (#349). |
| Ctrl+W | Close the selected tab. Pinned tabs follow the pinned close setting. |
| F6 | Move focus between sidebar and page. |
| Arrows, Home, End | Move in Pinned, Today, Favorites and the switcher. Right and Left expand and collapse a folder. |
| Enter | Activate. Toggles a folder. |
| F2 | Rename. |
| Delete | Close the focused tab. With several rows selected: ask, then close them on a second Delete (#265). |
| Ctrl+click, Shift+click | Toggle one row, or select the range from the last row clicked, in one section (#265). |
| Shift+Up, Shift+Down | Extend the selection by one row (Shift+Left, Shift+Right on a Favorites tile) (#265). |
| Ctrl+A | Select every tab of the focused row's section (#265). |
| Shift+wheel, horizontal swipe | Switch Workspace. |
| Right-click, Menu key | Tab context menu. |
| Esc | Close the command bar, menu or popover. On a row while rows are selected: clear the selection. |

On macOS, Cmd replaces Ctrl where the platform expects it. The macOS map is not set: the Linux and Windows map above is built first, and the macOS map waits for #132.

Mouse: drag rows to reorder or move between Today, Pinned, folders and Favorites. Middle-click closes a tab. Drag the sidebar's inner edge to resize. With the sidebar hidden, move to the outer screen edge to peek.

## Motion

Aerie wants motion with the feel of Arc, without copying its assets (maintainer request, #142). Every row below is also a card in `motion.html` with a live demo and the curve. Values are in `tokens.json` under `motion-*`. Each token with a reduced-motion value carries it in the same file.

| Interaction | What moves | Duration token | Easing token | Reduced-motion version |
| --- | --- | --- | --- | --- |
| Sidebar show and hide | Sidebar `transform` by its width plus `motion-distance-sidebar-hide-offset`. The card takes its new bounds in one step and follows with a `transform` of the distance its edge moved (#219). | `slow` (280) show, `base` (200) hide | `decelerate` show, `accelerate` hide | Sidebar fades (opacity, 140 ms). The card snaps. |
| Auto-hide peek | Sidebar `transform` from the edge. | `peek-show` (250), `peek-hide` (150) | `spring` show, `accelerate` hide | 100 ms fade. Delays and grace stay. |
| Workspace switch | Two panes translate one pane width as a strip. | `workspace-switch` (250) | `spring-settle` | 140 ms crossfade of the panes. |
| Theme and tint crossfade | Opacity of two tint layers. A whole-chrome crossfade with two layers when theme or mode changes. | `xslow` (380) | `standard` | 140 ms. A settings change applies instantly. |
| Swipe with rubber band | Strip follows the fingers. Release springs to a pane. | `workspace-switch` (release) | `spring-settle` | Nothing moves while swiping. Release crossfades 140 ms. |
| Open tab | Row content scales from 0.96 to 1 and fades in. Row height grows from 0 (the layout exception). | `base` (height), `fast` (content) | `standard`, `decelerate` | Content fades in 90 ms. Height snaps. No scale. |
| Close tab | Row content slides 8 px toward the outer edge and fades. Then row height collapses. | `fast`, then `base` | `accelerate`, `standard` | Fade 90 ms, then height snaps. |
| Pinned tab close | Favicon opacity to 0.55, then a static desaturate. The next tab takes the selection. | `fast` | `standard` | Instant swap. |
| Pin and unpin | FLIP. The pinned tab moves on the spring. Other rows close the gap. | `spring-duration` (420) and `base` | `spring`, `standard` | Instant. |
| Drag (lift, shift, settle) | Row scales to 1.02. Rows it passes shift one row. The dropped row springs from the release point. | `fast`, `base`, `spring-duration` | `standard`, `spring` | No scale, no shift, instant drop. The row still tracks the pointer. |
| Drag onto a Workspace icon | A ring scales from 1.25 to 1 and rises from 0.15 opacity. Then the Workspace switch. | `ws-drag-hover` (500, timing) | `linear` | Static ring at 0.6. The 500 ms dwell stays. |
| Folder reveal and collapse | Opacity of the children, first 6 staggered 15 ms. Chevron rotates 90 degrees. Container height (layout exception). | `folder-reveal` (200), `folder-collapse` (180), `fast` (chevron) | `in-out`, `standard` (chevron) | Opacity only 90 ms. No stagger. Height and chevron snap. |
| Command bar | Scrim and bar fade. Bar scales from 0.98. | `fast` in, `xfast` (90) out | `decelerate`, `accelerate` | Opacity only, 90 ms. |
| Popover and menu | Popover drops 4 px. Menu scales from 0.97. Both fade in. No closing animation. | `fast`, `xfast` | `decelerate` | Opacity only, 90 ms. |
| Toast | Rises 6 px and fades in and out. | `fast` | `decelerate` in, `accelerate` out | Opacity only. |
| Media card | The same as the toast: rises 6 px and fades in, fades out. It stays while the media plays. | `fast` | `decelerate` in, `accelerate` out | Opacity only. |
| Recent tabs overlay | The same as the command bar: it fades in from `motion-opacity-cmdbar-start` while it scales from 0.98 to 1; it fades out. | `fast` in, `xfast` (90) out | `decelerate` in, `accelerate` out | Opacity only, 90 ms. |
| Tab preview card | The same as the popover: it drops 4 px (`space-4`) while it fades in. A card that moves from one row to the next appears at once. It goes at once, with no closing animation. | `fast` | `decelerate` | Opacity only, 90 ms. |
| Tooltip | Opacity fade after a rest delay of `tooltip-delay` (400 ms). It disappears at once. | `xfast` | `decelerate` | Same. |
| Sleeping tab | Favicon opacity to 0.55, then a static desaturate. | `fast` | `standard` | Instant. |
| Archive moment | A copy of the row shrinks to 0.25 and flies to the Archive button. The button pulses to 1.25 and back. | `archive-collapse` (320), `archive-pulse` (360) | `accelerate`, `standard` | Copy fades 120 ms. Button flashes colour 140 ms with no scale. |
| Archive restore | A copy flies from the panel into Today on the spring. | `archive-restore` (340) | `spring`, `accelerate` | Fades 120 ms. |
| Auto-file | The row flies into the folder after a pause. The folder row flashes the accent colour. | `autofile-delay` (280, timing), `autofile-pulse` (700) | `spring`, `standard` | Pause 120 ms. The row fades in place. Pulse 300 ms. |
| Folder editor sheet | Slides 10 px from the sidebar edge and fades. | `sheet-enter` (180), `sheet-exit` (120) | `decelerate`, `accelerate` | Opacity only, 90 ms. |
| Switch and chip toggle | The knob slides. The track colour crossfades. | `switch` (120) | `standard` | 60 ms. |
| Horizontal tab open and close | Open: scale 0.96 to 1, width grows from 0. Close: slide 8 px, fade, width collapses. | `tab-open` (200), `tab-close` (140), `xfast` | `decelerate`, `standard`, `accelerate` | Open fades 140 ms. Close fades 90 ms and removes at once. |
| Startup, restore, snaps | Nothing. | `instant` (0) | none | Same. |

Durations are in milliseconds. The `fast` token is 140 ms (90 reduced), `base` 200 (140), `slow` 280 (140). The spring token is stiffness 380, damping 32, mass 1, sampled as a `linear()` curve over 420 ms. `spring-settle` is the critically damped version.

### Performance rules

1. **Compositor layers only.** Animate `transform` and `opacity`. In native Views this means `ui::Layer` with `ui::LayerAnimator` (transform and opacity elements). In WebUI, Web Animations or CSS on the same two properties. Shadows, filters, blur and colour are never animated. They switch with the state. The one colour transition is a 30 px switch track.
2. **No layout per frame, one exception.** The tab-list row height (open tab, close tab, folder reveal and collapse, archive collapse) is the only property that lays out during an animation. It affects one list, runs at most 200 ms and is clipped. The horizontal strip's tab width is the same exception for that one strip. Nothing else resizes while an animation plays. The sidebar width, the page card and the toolbar change in one step.
3. **No animation on startup paths.** First paint, session restore and the first Workspace render run with motion off. Animations start only from a user action after the window is interactive. No animation object, layer or curve is built before then. The curves are constants.
4. **Reduced motion is honoured everywhere.** The OS setting (`prefers-reduced-motion`, and the platform equivalent in Views) and the in-app setting both apply. Every token with a `reduced` value uses it. Movement is removed, and state changes become opacity fades of 90 to 140 ms or an instant swap. Delays that are behaviour (hover dwell, keep-open, drag dwell) stay the same.
5. **One owner per animation.** A new animation on an element cancels or reverses the running one from its current value. No stacked timers, no leaked animators.
6. **A test proves reduced motion.** A browser test, and a Bench check, load the sidebar with reduced motion forced, run each interaction, and assert that no transform animation is created on any layer and that every opacity animation is 140 ms or less. A second test asserts that, in normal mode, no animated property outside `transform`, `opacity` and the tab-list row height is created.
7. **Frames are measured.** The Bench check `sidebar_frames` (issue #195, [bench.md](bench.md#sidebar-frame-times)) drives show, hide, resize and folder expand and collapse on a private Xvfb at 60 Hz, in normal and in reduced motion, and fails on a dropped frame, on a p95 frame time over one vsync (16.7 ms), or on a layout during the slide and the crossfade. Its first run on the build of 2026-11-15 does not pass: the hide puts one frame on screen in 200 ms (the slide is a cut), and the first frame of each animation takes 15 to 20 ms. The numbers and the likely cause are in bench.md.

## Design Tokens

[ADR 0007](adr/0007-single-design-token-source.md) records the decision. `prototypes/sidebar/tokens.json` is the seed.

### Groups

| Group | Contents |
| --- | --- |
| `color` | Frame base, text, muted text, surfaces, field, row states, divider, hairline, scrim, status colours (ok, warn, danger), danger fill. Light and dark values. |
| `tint` | Tint angle and grain maximum. |
| `theme` | One entry per theme. Plain keys (`tint-strength`, `accent-hue-share`, `accent-base`, `marker-width`, `strip-height`, `selected-ring`, and others) apply to the active theme and mode. Keys such as `color.text` or `shadow.card` override that token while the theme is active. `_modes` lists the modes a theme supports. |
| `workspace` | The 8 presets: gradient stops and an accent per mode. |
| `shadow`, `radius`, `space`, `type` | Elevation, corner radii (4 to 999), a spacing scale (0 to 32), type sizes, line heights and weights. |
| `size` | Sidebar, rail, rows, tiles, favicons, hot zone, focus ring, sheet, editor preview, and all horizontal-tab sizes (`hz-*`). |
| `motion-*` | `duration`, `easing`, `spring`, `distance`, `scale`, `opacity`, `timing`, `ratio`. |

### Naming and files

- The CSS variable is `--aerie-<group>-<token>`. The C++ constant follows the same name in the generator's naming style.
- A token has either `value` (with an optional `unit`) or `light` and `dark`. A token with a `reduced` value also carries its reduced-motion version.
- Nobody edits generated output by hand.

### Pipeline

| Step | Tool | Output |
| --- | --- | --- |
| Generate CSS | `gen_tokens_css.py` | `tokens.css`: `:root` blocks for shared, light and dark values, one block per theme and mode (`:root[data-theme][data-mode]`), and reduced-motion blocks (`prefers-reduced-motion` and `[data-reduced-motion]`). It also checks the horizontal icon-only threshold. |
| Generate C++ | To build in M2 | A generated header with colour, size and motion constants and per-theme tables, for native Views. |
| Check contrast | `check_contrast.py` | Exit 1 on any failure. |

Both generators move into the source tree in M2 (see the ADR).

### Contrast rules and the check

`check_contrast.py` rebuilds the frame the way the sidebar paints it, samples the sidebar column on both sides of a 1440 by 900 window, and checks every theme, mode and Workspace preset.

| Pair | Minimum |
| --- | --- |
| Text on the frame | 4.5:1 (7:1 in High contrast) |
| Muted text on the frame | 4.5:1 (7:1 in High contrast) |
| Accent and focus ring | 3:1 |
| Status colours (ok, warn, danger) on each theme's popover surface, and on their own chip tints | 4.5:1 |
| Text on the danger fill | 4.5:1 |

The run on this branch reports 0 failing combinations. In M2 the check runs in CI. A change that fails it does not merge.

## Tab Model

The sidebar reads and writes one headless service, the Tab Model (issue #176, spec #1). It has no Views code. The records and the model are in `overlay/components/aerie_tab_model`; the per-profile service and its binding to the tab strips are in `overlay/chrome/browser/aerie_tab_model`.

### Records

| Record | Fields |
| --- | --- |
| All | A stable `id`, `created`, `modified`, and `change` (the model's change counter at the record's last write). |
| Workspace | `name`, `icon`, `colour`, `theme`, `mode`. A fresh profile gets one, the home Workspace: "Personal", colour `dusk`, theme `default`, mode `default`. Since #349 there are 1 to 9, in the user's order; see "Many Workspaces, as built (#349)". |
| Tab | `workspace_id`, `section` (`today`, `pinned` or `favorite`), `parent` (a folder id, or none), `position`, `pinned_url`, `manual_name`, `last_active`, `sleeping`, `archived_at`. |
| Folder | `workspace_id`, `section`, `parent`, `position`, `name`, `icon`, `kind` (`manual`, `auto` or `smart`), `rules`, `behaviour`. The slices that define rules and behaviours add their fields. |
| Change | `counter`, `id`, `type` (`added`, `changed`, `moved` or `removed`), `kind`, `record_id`, `time`. Every write appends one. The log keeps the newest 1000. Nothing reads it yet; it is there for sync (story 96), which this slice does not build. |

The theme ids, mode values and colour preset names are stored as written by the editor and are persisted values (ADR 0007). The model does not check them.

The model refuses an add or a move that names a folder that does not exist, that puts a folder inside itself, or that would make a 13th Favorite in a Workspace (the cap is a constant, 12). Removing a folder moves what was inside it up to the folder's own parent.

### Saved state

`AerieTabModel/state.json` in the profile, with `version` 1 and a migration table for later versions. It is written with `base::ImportantFileWriter` (atomic, one write for a burst of changes) and when the profile closes. It is read on the thread pool after the profile is created. The merge into the model is the only part on the UI sequence. Nothing is saved until the read has finished, so a partial model cannot cover the stored one. The sidebar can draw an empty section and fill it when the model reports `OnModelLoaded`.

A file that is not valid, has the wrong shape, uses an id twice or comes from a newer build is moved to `state.json.bad` (an older `.bad` is replaced), and the model starts empty. An off-the-record profile (an Incognito window) has its own Tab Model, separate from the regular profile's. It stays in memory, starts empty and writes nothing. A guest or system profile has none.

A Today tab that was open when the state was saved is removed when it is read back (and the removal is logged), unless it was sleeping or archived. This slice does not match a tab that session restore brings back to an old record, so the old record would only pile up. Matching them is for the slice that restores tabs.

The prefs `aerie.tabs.archive_after` (`12h` default, `24h`, `7d`, `never`) and `aerie.tabs.sleep_after_minutes` (60 default; 15 to 480, or 0 for never) are registered and can be written from the settings page. Sleeping is implemented (#179, `SleepController`); nothing archives a tab yet (slice F).

### Binding to Chromium tabs

An adapter observes `TabStripModelObserver::OnTabStripModelChanged` for every normal window of the profile. A tab that is inserted gets a `today` record. A tab that moves gets a new `position`, and the tab that becomes active gets a new `last_active`. A closed tab loses its record. A tab dragged to another window keeps its record. The `tabs::TabHandle` is the join key while the browser runs; the record id is what is stored. Navigating does not change a record. The adapter does not make the tab strip follow the Tab Model order. That is #186 (slice J).

### Pinned tabs and the Chromium pinned bit

Decision: tabs in Aerie's Pinned and Favorites sections do not carry the Chromium pinned bit. `PinnedTabService` saves the tabs that have the bit and restores them at startup, so with no bit it has nothing to restore and Aerie's Pinned section cannot come back twice. Aerie's own Pinned tabs are restored from `pinned_url` by `PinnedTabsController` (#180). The other reason is sleep: Chromium refuses to discard a tab that has the bit (`discard_eligibility_policy.cc`, `kPinnedTab`), and #179 (slice G) has to sleep pinned tabs. No patch is needed for this.

If the spike for horizontal tabs (#186, slice J) shows that the strip needs the bit, keep the bit for that case and add a small hook patch at the `kPinnedTab` line of that policy. Until then nothing in Aerie sets the bit, and the browser test `tab_model_browsertest.cc` checks that no tab has it and that nothing is saved for `PinnedTabService`.

### Chromium tab groups

Chromium tab groups are flat and contiguous, so they cannot hold folders nested five deep. Folders are Tab Model records only. `TabGroupModel` stays unused by the Aerie sidebar.

### What this slice does not do

- No Views, rows, menus or animation (slices B to J).
- No sync, encryption or import (#171), no Workspace switcher or editor, no `Move to workspace` (M5, ADR 0006).
- No archive or sleep logic; only the fields and prefs.
- No `TabStripModel` order mirroring (#186).
- The browser test `tab_model_browsertest.cc` is not in a BUILD.gn yet. It joins the Aerie browser-test target that #175 adds, so it runs once both have landed.

## Pinned tabs and Favorites

Issue #180. Pinned tabs and Favorites are kept across restarts, they never carry the Chromium pinned bit (see "Pinned tabs and the Chromium pinned bit"), and Ctrl+W on them does not lose the page.

- **Keep.** A Pinned or Favorite record outlives its tab. When the tab goes away the record stays; at startup, and when a window opens, the controller makes one unloaded tab for each record that has none (`chrome::AddRestoredTab`, `kDeferUntilActivation`). Nothing is fetched until the user selects the row. The row or tile shows as asleep (#179). A record keeps its title (`last_title`) so the row is not blank before the page loads.
- **Pinned section.** A flat list above the New Tab row, its own scroll view capped at six rows, so 20 pinned tabs never push Today off the sidebar. Role `tree`, name "Pinned tabs". Rows are the Today rows and drag like them (#182).
- **Favorites.** A grid of tiles, 4 columns (`size-favorites-columns`), at most 12. Role `grid`, name "Favorites"; each tile is a `button` named by the tab title, with ", asleep" when it sleeps and the tooltip "Asleep, frees memory". One Tab stop; arrows move in two dimensions. The 13th Favorite is refused: nothing changes, a toast says "Favorites are full. Remove one to add another." (`status` role). Remove from Favorites returns the tab to `previous_section` (Pinned or Today).
- **Back to pinned page.** A pinned row whose page left `pinned_url` (scheme, host, port and path; query and fragment ignored) shows a button of `size-back-button`, tooltip "Back to pinned page", that navigates the tab to `pinned_url`. This is a normal navigation, so the user can go Back from it; only the reset of the close action (below) replaces the history entry. The button is a pointer control and has no focus stop. The keyboard ways are Backspace on the focused pinned row (Alt+Left is the browser's Back, except while a sidebar row has focus, where it outdents the row, so it is not used here) and the "Back to pinned page" item of the row's context menu; both exist only while the tab is away from its page.
- **Close pinned tab** (setting `aerie.tabs.pinned_close`, Settings > Sidebar, default `reset-sleep-switch`). `reset-sleep-switch`: if the tab is away from its page, the first press navigates back to it (replacing the history entry), sleeps the tab and selects another tab; on a tab that is at its page already there is nothing to reset, so it only sleeps (tooltip "Sleep"); the second press, on a tab that is asleep and at its page, unpins and closes. A tab that is asleep and away still gets the reset, which loads the pinned page once and sleeps it again: Chromium cannot change a discarded tab's page without loading it. The tab that is selected is the next row in the sidebar order (Favorites, Pinned, Today), else the row above, else a new tab. `sleep`: sleep and switch, page kept. `close`: unpin and close. The close button tooltip says which: "Reset and sleep", "Sleep" or "Close". Ctrl+W goes through `chrome::CloseTab` (patch 0036) and the close button and Delete through the same controller call.
- **Never auto-archived.** The auto-archive rule reads Today records only; a Pinned or Favorite record is never marked archived.
- **Context menu.** Pin tab or Unpin tab, Add to Favorites or Remove from Favorites, Sleep tab, Close tab. It opens from 0.97 (`motion-scale-menu-enter`) and fades in on `fast`, `decelerate`; reduced motion only fades in (90 ms).
- **Motion.** When a tab changes section its row or tile moves from the old place on the spring (FLIP, 420 ms); the rows around it close the gap on `base`/`standard`. Reduced motion (OS flag or `aerie.motion.reduce`) places them at once, with no transform animation.
- **Toast.** Rises `motion-distance-toast-rise` (6 px) while it fades in on `fast` and `decelerate`, holds for `motion-timing-toast` when it has no actions and for `motion-timing-toast-action` when it has actions (the 13th-Favorite toast has none), fades out on `fast` and `accelerate` without moving. Reduced motion: opacity only, on the reduced `fast` duration.
- **Pinned list height.** It shows `size-pinned-max-rows` (6) rows and then scrolls.
- **Why it differs from the brief, in three places.** The back-to-pinned button follows `OnTabChangedAt` of the tab strip instead of a `ContentsObservingTabFeature` and `DidFinishNavigation`: the sidebar already refreshes every row from that call, and one more observer per tab would add nothing. The URL comparison ignores the query and the fragment, so a tracking parameter does not make a page look like it left its pinned page. The close setting also applies to Favorites, because a Favorite tile has the same Ctrl+W risk of losing a page.
- **Network.** None. The URL comparison parses strings.

## Sidebar layout and Helium's layouts

Decided with issue #177. Helium ships four tab layouts (classic, compact, vertical, dynamic) and a Zen mode. Aerie has one layout, the sidebar, and one more planned, horizontal tabs (#186). Helium's layout patches stay applied, because other Helium code reads their prefs, and Aerie locks them instead.

| Pref | Meaning |
| --- | --- |
| `aerie.sidebar.layout` | `sidebar` (default) or `horizontal`. Only `sidebar` is built. A value that is neither reads as `sidebar`. |
| `aerie.sidebar.width` | Width in pixels. Default `size-sidebar-width` (260). It is clamped to `size-sidebar-min` .. `size-sidebar-max` (200 to 400) when read. |
| `aerie.sidebar.visible` | Shown (default) or hidden. |

While the layout is `sidebar`, Helium's `helium.browser.layout` is `vertical` and `helium.browser.zen_mode` is off, and the user cannot change them: they have fixed values in the command-line layer of the pref service, which wins over the user's own file and makes both prefs not user-modifiable ([ADR 0008](adr/0008-lock-helium-layout-in-the-command-line-pref-layer.md)). A new profile starts that way, and an old profile, sync or an extension cannot bring another layout back. The Settings page cannot write them either: they are not on the settings_private allowlist, and the Appearance page shows an empty "Sidebar" section where the layout picker was. Helium has no flag for the layout. Keyboard resize steps are 10 px (`kKeyboardResizeStep`).

Save page moves to Ctrl+Shift+S on Windows and Linux so that Ctrl+S can show and hide the sidebar.

### Native sidebar view

Decided with issue #177. `VerticalTabStripRegionView` is `final`, owns the column's slot in `BrowserViewTabbedLayoutImpl`, its background with the rounded corners, its resize area and its width, and `BrowserView` holds it in about forty places. Replacing the class would mean re-cutting all of those. So the sidebar swaps the contents of the region instead (`patches/sidebar/0024`): while the layout is the sidebar, the constructor adds `AerieSidebarView` (overlay, `chrome/browser/ui/views/aerie_sidebar`) to the content area, hides the bottom container, and hides the tab strip view, which stays in the tree because other code reads it. The tab strip is no longer drawn, and tab drag and drop in it is gone with it.

How the pieces work today (`patches/sidebar/0025` to `0027`):

- **Show and hide.** Ctrl+S (`IDC_CTRL_S_SHORTCUT`) flips `aerie.sidebar.visible`. The region view watches the pref. A hidden sidebar has width 0 and takes no room, so the page card takes its new size in one step and follows the column with a transform (see "Page card follow" below). The column slides on its layer with `AnimateLayer` using `ShowMotion` and `HideMotion` (transform and opacity only; opacity only under reduced motion). On the way out the page gets its room at once and the column slides out over it at its old width (`aerie_sidebar::HideSlide`, `patches/sidebar/0033`); when the slide ends the column leaves the layout. A show gives the page its narrower width at once too, and the frame behind the column (its tint) is then already at its final place, so the same opaque card (`AerieSidebarPeekSurface`) slides in with the rows for the whole show, for as long as the region's layer animates (`AerieSidebarView::SlideObserver`, issue #248). The region's layer is the one animation: the card and the rows are under it and never animate on their own, so they have the same transform, the same opacity and the same start frame in a show and a hide, in normal and in reduced motion (`AerieSidebarStepUiTest`). The state is restored after a restart because the pref is.
- **Resize.** Helium's resize area at the inner edge, named "Resize sidebar", role splitter. Drag has no snap points and no collapse. Left and Right move it 10 px and the new width is announced. The width is clamped to 200..400 and stored in `aerie.sidebar.width` when the drag ends. The state controller never collapses and has no expand on hover while the layout is the sidebar.
- **Today list.** One row per unpinned tab of the window: favicon, title, a close button on hover or focus, click selects, middle click closes. The rows follow `aerie_sidebar::TodayList` (the Tab Model) and are looked up in the window's tab strip through the Tab Model's adapter, so a tab of another window of the profile has no row here. The Tab Model tells its observers before the adapter has joined a new record to its tab, so the view syncs its rows in a task after the change.

The top row and the address pill (`patches/sidebar/0031`, issue #215): `AerieSidebarTopRow` holds the window controls (drawn only where the frame draws them on the trailing side, Linux; a leading exclusion such as the macOS traffic lights becomes an inset), the toggle, and Back, Forward and Reload, and its empty part is the window drag handle. The real `LocationBarView`, with the Guard icon and its blocked count, sits in the pill below it, and the toolbar row above the page is gone. The toolbar itself stays alive in the bottom bar, because it still owns the app menu, extensions and profile buttons; those have no design home yet. The omnibox popup is as wide as the pill. Tests: `AerieSidebarPillBrowserTest`, `AerieSidebarGuardUiTest`.

What is not built yet in the view: Favorites, Pinned, folders and the Workspace switcher; the bottom bar's final content; and the theme and Workspace colours of the adopted Back, Forward, Reload, the address pill and the bottom bar buttons (they still use Chromium's colour roles until the ColorMixer bridge of ADR 0007 exists). The width limits are global to Helium's strip code (`vertical_tab_strip_state.h`: 260 default, 200 minimum, from 0025), so issue #186 has to look at them again when it builds the horizontal layout.

Keyboard and row motion, as built (issue #215, slice 2). The Today list is one roving tab stop: the selected row takes Tab, Up, Down, Home and End move the stop, and Delete and Ctrl+W close the focused row (not the selected tab). F6 visits the top row, the address pill, the Today list and the bottom bar, then the page (`patches/sidebar/0032`; `GetAccessiblePanes`). The focus ring is 2 px with a 2 px offset, on a layer of its own so that a row's clip does not cut it. A row that opens scales and fades in and then its height grows; a row that closes slides and fades and then its height collapses (`aerie_sidebar_motion.*`). Tests: `AerieSidebarKeyboardUiTest` (keys and F6), `AerieSidebarMotionUiTest` (the animators carry only transform and opacity; under reduced motion no transform and no opacity animation over 140 ms, forced by the operating system's flag and by `aerie.motion.reduce`), and the accessibility-tree test in `AerieSidebarBrowserTest`.

Colours and drag, as built (issue #215, slice 3). The rows, the top row and the focus rings take their colours from `ResolveSidebarPalette` (theme tokens plus the Workspace colour, `aerie_sidebar_palette.*`); there is no colour literal outside `aerie_tokens.h`, and `tests/test_sidebar.py` scans for one. Dragging is described under "Dragging, as built" (issue #182). With the sidebar hidden by Ctrl+S, Ctrl+L focuses the omnibox but the address pill is in the hidden column, so the omnibox is not drawn; that gap stays (it needs a peek or a pref flip, a design choice). With auto-hide, Ctrl+L peeks the sidebar (issue #184).

### Page card follow (issues #215, #219)

**What is built.** The page card slides with the sidebar column on show and hide. Only the transform of the card's layer animates (no bounds, no opacity), on the same duration and easing as the column. Under reduced motion, from the OS flag or from `aerie.motion.reduce`, the card snaps and the column fades. The logic is `AerieSidebarCardFollow` (overlay, `chrome/browser/ui/views/aerie_sidebar`); `patches/sidebar/0059` only calls it from `VerticalTabStripRegionView::OnAerieVisibleChanged`, before the layout that moves the card. Steps of a follow:

1. `Follow()` (the one call the patch makes) takes the card's layer transform off (what the card still had to travel in an interrupted slide is kept) and waits for the layout.
2. The layout gives the card its new bounds in one step. A size change lays the card's children out inside `View::SetBoundsRect`, then notifies observers. The native view hosts under the card (the page) only queue their own layout (`NativeViewHost::OnVisibleBoundsChanged` calls `InvalidateLayout`).
3. In the bounds-changed notification the follower lays the card out at once, while it is still untransformed. A layout of the native view hosts alone does not do: it leaves the needs-layout flags set along the path to them, and the next layout pass would run them again with the transform on (the page was 260 px off on every sampled frame). Only then does it give the card a layer, set the transform to the distance its edge moved and animate it to identity.
4. When the animation ends or is aborted, whatever its length (the follower observes the layer's animator, it does not time the slide), the card gives up its layer and the native view hosts are asked to lay out once more, so a layout that ran during the slide cannot leave the page off.

**Why the first try failed (#215), and what the measurement shows now.** `NativeViewHost::Layout` places the page's native view with `ConvertRectToWidget`, which folds the card's layer transform at that moment into the position. In this Chromium (158) `kNativeViewHostManagesLayers` is on by default (`ui/views/views_features.cc`): the host has a layer and the page's layer is a child of it, so the page already moves with the card's layer. The first try started the transform before the hosts' queued layout ran. The layout then counted the start offset a second time, and nothing laid the page out again when the transform ended: the page layer ended exactly one column width off (right after a hide, left after a show). The old write-up said the page cannot follow a transform; that was not so. The untried approach "lay the host out again when the transform ends" is in step 4, but alone it cannot fix the frames in between (every layout while the transform is on folds it in). What fixes them is the order in steps 1 to 3: the layout runs with no transform, and the transform starts after it. The other untried approach, a layer of the page of its own, is what the managed layers already are.

**Tests.** `aerie_sidebar_motion_uitest.cc`:

- `ThePageIsUnderTheCardAfterHideAndShowWithMotion` reads the origin of the page's native layer and of its render widget view in the window on every frame it can see of a hide and of a show, against where the card draws its contents view. At rest they are the same pixel. In flight they may differ by 1 px, because the contents view's position rounds the fractional transform down and the layer's rounds to nearest. The old fault was 260 px. The test needs at least two in-flight frames in each direction.
- `HideAndShowAnimateOnlyTheTransformOfTheColumnAndTheCard`: the card has its new bounds at once, its layer animates the transform and nothing else, the bounds do not change during the slide and the layer is gone afterwards.
- `ASlowSlideKeepsTheCardLayerUntilItEndsAndThenTheNativePageIsExact`: at four times the duration the card still has its layer long after the nominal end, then lets go of it, and the page is exact at rest.
- `ReducedMotionFadesTheColumnAndTheCardSnaps` (OS flag and `aerie.motion.reduce`): the card never gets a layer.

**A real display.** Xvfb never showed the first fault, and the Bench frame times are measured with software GL. The slide has not been looked at on a real display with a GPU. That check is left for the maintainer: hide and show with Ctrl+S, in light and dark, with the sidebar on the left and on the right, and see that the page stays under the card's edge for the whole slide and ends exactly under the card.

## Open points carried into M2 planning

Rows marked "Decided" were settled in the M2 planning session (maintainer, 2026-11-09). The rest stay open.

| Point | Detail |
| --- | --- |
| Sleeping-tab desaturate | The desaturate is a static filter that snaps on after the opacity fade, because filters are never animated. A smoother option is a second grey favicon layer crossfaded over the colour one. It costs one extra layer per sleeping tab. Judge it in the native build. |
| High contrast auto-switch | The switch under `prefers-contrast: more`, and `forced-colors`, are untested in a native build. The mockup only simulates them. |
| Rule grammar details | Decided for M2: no regular expressions. The four rule types only. Rename rules rewrite with `{title}` and `{host}` or "Remove text"; `$1` captures wait until regular expressions are allowed (#146). |
| Folder rule against routing rule | What wins when a folder rule and a Workspace routing rule both match is open in #172. |
| Horizontal drag between groups | Dragging a tab between Pinned and Today, and into folders, in the horizontal strip is not designed in detail. |
| Idle sleep timeout | Decided: a tab sleeps after 1 hour idle. The setting offers 15 minutes to 8 hours, and never. #141 can override it per folder. |
| Favorites cap | Decided: 12 Favorites (3 rows of 4). |
| Archive exceptions | Decided: auto-archive skips the selected tab and tabs playing audio. |
| Workspace wrap-around | Decided: no wrap. Ctrl+Shift+] on the last Workspace does nothing. |
| Whole-chrome crossfade in Views | The mockup uses View Transitions. Views needs an equivalent that fades two complete layers, such as a snapshot layer. How is not decided. |
| Folder editor surface | Decided: native Views. |
| macOS shortcuts | Decided for #349: the Linux and Windows map is built (Ctrl+Shift+1 to 9, Ctrl+Shift+[ and ]). The macOS map (Cmd and Option) waits for #132. |
| Custom colour and contrast | The mockup adjusts a custom colour that fails contrast and shows a chip. The adjustment rule (which channel moves, and by how much) is not specified. |
| Smart folder rows in two places | A tab matching a smart folder shows both there and in its real place. The mockup draws both. Selection and drag rules across the two are not fully specified. |
| Zen light and dark from colour | Zen picks light or dark from the Space colour. The maintainer decided against it for Aerie. Only the readable-text idea (accent tinted toward black or white) remains a candidate. |
| Workspace UI | Decided: M2 builds one Workspace record in the Tab Model (colour, theme, mode). The switcher, swipe, Workspace editor and per-Workspace overrides ship in M5 with isolation (ADR 0006). |
| Later work | Import from Arc and Zen (#171, M5). Link routing by domain (#172, M5). On-device AI titles (#147, moved to Post-M5). Mobile companions. |

## Dragging, as built (issue #182)

- **Where it lives.** `aerie_sidebar_drop_target.*` (`ComputeDropTarget`, pure, unit tested) turns a point and the measured rows into a drop target: a section, a container and an index, or a refusal with a reason. `aerie_sidebar_move.*` (`ApplyMove`, `ComputeKeyboardMove`) writes the move into the Tab Model and numbers the siblings. `AerieSidebarDragController` (Views) runs one drag; it is made on the first drag, not at startup, and it does not use the tab strip's `TabDragController`. No OS drag and drop.
- **Targets.** On a folder row the top 20% and the bottom 20% mean before and after, and the middle 60% means into the folder (`motion-ratio-folder-edge`); the bottom edge of an expanded folder means first child. Tab rows split in halves. Past the last row is the end of the section. A Favorites drop takes a slot in the tile grid. A drop past 5 levels, a folder into itself and a 13th Favorite are refused: the hint "Can't nest deeper than 5 levels" (or the Favorites-full message) shows, the outline is red, the cursor is not-allowed and nothing moves.
- **Look and motion.** The dragged row is a ghost layer above the list with `shadow-lift`; the real row stays in its slot at opacity 0. The lift scales to `motion-scale-lift` (1.02, `fast`, `standard`). Rows after the source and rows from the insertion point shift one row with layer transforms (`base`, `standard`); nothing is laid out. The drop settles on the spring (`motion-spring-duration`, 420 ms). Only transform and opacity animate. Reduced motion: no scale, no shift, instant drop; the ghost still tracks the pointer. The drop indicator and the ghost never change visibility or size of a sibling, so the sidebar does not lay out again while the pointer moves.
- **Tab strip.** The drop moves the tab in the window's tab strip and the Tab Model follows (as it did before #182): after a drop or an Alt+Arrow move in Today, the Today tabs of the window take the strip slots they hold, in the order of the list read from the top (a folder's tabs follow the folder row). A move of the strip makes the adapter write the strip index into the record, so the order of the list is written back afterwards. Pinned and Favorite moves leave the strip alone.
- **Settle and a new drag.** A drag that starts on the row that is still settling picks the settling layer up where it is (its scale and its place), with one animation on that layer (the lift), not a second one.
- **Empty sections and dividers.** A hairline sits between Favorites and Pinned and another between Pinned and Today. Both are always there, also when the section above is empty (an empty Pinned list or Favorites grid has no height otherwise). Each draws one pixel in the `divider` colour; the view is `space-8` high, which is its hit area. It has no label; its accessible name is "Favorites" or "Pinned". A drop on the Favorites divider puts the item at the end of Favorites; a drop on the Pinned divider puts it at the end of Pinned. While the pointer is over a divider it lights up with a 2 px accent line (red when the drop is refused), and no row shifts. Nothing opens, floats or moves when a drag starts. **Maintainer's choice, 2026-11-13** (option 2 of three: headings, a divider, or floating bands). The two dividers add about 16 px of height to the sidebar.
- **Scroll.** The list scrolls when the pointer is in its top or bottom 24 px (6 px every 16 ms; these two numbers are not design tokens).
- **Cancel.** Esc, losing the mouse capture, the sidebar hiding, a structural change of the lists (a tab closed, a folder deleted) and window close all cancel: the ghost settles back and nothing is written. A release outside the window moves a tab to a new window (the old behaviour of #215); a folder or Favorite released there goes back.
- **Keyboard.** Alt+Up and Alt+Down move the focused row among its siblings. Alt+Left outdents it to after its folder; Alt+Right indents it into the folder before it, with the depth limit. These two keys do this only while a sidebar row has keyboard focus (the row asks the key before the browser's accelerators); everywhere else Alt+Left and Alt+Right are Back and Forward. The move is announced politely: "Moved to Trips, position 2 of 4". Alt+Arrow on Favorites tiles is not built.
- **Values that are not design tokens.** None of these has a token, and none was invented. Each is a constant in the code with a comment, because the interaction needs a number and the token set has none that fits: the auto-scroll edge, 24 px (the brief gives it; no token), the auto-scroll step, 6 px per tick, and the auto-scroll tick, 16 ms (about one frame at 60 Hz: the scroll follows the display, a slower tick would look jerky); the slack of the drag layer, 50 ms after the motion's own duration (so that the last frame is drawn before the layer is removed); the air between the bar of a Favorites slot and its tile, 1 px. The thickness of the drop mark is `size-focus-ring-width` (the mark is drawn like a focus ring), and the shadow room of the ghost, 24 px, only has to hold `shadow-lift`. Whoever adds tokens for these later changes one constant each. The Archive panel adds three more: the list stops growing and scrolls at 320 px (`kListMaxHeight`; no token is a list height), the controller waits 30 ms after a flight's own duration before it removes the copy (`kLandingSlackMs`; the same reason as the drag layer's slack: the last frame is drawn first), and the popover's drop on opening is 4 px, which borrows `space-4` because the token set has no popover distance.
- **Not built.** Hover-to-open for a collapsed folder: `tokens.json` has no folder-hover timing, so a collapsed folder takes a drop into it without opening. Tokens are not invented; a maintainer can add one later.
- **Numbers.** Browser test `AerieSidebarDragTraceBrowserTest` (50 rows, 250 pointer moves over about 2.2 s, motion on): 130 main frames, 0 missed, longest gap 18.8 ms, 0 layouts while the pointer moves, 0 rows whose bounds changed. It runs in the browser-test compositor, not on a display.

## Densities, side and auto-hide, as built (issue #184)

- **Where it lives.** `components/aerie_sidebar/aerie_sidebar_density.*` (`Density`, `DensitySizes`, `SizesFor`, `IsAutoHidden`, `EffectiveWidth`; pure, unit tested) and `aerie_sidebar_peek.*` (`SidebarPeekController`, `ScopedBusy`; pure, unit tested with a fake task runner). The Views side is `aerie_sidebar_peek_driver.*` (the pointer monitor, the cursor poll, the slide, the busy-source wiring), `aerie_sidebar_peek_surface.*` (the card and its shadow) and `aerie_sidebar_floating.*` (the width property the window layout reads). Patches `sidebar/0042` (state controller), `0043` (region view and window layout), `0044` (Settings and the one place the density is set) and `0045` (F6 and Ctrl+L peek the sidebar from the focus commands).
- **Prefs.** `aerie.sidebar.density` (`comfortable` default, `compact`, `rail`, `auto-hide`) and `aerie.sidebar.side` (`left` default, `right`). Both are in the settings_private allowlist and in the Sidebar section of Settings (Lit radio groups). `aerie.sidebar.side` is the one source of the side; the state controller copies it to Helium's right-aligned pref, which the window layout, the frame tint and the window menu already read, so the mirror is Helium's own. Helium's Zen mode stays locked off (ADR 0008); nothing here reads it.
- **Sizes.** Comfortable and compact come from the generated tokens (`size-row-height`, `size-tile`, `size-favicon`, `size-inset`, each in both). The rail is `size-rail-width` (56 px) with square `size-rail-tile` (34 px) tiles. Auto-hide lays out as comfortable. A density change re-lays out once, with no animation.
- **Rail.** Icons only. Titles, trailing items (close, back-to-pinned, pencil), the section label, the folder chevron and the resizer are hidden. Favorites are one column. The top row stacks its controls. The address pill becomes a square Guard button that opens the Guard panel; the pill's location bar is hidden, not removed. Every full title stays as the accessible name of its row (`AerieSidebarBrowserTest`-style test: `TheRailKeepsTheFullNamesInTheAccessibilityTree`). The rail's width is fixed: it does not write `aerie.sidebar.width`, so the width the user chose comes back with another density. The rows sit in lists that keep focus-ring room, so the other children get the same margin in the rail and every tile is 34 px square.
- **Auto-hide.** The sidebar leaves the window layout (flow width 0) when the density is auto-hide and `aerie.sidebar.visible` is false. Choosing auto-hide undocks it; choosing another density docks it. That write is made once, by the settings_private setter where the density is set (`PrefsUtil::SetPref`, patch 0044), and only when auto-hide starts or ends; a window's pref observer never writes it. Ctrl+S flips `aerie.sidebar.visible` in every density: with auto-hide it docks and undocks, without any slide. The region view stays visible; the sidebar view inside is hidden until the peek.
- **Floating.** While peeked, the region gets `kFloatingWidth` and the window layout gives it that width as expand-on-hover-style overlap, so the page card does not move. An opaque card (`frame` first stop, else `frame-base`) with `shadow-peek` is painted by `AerieSidebarPeekSurface`, on its own layer, under the rows. A hide that slides floats the column through the same `kFloatingWidth` and shows the same card for the whole slide (the sidebar view watches the property), so the rows never slide over the page without a background (issue #237); the card goes when the slide lands. The slide is `peek-show` (250 ms, spring) and `peek-hide` (150 ms, accelerate) on the region's layer: transform and opacity only. Reduced motion is a 100 ms fade with no transform, in and out; the delay, the leave time and the grace distances are unchanged. The `peek-hide` token's reduced value is 90 ms, which does not match the design's "100 ms fade" (the motion table); a token value changes only in its own pull request, so the hide takes `peek-show`'s reduced value (`PeekHideDuration`) and the token stays at 90. Follow-up for a token PR: set `peek-hide` reduced to 100 and drop `PeekHideDuration`.
- **One timer owner.** `SidebarPeekController` owns one `base::OneShotTimer`. Pointer position, busy sources, F6 and keep-open are inputs; the transition table in the controller and in this document's "Auto-hide peek" section are the same table. The controller has one test for each Zen bug (edge jitter, stuck open after a menu closes, leaving during the slide-in, reversing a hide) and one for each row of the table. It is not reentrant: while observers hear of one change, an input they feed back (a pointer test, a released hold, F6, a keep-open toggle) waits until every observer has been told, so none sees a transition whose `from` is not the state it saw last. The driver gives the controller the reduced-motion timings before every input it feeds it, so a change of the setting is in force for the next peek.
- **Cursor poll.** The only repeating timer of the slice is a 100 ms poll of `display::Screen::GetCursorScreenPoint()`. It runs only while the sidebar is shown, pinned, showing or leaving and the pointer is outside the window (the window gets no mouse events then, and the grace distance needs the pointer). It is off when the sidebar is hidden, when the pointer is inside the window and when the density is not auto-hide. An idle browser has no repeating timer from this slice (`TimersAreOffWhileHidden`). The 100 ms is not a design token; it is a constant with a comment, because the poll needs a number and the token set has none. No new token was invented.
- **Busy sources.** `ScopedBusy` holds the sidebar open; each source holds its own, so that none can forget to release it (the holder's destructor releases). In the view: a context menu (`kMenu`, taken before the menu runs, released by its closed callback), the tab rename popover (`kPopover`), the folder sheet (`kFolderSheet`), a drag (`kDrag`), inline rename (`kRename`, held while any row is renaming, from the row's callback) and a resize drag of the edge (`kResize`, from the region view). In the driver, which sees focus and bubbles: the omnibox having focus (`kOmnibox`, held from the focus listener while it has focus), focus held after F6 (`kFocus`, held from F6 until focus leaves the sidebar; if the focus did not land inside by the end of that turn the hold is released, so it cannot stick) and the Guard panel or any bubble anchored in the sidebar (`kGuardBubble`). The bubble is the one source that cannot hold its own: the page-action code makes the Guard panel, and the sidebar has no hook in it, so the driver looks for a bubble anchored in the sidebar when the pointer is about to leave and when focus changes, and releases when the widget is destroyed. The Archive panel (#183) is a `BubbleDialogDelegate` anchored to the Archive button in the sidebar, so the bubble hold covers it and the sidebar stays open under it. Browser tests go through the real wiring for the menu, the drag, the resize, the folder sheet, the Guard panel, the omnibox, F6 focus and rename.
- **Keys.** Ctrl+Alt+S is a focus-manager accelerator that exists only while the sidebar is auto-hidden; it toggles keep-open and shows a toast (`IDS_AERIE_SIDEBAR_PEEK_KEPT_OPEN`, `IDS_AERIE_SIDEBAR_PEEK_RELEASED`). F6 peeks the sidebar open from the window's pane rotation (`BrowserView::RotatePaneFocusFromView`, patch 0045), not from listing the panes (`GetAccessiblePanes` is a query again); the sidebar then stays open while focus is inside, and goes when focus returns to the page. Ctrl+L peeks it open the same way, from `BrowserView::SetFocusToLocationBar` when the user asked for it (a focus the browser moves itself, in a new window or tab, does not peek), and the omnibox then holds it open while it has focus.
- **Decisions.** (1) Density and side live in the profile prefs and apply to every window; there is no per-window density. (2) Auto-hide keeps the user's width. (3) The rail is not resizable and does not change the saved width. (4) A bubble anchored in the sidebar holds the peek open without a per-bubble opt-in, so the Guard panel, and later bubbles, are covered by default.
- **Values that are not design tokens.** `kCursorPollInterval`, 100 ms (the cursor poll, above; six frames at 60 Hz; no token fits); the row icon of the compact density, derived and not a token (`DensitySizes::row_icon`: compact takes the same step down as the tile's favicon, because the tokens have a compact favicon but no compact row icon). The footprint of the floating sidebar uses the density's `size-inset` token, and the card's shadow room is computed from `shadow-peek` (the larger of light and dark).
- **Known gaps.** Screenshot comparison: earlier slices (#177, #178, #182, #139, #181) built no pixel-comparison browser tests, so there is none here; the light and dark gallery cards are the record, and a pixel framework would be a project of its own. In the rail the bottom bar is the Chromium toolbar, which does not fit in 56 px: see the rail's bottom bar below. On a bare Xvfb without a compositor the card's rounded corners and shadow do not render in screenshots.
- **Numbers.** Browser tests `AerieSidebarDensityBrowserTest` (11 tests, 4 densities x 2 sides in `EachDensityLaysOutOnce`, `TheSideMirrorsTheWholeWindow`, the restart pair) and interactive UI tests `AerieSidebarPeekUiTest` / `AerieSidebarPeekReducedMotionUiTest` (5 tests).

## Theme and mode as built (issue #185)

**What draws what.** The Aerie theme draws the sidebar, the frame and the card. Chromium's own surfaces (menus, bubbles, dialogs, the omnibox popup) follow it through the Aerie ColorMixer. Chromium's user colour and `kGrayscaleThemeEnabled` are not touched: they still draw the toolbars of other windows (a window with no tint, such as a popup), and the two coexist. The "Make it yours" step of the setup page sets Mode only (it writes `aerie.appearance.mode` and the browser colour scheme); the Theme is chosen in Settings. Bench `setup_theme` is unchanged because it reads `--color-sys-header` from `chrome://theme/colors.css`, and the setup step still reaches that colour the same way: Mode drives `ColorProviderKey.color_mode`, and the Neutral default (Vivid, no Workspace tint on that page) is not altered.

**The look.** The effective look is `ResolveEffectiveLook()` (components/aerie_design_tokens). A Workspace override beats an explicit global choice, which beats `prefers-contrast: more` (High contrast) and then Vivid. Choosing Vivid counts as a choice. Mode is the Workspace mode, else the global one; System follows the window's colour mode. OLED in light mode shows Clean. Forced colours draw the frame, the sidebar and the card from the system colours, with no tint, and the mixer adds nothing.

**ColorId mapping.** The mixer is added by one call after the Chromium mixers (patch 0047) and sets, from the theme's tokens: surface (`surface-popover`) on the menu, bubble, dialog, primary and omnibox-results backgrounds and `kColorSysSurface`, `kColorSysSurfaceContainer` and `kColorSysSurfaceContainerLow`; text on the primary, menu-item, dialog and label foregrounds, the omnibox text and `kColorSysOnSurface`; muted text on the secondary foreground, the dimmed omnibox text and the subtle and secondary on-surface roles; the accent on `kColorAccent`, `kColorSysPrimary` and `kColorSysPrimaryContainer`; the text on the accent (`text-on-accent`, or the readable one of black and white when the token falls under 4.5:1, and 7:1 for High contrast) on `kColorSysOnPrimary`, `kColorSysOnPrimaryContainer` and `kColorButtonForegroundProminent`; the focus ring on `kColorFocusableBorderFocused` and `kColorSysStateFocusRing`; the divider on `kColorSeparator`, `kColorMenuSeparator` and `kColorSysDivider`; the hairline on `kColorMenuBorder` and `kColorBubbleBorder`.

**Limit: the mixer state is per process.** `ColorProviderKey` has no Theme field, so the Theme and the Workspace colour are process-global state in the mixer, and a change empties the ColorProviderManager cache. Every window shows the same Theme. A per-Workspace override on a different window (M5) needs a key field, or `Widget::SetColorModeOverride` for the mode alone.

**Crossfade.** A change of theme or mode made in Settings crossfades the whole window. `wm::RecreateLayers` keeps the old, already-painted layers as a snapshot that fades from 1 to 0 over `motion-duration-xslow` (380 ms) on `motion-easing-standard`, with `opacity` the only property animated. `Layer::Mirror` is not used, because it is live and would show the new look. A second change keeps the snapshot and fades from the opacity it has reached. Reduced motion, the launch and a change made by the operating system apply at once. The snapshot, its timer and its animation end when the window leaves its widget.

## Archive, as built (#183)

What the code does, and the choices the issue left open.

- **Records.** An archived tab stays in the Tab Model as a Today record with `archived_at` and `archive` (URL, title, favicon key, the Today folder it was in, and up to 5 last navigation entries, kept as `sessions::SerializedNavigationEntry` data). No row shows it. It keeps its record id, so a restored tab is the same record.
- **When.** `ArchiveSchedule` owns one `base::OneShotTimer`, armed for the earliest of: a candidate tab's `last_active` plus the timeout, and the oldest archived record plus the retention. It is re-armed on activation, audio start and stop, a change of either pref and a wake from sleep. There is no poll. The clocks are injected, so a browser test moves time by hand.
- **Exempt.** The selected tab, tabs that play audio (a tab whose sound stops starts its time again), Pinned, Favorites, and tabs in a Pinned folder. A Today folder's tab archives. A page that asks to confirm leaving (beforeunload) is not archived: the timer tries again after another full timeout. The archiver asks the model for the timeout of a tab, which is the hook for folder timeouts (#141).
- **Closing and "Recently closed".** Decided: the tab is closed with `CLOSE_NONE`, so Chromium's `TabRestoreService` gets no entry. The Archive is the only place the tab lives, so restoring from the Archive never meets a second copy and "Reopen closed tab" does not offer an archived tab. The record is written first; if the tab does not close, the record is put back.
- **Addresses on disk are untrusted.** The state file is user data. Chromium's own session restore (`components/sessions`, `chrome/browser/sessions`) filters nothing per entry; the only guard is deeper, in `NavigationControllerImpl`, which refuses a renderer-debug URL (`javascript:` among them) and one longer than `url::kMaxURLChars` when a navigation starts. Aerie uses an allowlist instead: `IsRestorableArchiveUrl` accepts `http`, `https`, `about:blank` and `chrome://` pages, except the debug pages that crash, hang, kill or restart the browser (matched by host: `crash`, `kill`, `hang`, `quit`, `restart` and the others in Chromium's `blink/public/common/chrome_debug_urls.h` and `chrome::ChromeDebugURLs()`; a browser test checks every entry of Chromium's own list). Everything else is refused: `file:`, `data:`, `blob:`, `filesystem:`, `javascript:`, `chrome-untrusted:`, `chrome-extension:`, `devtools:`, `view-source:`, an address that does not parse and one over `url::kMaxURLChars`. The check runs when a tab is archived, when the file is read and again in `TabArchiver::Restore`, which never hands such an address to `chrome::AddRestoredTab`. If the tab cannot be opened, the record goes back to the Archive as it was (it is not left as a Today record with no tab).
- **What is written, and what is not.** `ArchiveTab` drops every entry that fails the allowlist or is over 8 KB (`kMaxArchivedUrlBytes`) and cuts every title to 1024 bytes on a character boundary (`kMaxArchivedTitleBytes`), so a record cannot grow with the page. If the page the tab shows now fails (the last entry), the tab is **not archived and stays open**: `TabArchiver` treats it as exempt (the timer never picks it) and the Archive button's path refuses it before the row moves. A restore must never open an earlier page in its place.
- **A bad record on load loses only itself.** A malformed `archive` field on a tab record no longer makes the whole file corrupt (which lost Pinned, Favorites and folders). On a record that is archived, the record is dropped; on a live record, the field is left out and the record is kept. Entries that fail the allowlist are dropped on read. If that removes the entry that `archive.url` names (the page that was archived), or leaves none, the archived record is dropped instead of restoring onto a different page.
- **Incognito.** Tabs of an off-the-record profile are never archived: `TabArchiverFactory` builds nothing for them (`kOriginalOnly`), and the Archive button is hidden in an Incognito window. An archive of private pages would outlive the session in a list. Closing a pinned tab there closes it as before.
- **Shutdown.** `TabArchiver::Shutdown` stops the timer and the model observation first, so a late timer task cannot close a tab while the profile goes away. `ArchiveSchedule`'s destructor `DCHECK`s that `Shutdown` ran, because the timer holds an unretained pointer. The wake observer is added to `base::PowerMonitor` unconditionally (it keeps observers added before the monitor starts), so waking re-arms the timer whatever the order of construction.
- **Cost of re-arming.** `ArchiveSchedule::Rearm` runs on every change of the model. It makes one pass over the records with a check that calls out to nothing, and asks the owner whether a tab is exempt only for the earliest candidate (again for the next one when that tab is exempt, which is the selected tab of each window and the tabs that play audio). It is O(n) in the number of records, not O(n) calls to the exemption.
- **Restoring.** The tab is reopened with its saved entries (so Back works), selected, in the Workspace of the record. Folder: decided, it goes to the top of the Today folder it came from if that folder still exists and is in the same Workspace (the folder is expanded so the tab shows), else to the top of Today. Restoring a record that is not archived does nothing.
- **Pinned close.** The second press of a pinned close (#180) unpins the tab, then archives it through the same path.
- **Retention.** `aerie.tabs.archive_keep`: `7d`, `30d` (default), `90d` or `forever`. Records older than that are dropped by the same timer. Settings, Sidebar has two rows: "Archive Today tabs after" (`aerie.tabs.archive_after`, the pref the panel header menu also writes) and "Keep archived tabs for".
- **Startup.** The archiver is a lazily created keyed service. The sidebar builds it a few seconds after the window opens. A tab that was already overdue when it is built (the first 10 s) archives without motion.
- **Panel.** A popover (`AerieSidebarArchivePanel`) above the Archive button: a dialog named "Archive", a header with the timeout as a menu button, a searchbox (title and URL, case-insensitive), and a listbox grouped Today, Yesterday, Last week, Earlier by local calendar day (a group with no row has no heading). Each day is a group (role `group`, named by its heading) inside the listbox. The rows are one Tab stop with roving focus: only the active row is a Tab stop and the selected one; Up and Down move between the search and the rows, Home and End jump to the first and the last row, and every row carries its position in the whole list and the list's size. Enter restores (from the search it restores the first match), Esc closes. The timeout menu opens as a keyboard menu when the button was activated by Enter or Space. Focus returns to the Archive button after Esc or a click outside; after a restore the restored tab is selected and focus goes to its page (decided: the user asked to see that page). After a restore the sidebar announces "Restored <title>". The Workspace filter is M5.
- **Motion.** Archive moment: when the archiver is about to close a tab, the sidebar takes a copy of its row. The copy shrinks to `motion-scale-archive-collapse` and flies to the button over `archive-collapse` (`accelerate`) and fades as it lands. The real row leaves with the ordinary row close (it slides, fades and collapses its height), which the copy covers. Where the copy lands, the button scales to `motion-scale-archive-pulse` and back over `archive-pulse` (`standard`), half each way. Restore: a copy flies from the panel row to the top of Today over `archive-restore` on the spring. Popover: drops 4 px and fades in on `fast` and `decelerate`; no closing animation. Reduced motion (OS flag or in-app): the copy fades 120 ms, the button flashes its colour for 140 ms without scale, restore fades 120 ms, the popover fades 90 ms. Only `transform` and `opacity` animate (and the row height of the Today list).
- **Network.** None. A restored tab loads its page like any navigation.

## Selecting several rows, as built (issue #265)

Behaviour is borrowed from Crest (`BrowserTabSelectionInteraction.swift`, `BrowserTabBatchActions.swift`); the code is Aerie's own.

- **Model.** `aerie_sidebar::SelectionModel` (`components/aerie_sidebar/aerie_sidebar_selection.*`, headless, unit-tested). The view hands it the visible rows in order (Favorites, Pinned, Today) after every sync. It holds a set of record ids, an anchor (the row last clicked, even one that the click took out) and the moving end of a range. A selection lives in one section: Ctrl+click in another section starts a new selection there, and a range never crosses sections. Folder rows and rows of smart folders cannot be selected, but a range passes over a folder row and takes the tabs of an open folder. A row that leaves the list (closed, archived, hidden by a shut folder) leaves the selection.
- **Clicks.** Ctrl+click toggles (Cmd on a Mac). Shift+click selects from the anchor; with nothing selected the open tab is the anchor when it is in the same section. A plain click, Enter or Esc clears the selection. Selected rows and tiles draw with `color-row-selected`, the same fill as the open tab, so no new colour is added.
- **Batch menu.** Right-click on a selected row (two or more selected). Items: Unpin or Pin, Remove from Favorites or Add to Favorites, Move to new folder, Move to folder, Archive (Today only; the same call as the timer, through `AerieSidebarArchiveController`), Sleep (disabled when no tab can sleep; tabs that cannot sleep stay awake), Close, Clear selection. Names carry the count ("Close 3 tabs"). Add to Favorites adds as many as fit under `kFavoritesCap` (12) and says how many did not. Close follows the pinned-close setting for each Pinned or Favorite tab. "Rename rules" (#146) is not in the menu. Right-click on a row outside the selection opens that tab's own menu, which gains "Select range to here" and "Clear selection" while rows are selected.
- **Drag.** Dragging a selected row drags the whole selection. The ghost shows a count badge (text colour pill, frame colour number). The selected rows hide where they are; rows do not shift (the selected rows may be far apart) and the drop line shows the place. On drop the tabs go before the first sibling that is not on the move, in display order, so their order is kept. A release outside the window does not open a new window for a selection. Dragging a row outside the selection drags that row and ends the selection.
- **Keyboard.** Shift+Up and Shift+Down extend (Shift+Left and Right on a tile); Ctrl+A selects the section; Esc clears; Delete on a selection of two or more shows "Press Delete again to close N tabs" and closes on a second press within 4 seconds. Any change of the selection takes the question back. Delete on one row closes at once, as before.
- **Screen readers.** A selected row reports selected; the Today and Pinned trees and the Favorites grid are multiselectable; a change announces "N selected". Views has no custom accessibility actions, so "Select range to here" is the standard set-selection action on a row, and both "Select range to here" and "Clear selection" are items of the row's context menu (which assistive technology opens with show-context-menu and the Menu key opens).
- **Motion.** None of its own: selection changes are instant, and the drag uses the lift, settle and reduced-motion rules of #182.
- **Tests.** `aerie_sidebar_selection_unittest.cc` (model), `aerie_sidebar_selection_uitest.cc` (clicks, menu actions, drag, keys, accessibility).

## Clear, as built (#266)

Behaviour is borrowed from Crest (`BrowserCurrentTabsDivider.swift`): Clear keeps the tabs recoverable. The code is Aerie's own.

- **The button.** "Clear", a text button at the end of the Today heading (after the sleeping summary), muted text colour (`text-muted`), own focus ring, tooltip "Archive the tabs in Today. Hold Alt to close them instead." Role `button`. Enter and Space press it. The Today heading hides in the rail, and so does the button.
- **What Clear does.** A click archives every unpinned Today tab of the window, folders open or shut, through `AerieSidebarArchiveController::ArchiveTab` (the call the batch menu uses), with the reason `cleared`. Pinned and Favorites are other sections and are never touched. A tab the archiver refuses stays open: one whose page asks to confirm leaving (beforeunload) or shows an address the Archive cannot keep (`file:`, `data:`, and so on). Clear first asks the archiver which tabs it will take (`TabArchiver::CanArchive`), so it counts only those. When none can be archived, nothing happens: no new tab, no toast. The selection is cleared next. When the tabs Clear will archive or close are all the tabs of the window, a new tab page opens first, so the window stays; a refused tab that stays open keeps the window by itself, so no extra tab opens then.
- **Alt+Clear and the menu.** Alt+click (Alt+Enter on the focused button) closes the tabs as the close button does, and keeps no record. Right-click, or the Menu key or Shift+F10, opens the Clear menu: "Archive all" (the same as a click) and "Close all" (the same as Alt+click). The menu is `AerieSidebarContextMenu` with `Target::kClear`.
- **The reason.** `ArchiveData.reason` (persisted as `archive.reason`, written only when set, added without a schema bump) is empty for the timer and for every older record, or `cleared`. A value that is not a known reason reads as none. `ArchivedRow.reason` reaches the Archive panel: a row shows "Cleared" in the caption size and `text-muted`, and its accessible name reads "<title>, cleared, <workspace>".
- **The toast.** After an archiving Clear the sidebar's toast shows "N tabs archived" ("1 tab archived") with an Undo button, using the toast surface of #139 (the "Don't file this site" button is hidden for it). It holds for `motion-timing-toast-action` (6 s), as the other toast with actions does, and goes by itself afterwards. The label has the `status` role. Because the toast is in the sidebar's focus order after the Today list, Tab reaches Undo, and Enter or Space presses it. A screen reader hears "N tabs archived. Undo is available." in place of the bare label text. Motion is the toast motion above, reduced motion included. Colours are `row-selected` for the card and `text` for the label and the button. Any other toast replaces it, and with it the chance to undo: the list of cleared tabs is dropped whenever a toast is shown.
- **Undo.** Brings back the tabs that Clear archived and that are still archived with the reason `cleared`: a tab the user already restored from the Archive panel is not opened again, and one that was restored and then archived again by the timer is not touched. Each is restored with `TabArchiver::Restore` (it keeps its record, history and Workspace), then moved back to the position key it had in the Today folder it was in. Positions are sort keys that survive archiving, and a tab restored from the Archive panel goes above every sibling, archived ones included, so the others return in their original order and folders whatever was restored or refused in between. If that folder is gone, the tab stays at the top of Today. Undo selects the last tab restored, as any restore does.
- **Incognito.** A private window keeps no Archive (see "Archive, as built (#183)"), so Clear there closes the tabs, shows no toast and has no Undo, and its menu has "Close all" only. Closing is what a private window means by "gone".
- **Tests.** `aerie_sidebar_clear_browsertest.cc`: Clear archives and the Archive says "cleared", Undo restores order and folders, Undo after a restore from the panel, Alt+Clear and "Close all" keep no record, Pinned and Favorites untouched, a private window, every tab refused (nothing changes), some refused (no extra tab), a folder with a sibling that stays, Undo on a later toast. `aerie_sidebar_clear_uitest.cc`: the toast text and announcement, Tab to Undo and Enter, the timeout, Enter and Alt+Enter on the focused button.

## Folder behaviour, as built (#141)

Each manual or auto-filing folder can set three behaviours. A smart folder has no Behaviour section: it owns no tabs.

- **Where it is set.** The Behaviour section of the folder editor sheet. Each row has a switch and a value drop-down. With the switch off the drop-down is disabled and shows the inherited value, and the row says "Inherits global", or "Inherits from <folder>" when a folder above sets it. Edits apply at once and are stored in the folder record, so they survive a restart. Changing a global value in Settings updates the rows that inherit.
- **Which value wins.** The nearest folder above the tab that sets the behaviour, then the global setting. For archive and sleep a tab outside every folder uses the global setting. For links, a tab outside every folder is not changed at all (see the limits).
- **Auto-archive.** Never, 12 hours, 24 hours or 7 days. In a Pinned folder the row is off and disabled, with the note "Pinned tabs never archive". The selected tab and a tab that plays audio are not archived, in any folder. One archive timer is armed for the whole profile, for the earliest due tab. It is armed again when a folder is added, edited, moved or deleted.
- **Sleep tabs after.** 15 minutes to 8 hours, or never. One sleep timer, armed again in the same cases.
- **Links open.** New tab or in place. The global value is the new setting "Links open" in Settings, in the Sidebar section (`aerie.tabs.links_open`, default new tab). It is the default for the tabs in folders only: a tab in no folder keeps opening links as the page asks.

**Exact link rules.** The rule changes only a link, from a tab that is in a folder, that would open a new foreground tab and that a click on the page caused, where the new tab has no opener. That is a link with `target="_blank"` (which has no opener by default), as the browser sees it. In place, the link loads in the tab that holds it, and Back returns to the page. These are left as they are: Ctrl-click, Cmd-click and middle-click (background tab), Shift-click (new window), pop-up windows (`window.open` with features), `window.open` and links with `rel="opener"` (the new tab keeps its opener), and links that do not open a new tab. Only `http` and `https` addresses are opened in place.

**Placement.** When a folder says "new tab", the new tab opens in that folder, right after the tab that held the link. When the value only comes from Settings, a new tab goes where it went before. A tab in a Pinned folder gets no placement: its new tab goes to Today. In a Pinned folder, "Links open: in a new tab" therefore opens the new tab in Today as usual and places nothing next to the opener, since Pinned holds only pinned tabs.

**Limits.**
- A form that is sent with POST to a `target="_blank"` page is not a link, and keeps opening a new tab and sending the POST. A small Chromium patch (0055) leaves the "form sent with POST" flag of a new window, and the referrer the page chose, on the new tab before the browser decides.
- A link that opens in place sends the referrer that the page chose for that link (its referrer policy, and `rel="noreferrer"`, are kept), the same as a plain link in the same tab.
- A link inside an embedded frame, or on a page that has a frame sandboxed against navigating the top level, still opens a new tab. A frame must not take the tab over.
- A tab that is in no folder is never changed, whatever Settings say. The global "Links open" value is the default for the tabs of folders that set nothing (their own value, or that of a folder above them, comes first). Pinned and Favorites tabs are in no folder, so they are not changed.

**Motion.** The sheet and the switches use the tokens of #139. Under reduced motion (the operating system's flag or the in-app setting) the sheet is opacity-only at 90 ms, and a switch moves with no transform animation.

## Keep loaded, as built (#267)

A tab can be kept loaded so it never sleeps. It protects a call, music, a chat or an editor.

- **Where it is set.** "Keep loaded" is a check item in the context menu of a tab row (Today, Pinned or Favorites; a row in a smart folder acts on the real tab). It sits above "Sleep tab". The Menu key and the arrow keys reach it like any item. The batch menu of a selection does not have it yet.
- **What it does.** The idle sleep timer skips the tab, and so does auto-archive, whatever the folder rules or the global settings say: the flag on the tab beats every folder behaviour. The check is in the one Effective resolver (`ResolveSleepAfter`, `ResolveArchiveAfter`), so both timers and the folder sheet agree. Chromium's own discarding (memory pressure, Memory Saver) is stopped too: the controller keeps the tab non-auto-discardable (`TabLifecycleUnitExternal::SetAutoDiscardable(false)`) in step with the flag, on every change of the record and when a tab is inserted. Only a tab that Aerie made non-discardable is made discardable again when it is unkept; a tab that something else (an extension) set is never touched. A tab whose lifecycle unit does not exist yet is tried again when the current event is done, and at its next change. The user's own "Sleep tab" still works on a kept tab. Switching Keep loaded on for a sleeping tab loads it again, without selecting it, so the mark never sits on a sleeping row.
- **Where it is stored.** `keep_loaded` on the tab record in the Tab Model (`state.json`), written only when true, so older files read as false. It survives a restart with the record.
- **The mark.** A small ring-and-dot icon (`aerie_keep_loaded.icon`, `size-sleep-badge`, colour `text-muted`) after the title, with the tooltip "Kept loaded: this tab never sleeps or archives". It appears and goes at once; there is no motion, so reduced motion changes nothing. The rail (icons only) shows no mark. The row's accessible name ends with ", kept loaded" (before ", renamed"). The mark is not a button or a focus stop. Favorites tiles show no mark yet.

## Mute from the row, as built (#268)

The audio mark of a tab row is a button that mutes the tab.

- **What it shows.** After the title, a speaker while the tab plays sound (`text` colour) and a crossed speaker while the tab is muted (`text-muted` colour), from Chromium's `volume_up` and `volume_off` vector icons, `size-pencil-button` (20 px) hit area. It is hidden for a tab with no sound and in the rail (icons only). Favorites tiles show no mark yet.
- **Which state.** "Muted" follows the tab's own mute state (`WebContents::IsAudioMuted()`), so the mark stays for as long as the tab is muted, even after it goes silent: the user can always unmute from the sidebar (Arc does the same). "Playing" is the `kAudioPlaying` tab alert of Chromium (`TabAlertController`, the state of the stock tab strip's audio indicator: the tab was recently audible). `AerieSidebarAudioWatcher` watches the alert and `DidUpdateAudioMutingState` of every tab and refreshes the rows when either changes. When the mark goes while it has focus (unmuting a silent tab), focus moves to the row.
- **What it does.** A click or Space or Enter calls `SetTabAudioMuted(contents, !contents->IsAudioMuted(), TabMutedReason::kAudioIndicator, "")`, the call of `BrowserTabStripController::ToggleTabAudioMute`. The click goes to the button and does not select the tab. A row in a smart folder acts on the real tab.
- **Name and tooltip.** "Mute tab" while the tab plays, "Unmute tab" while it is muted (both as the tooltip and as the accessible name). The row's own accessible name does not change.
- **Keyboard.** The button is a focus stop while it shows: Tab from the row reaches it, Space and Enter press it. It has the shared sidebar focus ring.
- **Motion.** None. The mark appears, changes and goes at once, so reduced motion changes nothing.

## Media card, as built (#263)

A compact card above the bottom bar shows the tab that plays audio or video, so the user can pause it, skip a track or find the tab without leaving the page in front.

- **What it shows.** The title and the site (the host of the page, without `www.`), then three buttons: Play or Pause (the name and the icon follow the state), Next track and Go to tab. The card is a `group` named "Now playing". The title is the track title that the page set in the Media Session API when it set one, and the tab's title otherwise. Both are page text, drawn as plain text and elided at the end. The card uses `row-selected` for its surface, `text` and `text-muted` for text and icons, and the Workspace accent for the focus rings, as the toast does.
- **Where the data comes from.** `AerieSidebarMediaController` watches the `content::MediaSession` of every tab in the window, the same session the OS media keys and Global Media Controls read, through its mojo observer: the playback state, whether the user may control it, the metadata title and the list of actions. The web-facing API is the one that already exists (`navigator.mediaSession`); nothing was added. Only one Workspace exists today, so every tab of the window is in the current Workspace; when Workspaces switch, only the tabs of the open Workspace belong here.
- **Which tab.** The tab that started playing last. When no tab plays, the card keeps the tab it showed while that tab's page still holds a controllable session (it is paused), so Play can resume it. It goes when the media ends or its player goes away, when the page navigates away, or when the tab closes.
- **The buttons.** Play and Pause call `Resume` and `Suspend` on the session as a user action, the way the OS media keys do. Next track calls `NextTrack`, and it is enabled only while the page handles the `nexttrack` action. Go to tab activates the tab in the window's tab strip. All three are buttons in the sidebar's focus order, with the sidebar focus ring; Enter and Space press them.
- **Motion.** The toast motion, with no hold: the card stays while it is wanted. It fades in on `fast` and `decelerate` while it rises `motion-distance-toast-rise`, and fades out on `fast` and `accelerate`. Under reduced motion (the OS flag or the in-app setting) it is opacity only and never moves.
- **Rail.** The collapsed rail has no room for a card, so it hides it, with no animation, and brings it back when the sidebar leaves the rail. Keyboard use of the rail's media is not in this slice.
- **Private windows.** The card works in a private window too: it is local, and it writes nothing.
- **Tests.** `aerie_sidebar_media_uitest.cc`: no card while nothing plays, title and site, the page's track title wins, Play and Pause, Next enabled only when the page handles it and wired to its handler, Go to tab, the card goes when the playback ends and when the tab closes, the last tab to play wins, and the card's reduced-motion and full-motion fades.

### Automatic picture-in-picture (#263)

Chromium's `AutoPictureInPictureTabHelper` already enters picture-in-picture for a tab that stops being the active tab of its window while its video plays. Aerie turns it on:

- **The Settings switch.** It is Chromium's own: Settings, Privacy, Site settings, Automatic picture-in-picture. Its default switch is on, because `patches/sidebar/0056` starts the content setting `AUTO_PICTURE_IN_PICTURE` at "allow" (it started at "ask", which also asks for high media engagement and shows an allow or block prompt in the picture-in-picture window). The same page has the list of sites that are blocked or allowed, so a per-site exception sits with the other site settings, and the page info of a site has the same toggle.
- **What the default widens.** With "allow" at the start the old gates are gone. Upstream asks for high media engagement and then a prompt before a site may use this. Now any https page that registers an `enterpictureinpicture` media session handler is called when the user switches away from its tab, with no prompt, and can open a document picture-in-picture window of its own then. A page that has a playing video and no handler gets the browser's own video window. It is still only after the user's own switch, and the user can turn it off for all sites or for one site (Settings, or the page info of the site). This is the opt-out rule at work (every convenience on, switchable off); it is a wider default than Chromium's and is recorded here and in the header of patch 0056.
- **The Settings page.** Upstream, the first radio option of the category page says "allowed" but sets "ask". Patch 0056 makes it set "allow", so the default shows as selected and turning it back on restores the default.
- **Pages that set no handler.** Chromium enters on its own only for a page that handles the `enterpictureinpicture` media session action. The same patch turns on `BrowserInitiatedAutomaticPictureInPicture`, which lets the browser do it for a page that has one playing video and no handler.
- **Tab and Workspace switches.** The trigger is the tab helper's observer of the tab strip: the tab stops being active. A click on a sidebar row, Ctrl+Tab all end there, and so will the Workspace switch of M5 (it must activate a tab of the other Workspace through the tab strip). No Aerie code starts picture-in-picture.
- **What it does not do.** A page cannot move the active tab, so it cannot start this by itself; a page that asks for picture-in-picture without a click is refused as usual. A site on "block", a tab that uses the camera or the microphone, a page that is not https or file, and media that is muted or not audible are left alone. The pages see only the standard picture-in-picture events.
- **Tests.** `aerie_auto_pip_settings_browsertest.cc` loads Settings: the site settings list the category, its page shows the "allowed" option selected by default, and the options turn the content setting off and on. `aerie_auto_pip_browsertest.cc`: the switch and the browser's entry are on by default, a playing video enters when the user switches away, it does not enter with the switch off or for a blocked site (each test then turns it on again and sees the entry, so the wait is long enough), it does not enter while the tab stays in front, and a page that asks for it without a click is refused.

## Recent tabs, as built (#269)

Ctrl+Tab goes to the tab used before, and shows the recent tabs as cards while Ctrl is held, as Arc does.

- **Keys.** Ctrl+Tab opens the overlay with the previous tab (the second card) selected. While Ctrl is held, Tab steps to the next card and Ctrl+Shift+Tab to the one before, both wrapping round. Ctrl+Shift+Tab as the first press selects the least recent card shown. Releasing Ctrl switches to the selected tab. Esc closes the overlay and stays on the tab. Leaving the window with Ctrl held cancels. A window with one tab shows nothing. Ctrl+PageDown and Ctrl+PageUp are not taken: they go along the tab order, as in Chromium.
- **The order.** `aerie_sidebar::RecentTabs` (`components/aerie_sidebar/aerie_sidebar_recent_tabs.h`) keeps the tabs most recent first: an activation moves a tab to the front, a closed tab drops out, a new tab opened in the background goes last, and a restored window starts in strip order with the active tab in front. `RecentTabSession` is the open overlay: a snapshot of the first cards, so the order does not shift under the user's eyes, and the selected card.
- **Scope.** The tabs of the window. This stands in for "the current Workspace" until Workspaces exist (M5); when they do, the view hands the model only the tabs of the open Workspace.
- **Cards.** Every tab of the window is in the switcher, but the overlay shows at most `size-switcher-max-cards` (5) cards at a time, fewer in a narrow window. Stepping past the last card shown slides the shown cards along the selection, so the selected card is always in view, and releasing Ctrl switches to it. The screen reader is told "N of M" over all the tabs. A card is `size-switcher-card-width` (176 px) wide with a snapshot area `size-switcher-snapshot-height` (104 px) high, then the favicon, the title (the title the sidebar shows, so a name the user gave wins) and the site. With no snapshot the area shows the favicon large on the `row-hover` fill. The selected card has the `row-selected` fill and the Workspace accent ring (`size-focus-ring-width`). The overlay is a floating card with the `shadow-peek` shadow, centred over the window. It is a popup window that never takes focus, so the page keeps its focus.
- **Snapshots.** They are the thumbnails that Chromium keeps for the tab hover cards (`ThumbnailTabHelper`), in memory only; Aerie takes none of its own and writes none. Only a tab that already has one gets one on its card. A tab of an incognito window never gets one, neither asked for nor shown. `aerie_sidebar::IsPrivateTab` (`aerie_sidebar_tab_snapshot.h`) is the one gate, shared with the tab preview card (#270), and it is where a Private Workspace (#259) is added when it exists.
- **Settings.** "Ctrl+Tab cycles recent tabs" in the Sidebar section, on by default (`aerie.sidebar.recent_tab_switcher`, patch 0057). It is read at each Ctrl+Tab, so a change applies at once. Off gives Chromium's Ctrl+Tab, along the tab order.
- **Motion.** The command bar's: the overlay fades in on `fast` and `decelerate` while it scales from `motion-scale-cmdbar-enter` (0.98) to 1, and fades out on `xfast` and `accelerate`. Under reduced motion (the OS flag or the in-app setting) it is opacity only, 90 ms.
- **Screen reader.** The overlay is a list box named "Recent tabs" and each card an option named "title, site" with its selected state. The page keeps the focus, so each change of the selected card is announced politely through the sidebar's view: "Charlie, charlie.test, 2 of 4".
- **Esc.** While the overlay is open, Esc only closes it: a handler on the window takes Esc, and its release, before the page or the address field see them (aura builds; where there is no aura, the key is only observed, and the page sees it as well). The mouse does not pick a card: the overlay takes no pointer events.
- **Colours.** The overlay is a popover like the command bar: `surface-popover`, `text`, `text-muted`, and the Workspace accent for the selection ring (the popover text where the accent is under 3:1 on the popover surface). They are `SidebarPalette::popover_*`, and a unit test holds their contrast over every theme, mode and Workspace preset: 4.5:1 for text (7:1 in High contrast), 3:1 for the ring. A tab with no favicon of its own shows a globe in the popover text colour, not Chromium's grey default.
- **Tests.** `aerie_sidebar_recent_tabs_unittest.cc` (the order and the session) and `aerie_sidebar_recent_tabs_uitest.cc` (hold, step, step back, release, cancel, the setting, snapshots and incognito, and the screen reader names).

## Tab preview card, as built (#270)

Resting the pointer on a tab in the sidebar shows a card beside the row, as Arc does: the title, the host, the full URL on a line of its own, and a snapshot of the page when the tab has one. The card is the preview of a tab; it does not replace the tooltip of a close button or a mark, which stay.

- **When.** After `tooltip-delay` (400 ms) of the pointer on a row, and not if the pointer leaves first. While a card is up, or within that delay after one went, the next row shows its card at once, so that a sweep down the list does not stop at each row. A press on the row, leaving it, and losing focus close the card with no motion; after a press it stays away until the pointer comes back. A row with keyboard focus shows it at once, with no delay. Only the keyboard's focus does: an arrow key or Tab onto the row. Focus that code sets (focus restored after a change, a click) shows no card. Esc closes the card while the row has focus, and the key goes no further; with no card up, Esc does what it did (clear a selection, stop loading). That is the way to dismiss the card with no move of the pointer or the focus (WCAG 1.4.13). A press anywhere in the window, including on the mute mark or the close button of the row, closes it before the press is handled. The card is for tab rows and Favorites tiles, not for folders. The row's own tooltip for a title cut off by the row is gone: the card shows the whole title.
- **Where.** `aerie_sidebar::PlaceHoverCard` (`components/aerie_sidebar/aerie_sidebar_hover_card.h`): beside the row on the page side of the sidebar, so the right of the row for a sidebar on the left and the left for a sidebar on the right. The side is read from where the row lies in the window on screen (`HoverCardPrefersRight`), not from the side setting, so a mirrored (right-to-left) UI, which puts the sidebar on the right, gets the card on the left. The parts of the card are laid out from the leading edge and mirrored, and its labels align to the head, `space-8` from it and level with its top. It is moved up or down to stay inside the display's work area (a bottom row moves it up). If its side has no room it goes to the other side. It never covers the row; where neither side has room it stays on screen first. It is a popup window that never takes focus and takes no pointer events, so the pointer is never over it.
- **What.** `size-hover-card-width` (264 px) wide, `space-12` of padding. The snapshot is `size-hover-card-snapshot-height` (148 px) high, with `radius-sm` corners, cropped to fill; with no snapshot there is no area and the card is only text. Under it the favicon and the title (one line), then the host (muted, without a leading `www.`; a file or an internal page shows its scheme), then the full URL (muted, up to three lines, cut with an ellipsis). A tab with no title yet shows its host as the title. While the card is open, a new title or address of the tab reaches the card and the row's description. A tab with no URL has no URL line. The card is the popover look of the recent tabs overlay: `surface-popover`, `text`, `text-muted` (`SidebarPalette::popover_*`, via `PopoverPaletteOf`) and the `shadow-peek` shadow, so its contrast is the one the palette unit test holds for every theme, mode and Workspace preset (4.5:1 for text, 7:1 in High contrast).
- **Snapshots.** The same path as the recent tabs overlay (`aerie_sidebar_tab_snapshot.h`): the thumbnail that Chromium keeps for its tab hover cards, in memory only. Aerie takes none of its own, writes none, and asks only for a tab that already has one. `aerie_sidebar::IsPrivateTab` is the one gate for both cards: an incognito tab never has a snapshot asked for or shown, and a Private Workspace (#259) is added on that one line when it exists. The text of the card shows for a private tab as it does for any other.
- **Settings.** "Show page previews on tab cards" in the Sidebar section, on by default (`aerie.sidebar.hover_card_snapshots`, patch 0058). Off keeps the text and shows no snapshot. It is read each time a card opens.
- **Motion.** The popover's: the card drops `space-4` while it fades in on `fast` and `decelerate`; under reduced motion (the OS flag or the in-app setting) it only fades, in 90 ms. It closes with no motion.
- **Screen reader.** The card is not a stop. While it is up, the row's accessible description is "host, full URL", for example "example.com, https://example.com/a/b". The row's name is already the title. The description goes when the card does. Keyboard users get the card, and with it the description, by moving focus to a row.
- **Tests.** `aerie_sidebar_hover_card_unittest.cc` (the placement rectangle and the text) and `aerie_sidebar_hover_card_uitest.cc` (the delay, leaving before it, the placement for the top and bottom rows and a sidebar on the right, programmatic focus showing nothing, real arrow and Esc keys with the description, a press on the row and on its close button, a new title while open, snapshots, the Settings switch and incognito). Two of the keys are real key events. A closing card is destroyed by a task of its own, not inside the key or mouse event that closed it: with the window closed inside the event, the X11 key sender of the tests waited for an event that never came.

## Many Workspaces, as built (#349)

**Tab Model.** The model holds the Workspaces in the user's order: `workspaces()`, `AddWorkspace`, `UpdateWorkspace(id, mutate)`, `MoveWorkspace`, `RemoveWorkspace(id)`. The home Workspace (`home_workspace()`, `home_workspace_id()`) is the first one a profile had; it never moves out of being home and it is never removed. The model refuses a tenth Workspace (`kMaxWorkspaces`, 9) and cuts a name to 24 characters (`kMaxWorkspaceNameLength`, Unicode code points), whatever the UI does. Each window has an active Workspace, `active_workspace_id(window)` (the home Workspace until the window switches); `SetActiveWorkspace` tells observers through `OnActiveWorkspaceChanged`. The active Workspace is kept in memory only, so a new window, and every window after a restart, starts on the home Workspace. Each Workspace has its own Favorites (12), Pinned and Today; every walk of a section (`BuildVisibleRows`, `SectionTabIds`, `OrderedChildren` and the rest) takes the Workspace id, and an item-based edit stays in the item's Workspace.

**Saved state.** `state.json` is version 2: the one `workspace` record of version 1 became the `workspaces` list plus `home_workspace`. The migration step keeps the record as the first and home Workspace and cuts a longer name to the cap. A list that is empty, has more than 9 records, a name over 24 characters, an id used twice, or a home that is not in it is corrupt: the file goes to `state.json.bad` and the model starts fresh. Every Workspace of the model is in the `aerie.workspaces.list` pref (ADR 0006, constraint 7): adding one lists it, and the service lists them all again after each read.

**Switcher.** `AerieWorkspaceSwitcher`, a row just above the bottom bar (the bottom bar itself holds the Archive button and the toolbar's buttons, and nine icons do not fit beside them at the narrowest width). One disc per Workspace in its accent with its initial (`size-workspace-icon`), a ring on the selected one (`size-workspace-icon-ring-width`, `size-workspace-icon-ring-gap`), `radiogroup` "Workspaces" with `radio` icons. The icons are one views focus group, as `views::RadioButton`s are: Tab and Shift+Tab stop only on the selected icon, and the focus manager moves the focus between the icons with the arrow keys (Left and Up go back, Right and Down go on, and they wrap) without a switch. In the rail `UpdateRail` turns it into a column (`AerieWorkspaceSwitcher::SetVertical`) and gives it the rail's focus-ring margin like the other children. The shortcuts are one map, `aerie_workspace_keys` (in `aerie_workspace_switcher.h`): the window registers `All()`, the sidebar answers with `Target()`, and each icon's tooltip names `ForNumber()`. "New workspace" follows; until the editor lands it makes "Workspace N" in the next preset (`PickNewWorkspaceDefaults`, next to `WorkspaceSwitcherModel`) and switches there. N is the count after the add, or the next number after it that no Workspace's name holds, and the preset is the one at the count or the next one no Workspace has, so after a Workspace in the middle is removed neither a name nor a preset in use repeats. Every new Workspace, the home one of a fresh profile included, gets its icon, theme and mode from `NewWorkspace`. At 9 Workspaces the button is turned off (its icon at `opacity-disabled`) and its tooltip says why. With one Workspace the icons are hidden, and the tab menus have no "Move to workspace" (#351, below).

**Switching.** A click, Ctrl+Shift+1 to 9 and Ctrl+Shift+[ and ] (registered with the window's focus manager, like Ctrl+Tab, so they work wherever the focus is and while the sidebar is hidden) call `TabModelService::SwitchWorkspace`: the window's lists show the Workspace and the tab of it that the window used last is selected, or a New Tab page opens in its partition when it has none. The ends do not wrap. Mouse back and forward and Alt+Left and Alt+Right are not bound to anything new. Only these, and an archive restore, change the window's Workspace: selecting a tab never does (maintainer, 2026-12-09). Tab cycling stays inside the Workspace the window shows: Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+PageDown and Ctrl+PageUp go round its tabs in the strip order and step over the tabs of other Workspaces (`AerieSidebarView::OnTabCycleKey`: Ctrl+PageDown and Ctrl+PageUp are registered at the high priority with the Workspace keys, and Ctrl+Tab and Ctrl+Shift+Tab come through the recent tabs switcher, which holds their high priority and hands them on when it is turned off or has fewer than two tabs to show; with every tab of the window in the shown Workspace, Chromium's command runs as before), and the recent tabs switcher's cards are the shown Workspace's tabs only. The tab list shows only that Workspace's rows, so a click cannot leave it either. A restored archived tab is made in its own Workspace: the archiver switches the window there first. An archived tab whose Workspace is gone opens with its address in the window's current Workspace, and its record moves there (ADR 0006 rule 4, amended 2026-12-09: the blank rule is for session restore only). An Incognito window has no Workspaces (ADR 0006, constraint 9): its sidebar shows no switcher and registers none of these keys, so Ctrl+Shift+[ and ] and the rest reach the page or Chromium as in any window; every such check goes through `TabModelService::ForWorkspaceWindow`. Removing a Workspace (`TabModelService::RemoveWorkspace`) moves every window that shows it to its neighbour, then calls `EraseWorkspaceData`, which closes its tabs and erases its records, partition, history and grants and unlists it.

**Slide.** The pane (Favorites, Pinned, the New Tab row and Today) and the host that clips it have layers of their own. At a switch the pane's layer is handed over with its pixels (`ui::LayerOwner::RecreateLayer`), the lists change under a fresh layer, and the two layers move one pane width on `workspace-switch` and `spring-settle` (`aerie_sidebar::WorkspaceSwitchMotion`). Nothing else animates: rows do not play their open motion during the switch. Under reduced motion the two layers crossfade over 140 ms and nothing moves. A child of the pane that has a layer of its own (a row in the middle of its own motion) is not in the outgoing copy. The frame tint follows the window's active Workspace at once, under the whole-chrome crossfade of #351 (below).

**Startup.** Only visible tabs are loaded by session restore (`SessionRestoreDelegate::RestoreTabs` hands only the visible ones to the loader) and Pinned and Favorites tabs of every Workspace are made with `kDeferUntilActivation`, so the tabs of a Workspace the window does not show load nothing at startup. The Bench `perf` check proves it with `startup_workspaces_ms` (#351): three Workspaces and 100 tabs restored, and a failure when a restart loads a tab of a Workspace the window does not show (`docs/bench.md`). The browser test `InactiveWorkspaceTabsAreNotLoadedAtStartup` has three Workspaces too.

**Shortcuts on macOS.** Not built: the map waits for #132.

## Moving tabs, each Workspace's look and the badge, as built (#351)

**Move to workspace.** The menu of a Today tab, and the menu of a selection of Today tabs (#265), have "Move to workspace", a list of every other Workspace by name in the user's order (`aerie_sidebar::MoveToWorkspaceTargets`). With one Workspace the item is not there; an Incognito window has none. A Pinned tab and a Favorite have no such item: a move lands in Today, and the Tab Model's `WorkspaceTabs::MoveToWorkspace` refuses them (decided: unpin first). A row of a smart folder has no item either; the real row has it. Choosing a Workspace calls `TabModelService::MoveTabsToWorkspace`: each tab, in the order of the list, becomes a new tab made in the target's storage partition with the address it shows, placed at the end of the target's Today (after its folders, `LastPosition`), and then the old tab closes (ADR 0006, constraint 2: no re-parenting, the page keeps nothing). The window does not switch. When the selected tab is one that leaves, the window first selects the tab of its Workspace it used last, or opens a New Tab page there, so it never selects a tab of another Workspace. A screen reader hears "Moved to Work". A tab that has not committed a page yet does not move.

**Each Workspace's look.** A window is drawn in the look of the Workspace it shows: its theme and mode, when they are not `default`, beat the global choice (`appearance::ReadLookChoice`, then `ResolveEffectiveLook`); its colour is the tint and the accent and never picks light or dark. A Workspace with a mode of its own also pins the window's colour mode (`Widget::SetColorModeOverride`, `tokens::WindowColorModeOverride`), so Chromium's menus, bubbles and dialogs of that window are light or dark with it; with `default` the browser's colour scheme carries the global mode as before. The Theme of Chromium's own surfaces is still one per process (see "Limit" in "Theme and mode as built"): two windows that show Workspaces of different themes give the mixer the theme of the one that changed last.

**Crossfade of a switch.** The Tab Model tells observers before a window switches (`OnActiveWorkspaceWillChange`). When the incoming Workspace's look or colour differs from the one drawn, `LookCrossfade` keeps the window's layers then, before the sidebar and the frame change, as the top child of the window's fresh layer (as a sibling a restack of the window would hide it), and fades them from 1 to 0 over `motion-duration-xslow` on `motion-easing-standard`, opacity only. The pane slide runs underneath. Under reduced motion a switch still fades, over the reduced value of `motion-duration-xslow`, while a change from Settings stays instant. Two Workspaces with the same look and colour switch with no fade.

**Workspace badge.** `AerieWorkspaceBadge`: the switcher's icon at `size-icon`, a disc in the Workspace's accent (drawn in that Workspace's own look) with its first letter at the caption size in the on-accent colour. It is on the Recent tabs cards (#269), at the end of the title line, and on the Archive panel rows (#183), before the Workspace's name. Nowhere in the sidebar's own lists. With one Workspace nothing mixes, so no list has a badge. Its tooltip and accessible name are "In Work"; on an Archive row the row's own name already says the Workspace, so the badge is not read twice. Recent tabs lists only the shown Workspace's tabs since #349, so every card there has the same badge.

**Tests.** Unit: `AerieAppearanceInputsTest` and `AerieEffectiveLookTest` (the per-Workspace look and the pinned mode), `AerieMoveToWorkspaceTest` (the list). Browser: `AerieLookWorkspaceBrowserTest` (two looks, the two-layer fade over `xslow`, no fade between equal looks), `AerieSidebarWorkspacesBrowserTest` (the item hidden with one Workspace, a move through a tab's menu and through a selection's, the badge). Interactive UI: `AerieLookReducedMotionUiTest.AWorkspaceSwitchFadesOverTheReducedXslow` and `AerieLookFullMotionUiTest`.
