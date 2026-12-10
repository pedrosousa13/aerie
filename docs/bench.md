# The Aerie Bench

The Bench launches a built browser with a throwaway profile, drives it over the
DevTools Protocol, serves local fixture pages, and records every network
request the browser makes, page requests and browser-initiated ones alike. It
writes machine-readable JSON and a human summary. It is the test seam that the
zero-Google-traffic proof, the hardening checks, the CI gate and the
performance metrics build on.

Python 3.11+, standard library only. No Playwright, no Node, and no network except the one-time download of the pinned benchmark copies (`--download-benchmarks`), the download of the pinned adblock host list (`adblock_score`, see "The `adblock_score` check") and the opt-in live run `--adblock-online`; the other checks use none.

## Run it

```sh
./aerie bench                                   # the browser ./aerie build produced; smoke check
./aerie bench --binary /path/to/chrome          # any Chromium-family binary
./aerie bench --binary /path/to/chrome --check smoke --check browser_requests
./aerie bench --check zero_traffic              # zero Google/Helium traffic (about 6 minutes)
./aerie bench --check zero_traffic --baseline /path/to/unmodified/helium   # and prove it fails there
./aerie bench --scenario tools/aerie_bench/scenarios/click-through.json
python3 -m aerie_bench --binary /path/to/chrome # same thing without ./aerie
```

Exit code: `0` all checks passed, `1` a check failed or errored, `2` the
harness itself failed (bad binary, bad scenario, unknown check).

Options:

