# Crash reports

Issue #262. A crash report is kept on the device, never uploaded, and the user can see and delete it.

## What the browser does

- The crash handler (`aerie_crashpad_handler`) starts without an upload address (`crash/0001`). The
  database's upload switch is only ever set to off, and a request to upload one report is a no-op
  (`crash/0002`). The reporting mode is always Disabled; no pref turns it on.
- A crash leaves `<config>/Crash Reports/pending/<id>.dmp`. Files are mode 0600 and folders 0700; the
  list step tightens a file that is looser.
- Helium deleted pending reports at startup. Aerie keeps them and prunes to the newest 20 at startup and
  whenever Settings lists them (`CrashReportStore::Prune`). The startup prune logs one line with how
  many dumps it deleted and how many are left, as an error when more than 20 are left.
- A `.dmp` file in `pending/` or `completed/` that Crashpad's database does not list (for example one
  with a lock that a crashed handler left behind) cannot be listed, so Prune and Delete all delete it
  whatever the cap (issue #283). A link is removed as a link and its target is never opened or
  deleted. Prune leaves one whose lock was taken in the last minute, because the handler may still be
  finishing it, and the count skips it too; Delete all deletes it. Right before each such delete
  the database is asked again, so a report it has listed since stays. So the count, the list and the
  delete agree on which dumps exist.

## Settings > Crash reports

`chrome://settings/crashReports`. Each row shows the time, the process type (browser, renderer, GPU,
utility) and the version. Buttons: Delete (per row), Delete all, Open folder. Nothing is sent.

The handler (`AerieCrashReportsHandler`) has four messages: `aerieCrashReports.list`, `.delete(id)`,
`.deleteAll`, `.openFolder`. None takes a path; an id must be a UUID of a report in the database. The
answer holds the id, the time, the process type, the version and the limit, never a path or any content
of a dump. Process type and version are read from the dump with bounds checks on every offset
(`dump_facts.cc`); only plain tokens are accepted, so page text cannot reach the page.

## Tests

- `components/aerie_crash_reports` unit tests: dump facts, listing, delete, prune, modes.
- `aerie_browser_tests`: handler messages; upload URL empty; no pref or caller turns uploads on.
- Bench `zero_traffic` crash step: see [bench.md](bench.md).
- Source gates (`check_crash_reporting`) pin the patched code.

## Forcing a crash

No dedicated debug URL exists. Chromium's own `chrome://crash` (renderer) and
`chrome://inducebrowsercrashforrealz` (browser) force a crash, and the Bench uses DevTools
`Browser.crash`. `AerieCrashOnDeviceBrowserTest` navigates a tab to `chrome://crash` in the browser
test binary (Crashpad runs there, with `--enable-crash-reporter-for-testing`) and checks that a dump
appears in the crash database with mode 0600 and nothing is added to `completed/`.

## Limits of the cap

The cap of 20 holds at startup (`PruneReportsInBackground`) and on every list in Settings. There is
no hook for a crash during a session, so a session can briefly hold more than 20.