| Flag | Meaning |
| --- | --- |
| `--binary PATH` | Browser to test. Default for `./aerie bench`: the Helium/Aerie binary in the build root. Required for `python3 -m aerie_bench`. |
| `--check NAME` | Run this check; repeat for several. Default: `smoke`. |
| `--scenario FILE` | JSON scenario (see below). `--check` overrides its `checks` list. |
| `--headed` | Show the window. Default is `--headless=new`. |
| `--no-sandbox` | Pass `--no-sandbox`. Containers only; recorded in the results. See "Sandbox" below. |
| `--out DIR` | Results directory. Default `<build root>/bench/<UTC timestamp>/`. |
| `--timeout SEC` | Timeout for each CDP command (default 30). |
| `--services MODE` | `browser_requests`: `require`, `optional`, `skip` or `auto` (default). `skip` does not run the probe (use it for Aerie builds). `auto` skips the probe when no `--binary` is given (the default build is Aerie, which makes no requests of its own; decided by the absence of `--binary`, never by name or version), and for an explicit `--binary` requires the seeded services call if it identifies as Helium/Aerie by file name or `--version`, and is optional for other binaries. `--services require` forces it everywhere. |
| `--services-wait SEC` | `browser_requests`: longest wait for the first browser-level request (default 20). It stops early once the condition is met. |
| `--zero-traffic-idle SEC` | `zero_traffic`: length of the idle phase (default 300, the issue's 5 minutes). |
| `--zero-traffic-settle SEC` | `zero_traffic`: quiet time after the first page, the first-launch phase (default 60). |
| `--zero-traffic-strict` | `zero_traffic`: also fail on blocked attempts to `.qjz9zk` dummy hosts and `trk:` URLs, and on attempts the request policy refused. |
| `--widevine-online SEC` | `widevine_opt_in`: also wait up to SEC in an opted-in browser for Widevine to download and become available. It needs a network that reaches Google, so it is off (0) by default. |
| `--adblock-baseline FILE` | `adblock_score`: compare with a stored score, the `adblock_score.json` that an earlier run wrote. Fails when the score dropped by more than 2 points or when a host that the baseline blocked now gets through. A file that cannot be read is an error. Without the flag the check passes and records the score. |
| `--adblock-online SEC` | `adblock_score`: also load the live `https://adblock.turtlecute.org` in a second browser, wait up to SEC seconds for its test to finish and record its score. Informational: it never fails the run. It needs the network, so it is off (0) by default. |
| `--adblock-update-pin [COMMIT]` | Move the pin of the `adblock_score` host list: download the list at COMMIT (default: the newest commit that changed it), check that it parses, write `tools/aerie_bench/adblock_hosts.lock.json`, cache the file and exit. Needs the network. Review the diff of the lock and commit it, as for a filter-list bump. |
| `--workspaces-enforce` | `workspace_isolation`: judge every probe for real. This is the default since issue #348, and the flag does nothing more; it stays so old command lines work. See "Workspace isolation" below. |
| `--baseline PATH` | `zero_traffic`: also run the check on this browser (an unmodified Helium build, or any browser that talks to Google) and require it to fail. If it passes, the check is vacuous and the command exits 1. |
| `--perf-baseline FILE` | `perf`: compare with this perf document (`main.json` of a `--perf-record` directory) and fail when a metric regressed past its threshold. A file that does not exist fails the run, unless `--perf-first-run` is given. |
| `--perf-first-run` | `perf`: with `--perf-baseline`, pass when that file does not exist yet. For the very first run, before any main build was recorded. It does not excuse an unreadable baseline or a regression. |
| `--sidebar-frames-baseline FILE` | `sidebar_frames`: compare with this document (`sidebar-frames-main.json` of a `--sidebar-frames-record` directory) and fail when an animation got worse past its threshold. A file that does not exist fails the run, unless `--sidebar-frames-first-run` is given. |
| `--sidebar-frames-first-run` | `sidebar_frames`: with `--sidebar-frames-baseline`, pass when that file does not exist yet. It does not excuse an unreadable baseline or a regression. |
| `--sidebar-frames-record DIR` | `sidebar_frames`: after a passing run, append `sidebar_frames.json` to `DIR/sidebar-frames-history.jsonl` and make it `DIR/sidebar-frames-main.json`. Use it by hand on builds of main only; no automation passes it yet. |
| `--sidebar-frames-repeats N` | `sidebar_frames`: how many times each animation runs (default 5, at least 2). |
| `--download-benchmarks` | Download the pinned Speedometer and JetStream copies into the build root, check their sha256 and unpack them (see "Pinned benchmark copies"). Needs the network; a copy that is already there is not downloaded again. |
| `--perf-record DIR` | `perf`: after a passing run, append `perf.json` to `DIR/history.jsonl` and make it `DIR/main.json`. Use it on builds of main only. |
| `--perf-commit SHA` | `perf`: with `--perf-record`, the source commit the browser was built from; stored as `commit` in `main.json` and `history.jsonl`. Default: HEAD of the checkout the Bench runs from (12 characters), with a warning when `--binary` is given, because that browser may not come from HEAD. |
| `--perf-compare-binary PATH` | `perf`: run the same suite on this browser (Helium, stock Chromium) and write `perf-comparison.md`, both side by side. |
| `--perf-compare-name NAME` | `perf`: how that browser is named in the report (default `Helium`). |
| `--perf-skip-benchmarks` | `perf`: do not run Speedometer and JetStream. Their metrics are listed under `skipped` in `perf.json`. Without this flag a benchmark that cannot be measured fails the check. |
| `--perf-settle SEC` | `perf`: wait after the ad-heavy pages before reading memory (default 3). |
| `--flag FLAG` | Extra browser flag; repeat for several. |
| `--build-root DIR` | Build root (env `AERIE_BUILD_ROOT`, default `/mnt/linux2/aerie-build`). `./aerie bench` only for the flag; `python3 -m aerie_bench` takes it too. |
| `--lock-timeout SEC` | `./aerie bench` only. How long to wait for the build-tree lock (default: wait; `0` fails at once). See [ci.md](ci.md). |

## Your own CDP script (or a screenshot)

For an ad hoc script, use the Bench's launcher. Do not start the browser with your own
`subprocess` call and `--remote-debugging-pipe`: the pipe needs the browser's fds 3 and 4 wired
exactly, and `launcher.spawn` does that.

One-liner, a screenshot of a local page (works under `./aerie locked`). It needs a local server; start one first
in the directory you want to show:

```sh
python3 -m http.server 8000 --bind 127.0.0.1 &
./aerie locked -- python3 tools/aerie_bench/shot.py --binary "$(./aerie info | awk '/^binary/{print $2}')" http://127.0.0.1:8000/ --out /tmp/page.png
```

It uses a throwaway profile, and prints the PNG path and size. `--headed` shows the window,
`--no-sandbox` is for containers.

For other CDP work, copy `tools/aerie_bench/shot.py`: `launcher.spawn(launcher.build_argv(...), env=browser_env(os.environ, profile))`
returns a `BrowserProcess` whose `.client.send(method, params, session_id=...)` speaks CDP, and
`.shutdown()` stops the browser.

Always start the browser through `launcher.spawn`. It wires the browser's fds 3 and 4; a hand-made
`--remote-debugging-pipe` launch fails with "Remote debugging pipe fds not open" (issue #97).

## What a run does

1. Starts the fixture server on `127.0.0.1`, ephemeral port. It serves
   `tools/aerie_bench/fixtures/` only and logs every request it gets.
2. Creates a fresh `0700` profile under `<build root>/bench-tmp/`.
3. Starts the browser with `--remote-debugging-pipe` (no TCP debug port),
   `--log-net-log` (NetLog), `--no-first-run`, `--password-store=basic`,
   `--no-proxy-server` and `--host-resolver-rules` (see below). Every host
   except loopback fails to resolve. The attempt still appears in the NetLog,
   so external traffic is recorded and refused rather than needed.
4. Runs the checks against the live page.
5. Sends `Browser.close`, waits for the process (terminate, then kill, if it
   hangs), and parses the NetLog.
6. Runs each check's after-exit step, deletes the profile, writes the results.

The resolver rules are `launcher.RESOLVER_RULES`: `*.bench.test` maps to the
loopback fixture server, `localhost`, `*.localhost`, `127.0.0.1`, `127.0.0.2`
and `::1` stay resolvable, everything else is `~NOTFOUND`. `*.localhost` names
are separate sites that HTTPS-only mode does not touch. `*.bench.test` names
are separate sites that HTTPS-only mode does upgrade, which is what the
hardening checks need to prove it is on. The NetLog parser counts both as
loopback, not external.

The browser gets an allowlisted environment (`PATH`, `LANG`, `LC_*`, `TZ`,
`DISPLAY`, `WAYLAND_DISPLAY`, `XAUTHORITY`, `XDG_RUNTIME_DIR` and similar), with
`HOME`, `XDG_*_HOME` and `TMPDIR` inside the throwaway profile. Tokens from
the calling shell do not reach it. On timeout the whole process group is
terminated, then killed, under one shared deadline.

The Bench never passes `--disable-background-networking`,
`--disable-component-update` or `--disable-sync`: they would hide the traffic
the later checks must audit.

## Results

Under `<build root>/bench/<UTC timestamp>/` (mode `0700`):

| File | Content |
| --- | --- |
| `results.json` | Schema 1. Binary and version, flags, per-check status and detail, `network.requests` (every URL request from the NetLog: url, method, initiator, host, `external`, `net_error`), `network.fixture_requests`, `network.external_requests`, exit info, `profile.deleted`, overall `status`. |
| `summary.txt` | The same, for people. Also printed by the command. |
| `netlog.json` | Raw Chromium NetLog. Can hold request headers; do not upload it as a CI artifact without review. |
| `smoke.png`, other `*.png` | Screenshots. |
| `browser-stderr.log` | The browser's stderr; first place to look when launch fails. |
| `adblock_score.json` | `adblock_score` only: the score, per category and per host, in the format `--adblock-baseline` reads. |

### results.json, schema 1

| Field | Type | Meaning |
| --- | --- | --- |
| `schema` | int | Always `1`. Bumped on any breaking change. |
| `scenario` | string | Scenario name (`default` without `--scenario`). |
| `binary.path`, `binary.version` | string, string or null | Browser tested and its `--version` output. |
| `started`, `duration_s` | ISO 8601 UTC string, number | Start time and wall time. |
| `flags` | string[] | Browser command line after the binary (includes the profile path). |
| `headless`, `no_sandbox` | bool | Mode switches used. |
| `seeded_helium_services` | bool | Whether the profile prefs were seeded for the services probe. |
| `seeded_prefs_by` | string[] | Checks that seeded their own profile prefs through `profile_prefs` (for example `zero_traffic`). Added to schema 1 without a bump: existing readers ignore it. |
| `profile.path`, `profile.deleted` | string, bool | The throwaway profile and whether it is gone. |
| `checks[]` | object | `name`, `status` (`pass`/`fail`/`error`/`skip`, and `xfail`/`xpass` for a check written before its feature), `detail`, `duration_s`, `data` (check-specific object). |
| `network.netlog` | string or null | NetLog file name in the results directory. |
| `network.netlog_requests` | int | URL requests in the NetLog. |
| `network.requests[]` | object | Every NetLog URL request: `source_id`, `time`, `url`, `method`, `scheme`, `host`, `initiator` (null for browser-initiated), `net_error` (null or code), `external` (bool, non-loopback). |
| `network.external_requests[]` | object | The `external` subset of `network.requests`. |
| `network.fixture_requests[]` | object | What the fixture server saw: `time`, `method`, `path`, `host`, `status`, `user_agent`, `cookie`, `authorization`, `sec_purpose`, `purpose` (the last three are the request headers of that name, empty when absent). |
| `exit.clean`, `exit.code` | bool, int | `Browser.close` led to exit code 0 within the deadline; the exit code (negative: signal). |
| `status` | string | `pass` when every check is `pass`, `skip` or `xfail`, the profile is deleted and the browser exited; else `fail`. |
| `files` | string[] | Files written to the results directory. |

Results stay in the build root. Performance baselines are kept outside the repo; see "Performance metrics".

## Performance metrics

`./aerie bench --check perf` measures, and writes `perf.json` next to `results.json`
(schema 1: `label`, `binary`, `started`, `metrics`, `skipped`, `failed`). `metrics` maps a metric name to a
number; a run that measured everything has all six. `skipped` maps a metric that
`--perf-skip-benchmarks` turned off to the reason; `failed` maps a metric that could not be measured to the
reason. The same three maps are in the check's `data` in `results.json`.

| Metric | How it is measured |
| --- | --- |
| `memory_after_ad_pages_mb` | The browser loads the three pages in `fixtures/perf/` one after the other (each names real ad and tracker hosts and has local frames and a script that build page content), waits `--perf-settle` seconds, then the Bench sums `VmRSS` over the browser's process tree from `/proc`. Linux only. A browser that blocks the ad requests loads less, so this number follows the blocker. |
| `startup_cold_ms` | Median over 3 launches, each on an empty profile: from starting the process to the load event of the first fixture page. The operating system's file cache is not dropped, so "cold" means an empty profile and not an empty disk cache. |
| `startup_warm_ms` | Median over 3 launches of the same measurement on a profile that already ran once. |
| `startup_workspaces_ms` | Startup with Workspaces (issue #351). A browser started with `--aerie-test-workspaces=ws1,ws2` opens 100 tabs (`/index.html?ws-tab=N`) spread evenly over three Workspaces (the home one, `ws1` and `ws2`) through `chrome://workspace-test` and waits until every page has loaded, then closes, so the session holds them. Then it restarts 3 times on that profile with `--restore-last-session`: the median of the same measurement as the warm start, from the spawn to the load of the fixture page opened once every restored tab is in the browser (`Target.getTargets`; a page opened before could get a window of its own). After each restart `workspaceTest.list()` must show the 100 tabs, and no tab of `ws1` or `ws2` may have a renderer process: the window starts on the home Workspace, and the tabs of the Workspaces it does not show load nothing at startup. A missing tab or a loaded one fails the check and the metric is not recorded. It needs a test build (`chrome://workspace-test`); the browser of `--perf-compare-binary` has no Workspaces, so its run lists the metric under `skipped`. |
| `speedometer_score` | The score of Speedometer 3.1 (the "Score" metric, a mean over 10 iterations), run from the pinned local copy; see below. |
| `jetstream_score` | The overall score of JetStream 3 (the geometric mean of the workload scores, as the driver's own "Overall Score"), run from the pinned local copy. |

### Memory when a tab sleeps (manual run)

`memory_after_ad_pages_mb` does not put tabs to sleep, so it is not worse because of #179: the sleep controller is created lazily a few seconds after a window opens and owns one timer. To see memory drop when a tab sleeps, run a Bench-built browser with a profile, open the three fixture pages in background tabs, note the `VmRSS` sum of the process tree (`ps --ppid`/`/proc`, as the Bench does), choose "Sleep tab" in a row's context menu, wait `--perf-settle` seconds and sum again. The sum falls by about the renderer of the slept tab; the Today header shows the estimate (rounded to 10 MB) that the browser measured before it slept the tab. A scripted step is a follow-up.

### What fails the check

All six metrics are required. The check fails (status `fail`, exit code 1, nothing recorded as a baseline) when:

- a benchmark copy is missing from the build root, the benchmark page does not load, does not
  make progress for `stall_s` (180 s) or finish within `timeout_s` in `DRIVERS` (600 s for Speedometer, 900 s for JetStream), is not visible, or
  gives no positive number (a JetStream workload that errored, or a Speedometer run that stopped
  on an error). The detail line names the metric and the reason, and `failed` in `perf.json` holds it too;
- with `--perf-baseline`, any metric is worse than the baseline past its threshold (see "Thresholds"), or
  the baseline file does not exist and `--perf-first-run` was not given.

It errors (also not a pass) when memory cannot be read from `/proc` or the baseline file cannot be parsed.

The only way to skip a metric is `--perf-skip-benchmarks`. The two score metrics are then listed
under `skipped`, the check can still pass, and a comparison with a baseline that has them reports them
as `not_measured` instead of failing. Memory and startup cannot be skipped. The PR gate and the nightly never pass
the flag.

### Pinned benchmark copies

Speedometer and JetStream are not in this repository. `helium.lock` pins one archive of each
(`[bench.speedometer]`, `[bench.jetstream]`: URL, commit, sha256, licence), the way it pins Chromium's
tarballs. `./aerie bench --download-benchmarks` (or `PYTHONPATH=tools python3 -m aerie_bench.benchmarks fetch`)
downloads each archive once into `<build root>/downloads/`, refuses it unless its sha256 matches
(a mismatch renames the file `.rejected` and nothing is unpacked), then unpacks it into
`<build root>/bench-vendor/<name>/` through a temporary directory (links, absolute paths and `..` in the archive are
refused). The Bench fixture server serves that directory read-only under `/vendor/<name>/` and nothing outside it.
`./aerie prune` keeps the two archives. The build never reads them, and neither is shipped in the browser.
The Bench itself makes no request to the network; only the download step does, and the benchmark pages
load every file from the loopback fixture server (the real run for this change saw no external request in the NetLog).

| Benchmark | Pin | Upstream |
| --- | --- | --- |
| Speedometer 3.1 | commit `1386415be8fef2f6b6bbdbe1828872471c5d802a`, archive `speedometer-3.1-1386415be8fe.tar.gz`, sha256 `cfefa818d7789ed2f2b9f3f1bf608cc35e4e8241489eef47049296ce92791313` | github.com/WebKit/Speedometer, branch `release/3.1` (no release tags exist upstream) |
| JetStream 3 | commit `5fb9b4915f47792e6368d54d79ba3ba85e5600cc`, archive `jetstream-3-5fb9b4915f47.tar.gz`, sha256 `ddac483ff83374e8140b954e6bdf85b54e327f85b6effeb8beb8e91570e276b7` | github.com/WebKit/JetStream, `main` at that commit (no release tags exist upstream) |

The archive hash is of the archive GitHub generates for the commit. GitHub does not promise to
keep those bytes the same forever; if a download ever fails the hash, check that the commit is
unchanged, then re-pin (below). The commit id, not the hash, is what identifies the source.

**Licences.** Both repositories have a top-level `LICENSE` that is BSD-2-Clause in form (Speedometer:
Apple, Google, Mozilla and Microsoft; JetStream: Apple). Both bundle third-party workloads that carry their
own licence files; the ones found (`LICENSE*` and `license.md` files in the archives) are MIT, BSD and Apache-2.0. Aerie
copies none of it into the repository or the browser: the archives are downloaded for local measurement only.
This does not depend on any Helium patch, so it has no row in the Helium dependency ledger. To check a licence yourself, unpack the archive and read `LICENSE`.

**How each score is read** (`DRIVERS` in `tools/aerie_bench/benchmarks.py`; the expressions were run against the
pinned copies, headless, on `out/Default/aerie` of Helium 0.21.1.1, not against stubs only):

| Benchmark | Loads | Done when | Score |
| --- | --- | --- | --- |
| Speedometer | `index.html?startAutomatically` | `benchmarkClient._hasResults === true` | `benchmarkClient._metrics.Score.mean`; a run that stopped on an error has no `Score`, which fails. |
| JetStream | `index.html?startAutomatically=true` | `JetStream.isDone === true` | geometric mean of `JetStream.benchmarks[*].score`; null when `JetStream.errors` is not empty or a score is not positive, which fails. |

To move a pin: change `commit`, `url`, `archive`, `sha256` and, if the licence changed, `license` in `helium.lock`;
run `--download-benchmarks` on a clean build root; run `./aerie bench --check perf` once to see both scores; update the
table above. Scores of different pins are not comparable, so record a new baseline (below) after a move.

### Baseline and the PR gate

The baseline is the last recorded main build, a directory with `main.json` (the latest document)
and `history.jsonl` (every recorded build, one JSON object per line):

```sh
./aerie bench --download-benchmarks --check perf --perf-record /mnt/linux2/aerie-perf          # by hand, on a main build
./aerie bench --download-benchmarks --check perf --perf-baseline /mnt/linux2/aerie-perf/main.json   # fails on a regression
PYTHONPATH=tools python3 -m aerie_bench.perf compare perf.json /mnt/linux2/aerie-perf/main.json
```

The nightly (docs/ci.md) passes `--perf-record` when it runs the full Bench, and the PR gate has a
`perf` step with `--perf-baseline`. Both use `AERIE_PERF_DIR` (default `/mnt/linux2/aerie-perf`) and both
pass `--download-benchmarks`. A run that did not pass is never recorded.

**Recording the first `main.json`.** Until one exists, the gate's `perf` step fails with "no baseline at ..."; it
does not pass. Record one from a build of main, either by waiting for the first nightly that passes
the whole Bench or by running, on that build:

```sh
./aerie bench --download-benchmarks --check perf --perf-record /mnt/linux2/aerie-perf
```

That writes `main.json` and the first line of `history.jsonl`. To let one gate run through before that (for
example the PR that introduces the gate), set `AERIE_PERF_FIRST_RUN=1` in the gate's environment; the step then
passes `--perf-first-run`. Unset it again afterwards: with it set, a missing baseline passes quietly.

**Refreshing the baseline.** A baseline goes stale silently: the browser changes and so does the machine, and
nothing fails until a gate run happens to cross the limit (issue #243: `memory_after_ad_pages_mb` read 970.6 MB
in the baseline and 1100 to 1150 MB on every build, on every commit, since). Refresh it:

- when `perf` fails on an unmodified main build (check first that the failure is not a real regression, see below);
- after a Chromium or Helium bump (`./aerie bump`), a change of the benchmark pins or of the fixture pages in
  `fixtures/perf/`, or a new machine or a big change to the machine (kernel, RAM, other load);
- at least once a month, so a slow drift stays visible in `history.jsonl` and not in one failing gate.

Steps, on the checkout of main with its browser built (`./aerie build` leaves the tree at the commit you record):

```sh
git checkout main && git pull --ff-only
./aerie build
# 1. Get a steady state: repeat until two memory readings in a row are within 3% of each other.
#    Memory follows the machine state (a freshly booted machine reads about 100 MB low).
./aerie bench --check perf --perf-skip-benchmarks
./aerie bench --check perf --perf-skip-benchmarks
# 2. Record once, in the steady state. --perf-record stores the commit (HEAD of the checkout, or
#    --perf-commit SHA) as "commit" in main.json and in the line it appends to history.jsonl.
./aerie bench --download-benchmarks --check perf --perf-record "${AERIE_PERF_DIR:-/mnt/linux2/aerie-perf}"
# 3. Check the baseline against the same build: it must pass, and "commit" must be the commit you built.
./aerie bench --check perf --perf-baseline "${AERIE_PERF_DIR:-/mnt/linux2/aerie-perf}/main.json"
python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("commit"))' "${AERIE_PERF_DIR:-/mnt/linux2/aerie-perf}/main.json"
```

A baseline recorded while the machine is in its high-memory state is lenient by up to about 100 MB: the gate then
accepts a build that reads low on a fresh machine. That trade-off is accepted for now; a stricter rule (the median
of several full runs, or a fixed measurement environment) can replace the single steady-state run later.

Recording appends to `history.jsonl`, so the refresh is visible in `perf.py series`; to start the series again,
move the old directory aside first. A baseline without a `commit` key (recorded before #243) cannot be traced;
refresh it. To bisect a failing `perf`, build each commit, run `--perf-skip-benchmarks` at least three times and
compare medians: the same commit read 1044 MB on a freshly booted machine and 1140 MB an hour later (below).

**What moved `memory_after_ad_pages_mb` (issue #243).** The recorded 970.6 MB was a single low reading that no
build reproduces. Three runs each, on one machine, `--perf-skip-benchmarks`, median in MB:

| Build | Runs | Median |
| --- | --- | --- |
| `95cbaa8` (before #183 and #146) | 1139.4, 1143.6, 1122.2 | 1139.4 |
| `a4ef0ba` (#183, archive unused Today tabs) | 1155.7, 1134.7, 1154.6 | 1154.6 |
| `45e813c` (#146, tab title rename rules) | 1136.0, 1150.0, 1129.3 | 1136.0 |
| `f80fe43` (main, first, 54 minutes after boot) | 1023.9, 1044.5, 1047.0 | 1044.5 |
| `f80fe43` (main, again an hour later) | 1135.6, 1143.9, 1146.8 | 1143.9 |

No commit in the range adds memory: #183 is +15 MB, inside the run-to-run spread (about 30 MB), and #146 takes
it back. Earlier Bench runs in the build root read 1030 to 1080 MB from 9 to 13 November and 1100 to 1150 MB from
14 November on, with no change in the code that loads the pages; the machine state moves the number by 100 MB.
The growth is therefore machine drift, not a leak, and the old baseline was a low outlier. The fix is the
refresh above.

A change is a regression when it is worse than the baseline by more than the percentage and by
more than the absolute floor, so a large percentage of a tiny number is not one.

### Proving the gate trips

`tools/aerie_bench/testdata/memory-hog.patch` is a deliberately bad test patch: the browser process allocates and touches
768 MB at startup (`chrome/browser/chrome_browser_main_linux.cc`, a file no Helium or Aerie patch edits). It is not in
`patches/series`, and nothing applies it unless you ask. The unit tests prove the thresholds and the failing exit code
with a stubbed memory reading and that the patch applies to a copy of the real file; they cannot prove that the real
browser holds more memory. That takes a build:

```sh
# 1. a normal build of the commit under test; record its numbers as the baseline in a scratch directory
./aerie build
./aerie bench --download-benchmarks --check perf --perf-record /tmp/perf-trip        # writes /tmp/perf-trip/main.json
# 2. apply the test patch to the tree ./aerie build prepared (<build root>/src/helium-<version>), and rebuild
PYTHONPATH=tools python3 -m aerie_bench.testpatch apply /mnt/linux2/aerie-build/src/helium-0.21.1.1
grep -c aerie_bench_memory_hog /mnt/linux2/aerie-build/src/helium-0.21.1.1/chrome/browser/chrome_browser_main_linux.cc   # must print 2
./aerie build                                                   # no layer touches that file, so it should be kept; ninja rebuilds it
grep -c aerie_bench_memory_hog /mnt/linux2/aerie-build/src/helium-0.21.1.1/chrome/browser/chrome_browser_main_linux.cc   # still 2, or stop
# 3. the gate step's own command line against that baseline must exit 1 and name memory
./aerie bench --check perf --perf-baseline /tmp/perf-trip/main.json; echo "exit $?"
# 4. take the patch out and rebuild
PYTHONPATH=tools python3 -m aerie_bench.testpatch revert /mnt/linux2/aerie-build/src/helium-0.21.1.1
./aerie build
```

Expected at step 3: `REGRESSED    memory_after_ad_pages_mb: ... against ...` in the check detail, `perf` status `FAIL`, exit
code 1. A passing exit code there means the gate cannot trip: stop and investigate. `testpatch check TREE` tests the
patch without changing anything, and refuses the Aerie checkout. `./aerie build --clean` also removes the patch.
Use a scratch build root (`--build-root`) if the tree must stay untouched, and never leave the patched binary where the gate or the
maintainer's build uses it. If the second `grep` prints 0, the build undid the edit and the binary is not the patched one.

### Thresholds

These are `perf.METRICS` in `tools/aerie_bench/perf.py`; a test fails when this table and the code
differ. They were set from the expected noise between two runs of one build, not from measured
data on the reference machine. Tighten them once the history (below) shows how much a build varies.

<!-- perf-thresholds:start -->
| metric | better | fails when worse by more than | rationale |
| --- | --- | --- | --- |
| `memory_after_ad_pages_mb` | lower | 10% and 30 MB | Resident memory of the whole process tree after the ad-heavy fixture pages load and settle. Repeated runs of one build differ by a few percent; 10% and 30 MB is outside that and still catches a leak or a cache that grew. |
| `startup_cold_ms` | lower | 25% and 200 ms | Spawn to first page load on an empty profile. Disk and CPU load make it the noisiest metric, and a launch is a few seconds, so the margin is wide. |
| `startup_warm_ms` | lower | 25% and 150 ms | Spawn to first page load when the profile already ran once. Same noise as cold start. |
| `startup_workspaces_ms` | lower | 25% and 200 ms | Spawn to first page load when the browser restores three Workspaces with 100 tabs. The tabs of the Workspaces the window does not show must not load, so this stays near the warm start; a regression means restore does work for them. Same noise as the other startups, and the restore adds disk work. |
| `speedometer_score` | higher | 7% | Speedometer 3.1, run locally from the pinned copy in the build root. Scores move a few percent between runs. A run that cannot measure it fails. |
| `jetstream_score` | higher | 7% | JetStream 3, run locally from the pinned copy in the build root. Same noise as Speedometer. A run that cannot measure it fails. |
<!-- perf-thresholds:end -->

### Reports

```sh
PYTHONPATH=tools python3 -m aerie_bench.perf series /mnt/linux2/aerie-perf          # Markdown table across builds, with the change from the row above
PYTHONPATH=tools python3 -m aerie_bench.perf side-by-side aerie/perf.json helium/perf.json
./aerie bench --check perf --perf-compare-binary /path/to/helium         # runs both, writes perf-comparison.md
```

Comparison mode runs the whole suite on the second browser with no baseline and puts both in one
table. The other browser is a reference: its own failures, or a run that gives no metrics, do not fail Aerie's run (a note is printed and no comparison file is written). Stock Chromium
works the same way (`--perf-compare-name "Stock Chromium"`). Memory and startup are lower-is-better;
scores are higher-is-better.

## Sidebar frame times

`./aerie bench --check sidebar_frames` measures whether the native sidebar's motion reaches the screen at the display's
rate (issue #195). Arc-like motion only counts if it never drops a frame, so the Bench fails when it does. It writes
`sidebar_frames.json` (schema 1, the shape of `perf.json`: `metrics`, plus `animations` with every number, plus
`control`) and `sidebar_frames_traces.json` (the condensed traces, for looking at a failure; see "Privacy and limits
of the method"). A run takes about two minutes.

### What it does

1. Starts a private **Xvfb** (`-nolisten tcp`, `-auth` with a random cookie in a private 0600 file in a 0700 temporary directory that is removed afterwards, no window manager, 60 Hz; the helper waits at most 15 s for the display number) and a browser with a real window on it
   (`session.variant(headed=True, env=DISPLAY)`; the run's own browser stays headless). Without Xvfb or the X11 and
   Xtst libraries the check fails and says what is missing.
2. Seeds the profile's `Default/AerieTabModel/state.json` with one **auto-filing folder** in Today (collapsed, rule: the
   domain `folder.localhost`) and opens 15 tabs on `t<N>.folder.localhost`; the folder files them. The pages are
   `fixtures/sidebar_frames/tab.html`. Nothing leaves the machine: every name is on `*.localhost`, everything else
   fails to resolve (`launcher.RESOLVER_RULES`), and `zero_traffic` does not change.
3. Drives the sidebar with **real X events** through XTEST (`xinput.py`, `ctypes`, no `xdotool`): Ctrl+S to hide and
   show, a click on the folder row to expand and collapse (the row is found in the views tree through UI DevTools,
   `UiDevTools.screen_rect`), and a mouse drag on the resize edge (24 moves, one per vsync, 100 px out and back). It
   checks through UI DevTools, after each toggle, that it took effect (the sidebar region has a width or none, the folder
   has more rows or not) and fails the run with a clear error if an input was lost (the expanded folder of the control is not
   read, because the tree of 300 rows does not come back in time; the collapse after it is checked, which catches a lost
   expand too). The window of an animation starts at the first state-changing input event (key down, button press, the
   first move of a drag), reported by the input helper on the trace clock. It waits out the "Filed into..." toast, runs one of each untraced (the first run of a layer or a glyph cache is not
   what the user feels every time), and then runs each animation 5 times (`--sidebar-frames-repeats`), alternating
   (hide, show, hide, show, ...), with a CDP `Tracing` session around each group.
4. Repeats it in a second browser with `--force-prefers-reduced-motion` (the crossfades: `reduced_show`,
   `reduced_hide`, `reduced_folder_expand`, `reduced_folder_collapse`; there is no reduced form of dragging the edge).
5. Runs the **negative control** (below).

### What it records (observe) and what it decides (judge)

`checks/sidebar_frames.py` observes and decides nothing. `frames.py` reads a trace and judges, with unit tests on traces
recorded from real runs (`tools/aerie_bench/testdata/sidebar_frames/`, `tests/test_bench_frames.py`). The trace holds the
browser's compositor events and viz's display events, on the clock that Python's `time.monotonic` uses, so the check
knows when it pressed the key. From each animation's window (its start to its nominal end plus one vsync):

| Number | Meaning |
| --- | --- |
| `frame_time_ms` p50, p95, p99 | The pipeline time of the frames the compositor presented (the `PipelineReporter` async events: from the begin-frame to the frame on screen), nearest-rank percentiles over all repeats. |
| `interval_ms` p50, p95, p99 | The gaps between frames on screen (`STEP_DRAW_AND_SWAP` of `Graphics.Pipeline`). Informational: a vsync timer under Xvfb ticks 16.6 to 18 ms apart. |
| `missed_frames` | Vsyncs with no frame on screen: a gap of 1.5 vsyncs or more counts `round(gap / 16.67) - 1`, and a stall between the last frame and the animation's nominal end counts too. An animation that puts nothing on screen misses all of its frames. |
| `dropped_reports` | Frames the compositor itself reports as `STATE_DROPPED`. |
| `dropped_frames` | The larger of `missed_frames` and `dropped_reports` (a dropped frame also leaves a gap; adding them would count it twice). `dropped_per_run` has the count of each repeat. |
| `layout_frames`, `compositor_only` | Vsync slots, between the first and the last frame and not within 1.5 vsyncs of them, in which `View::LayoutImmediately` ran. `compositor_only` is true when there are none: only layers animated (docs/sidebar-design.md, "Motion", rule 2). The start and the end of a slide lay out once (the card snaps, the column leaves the layout); that is not a layout per frame. |

The nominal durations are the design tokens (`tests/test_bench_frames.py` compares them with
`prototypes/sidebar/tokens.json`): show 280 ms, hide 200, folder expand 200, folder collapse 180, drag 400; reduced
140, 140, 90, 90.

### Limits and thresholds

The acceptance limits are absolute, from the issue, at 60 Hz. Every animation is judged against them, in normal and in
reduced motion. `compositor_only` applies only where the design allows no layout per frame: show, hide and their
reduced forms. It does not apply to the folder, whose row height is the one allowed exception, nor to the drag, which
lays out for every pointer move by nature.

<!-- sidebar-frames-limits:start -->
| measure | limit | meaning |
| --- | --- | --- |
| `p95_frame_time_ms` | at most 16.7 ms | The 95th percentile of the time from a frame's begin-frame to the frame on screen. One vsync at 60 Hz is the budget: a frame that needs longer than that is on screen a vsync late. |
| `dropped_frames` | 0 | Vsyncs with no new frame while an animation runs, counted from gaps between frames on screen (1.5 vsyncs or more) and from the compositor's own `STATE_DROPPED` reports, whichever is larger. The issue allows none. |
| `compositor_only` | true where the design allows no layout per frame | No Views layout between the first and last frame of the slide or the crossfade. A layout per frame means something animates a size or a position and not a layer's transform or opacity. |
<!-- sidebar-frames-limits:end -->

The comparison with the last main build is the one `perf` makes: a change is a regression when it is worse by more than
the percentage and by more than the absolute floor. The metric name in a document is `<animation>.<kind>`, for example
`show.p95_ms`. `frames.METRICS` is the code; a test fails when this table and the code differ.

<!-- sidebar-frames-thresholds:start -->
| metric | better | fails when worse by more than | rationale |
| --- | --- | --- | --- |
| `<animation>.p95_ms` | lower | 25% and 2 ms | The 95th percentile frame time of one animation. Frame time is a few ms in the steady state and about one vsync for the first frame of a slide, and a run of a few repeats moves by a millisecond or two on its own, so a change needs both 25% and 2 ms. |
| `<animation>.dropped_frames` | lower | 0% | Dropped frames, summed over the repeats of one animation. Any increase over the baseline fails: the acceptance limit is zero, so a baseline above zero can only go down. |
<!-- sidebar-frames-thresholds:end -->

A missing baseline file fails the check (or passes with `--sidebar-frames-first-run`); an unreadable one is an error; a
metric that the baseline has and the run does not is `missing` and fails. Recording and reading are as for `perf`:

```sh
./aerie bench --check sidebar_frames --sidebar-frames-record /mnt/linux2/aerie-perf          # by hand, on a main build
./aerie bench --check sidebar_frames --sidebar-frames-baseline /mnt/linux2/aerie-perf/sidebar-frames-main.json
```

`sidebar_frames` runs by hand (`./aerie bench --check sidebar_frames`) until its p95 goal is met (#245). Neither the nightly nor the
PR gate runs it, and nothing passes `--sidebar-frames-baseline` or `--sidebar-frames-record`: the comparison is manual until
then. After that it joins the nightly (docs/ci.md), which records its baseline. It needs a private Xvfb and about two minutes,
and today it fails (the p95 of the first frames and the drag; see the numbers; the hide slides since #237).

### The negative control

A judge that cannot fail proves nothing, so the check runs a third browser whose folder holds **300 tabs**, and expands
and collapses it. Expanding a folder of that size creates 300 rows and lays them out inside the animation
(docs/sidebar-design.md measured 175 ms of main thread and missed frames). On the train box the frames of that expand
take about 660 ms and 12 of the 12 vsyncs of each 200 ms animation have no frame on screen. The same judge must fail it;
if it does not, the whole check fails ("the negative control did not fail"). It needs no C++ and no switch in the
browser: it is a layout-heavy path that the product already has. `tests/test_bench_frames.py` runs the judge on the
recorded control (`folder-expand-300-tabs.json`) and on recorded passing and failing traces.
`tests/test_bench_sidebar_frames.py` runs the check with a scripted observer whose control passes (the check must
fail) and whose control fails (the check passes).

### Privacy and limits of the method

- Every page is a fixture on `*.localhost`; the browser's own traffic is refused as in every Bench run. The traces are
  written to the results directory and nowhere else; nothing uploads them. They hold timestamps and event names and
  no page content, but treat them like the NetLog and do not attach them to a public report without a look.
- 60 Hz only: Xvfb has no 120 Hz mode. A macOS run, and 120 Hz, wait for #132. The frame source under Xvfb is a 60 Hz
  timer and the compositor draws in software (`SoftwareRenderer`), so these are the compositor's frame times on this
  box, not a GPU's.
- "p95" is nearest-rank over every frame of every repeat. An animation has 9 to 18 frames, so one slow first frame
  per repeat (see the numbers) is 5% to 11% of them and decides the p95. Tighten nothing until the history shows the
  spread.
- The check does not look at what the frames show, so an animation that draws the wrong thing at 60 Hz passes. The
  Views UI tests (`aerie_sidebar_motion_uitest.cc`) assert which properties animate, and for reduced motion that no
  transform animation exists.

### Measured on the train box

AMD Ryzen 5 7600 (12 threads), Xvfb 1280x800 at 60 Hz, software compositing, Aerie 0.1.0 (Chromium 157), builds of
2026-11-19: main at 45e813c, and the #237 branch (the hide fix, on that main). Both ran `./aerie bench --check
sidebar_frames` on the same box, one after the other, 5 repeats each. `dropped` is summed over the 5 repeats.

| animation | main frames | main p95 ms | main dropped | branch frames | branch p50 ms | branch p95 ms | branch p99 ms | branch dropped | layers only (branch) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `hide` | 5 | 17.2 | 50 | 65 | 1.6 | 17.1 | 17.6 | 0 | yes |
| `show` | 89 | 16.8 | 0 | 90 | 1.7 | 16.9 | 18.7 | 0 | yes |
| `folder_expand` | 65 | 18.0 | 0 | 65 | 2.9 | 4.4 | 8.4 | 0 | no, layout in 43 slots |
| `folder_collapse` | 59 | 18.0 | 0 | 59 | 2.0 | 3.2 | 5.0 | 0 | no, layout in 16 slots |
| `resize` | 144 | 19.3 | 0 | 144 | 18.8 | 19.2 | 19.4 | 0 | no, layout in 125 slots |
| `reduced_hide` | 5 | 17.7 | 30 | 47 | 2.0 | 17.1 | 17.3 | 0 | yes |
| `reduced_show` | 48 | 17.5 | 0 | 47 | 2.5 | 17.4 | 18.3 | 0 | yes |
| `reduced_folder_expand` | 31 | 2.7 | 0 | 32 | 1.7 | 11.7 | 12.9 | 0 | yes |
| `reduced_folder_collapse` | 30 | 2.1 | 0 | 31 | 1.6 | 2.1 | 4.3 | 0 | yes |

The p95 of the folder animations moves a lot from run to run, in both directions, and not with the branch: an animation has
about 6 frames per repeat, so 30 frames in all, and the p95 is the second slowest. One slow first frame in 5 repeats
gives about 3 ms, two give 12 to 18 ms. Folder expand and collapse were 18.0 ms on main and 4.4 and 3.2 ms on the branch in
these runs; reduced folder expand was 2.7 on main and 11.7 on the branch; an earlier pair of runs had reduced folder
collapse at 2.9 on main and 18.3 on the branch, and it is 2.1 on both here. No diff of the branch touches the folder
animation. Compare p95 of these animations only over more repeats.

**The acceptance criteria are still not met on this build.** The check fails on the p95 of five animations (show,
hide, resize, reduced show, reduced hide: 16.9 to 19.2 ms). No animation drops a frame. The p95 goal of 16.7 ms is not met
and is not claimed: it is #245, which also holds the post-mortem of the `AerieFrameStart` try and the open questions.
Main fails the same check (and also drops 50 and 30 vsyncs in the hides).

- **The hide slides now (#237).** The hiding column floats over the room the page takes, so its region keeps real bounds
  for the whole slide: the hide has 65 frames and no dropped frame (before: 5 frames, 50 dropped), on layers only.
  Reduced hide: 48 frames, 0 dropped (before: 5 and 30).
- **The control fails as it must**, for p95 and dropped frames (the judge's own two reasons; "not measured" would be a
  separate harness failure): 12 of 12 vsyncs missed in every expand of the 300-tab folder (60 of 60 over the 5 repeats), 5 frames of about 674 ms, p95 677 ms (the run of 2026-11-19 on this branch; earlier runs had 11 to 13 frames of about 660 ms, p95 672 ms).

## Checks

| Name | Passes when |
| --- | --- |
| `smoke` | Browser launches, loads `/index.html`, the title matches, a screenshot is taken, and the browser exits with code 0 after `Browser.close`. |
| `browser_requests` | The browser made at least one request of its own. With services required (default for the build binary and for Helium/Aerie-identified binaries): the fixture server saw a Helium services call (`/bangs.json`, `/ubo/assets.json`, `/com`, `/ext`, `/dict/`). With services optional: that, or a request to a non-loopback host in the NetLog. Waits up to `--services-wait` seconds, less if the condition is met sooner. |
| `zero_traffic` | No URL request in the NetLog goes to a host on the denylist (`docs/network-denylist.md`), in three phases: first launch, 5 minutes idle, and the browse script. Fails on an empty capture. See "Zero traffic" below. Since issue #105 the build carries the filter list catalogue (publisher addresses for lists the user can turn on); no catalogue list is on by default, so a fresh profile contacts none of those hosts and this check is unchanged and must still pass. Since issue #106 the check must also pass on a profile in a German locale (`LC_ALL=de_DE.UTF-8 ./aerie bench --check zero_traffic`; Chromium on Linux reads the locale from the environment and ignores `--lang`): a browser in another language suggests regional lists and turns none of them on. |
| `ad_blocking` | The Filter Engine works, including at redirect hops. The page `/blocking/index.html` asks for real ad and tracker URLs (scripts, an image, a subframe, a `fetch`), and for two first-party files. Every URL in `fixtures/blocking/expected.json` under `blocked` must fail with `net::ERR_BLOCKED_BY_CLIENT` (DevTools `loadingFailed`) and must not appear in the NetLog; every `allowed` path must load with status 200 and be seen by the fixture server; the first-party script must run. Two first-party URLs redirect (`fixtures/redirects.json`): `/blocking/go-tracker` to a listed tracker, whose hop must be blocked (the redirecting URL answers 302, the target fails with `ERR_BLOCKED_BY_CLIENT` and never reaches the NetLog), and `/blocking/go-ok.js` to first-party content, which must load. The blocking must be the Aerie engine's: see below. |
| `adblock_score` | How many of the hosts of a pinned ad and tracker test list the browser blocks. Records the score; passes unless a `--adblock-baseline` is given and the score fell below it, or the run could not judge every host. Skips, with the reason, when there is neither a network nor a verified cached list. See "The `adblock_score` check". |
| `cosmetic_filtering` | The Filter Engine hides leftover ad containers, and a page cannot undo it. The page `/cosmetic/index.html` has boxes with the class names and ids of EasyList's generic hide rules and first-party boxes (one named `adventure`). Its own CSS hides nothing. Every `hidden` selector in `fixtures/cosmetic/expected.json` must have `display: none` and no box; every `visible` one must keep a box. The hide must be the engine's (`Aerie.Adblock.CosmeticRuleCount` has a sample with a sum above zero), and a page script that replaces `CSSStyleSheet` and the `adoptedStyleSheets` accessor must not see the injection (`window.cosmeticHijacked` stays unset). Two more cases prove ADR 0005 (issue #68). **Attacked** (the four boxes in the markup): 3 s after load the page empties `adoptedStyleSheets` through the real setter, removes its `<style>` elements and its `<link>` to `page.css`, and forces `display:block !important` inline on the boxes; they must still be hidden, because the hide is a user-origin sheet. **Late** (`.advert-box`, and `#adContainer` inside a wrapper): the page inserts them 3.5 s after load, long after the browser's load-time passes read its class names and ids; they must be hidden too. **Late class** (`.sponsored-links`): the page adds that class to an element that was already in the markup (as `promo`), also 3.5 s after load; it must be hidden. The page sets `window.cosmeticAttackDone` and `window.cosmeticLateInserted` when it has done both, and a run where either is unset fails (it proves nothing). The check waits for both, lets the hide settle, waits again and measures twice. The frame must have exactly one generic hide sheet. A user-origin sheet is not in `adoptedStyleSheets`, so the check counts it through the CSS domain: `CSS.getMatchedStylesForNode` on the `generic_sheet_probe` element (`.ad-slot`) lists the matching rules with their origin. Blink reports a user-origin rule as `user-agent` (user rules are matched before any tree scope, so the rule's CSSOM wrapper has no parent sheet and gets the inspector's default UA sheet), and the real UA sheet has no rule for `.ad-slot`, so the check counts the `user-agent` rules whose selector is exactly `.ad-slot`, and there must be one (`count_probe_rules` in `tools/aerie_bench/checks/cosmetic_filtering.py`; its tests record the reply shape). See [adblock.md](adblock.md#cosmetic-filtering-hiding-leftover-ad-containers). |
| `cosmetic_site_switch` | Per-site cosmetic hiding (issue #101). A second browser starts on a profile whose `AerieFilterLists/state.json` has `{"cosmetic_off": ["a.localhost"]}` (blocking exceptions: none). The fixture `/cosmetic/site-switch.html` has an ad box (`.ad-slot`, hidden by EasyList's generic rule) and a script whose file name a generic EasyList rule blocks (`/ad_header.js`). On `a.localhost` the box must stay visible (a layout box, `display` not `none`) and the script must still fail with `net::ERR_BLOCKED_BY_CLIENT`; on `b.localhost` the box must be hidden and the script blocked too (the control: the engine does hide the box on this page). The check waits for the hide on `b.localhost` and then waits longer on `a.localhost`, so a late hide is seen. Without the policy callback (`SetCosmeticFilteringPolicy`) the box on `a.localhost` is hidden and the check fails; `tests/test_bench_cosmetic_site_switch.py` runs that case on recorded observations. |
| `blocking_levels` | Blocking levels (issue #109). A second browser starts on a profile whose `AerieFilterLists/state.json` has `{"default_level": "standard", "levels": {"aggressive.localhost": "aggressive"}}`. The profile has two lists: a built-in one (EasyPrivacy's slot, its text replaced by one hand-written rule `/blocking/levels/important_builtin.js$important`) and one custom list, cached on disk so nothing is fetched, with `/blocking/levels/important_custom.js$important`. The fixture `/blocking/levels.html` asks for `ad_header.js` (EasyList's generic `/ad_header.js$script`), `important_builtin.js`, `important_custom.js` and `content.js`, each from its own host (first party) and, for the first three, from `127.0.0.1` on the same port (third party). On `standard.localhost` the first-party `ad_header.js` and built-in `$important` requests must not be blocked (the fixture server answers 404); the first-party custom-list `$important` request must be blocked, because Aerie has a second, custom-only engine that judges first-party requests in Standard, as brave-core does; the three third-party requests must fail with `net::ERR_BLOCKED_BY_CLIENT`. On `aggressive.localhost` (the control) all six of those requests must be blocked. `content.js` must load on both. On an engine without levels the first-party requests on `standard.localhost` would be blocked and the check would fail with "BLOCKED IN STANDARD"; that was not run against such an engine (the build train does that). `tests/test_bench_blocking_levels.py` runs the judge on hand-written observations only (see docs/adblock.md). |
| `phishing_protection` | The protection category works. A second browser started with `--aerie-test-protection-list` lists fixture `*.localhost` domains; the first browser, without the list, must load the same names (negative control). A listed main-frame navigation (and a subdomain of a listed domain) shows the interstitial: Go back is the primary button, Continue anyway is a link in the closed details section, the fixture server never saw the request, and the site's script and style did not reach the page. Go back returns to the previous page; Continue anyway loads the page, is remembered in that tab and not in a new tab. A listed subframe is blocked, and a control iframe to a clean host loads. A clean URL that answers 302 to a listed host is stopped at the hop, in the main frame and in a subframe. `Aerie.Protection.ListLoadSuccess` must have a true sample and no false one, and `Aerie.Protection.NavigationBlocked` at least eight true samples. See [phishing-protection.md](phishing-protection.md). |
| `mv2_extension` | Manifest V2 works and uBlock Origin is gone. A tiny MV2 extension (`tools/aerie_bench/extensions/mv2`) is installed with `Extensions.loadUnpacked` (the Bench's pipe session is a browser-target session, which is what allows that command; no launch flag is needed), its persistent background page must start and its listener must be live (the check fetches a probe URL from the background page until the extension cancels it, and only then loads the page; see "MV2 extensions and the hook" in adblock.md), its content script must run on `/mv2/index.html`, its blocking `webRequest` listener must cancel `/mv2/ext-block-me.js` (`ERR_BLOCKED_BY_CLIENT`) and leave `/mv2/allowed.js` alone, and the extension itself must say it cancelled it (its background page records every cancel and the check reads that list, so the Aerie engine cannot be what blocked it), and no DevTools target may exist under the bundled uBlock Origin's component id. |
| `aerie_guard_panel` | The Aerie Guard panel (issue #100), in two parts. First the page loaded directly in a tab, where no bubble captured a tab: passes when `chrome.send` is undefined, the page's Mojo handler answers `getState` with no site, and a `setGuardOn(false)` call changes no exception in `AerieFilterLists/state.json`; since issue #102 it also calls `setFingerprintingOn(false)` and `setFingerprintingOn(true)` and passes only if no `HELIUM_NOISE` setting changed (`profile.content_settings.exceptions.helium_noise` in `Default/Preferences`, read before and after) and the canvas a fixture page reads is the same before and after (the live signal, because the preferences file is written with a delay). Then the bubble, in a second browser started with UI DevTools (`--enable-ui-devtools=0` and the `ui-debug-tools-enable-synthetic-events` feature, see `tools/aerie_bench/ui_devtools.py`), which presses the Guard icon in the address bar as a user does: the panel opens, Escape closes it, the tab navigates, the icon opens it again, Escape closes it, the page still answers and the browser exits cleanly. Only that second browser opens the UI DevTools socket (and the incognito launch of `filter_lists`, which reuses this check's panel helpers to drive the panel of an incognito window; the incognito exception itself is judged there). Since issue #110 a third browser opens the panel on `fixtures/blocking/many-blocked.html`, which makes 300 blocked requests, the sixth with a 2000-character address: the panel's count must read 300, its list of blocked addresses must hold exactly 200 entries and none longer than 256 characters, and one must be cut to 256 (`judge_blocked_list`). The judgements have unit tests against a handler that takes a host from the page (or the site of a fingerprinting call), a browser that crashes on the second open, and a list with no bound, which must each fail. |
| `filter_lists` | Users manage filter lists and can turn blocking off per site (issues #10 and #103). Runs in a browser started with `--aerie-test-allow-loopback-filter-lists` and drives the Settings handler of the Aerie Guard section (`chrome://settings/aerieGuard`, `AerieGuardSettingsHandler`) through `sendWithPromise` (`aerieGuard.*`). Passes when: an `http://` list on a non-loopback host and a list that is an HTML page (`fixtures/filters/not-a-list.html`) both show an error and block nothing; adding the fixture list URL (`fixtures/filters/custom-list.txt`) blocks the page's three ads at once, without a restart, while first-party content loads; `Aerie.Adblock.PageBlockedCount` has one sample equal to the three blocked ads; a forced update (`aerieGuard.updateAll`) fetches the custom list again and every non-loopback request in the NetLog is an https request to a list publisher's own URL (easylist.to for the built-in lists, whose update fails in the Bench, which is tolerated); an exception for `news.localhost` lets the ads load there and not on `other.localhost`; the handler refuses a number as a host, a 5000-character host, a 5000-character list address, a number as a list id and a non-boolean switch (the promise rejects) and `AerieFilterLists/state.json` is the same text before and after (`tests/test_bench_filter_lists.py` runs the case of a handler without the length check, which must fail); and after the browser restarts on the same profile the list and the exception still apply, and the incognito exception does not. The incognito step does not use Settings (it always opens in the regular profile, and `chrome://settings` crashes in a DevTools incognito context). It runs in its own launch on the same profile, started with UI DevTools like the second browser of `aerie_guard_panel`: an incognito window (`session.incognito()`) loads the ad page as `incognito.localhost` (ads blocked), the check presses the Guard icon of that window and turns Guard off through the panel's Mojo handler (`setGuardOn(false)`, which sets the per-session incognito exception; the check refuses a panel that is not the incognito window's). Passes when the panel then shows Guard off and the ads load in that window, they stay blocked in the regular window and the host is not in the regular window's exception list (Settings handler), `state.json` does not hold the host while the window is open nor after it closed, and a new incognito window blocks the ads again (`tests/test_bench_filter_lists.py`, `IncognitoTest`, runs an exception that leaks into `state.json`, to the regular window or past the window's life, which must each fail). The panel helpers are in `checks/aerie_guard_panel.py`; the step lives in this check because it has the loaded list, the ad page and the profile. Per-list step (issue #104): both built-in lists have a rule count above zero; a hotjar script request, which only EasyPrivacy blocks, is blocked, loads past the filter while EasyPrivacy is off (`aerieGuard.setListEnabled`) and is blocked again when it is back on; the request to turn EasyList off answers `listError: "required"`, EasyList stays on and an EasyList request is still blocked (`tests/test_bench_filter_lists.py`, `ListsStepTest`, runs a handler without the guard, which must fail); an update of the custom list answers `updating` at once and ends `updated`; the update of a built-in list, which the Bench cannot reach, ends `failed` with an error code. The step's own tracker and ad requests (their URLs carry `?probe=`) are not counted as requests that no publisher owns: with EasyPrivacy off the tracker request passes the filter and the NetLog holds it, and the Bench's resolver refuses the name, so nothing leaves the machine. Own-rules step (issue #107): `aerieGuard.setCustomRules` saves a text with a rule that blocks `fixtures/filters/own/blocked.js` on `a.localhost` only (`fixtures/filters/own-rules.html`), a scriptlet line that would set `window.aerieScriptletMarker`, a line of HTML in a selector that would set `window.__aerieOwnXss` and a broad exception. Passes when the script is blocked at once (and does not reach the fixture server) on `a.localhost` and loads on `b.localhost`, the marker stays undefined (the scriptlet did not run), the state names lines 3, 4 and 5 with the reasons `scriptlet`, `unsafe_selector` and `matches_every_address`, `lists/custom.txt` is the saved text, the Guard page shows the HTML line as text (no `img`, `script` or other element inside the list of issues, nothing ran), a text over 256 KiB answers `too_large` and a number instead of a text is rejected, both leaving the saved rules blocking, and a blank text removes the rules and the file so the script loads again. The handler also refuses a 2 MiB text (a validation probe). `CustomRulesStepTest` runs the decision logic on a hand-made (synthetic, not recorded from a browser) observation where the scriptlet ran and no reason was reported, which must fail. No build that skips `sanitize_list` is run: the engine builds only hide stylesheets, so the marker check does not prove that `sanitize_list` ran. Catalogue step (issue #105): the handler's state groups the filter list catalogue by category (`annoyances`, `cookies`, `social`, `privacy`, `regional`) with every list off and none of them among the user's lists. `aerieGuard.setCatalogueList` takes a catalogue id only. The check sends an unknown id, an id in capitals, an empty id, a number, the address of a fixture URL (`/filters/catalogue-raw-address.txt`, which the server would log if anything fetched it) and the address of a real catalogue list as the id, and an unknown id to turn off. Passes when each promise rejects, the fixture server logs no request while they are sent, nothing is turned on and `AerieFilterLists/state.json` is the same text before and after (`tests/test_bench_filter_lists.py`, `CatalogueStepTest`, runs a handler that takes a raw address, a fetch that reached the server and a changed state file, which must each fail). The catalogue's real downloads are not made here: the addresses are the publishers', and the Bench reaches none of them. View source step (issue #108): the check adds the fixture list `fixtures/filters/source-list.txt`, whose text holds a `<script>`, an `<img onerror>` and an `<h1>`, after an `http://` address (refused with the code `insecure_url`, no entry). Passes when the entry shows the title of the `! Title:` line with its markup kept as text, `aerieGuard.viewSource` refuses the list's address, an unknown id, a built-in list, the user's own rules and a number, accepts the list's id, and the source page `chrome://aerie-list-source/<id>` has `document.contentType` `text/plain`, no `script`, `img` or `h1` of the list in the DOM, the marker the script would set undefined and the markup on the page as characters, and viewing it makes no request to the list's server (`tests/test_bench_filter_lists.py`, `ViewSourceStepTest`, runs a source page that renders the list as HTML, an http address that was added and a request made while viewing, which must each fail). Not covered here: an incognito tab cannot undo an exception that a regular window saved (the manager's unit tests). |
| `regional_suggestions` | A fresh profile in a German locale, `LC_ALL=de_DE.UTF-8` (issue #106; Chromium on Linux ignores `--lang`). It judges six things: the page's first language is German (the locale took); the Settings handler's `getState` names the German catalogue list in `suggested`; no catalogue row is on and none has left `idle`; `AerieFilterLists/state.json` has no entry that came from the catalogue (no file at all also passes, and the result says "no state file"); the NetLog holds no request to the host and path of any catalogue list (the built-in lists on the same host are not a catalogue fetch); and the fixture server saw no request during a quiet wait. A browser that turns the match on by itself fails the on, idle, `state.json` and NetLog signals. The judgement (`judge`) has unit tests on recorded observations (`tests/test_bench_regional_suggestions.py`). |
| `workspace_isolation` | Nothing crosses between two Workspaces (issue #73, ADR 0006). Every probe is judged for real; none is expected to fail (issue #348). See "Workspace isolation" below. Not in the default scenario; run `./aerie bench --check workspace_isolation`. |
| `widevine_opt_in` | Widevine is opt-in (#7). On a fresh profile `requestMediaKeySystemAccess('com.widevine.alpha')` is refused, chrome://components does not list the Widevine component, and the NetLog has no request that could fetch it (a real host, or any URL naming Widevine). Negative control: a second browser whose Local State has `aerie.widevine.enabled` must list the component, so the reader can see Widevine. A third browser on a fresh profile turns the pref on through `chrome.settingsPrivate` (the call the settings row makes) and must then list the component without a restart. With `--widevine-online SEC` the opted-in browser (NetLog capture mode Everything, QUIC off) must also answer the key system query with success within SEC seconds (the download reaches Google). That browser presses Widevine's Check for update button on chrome://components (an on-demand update, again every 60 seconds until the download lands): a live run showed that Google often answers the background check with `noupdate` ("bandwidth limit"). The update request body it sent to `update.googleapis.com` must name only Widevine's app id (the check fails if it names another or if no body can be read). The pass detail (and `online_host_outcomes` in `results.json`) lists every external host the two opted-in launches reached, each redirect hop counted on its own host, with the number of requests and how many the request policy allowed or refused (net error -22); this is the evidence for the `update_client` host rows (#280). A fourth browser, started with UI DevTools (`--enable-ui-devtools=0`, like `aerie_guard_panel`), loads the fixture `drm.html`, which asks for `com.widevine.alpha`. The check finds the prompt's accept button in the views tree by its label (read from `aerie_widevine_strings.grdp`), presses it with `DOM.dispatchMouseEvent`, and must then read the pref on and see the component listed without a restart. The pref must be off before the page loads, and the check fails if the button never appears or is not pressed (accept subcase; it needs a real build, the unit tests run it against a fake UI DevTools server). Not in the default scenario; run `./aerie bench --check widevine_opt_in`. |
| `setup_theme` | The setup page (`chrome://setup/`) starts on Neutral, Neutral is its first swatch, and Neutral is the plain theme (issue #92). After the page's own Continue clicks reach the theme step, the check chooses Alpenglow (the tint control), then Neutral under Light and under Dark. The frame colour `--color-sys-header` in `chrome://theme/colors.css` must be near grey under Neutral (channel gap at most 16; Chromium's grey palette is slightly cool), must be tinted under Alpenglow, and must differ between Light and Dark. Alpenglow is the negative control: a measure that cannot see a tint fails. |
| `row_padding` | Every row on an Aerie-owned Settings page has the standard inline padding (issue #205). The check opens the Aerie Guard page, the Security hardening page and the Appearance page, reads every `.cr-row` and `.settings-box` (the Appearance page: only the Reduce motion row, the others are Helium's), and compares each row's inline-start and inline-end padding with `--cr-section-padding` as the browser resolves it on that row and with the padding of Helium's own rows on the Appearance page (the built-in neighbours; the check fails if none can be read), requires the own-rules row (#107) and a filter list row on the Aerie Guard page, and checks that the first child starts at least that far from the edge. A row that fails is named. Negative control: one real Aerie Guard row gets `padding: 0` and is read again; it must be reported. The setup page is also opened on its search step; its option cards have their own layout, so each must have at least 8px inline padding on both sides and its first child must start at least that far in. A `continuation` row of Helium's (a second line inside a row, no start padding by design) does not count as a neighbour. The Aerie Guard panel is not measured here, because its page draws nothing until a bubble has captured a tab; `aerie_guard_panel` opens it. The Fingerprinting site list, About and the Widevine prompt are not covered by this check; the template test `tests/test_row_padding.py` covers the Settings templates. Source audit of every surface: `docs/row-padding-audit.md`. The train must show that `row_padding` passes on a real build and fails when the padding patch is reverted. |
| `perf` | Performance metrics (issue #16); see "Performance metrics" above. Not in the default scenario. Passes when all six metrics (memory, cold and warm startup, startup with three Workspaces and 100 tabs, Speedometer and JetStream scores) were measured, a restart with Workspaces loaded no tab of a Workspace the window does not show, and, with `--perf-baseline`, none regressed past its threshold and the baseline file exists (or `--perf-first-run` was given). A metric that cannot be measured fails it; only `--perf-skip-benchmarks` skips the two scores. |
| `sidebar_frames` | Frame times of the native sidebar (issue #195); see "Sidebar frame times". Drives show, hide, resize and folder expand and collapse with real X events on a private Xvfb, in normal and in reduced motion, and judges a Chromium trace of each. Passes when no animation drops a frame, every p95 frame time is at most one vsync (16.7 ms at 60 Hz), the slide and the crossfade animate only layers, the negative control (a folder of 300 tabs) fails the same judge, and, with a baseline, nothing regressed past its threshold. Not in the default scenario. |

`browser_requests` is a self-test for the Bench and for Helium. Aerie makes no
requests of its own, so a plain `./aerie bench` (no `--binary`, the default
Aerie build) skips it, prints one line saying so, and records the same text in
the check's `data.skipped_by` and `data.needs_baseline` in `results.json`. The
skip comes from the absence of `--binary`, never from the binary's name or
`--version`. `--services require` forces the probe. With an explicit `--binary`
that is an Aerie build, pass `--services skip`.

**Known gap.** On Aerie there is no browser-initiated request for the Bench to
see, so a plain Aerie run does not prove that the NetLog would show one. That
proof comes from `--baseline` (the same check fails on a browser that does talk
to Google or Helium). A better canary is possible: an https fixture on
127.0.0.1 configured as the extension proxy with
`--aerie-test-allow-loopback-extension-proxy`, plus a trigger that makes the
browser call it. It needs a certificate and a trigger that works with no
extension installed (`chrome.developerPrivate.autoUpdate` sends nothing then),
so it is left to a follow-up. Until then, the loopback switch and the
validator are covered only by the C++ unit tests.

`browser_requests` seeds the profile's `Default/Preferences` with
`helium.services.origin_override = http://127.0.0.1:<port>` (plus
`schema_version: 1`, `enabled: true`) before the first launch. Helium accepts
only https or localhost overrides, so its service calls land on the fixture
server. A browser without Helium services (stock Chromium) passes through the
NetLog path instead: its Google traffic is recorded and refused. On a
Helium/Aerie binary a silent services probe is a failure, so a regression
cannot hide behind other traffic. The check records `passed_via`
(`services`, `netlog` or null), `services_hits`, `external_hosts` and
`require_services` in `checks[].data`.

### Zero traffic

`zero_traffic` is the proof of the M1 promise. One run, three phases:

1. `first_launch`: fresh profile, first fixture page, then `--zero-traffic-settle` seconds (60).
2. `idle`: `--zero-traffic-idle` seconds (300) of nothing. Timers fire here.
3. `browse`: the fixture script (`index.html`, a click, `browse-a.html`,
   `browse-b.html`) and a best-effort update request from `chrome://extensions`.

The profile is seeded as the worst case: the user consented to Helium services
and turned every service on, with no origin override. Unmodified Helium then
calls `services.helium.imput.net`. Aerie must stay silent anyway, because its
code has no origin to call.

The verdict comes from the NetLog after the browser exits. It fails when:

- any request matches the denylist (Google and Helium/imput hosts), or any host name in a resolver,
  connect or socket event does (DNS prefetch, preconnect, DoH). The Bench's own resolver rules rewrite
  names to `~notfound` before some of those events are logged, so the host-name scan is a second net,
  not the main one;
- the capture holds no fixture page request at all (an empty capture proves nothing);
- (inconclusive) the NetLog is truncated or missing, or the browser did not exit with code 0.
  A crash or kill loses the tail of the log, which may hold the traffic that matters;
- with `--zero-traffic-strict`, any request goes to a `.qjz9zk` dummy host or a
  `trk:` URL. These are refused inside the network stack before any DNS query,
  so the default run lists them as `blocked` and still passes;
- with `--zero-traffic-strict`, the request policy refused anything (next paragraph).

**Crash step** (issue #262). After the three phases the check starts a browser on a new profile, crashes it
on purpose (`Browser.crash` over DevTools, which raises SIGTRAP in the browser process), and starts a second
browser on the same profile. It fails when: the first browser did not crash; the crash handler process
(`aerie_crashpad_handler`) is not found, or was started with `--url`; the database's `settings.dat` has the
upload switch on or cannot be read; the crash left no file in `Crash Reports/pending`, or the file was gone after
the relaunch; a dump is not mode 0600 or a folder of the database is not 0700; anything is in `completed/`
(a report handled as sent); the relaunched browser's NetLog is truncated or it did not exit with code 0; or the
NetLog of either browser holds a denylisted request, or any host or path with "crash" in it. The result holds
counts, modes and switch names, never a path or the contents of a dump. `--zero-traffic-no-crash` leaves the
step out. `tools/aerie_bench/crash_step.py`; `tests/test_bench_crash_step.py` runs it against a fake browser
that does each thing wrong in turn.

**Refused attempts.** The network service's request policy (issue #257, `docs/network-endpoints.md`,
"Request policy") refuses a request that the browser makes on its own unless it is on the reviewed
allowlist. A refused request fails with net error -22 (`ERR_BLOCKED_BY_ADMINISTRATOR`, which nothing else
returns for a network request) before any DNS query, so it left nothing and the default run still passes.
The check reports it by name so that a new upstream request is visible even though it is refused: the host
(never a path or query) from the NetLog, and the count in the `Aerie.Network.RequestPolicy.Refused`
histogram, read over DevTools at the end of the browse phase. The detail line says
`N attempt(s) refused by the request policy: host, ...`, and, when the counter is higher than the names the NetLog
gave, `N refusal(s) counted, M named`. A refused attempt that the browser needs (a component update the
project keeps, a filter list, the update check) is a bug: fix the allowlist in `docs/network-endpoints.md`.
The hops of a redirect chain before the refused one still count as traffic. The counter is recorded in the network
service process; if the browser has not merged that process's histograms, the reading is 0 even after a refusal, so
the NetLog names are the evidence and the counter is a cross-check (`refusal_counter_error` says why it could not be read).

`checks[].data` has `hits` (url, host, group, pattern, phase, net_error),
`blocked`, `refused` (host, group, phase, net_error), `refusal_counter` (int, or null when unreadable), `other_hosts` (external hosts that are not on the list, for review),
`phases` (cumulative request count at the end of each phase), `fixture_requests`
and `extension_update_probe_error`.

To see the check fail, run it on a browser that is not Aerie:

```sh
# the quickest demonstration; any Chromium that contacts Google fails within seconds
./aerie bench --binary /path/to/chrome --check zero_traffic --zero-traffic-settle 5 --zero-traffic-idle 20
# the acceptance proof: Aerie passes, and the unmodified Helium build must fail
./aerie bench --check zero_traffic --baseline /path/to/unmodified/helium
```

With `--baseline` the command exits 0 only if the first browser passes and the
baseline fails. A baseline that passes means the check cannot see traffic.

Limits: the NetLog covers URL requests (browser, extensions, workers). It does
not cover a separate process that makes its own sockets, such as the crash
handler. Crash upload is removed in the source and checked by the source gates
(`docs/network-endpoints.md`).

### Privacy report

`./aerie bench --report <dir>` is the release proof that Aerie never phones home (issue #253). It runs
`zero_traffic` (with its 5 minute idle phase and the crash step), `adblock_score`, and every fingerprinting and
hardening check in one run, then writes `report.html` and `report.json` into `<dir>`. The page is static: no
script, font or network load. `--report` picks its own checks, so it cannot be combined with `--check` or `--scenario`.

The report holds: the version and commit; every request to a host other than loopback, with its host, URL path,
phase and the reason it is allowed; the request count per phase (first launch, 5 minutes idle, browse script); the
blocking score; the fingerprinting and hardening results; the request policy's refusal count and the hosts it
refused; and a "rerun it yourself" section with the exact command and the sha256 of the binary. The command is built from the arguments of the run, with no local path: `<dir>` is the output directory, `--binary ./<name>` is the release binary wherever it was unpacked, and `<file>` stands for a file you supply.

The reason a host is allowed comes from the host table of the request policy in `docs/network-endpoints.md`
(`<!-- request-policy:hosts -->`): the same table the browser enforces, so adding an endpoint there is the only way to explain a request. Only that table counts: the "directed by the user" and "directed by a site" tables do not apply to an unattended Bench run, which has no user.

**The report is a release gate.** The command exits 1, and the release must not be published, when any of
these holds: a request to a non-loopback host is not in that table (the stray host is named); a request was
made to a host the table allows but a check failed; any required check is missing or did not pass; the idle phase was
shorter than 300 seconds (do not shorten it with `--zero-traffic-idle`); the crash step did not pass or was left
out; the commit or the browser version is unknown; the request policy's refusal counter could not be read; or the browser did not exit cleanly. A request that the policy refused (net error -22) never left the machine:
it is counted and named, and does not fail the gate. The report is written even when the gate fails, so the stray host can be read.

**Redaction.** The report is built from an allowlist of fields, never copied from the NetLog. A request keeps its
host and URL path only: no query string, fragment, user info, port, header or cookie. Check details go
through a scrubber that removes local paths, URL queries and cookie or authorization headers. Before the files are
written, a guard scans the finished text for local paths, query strings, cookies, the home directory, the build
root and the checkout, and refuses to write on a match (exit 2). Do not attach `netlog.json` to a release: it is not redacted.

**Manual release step** (until the release pipeline, #130, attaches it):

```sh
./aerie build
./aerie bench --report /path/to/release-report   # exit 0 required; takes about 10 minutes
# publish nothing if it exits non-zero. Otherwise attach report.html and report.json to the GitHub release
```

The generator is `tools/aerie_bench/privacy_report.py`; `tests/test_bench_privacy_report.py` tests it on
recorded observations (a clean one, and one with a stray request that must fail the gate).

### Branding checks

Three checks for the rebrand (issue #5). Run them with
`./aerie bench --scenario tools/aerie_bench/scenarios/branding.json`. They read
internal pages over DevTools, so they need a real build. Each says in
`negative_control` how it proves that it can fail. Their judging code is tested
against recorded observations in `tests/test_bench_branding.py`.

| Name | Passes when | Negative control |
| --- | --- | --- |
| `branding_no_helium` | The title and the text (including every shadow root, and the `aria-label`, `title`, `placeholder`, `alt` and `label` attributes) of 21 internal pages never contain the whole word Helium, in any case: About (`chrome://version`, `chrome://settings/help`), the settings pages, `chrome://flags`, the chrome-urls list, history, downloads, extensions, bookmarks and the others in `PAGES` (`tools/aerie_bench/checks/branding.py`). The check also presses Check for update on every component of `chrome://components`, waits for a failed update and scans the page again; a run where no update failed fails the check (#131). It also forces a download that fails (a 404 file) in a second browser (a window on an Xvfb, with UI DevTools; 150 s for the whole case, then it fails with the step that was running), finds the download button by the progress ring it holds, opens the bubble and scans `chrome://downloads` and the words on the native download bubble for Helium; a run where no download failed, or where the bubble could not be read, fails the check (#94). A page that does not load fails the check. | A fixture page with the word inside a shadow root is read by the same scanner and must be reported. A forced update that does not fail fails the check, so the failed-update case cannot pass without reaching the error path. A download that does not fail, or a bubble with no text, fails the check, so the failed-download case cannot pass without reaching the error path. |
| `branding_scheme` | A tab opened on `aerie://version` shows the version page, and one opened on `helium://version` does not (it ends on `about:blank` or an error page, like an unknown scheme). | A tab on the made-up scheme `zzz://version` must not load the version page either. |
| `branding_version` | About and `chrome://version` both show the Aerie release (`AERIE_VERSION`) and the Chromium version (`helium.lock`), and neither shows Helium's own version number. | The Helium version number must be absent, so a build that still shows it fails even with the other two present. |

Three exemptions are each limited to one page. On `chrome://version`, the
Command Line, Executable Path and Profile Path lines (build directory names)
and the exact string "The Helium Authors" are ignored: the copyright line
credits Aerie, Helium and Chromium, because Aerie is derived from both. On
`chrome://flags`, internal flag ids such as `#helium-noise` are ignored. The same
text on any other page fails the check. That includes `chrome://settings/privacy`,
`chrome://settings/languages` and the old Helium services link
(`chrome://settings/privacy/services`, which now opens the Settings home page):
the services page is gone (issue #23).

### Hardening checks

One check for each control in `docs/hardening.md`, plus three that cover the
whole set. They drive pages under `tools/aerie_bench/fixtures/hardening/`. Run
them all with `./aerie bench --scenario tools/aerie_bench/scenarios/hardening.json`
or one at a time with `--check hardening_https_only`. Each check uses its own host names, so an exception one check creates cannot change another. Each check says in `negative_control`
how it proves that it can fail, and runs that control for real in the same
Bench run, in the same browser or in a variant (see below).

| Name | Control | Passes when | Negative control |
| --- | --- | --- | --- |
| `hardening_https_only` | HTTPS-only mode | An http page on a non-exempt name (`plain.bench.test`) shows the HTTPS-only warning page with a visible Continue to site button, and the fixture server sees no request before the click. | After the click the page loads over http and the server sees it. |
| `hardening_localhost_dev` | HTTPS-only mode | `http://localhost:<port>`, `dev.localhost` and `127.0.0.1` load with no warning page, and `127.0.0.2` and `::1` are not upgraded to https. | `strict.bench.test` gets the warning page in the same run. |
| `hardening_http_exception` | HTTPS-only mode | One click allows a host over http, it is listed under Sites allowed over HTTP in settings, another host stays blocked, and Remove brings the warning page back. | The host is not on the list and is blocked before the click. |
| `hardening_third_party_cookies` | Third-party cookies | A frame from another site reads no cookie that its own site set. | A variant with third-party cookies allowed reads it. |
| `hardening_storage_partitioning` | Partitioned storage | A frame stores a value under site a and sees none under site c. | A variant with `--disable-features=ThirdPartyStoragePartitioning` sees it under both. |
| `hardening_webrtc` | WebRTC IP leak protection | ICE gathering (with a loopback STUN server) finishes, produces at least one candidate, and no candidate has a local address or an mDNS name. | A variant with the `default` policy and mDNS hiding off exposes a raw local address. |
| `hardening_prefetch` | No prefetch | No request reaches a hinted URL (`rel=prefetch`, `prerender`, speculation rules) and the TCP listener sees no preconnect. | The page's own control fetch and control connection are seen, and a variant with preloading on shows at least one speculative load. |
| `hardening_site_isolation` | Strict site isolation | The cross-site frame has its own iframe target. | A variant with `--disable-site-isolation-trials` has none. |
| `hardening_fingerprinting` | Fingerprinting protection | The canvas and audio hashes are each stable for one site in one session, also across two renders in one page. They differ across sites and across sessions, and both differ from the no-noise control. An `AudioWorklet` at the end of the same graph (issue #157) reads noised samples: the hash is stable for one site, differs across sites, equals the no-noise control with protection off for the site, and every sample is within the 0.01% jitter bound of the control's. It does not equal the rendered buffer: a worklet sees one block at a time. | A variant with `--disable-features=HeliumNoise` gives equal hashes on both sites, and its worklet samples are the reference. |
| `hardening_fingerprinting_gpu` | Fingerprinting protection, graphics card | With protection on, the WebGL unmasked vendor and renderer are the family strings (for example `Google Inc. (AMD)`), with no digit beyond the GL ES version, on the page and in a worker. WebGPU adapter info is empty, or there is no adapter (the result says which). | Three more browsers: `--disable-features=HeliumNoiseWebGL`, protection off for the whole browser and protection off for `a.localhost` must each show the real strings, and `b.localhost` must stay masked in the last one. |
| `hardening_fingerprinting_readpixels` | Fingerprinting protection, WebGL readPixels | `readPixels` of a drawn scene from the default framebuffer is stable for one site in one session (also across two reads and two loads), differs across sites and across sessions, and differs from the no-noise read. The same scene read from a framebuffer object equals the no-noise read exactly (compared as a hash). | Three more browsers: `--disable-features=HeliumNoiseCanvas`, protection off for the whole browser and protection off for `a.localhost` must each give one hash for the default framebuffer on both sites. The framebuffer object read is compared with that control, so noise applied to every framebuffer fails the check. |
| `hardening_fingerprinting_worker` | Fingerprinting protection | A canvas read-back (`getImageData`) and `navigator.hardwareConcurrency`, measured in the page, in a dedicated worker and in a shared worker on `a.localhost` and `b.localhost`. The worker values equal the window's on the same site, and the canvas hash differs between the two sites in every kind of context. Turning protection off for `http://[*.]a.localhost`, or for the whole browser, gives the real values in both kinds of worker (and the other site stays protected in the first case). Service workers are covered by the `worker_noise_tokens` source gate, not by this check. | A variant with `--disable-features=HeliumNoise` gives the same real values in the page and in both workers, on both sites. |
| `hardening_fingerprinting_popup` | Fingerprinting protection | A canvas read-back, the WebGL unmasked renderer, `navigator.deviceMemory` and `screen` size, read in the page and through the empty window that the page opens with `window.open('')` after a user gesture, on `a.localhost` and `b.localhost` (issue #156). The popup reads what its opener reads, and the canvas differs between the two sites. A popup that goes to `b.localhost`, opened directly or after being empty, reads `b.localhost`'s own values and not the opener's. Turning protection off for `http://[*.]a.localhost`, or for the whole browser, gives the real values in the popup (and a popup of `a.localhost` that goes to `b.localhost` stays protected in the first case). Device memory and screen are compared for equality only, because a machine can have real values equal to the protected ones; the canvas and the renderer string must differ from the real ones. Every browser runs at one window size so the page and the popup get the same screen size. | A variant with `--disable-features=HeliumNoise` gives the same real values in the page and in the popup. The train 12 build, which lacks `hardening/0017`, gave the real values in the popup (issue #156), which this check judges a failure. |
| `hardening_fingerprinting_site` | Fingerprinting protection | Canvas, audio and core count are equal on `x.a.localhost`, `y.a.localhost` and `a.localhost` (one site), and canvas and audio differ from `b.localhost`. Two incognito contexts differ from the regular profile and from each other. Turning protection off for `http://[*.]a.localhost` through the Site settings handler of a regular profile restores the real values on both hosts of the site, not on `b`. The regular profile's values are unchanged after the incognito contexts. (The off switch of an off-the-record profile is not driven here, because `chrome://settings` does not open off the record; `aerie_fingerprint_unittests` covers it.) An old origin-scoped exception and an `http://[*.]a.localhost` exception, both seeded in the profile, cover the whole site. | A variant with `--disable-features=HeliumNoise` gives the real, equal values on both sites; they are what turning protection off must restore. The equal-values step is the one that fails on origin keying. |
| `hardening_fingerprinting_screen` | Fingerprinting protection | At a fixed window size (`--window-size=1500,900`), `screen.width` and `screen.height` equal the smallest of the common sizes (1280x800, 1366x768, 1440x900, 1680x1050, 1920x1080, 2560x1440, 3840x2160) that fits the window's outer size. The available size equals it, `availLeft`, `availTop`, `screenX` and `screenY` are 0, the colour depth is 24, `isExtended` is false, `matchMedia('(device-width: Npx)')` and the height query agree with `screen`, `screen.width >= outerWidth` and `devicePixelRatio` is unchanged (`hardening/screen.html`). Event step (issue #159): the check dispatches a mouse move at client 50,60 with CDP `Input.dispatchMouseEvent` and a touch with `Input.dispatchTouchEvent` (touch emulation on), and the page records `screenX - clientX` and `screenY - clientY` of the first `mousemove`, `pointermove` and `touchstart`. On a protected page all three must equal `outerWidth - innerWidth` and `outerHeight - innerHeight`, the offset the page can work out itself, and must not change when the window starts at another place (`--window-position=10,10` and `240,180`) or when the page is zoomed (the profile's default zoom level 3, a layout zoom of 1.728, so `clientX` is not the frame point). | Three more browsers at the same window size: `--disable-features=HeliumNoiseScreen`, protection off for the whole browser and protection off for `a.localhost` must each show the real screen, and `b.localhost` must stay protected in the last one. For the events, the whole-browser-off and site-off browsers must give exactly the event offsets of the feature-off browser at the same window position, and the feature-off browser at the second window position must give other offsets (the real position moves them). The check is inconclusive (status `error`) when the real screen is already the common size, when the feature-off event offsets do not move with `--window-position`, or when the zoom variant's `innerWidth` is not smaller than the unzoomed one; it is never a pass then. |
| `hardening_fingerprinting_textmetrics` | Fingerprinting protection | Two loads of `a.localhost` read the same `measureText` values (widths, bounding boxes and font boxes for five strings in two fonts), `b.localhost` reads other ones, and every value is within 0.00015% of the real one (the range in `components/aerie_text_metrics`). The fixture also lays out a sticky header and a virtual list and reads their rectangles: the header stays at the top, the first row after it is the one scrolled to, and the rectangles are whole pixels, so the noise does not touch layout (`hardening/textmetrics.html`). | Three more browsers: `--disable-features=HeliumNoiseTextMetrics`, protection off for the whole browser and protection off for `a.localhost` must each show the real values (the feature-off browser the same on both sites), and `b.localhost` must stay noised in the last one. The equal-loads step is the one a per-document factor fails. |
| `hardening_fingerprinting_fonts` | Restrict fonts | The Bench profile has two test fonts in its fontconfig directory (`fixtures/fonts`, made by `make_fonts.py`): `Aerie Bench Probe`, installed but not on the allowlist, and `Droid Sans Mono`, a name on it. With the `aerie.fonts.restrict` pref on, the page (`hardening/fonts.html`) does not find the probe font by canvas `measureText`, by `@font-face local()` or in a worker (`OffscreenCanvas`), finds the allowlisted one by all three, a generic family still has a width, and text in Greek, Cyrillic, CJK and Arabic has the width it has without the restriction (the glyphs come from system fallback). The pref is off by default, and with it off the page finds the probe font by all three, which shows the page can see it. | Three more browsers with the pref on: `--disable-features=HeliumNoiseFonts`, fingerprinting protection off for the whole browser and protection off for `a.localhost` must each find the probe font, and `b.localhost` must stay restricted in the last one. |
| `hardening_device_memory` | Fingerprinting protection | `navigator.deviceMemory` in a window and in a worker, and the `Sec-CH-Device-Memory` and legacy `Device-Memory` headers the fixture server sees after an `Accept-CH` opt-in (`hardening/device-memory.html`), are at most 8 while protection is on. In a second browser with the `helium.noise.enabled` pref off and in a third with a per-site `helium_noise` (HELIUM_NOISE) block exception for the fixture origin, the window, the worker and both headers report the machine's real value (above 8), so an always-on cap fails, also in a worker. On a machine that reports 8 GB or less with the cap off the check is inconclusive (status `error`), never a pass. | A variant with `--disable-features=HeliumNoise` reports the machine's own bucket in the window, the worker and both headers. |
| `hardening_fingerprinting_media_devices` | Fingerprinting protection | `navigator.mediaDevices.enumerateDevices()` on `a.localhost` with no permission (`hardening/media-devices.html`): with protection on the list is exactly one `audioinput`, one `audiooutput` and one `videoinput`, each with an empty `deviceId`, `label` and `groupId` (issue #202). With the `helium.noise.enabled` pref off and with a per-site `helium_noise` block exception for the fixture origin it equals the real list of the feature-off browser. With a fake camera and microphone and a granted permission (`--use-fake-device-for-media-stream`, `--use-fake-ui-for-media-stream`, and the page calls `getUserMedia`) the protected page sees the same labelled devices, with their ids, as the feature-off browser. | A browser with `--disable-features=HeliumNoise` and no permission shows the machine's own list with empty fields; a list with a label or an id there, or a grant browser with no label, fails the check. On a machine whose real list before permission is already one entry of each kind (a camera, a microphone and a speaker) the pin cannot be told from the machine, so the result is inconclusive, never a pass. The development machine has no camera, so there the real list lacks a `videoinput` and the check can fail an unpatched build. |
| `hardening_fingerprinting_keyboard_layout` | Fingerprinting protection | `navigator.keyboard.getLayoutMap()` on `a.localhost` (`hardening/keyboard-layout.html`): with protection on the promise rejects with `NotSupportedError` and `navigator.keyboard.lock` and `unlock` are functions (issue #203). With the `helium.noise.enabled` pref off and with a per-site `helium_noise` block exception for the fixture origin it returns the same map, with entries, as the feature-off browser. | A browser with `--disable-features=HeliumNoise` must return a real map with entries; a rejection there, or an empty map, fails the check. |
| `hardening_js_optimizer` | JavaScript JIT per site | The JavaScript optimization page loads and its default is on. The JIT is turned off for site a through the Site settings handler (`setOriginPermissions`). Then a hot loop (`hardening/jit.html`) runs at least 2x slower on a than on b, also after a clean restart on the same profile; when one page frames the other site, in either order, the two run at different speeds (so in different processes); a renderer under the browser has `--disable-optimizing-compilers` in its `--js-flags`, and not every renderer has. Site b is not slowed. Each measurement is tied to a renderer by pid (the renderer whose CPU time grew during the loop): it must be one of the renderers started without the optimizing compilers for the site with the JIT off, and not for the other site. The same is judged after a rule written the way the Site settings Add site dialog writes it (`setCategoryPermissionForPattern`, pattern `[*.]a.localhost`, in a profile of its own), and for a rule that names only a subdomain (`s.b.localhost`): both the first visit and a second visit after leaving the page (`about:blank`) run with the JIT off, and site b stays on. The renderer behind a measurement is the one whose CPU time grew most during the loop (at least 5 ticks); this is a proxy, so a busy renderer elsewhere could be named by mistake and the check would fail rather than pass. | A second browser that never changes the setting: a and b run at the same speed and no renderer lacks the optimizing compilers. |
| `hardening_extension_prefs` | Extension lock | An extension with the privacy permission is refused when it writes the WebRTC policy, the preloading option or the third-party cookie setting. A second browser starts with third-party cookies allowed: the extension sets a broad cookie allow (accepted), the user switches to block through the settings page, and a third-party cookie is still blocked, the extension's broad rule reads as gone, its one-host first-party rule and the user's own allow keep working, and the rule comes back when third-party cookies are allowed again (#166). | The same extension changes `referrersEnabled`, blocks cookies and allows one site's own cookies. In the second browser the broad allow lets a third-party cookie through while they are allowed, and a site with no rule is blocked after the switch. |
| `hardening_pref_defaults` | all | The live pref values (read through `chrome.settingsPrivate` on the settings page) equal the defaults in `controls.json`. | A variant that seeds a different WebRTC policy is reported as a mismatch. |
| `hardening_settings_page` | all | `chrome://settings/privacy/hardening` has a row for every control with its default and cost text, and the live controls show the default. | A control id that is not in the table is absent. |
| `hardening_tamper` | all | A page with a user gesture that opens `chrome://settings` or `chrome://flags`, asks for storage access and probes cookies changes no hardened default. | An ordinary popup does open. |

The allow-then-block step of `hardening_extension_prefs` (#166) passed on a real build with patches 0016 and 0027 on 2026-11-24 (run `20261124T151217Z`, and again `20261124T152745Z` after the blocked-state test moved to the real `CookieSettings`). The second run is recorded as the fixture case `real_train_issue166_build` in `tests/fixtures/hardening/hardening_extension_prefs.json`.

Notes:

- The checks use `chrome://` URLs. If the scheme is renamed (issue #5), change
  `SETTINGS_URL` and `SETTINGS_ROOT` in `checks/hardening/`.
- DNS prefetch has no observable effect when every name resolves locally, so
  `hardening_pref_defaults` covers it through the preloading pref.
- A check that cannot show its own negative control fails. It never passes
  because nothing was seen.
- `tests/fixtures/hardening/*.json` hold the observations that `judge()` is
  tested against. They were written from what each browser feature is meant to
  do, before a hardened build existed. Replace them with observations from a
  real run (the `data` field of each check in `results.json`) after the first
  train build, and keep the failing cases.

### Variants and probes

`session.variant(extra_flags, prefs)` starts a second browser for a negative
control: a fresh throwaway profile with `prefs` seeded into
`Default/Preferences`, the main run's flags plus `extra_flags`, the same
fixture server. It is stopped and its profile deleted when the block ends, also
after an error. Variant browser logs are `browser-stderr-variant-<n>.log`.
To restart a browser on the same profile, make one with `with session.new_profile() as p:` and
pass it as `session.variant(flags, profile=p)` for each launch (the profile is deleted when the
`new_profile` block ends). After a variant block, its `netlog` holds that launch's NetLog records.
`with session.incognito() as inc:` opens a page in a new off-the-record browser context of the same browser (CDP `Target.createBrowserContext`) and disposes it when the block ends, also after an error; every call is a fresh context with its own seeds and in-memory settings. `inc` has the session methods (`navigate_url`, `evaluate`, ...). Variant sessions have `browser_pid`; `procmem.renderer_modes(pid)` reads
the renderers under it from `/proc` and says which run without the optimizing compilers.
`session.stun_probe()` is a loopback STUN server (so ICE gathering has a server). `session.tcp_probe()` is a loopback listener that counts connections (to see
preconnects). Other helpers: `session.navigate_url(url)` (a failed navigation
is returned as `{"error": ...}`), `session.wait_for(js)`, `session.targets()`,
and `evaluate(js, await_promise=True, user_gesture=True)`.

The fixture server also serves `/hardening/echo` (the request's cookie and
host) and `/hardening/set-cookie` (a `SameSite=None; Secure` cookie), and each
entry in `network.fixture_requests` now has `cookie`, `sec_purpose` and
`purpose`.

### The `ad_blocking` check

**Status:** Helium's bundled uBlock Origin is removed (patches dropped, asset download skipped; see
[helium-dependency-ledger.md](helium-dependency-ledger.md)), so on a real Aerie build this check can pass and
credit the blocking to the Aerie engine. The `mv2_extension` check proves the other half: Manifest V2 still works.
On a build that still has uBlock Origin, or on stock Chromium or Helium, it fails, which is the control.

The Bench resolves nothing but loopback, so an ad URL that is not blocked fails with
`net::ERR_NAME_NOT_RESOLVED` and shows in the NetLog, while a blocked one fails with
`ERR_BLOCKED_BY_CLIENT` and never reaches the network stack. The check reads that
difference. Stock Chromium and Helium (without the engine) fail it, which is the point;
this is the control. No traffic leaves the machine either way.

A build that still shipped uBlock Origin would block the same URLs with the same error. So a pass also needs the engine's own signals, read through DevTools
`Browser.getHistogram`: `Aerie.Adblock.EngineLoadSuccess` with a true sample and no false
one, and at least as many true `Aerie.Adblock.RequestBlocked` samples as the page has
expected-blocked URLs. A request that uBlock Origin stops never reaches the engine.

The page names real hosts, so it is the one fixture that references external URLs. A test
(`tests/test_bench_ad_blocking.py`) keeps that to `fixtures/blocking/` and to the hosts in
`expected.json`. The URLs are long-lived rules of big ad and analytics hosts. If a list
update ever unblocks one, the check fails and says which.

`checks[].data` also records, with no threshold:

| Field | Meaning |
| --- | --- |
| `metrics.page_timing` | `dom_content_loaded_ms`, `load_event_ms`, `response_end_ms` of the fixture page (Navigation Timing). |
| `metrics.resource_entries` | Number of resource timing entries. |
| `metrics.memory` | `total_kb` and a per-process list: resident memory of the browser's whole process tree (Linux, from `/proc`). |
| `metrics.engine_load` | Count, sum and mean in ms of the histogram `Aerie.Adblock.EngineLoadTime` (`null` if the browser has no such histogram). |

The check writes `ad_blocking-recording.json` (the DevTools events, the NetLog URLs, the
fixture server paths) to the results directory. The tests judge such recordings
(`tests/data/ad_blocking/`); to refresh them from a real run, copy a passing recording over
`pass.json`.

### The `adblock_score` check

Issue #155. It tracks how well Aerie blocks ads with a test in the style of https://adblock.turtlecute.org
(source: github.com/Turtlecute33/adblocktest), so the build train has a number to compare before and after changes to the
filter lists and the engine. Run it with `./aerie bench --check adblock_score`. There are two modes.

**Offline score (every train).** The test's host list (ad, analytics, error-tracker, social-tracker and device-maker hosts,
grouped in categories) is not in this repo: it is CC BY-NC-SA 4.0. `tools/aerie_bench/adblock_hosts.lock.json` pins its
URL (a commit of the source repository, so the bytes do not change), sha256, size and date. At run time the Bench downloads
the list, and refuses it unless it is https (no redirect to http, like `./aerie lists update`) and has the pinned size and
sha256. A verified download is cached in `<build root>/downloads/adblock-hosts-<sha256>.txt` (`./aerie prune` keeps the
current one). A train without a network uses that verified copy. With neither a network nor a verified copy the check
reports `skip` and says why; it never passes silently. A download that does not match the pin is an `error`, not a skip.

Every listed host is mapped to the loopback fixture server with `--host-resolver-rules` in a browser of its own (the shared browser's NetLog, which `zero_traffic` and `widevine_opt_in` judge, never holds these requests), and the page
`/adblock/index.html` sends one request per host, as the source test does: a HEAD `fetch` with `mode: 'no-cors'` for
`/fakepage.html`. The request goes over plain http to the fixture server, because that server is http. A host rule such as `||host^` matches either scheme; a rule anchored to `https://` would not match here. The check reads each request's outcome from DevTools and from the fixture server's log:

| Outcome | Meaning |
| --- | --- |
| blocked | DevTools reports `net::ERR_BLOCKED_BY_CLIENT`, the NetLog has no request and no lookup for the host, and the fixture server never saw it. |
| got through | A response arrived, or the fixture server saw the request. |
| leak | Blocked in DevTools but the NetLog or the fixture server saw the host. Fails the check. |
| not judged | Never requested, or failed for another reason. Fails the check, so a broken run never gives a score. |

A host under an HSTS preload entry (`ads.youtube.com`, `ads.pinterest.com`) gets an internal 307 to https from the browser; the check judges the https hop (blocked, or failed because the fixture server speaks http, which counts as got through).

The score is blocked / total, overall and per category, in the check's message and in `checks[].data.score` of
`results.json` (`overall`, `categories`, `blocked_hosts`, `through_hosts`, `unjudged`). The message lists every host that
got through. `data.hostlist` says which list was used (pin, and `download` or `cache`). `data.other_external_hosts` lists NetLog
traffic to hosts that are not in the list; it is recorded, not judged (`zero_traffic` is the check for that).

The check also writes `adblock_score.json` to the results directory. Keep one from a good build as the baseline:

```sh
./aerie bench --check adblock_score --out /path/to/baseline-run      # on a build to compare against
./aerie bench --check adblock_score --adblock-baseline /path/to/baseline-run/adblock_score.json
```

With a baseline the check fails when the overall rate fell by more than 2 percentage points, or when any host that the baseline
blocked and that is still on the list now gets through. Without a baseline it passes and records the score. If the baseline
was recorded with a different list, the message says so and the rates are compared. Negative control: a build with the Filter
Engine off, or a baseline with a higher score, fails the check (the unit tests do both against a fake browser).

Nothing leaves the machine: the only request the Bench makes is the list download. The pinned names resolve to loopback by rule;
every other name still fails to resolve, as in the other checks. `./aerie bench --check zero_traffic` is unaffected.

**What the offline score means.** It measures host blocking only: the share of the listed hosts whose request the browser stops.
The live site also has four page checks, two cosmetic (a static and a dynamic ad box) and two script checks (decoy `ads.js` and
`pagead.js`). They depend on the site's own domain being in a filter list, so they are not reproduced offline, and the offline
number is not the live site's score. The live site's overall score divides by all of its checks, and its bands are 0 to 30, 31 to 60
and 61 or more percent. The offline check does not use the engine's histograms: a request that Helium's bundled blocker stopped
would count too. `ad_blocking` is the check that credits the Aerie engine.

**Moving the pin.** `./aerie bench --adblock-update-pin [COMMIT]` downloads the list at COMMIT (default: the newest commit that changed
it), checks that it parses and that every entry is a plain host name, writes the lock and caches the file. Review the diff of the lock
like a filter-list bump and commit only the lock. A new list changes the host set, so record a new baseline after a move.

**Online run (`--adblock-online SEC`).** Off by default, like `--widevine-online`. With it, a second browser (with the network open;
the main browser stays loopback-only) loads the live `https://adblock.turtlecute.org`, waits up to SEC seconds for the page's test to
finish and reads the page: the totals of `#adb_test_r`, the four page checks, and per category how many vendors had a host get through.
The result is `checks[].data.online` next to the offline score, with `state`: `finished`, `timeout` (the test did not finish), `load_failed`
or `error`. The run is informational. It never changes the check's status, because the site can change; a page that does not load or
never finishes is reported, not raised. The page marks each host with an icon only, so the per-host result is not read, only the vendor
flag. The parser is tested against hand-written fake pages (`tests/data/adblock_online/`, each says it is not a recording). The first real
run has to confirm the markup. Whoever runs it sends a request to the live site, so do not enable it in an environment that must stay offline.

### Workspace isolation

`workspace_isolation` is the proof that M5 has to satisfy ([ADR 0006](adr/0006-workspace-isolation.md),
[threat model](security/workspaces-threat-model.md)). It was written before the feature, like a test before the
code. It runs the same shape of probe for each kind of state:

1. Write a unique token in Workspace X, in one tab.
2. Negative control: read it back in a second tab of X. If that fails, the probe fails with "negative control
   failed", so a leak cannot hide behind a probe that sees nothing.
3. Read it in Workspace Y. It must not be there.
4. Swap X and Y and repeat ("both directions").

**Nothing is expected to fail (issue #348).** `EXPECTED_TO_FAIL` in `tools/aerie_bench/checks/workspace_isolation.py`
is empty and stays empty: a probe that fails fails the run (`fail`, exit 1). While Workspaces were being built the set
listed the probes that were allowed to fail, and the check reported `xfail`; that is over. `--workspaces-enforce` is
the default, and the flag is accepted only so that an old command line still works. A build without the test page
fails every probe ("the Workspace test driver is not available").

**The fixture site.** The fixture server serves a test site under `/ws/` (`tools/aerie_bench/fixtures/ws/` and the
routes in `fixtures.py`): a login (a session cookie from `/ws/login` and localStorage), a service worker, a shared
worker, a cacheable and slow resource (`/ws/cached`), HTTP basic auth (`/ws/auth/<tag>/login`, and a probe that never
challenges), a page that visits and a page that styles `:visited`. The site's main origin is
`http://localhost:<port>`. Its second origin is the https twin on a second loopback port: `FixtureServer.enable_tls()`
makes a self-signed certificate with the `openssl` command and the check passes its public key hash to the browser as
`--ignore-certificate-errors-spki-list`, so the browser accepts that one key and no other. It sends the HSTS
header. Chromium ignores HSTS headers for `*.localhost`, so the check also starts the browser with
`--disable-features=IgnoreHSTSForLocalhost`; without it the `hsts` probe's control cannot pass. Paths under `/ws/` keep the connection open, so the Bench can see which socket carried a request; other
paths still close it.

**The driver.** Aerie has no sidebar yet, so a probe cannot switch Workspaces by clicking. It uses a test page
instead, `chrome://workspace-test`, served only with `--aerie-test-workspaces` (the prototype of train 8 has it;
see `tools/aerie_bench/workspace_driver.py` for the JavaScript calls M5's page has to offer). Probes only use the
`Driver` and `Tab` methods, so the unit tests run them against a fake browser with Workspaces
(`tests/workspace_fakes.py`). Each leak the fake can show has a test that proves the right probe fails.

| Probe | What it proves | ADR 0006 row |
| --- | --- | --- |
| `two_logins` | Story 92: user A in Workspace 1 and user B in Workspace 2, one window, each sees only its own cookie and localStorage. | none |
| `cookies` | A cookie set by the server in one Workspace is not sent from the other. | 1 |
| `dom_storage` | localStorage, sessionStorage, IndexedDB, the file system (OPFS), BroadcastChannel, Web Locks, SharedWorker and blob URLs. WebSQL is gone from Chromium. | 2 |
| `cache_storage` | Cache Storage. | 3 |
| `http_cache` | The standard cache probe: a resource cached in X is fast and answers `only-if-cached` in X; in Y it is a miss, slow, and reaches the server again. | 4 |
| `code_cache` | A layout check only: each Workspace partition has its own `Code Cache` directory in the profile. It does not read cache entries. | 4b |
| `service_workers` | A service worker registered in X is not listed in Y. | 5 |
| `hsts` | An HSTS header seen over https in X upgrades http in X and not in Y. | 6 |
| `dns` | A name resolved in X is in X's host cache and not in Y's. The test page resolves through the Workspace's own resolver and reads its host cache, so `--host-resolver-rules` does not hide it. | 7 |
| `sockets` | The NetLog: no socket carried requests of both Workspaces, and sockets were reused inside each one (the control). Judged after the browser exits. | 8 |
| `http_auth` | Basic credentials entered in X are not sent in Y. | 9 |
| `client_cert` | A client certificate choice stored for a server in X is not remembered in Y. The OS certificate store is shared by design and not probed. | 10 |
| `permissions` | A notification grant made in X reads `default` or `prompt` in Y (decision D2, gap G2). | 11 |
| `fingerprint` | Issue #121: one site shows equal canvas and audio values twice in Workspace X (control), and different canvas and audio values in Y, both ways. Core count may match, because it has only three noised values. It needs protection on; with protection off every Workspace shows the real values and the probe fails. | none |
| `history` | A page that a page of X navigates to is in X's history (waited for, the visit is written a moment later), is absent from Y's, and a link to it is `:visited` on that page in X and not styled `:visited` in Y; the Bench reads the link colour from a screenshot (decision D1, gap G8, issue #345). The visit is made by `location.href` from the page, because the browser keys a visited link by the page it came from. | 12 |
| `omnibox` | A page visited in X is suggested by X's omnibox and not by Y's (decision D1, gap G8, issue #346). The test page runs the history, shortcuts and most visited providers of a real autocomplete query, with the Workspace's newest tab as the visible one. | 12 |
| `preload` | Gap G5: preloading and DNS prefetch stay off, and the loading predictor, which uses the default partition, is not allowed to preconnect. The test page reports the profile's state (`preloadState`: the network prediction option and whether the loading predictor may preconnect). A page in each Workspace (`/ws/preload.html`) carries a link prefetch, a DNS prefetch and a preconnect; the link prefetch and the speculation-rules prefetch (the `PrefetchManager` path) must not reach the fixture server; the probe polls the NetLog until the control name shows, then waits one more second. The Bench's resolver refuses every name but loopback, so the host cache cannot show a DNS prefetch; the NetLog does: after the browser exits the log must never mention the hinted name and must mention a name the page asked for with `fetch` (the control; the page adds the `.workspace-probe.test` suffix itself, because its own address is in the NetLog). Judged in `finalize`, like `sockets`. | 18 |
| `renderer_process` | The two Workspaces have different renderer process ids. | 17 |
| `tab_move` | Story 95: a tab moved to the other Workspace uses that Workspace's login after reload, with no `window.opener` and no sessionStorage. | none |
| `external_link` | Story 94 (decision D4): a link handed over by another app opens a tab in the active Workspace. | 22 |
| `noopener` | `window.open(..., 'noopener')` from a Workspace tab stays in that Workspace (gap G6). | 21 |

A test reads the ADR and fails if a row that says "split" has no probe, if any row is waived (`WAIVED_ROWS` must be empty), if any probe is expected to fail, or if `preload` does not cover row 18.

**Known gaps.** None. Every split row of the ADR has a probe, `WAIVED_ROWS` and `EXPECTED_TO_FAIL` are empty.
Two probes read state that the page cannot reach through a public API, so the network context has two test calls for
them (patch `workspaces/0036`): `GetHostCacheIdForTesting` (a number that names the host cache the context uses) and
`HasClientCertChoiceForTesting` (does that Workspace's session remember a client certificate choice for a server).
`client_cert` makes a real TLS handshake: the fixture server has a second https listener that asks for a client
certificate (`FixtureServer.client_cert_port`), the profile has none, the browser goes on without one and remembers
that for the server in the session of the Workspace that asked, and the probe asks both Workspaces. `dns` cannot look
for a name in the cache: the Bench's resolver rules answer every name but loopback with "not found", and a loopback
name (`*.localhost`) is served without the host cache, so no lookup the Bench can make leaves an entry (the first
version of this probe did a real lookup and its control failed for that reason). So each Workspace makes a real
lookup, then the page names the host cache of each Workspace: the same Workspace must name one cache twice (control)
and the other Workspace must name another. That proves the caches are two objects, which is what ADR 0006 row 7
claims; it does not prove what a lookup writes. The two calls are **not in a release build**: they are marked `[EnableIf=aerie_test_workspaces]` in the mojom, and the C++ under the
buildflag `AERIE_NETWORK_TEST_HOOKS`, both driven by the GN arg `aerie_test_workspaces`.
A release build (`./aerie build --release`, `aerie_test_workspaces = false`) has none of them: not in the interface, not in `NetworkContext`, not
in the test double. A development build has them, behind no switch, and the test page is their only caller. The
`preload` probe reads the profile's state through `preloadState`: whether preloading is on (`IsSomePreloadingEnabled`)
and whether preconnect is allowed (`IsPreconnectAllowed`; the loading predictor always uses the default partition, so
it must not be allowed). Since issue #281 a second switch stands behind the preloading option: "Allow speculative
connections" (`aerie.network.allow_speculative_connections`, off by default), which the request policy in the network
service follows for preconnect, DNS prefetch and predictive prefetch. The probe judges the defaults, where both are off;
it reads the preloading option only, because that option decides whether the loading predictor may preconnect at all, and
`hardening_pref_defaults` checks the switch's default.

**What a Workspace costs (issue #348).** Measured on 2026-12-04, on the development build of the #348 branch as it was
then (Chromium 158, Linux, Xvfb, headed, software compositing), with `prototypes/workspaces/measure/measure.py`
(`--only memory --modes ...`, 3 runs of 5 Workspaces, total PSS of every browser process read after each step;
`--only switch`, 3 runs of 20 switches). The script is a prototype driver, not a Bench check; the numbers are not gated.
The measurement predates the merge of #281 (#364) into the branch. That merge adds one pref, off by default, and no
object per Workspace, so it was not measured again.

| What | Result | Bar |
| --- | --- | --- |
| Workspace overhead: memory per extra Workspace with one visited page, less the same page as a tab in one Workspace | **1.6 MB** (11.8 MB less 10.2 MB, the two rows below): 1.0 MB in the browser process, 0.4 MB in the network service, 0.2 MB other (derived) | under 10 MB: met |
| Memory per extra empty Workspace, `about:blank` tab, no history service yet | 9.0 MB (8.9 to 9.0 over three runs) | for comparison |
| Memory per extra Workspace, one visited blank page (the Workspace has its history service) | 11.8 MB (11.8 to 11.8) | for comparison |
| The same visited page, five tabs in one Workspace (the tab's own renderer, no Workspace overhead) | 10.2 MB (10.0 to 10.3) | for comparison |
| A tab at `about:blank` (renderer only) in one Workspace | 8.3 MB | for comparison |
| Switch between two Workspaces' tabs, median | **1.8 ms** (p95 3.8 ms, 60 switches) | 100 ms: met |

The switch is a tab activation (`workspaceTest.activate`) measured to the shown page's first animation frame, as
in the train 8 report: the build has no Workspace switcher that hides and shows tabs yet, so this is the cost the
Workspace adds to a tab switch, which is none.

How the overhead is derived. Each memory figure is the slope of a series: total PSS after the fifth tab less total
PSS before the first, divided by five, with each step the median of three runs. The 1.6 MB is the slope of "visit, each in a new
Workspace" (11.8 MB) less the slope of "visit, all in one Workspace" (10.2 MB): both series open the same page, so
the difference is what the Workspace adds. The 1.0 MB and 0.4 MB are the same subtraction done per process (the
browser process, the network service process), from the PSS after five Workspaces less the PSS after five tabs in one
Workspace, divided by five. `measure.py` writes only the total, so this split is not in its output. The 0.2 MB
"other" is not measured: it is 1.6 MB less 1.0 MB less 0.4 MB.

The memory bar of issue #348, "under 10 MB per empty Workspace", applies to the Workspace's own overhead, not to
the page's renderer (the maintainer's decision on #348). Of the 11.8 MB that a Workspace with one visited page
costs, 10.2 MB is the tab's own renderer process, which ADR 0006 makes one per site and Workspace on purpose
(constraint 10: a shared process would be a leak), and 1.6 MB is the Workspace: its partition, network context and
history service. Workspace code cannot shrink the renderer. Discarding or hibernating the tabs of a background
Workspace, which would, is issue #363. See `prototypes/workspaces/REPORT.md`, "Follow-up: issue #348".

The `sockets` probe reads the NetLog's source dependencies (URL request, stream job, socket). The parser is tested
on synthetic logs and was checked by hand against one real NetLog from a Bench run (that log is not kept in the repo); it has not seen a log with two
Workspaces.

### Writing a check

A check is a class in `tools/aerie_bench/checks/` registered with
`@register`:

```python
@register
class MyCheck:
    name = "my_check"
    seeds_helium_services = False          # True: seed the services prefs, as above

    def profile_prefs(self, server):       # optional: prefs merged into Default/Preferences
        return {}

    def run(self, session):                # while the browser is live
        session.navigate("/index.html")
        return CheckResult(self.name, "pass", "...")

    def finalize(self, session, result):   # after exit; session.netlog, session.exit are set
        return result
```

Both methods are optional. `Session` offers `navigate(path)`, `evaluate(js)`,
`click(selector)`, `screenshot(name)`, `fixtures.snapshot()`, `client` (raw
CDP) and, after exit, `netlog` and `exit`. Status is `pass`, `fail`, `error`
(an exception) or `skip`. Programmatic entry point:
`aerie_bench.runner.run_bench(binary, scenario, build_root, ...)`.

## Scenarios

```json
{
  "name": "click-through",
  "checks": ["smoke"],
  "steps": [
    {"navigate": "/index.html"},
    {"click": "#go"},
    {"evaluate": "document.getElementById('heading').textContent", "expect": "clicked"},
    {"screenshot": "after-click.png"},
    {"wait_ms": 100}
  ]
}
```

`navigate` takes a fixture path, never a URL. `screenshot` takes a plain `.png`
file name. A scenario with `steps` and no `checks` runs only the steps.

## Sandbox

Chromium's sandbox needs unprivileged user namespaces. On Ubuntu 23.10 and
later, AppArmor restricts them, and an unpacked browser binary aborts with "No
usable sandbox" (the Bench saves this in `browser-stderr.log`). Either install
an AppArmor profile for the binary or pass `--no-sandbox`. The Bench never adds
it on its own.

## Offline and security

- The fixture server binds `127.0.0.1` only; a test checks this.
- Nothing needs credentials or the network, except what `adblock_score` downloads (the pinned
  host list, https only, hash-checked; Bench-only, never the browser) and the opt-in
  `--adblock-online`. Fixtures reference nothing external (a test scans them).
- The CDP channel is a pipe, not a TCP port, so other local users cannot attach.
- The profile is deleted after every run, including after errors.

## Tests

```sh
python3 -m unittest discover -s tests -t . -v
```

The Bench tests run against a fake browser (`tests/bench_fake_browser.py`) that
speaks the pipe protocol. No real browser is needed.
