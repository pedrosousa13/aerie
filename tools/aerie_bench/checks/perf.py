"""perf: memory after ad-heavy pages, cold and warm startup, Speedometer and JetStream (issue #16), and
startup with three Workspaces and 100 tabs (issue #351).

Writes ``perf.json`` (see perf.py) next to the results. Every metric must be measured: a metric that
cannot be (a benchmark copy missing, a benchmark that errors or times out) fails the check, unless
the run was told to skip the benchmarks (``benchmarks=False``, ``--perf-skip-benchmarks``), which is
recorded in ``skipped``. With a baseline document it fails when a metric regressed past its
threshold; a baseline file that does not exist fails too, unless ``first_run`` is set
(``--perf-first-run``). Not in the default scenario.

Startup with Workspaces: a profile gets three Workspaces (the home one and ``WORKSPACE_IDS``) and
``WORKSPACE_TABS`` tabs spread evenly over them through ``chrome://workspace-test`` (test builds, with
``--aerie-test-workspaces``), then the browser restarts on it with ``--restore-last-session``. The metric is the
warm startup measurement on that profile, once every restored tab is in the browser. Each restart must restore the tabs and must not load a tab of a
Workspace the window does not show (it starts on the home Workspace): a loaded one fails the check. A browser
without Workspaces (``--perf-compare-binary``) skips the metric (``workspace_startup=False``).
"""

from __future__ import annotations

import json
import statistics
import time
from datetime import datetime, timezone
from pathlib import Path

from .. import benchmarks as benchmarks_module
from .. import perf, procmem
from ..session import CheckResult, Session
from . import register

AD_PAGES = ("/perf/ad-heavy-1.html", "/perf/ad-heavy-2.html", "/perf/ad-heavy-3.html")
STARTUP_PAGE = "/index.html"
BENCHMARKS = {"speedometer": "speedometer_score", "jetstream": "jetstream_score"}
# Startup with Workspaces (issue #351).
TEST_WORKSPACES_FLAG = "--aerie-test-workspaces"
RESTORE_FLAG = "--restore-last-session"
WORKSPACE_IDS = ("ws1", "ws2")   # with the home Workspace: three
WORKSPACE_TABS = 100
WORKSPACE_METRIC = "startup_workspaces_ms"
# The page each tab loads; the query tells the tabs apart and marks them in workspaceTest.list().
WORKSPACE_TAB_PAGE = "/index.html?ws-tab="
FETCH_HINT = "run ./aerie bench --download-benchmarks"


def median_ms(values: list[float]) -> float:
    return round(statistics.median(values), 1)


def _restored_too_few(restored: int) -> str:
    """Why a restart that holds only `restored` of the Workspace tabs is not measured."""
    return f"the restart restored {restored} of {WORKSPACE_TABS} Workspace tabs"


@register
class Perf:
    name = "perf"
    seeds_helium_services = False

    def __init__(self, baseline: str | None = None, settle_seconds: float = 3.0, startup_runs: int = 3,
                 benchmarks: bool = True, label: str | None = None, first_run: bool = False,
                 drivers: dict | None = None, workspace_startup: bool = True,
                 workspace_driver=None, workspace_timeout: float = 120.0) -> None:
        self.baseline = baseline
        self.settle = settle_seconds
        self.startup_runs = max(1, startup_runs)
        self.benchmarks = benchmarks
        self.label = label
        self.first_run = first_run
        self.drivers = drivers if drivers is not None else benchmarks_module.DRIVERS
        self.workspace_startup = workspace_startup
        # The chrome://workspace-test driver of a browser; a fake in the unit tests.
        self.workspace_driver = workspace_driver or _chrome_workspace_driver
        # How long the seeding, and each restart, may take to hold every Workspace tab.
        self.workspace_timeout = workspace_timeout

    # -- measurements ------------------------------------------------------------------------------

    def memory_mb(self, session: Session) -> float:
        """Memory after the ad pages, in a browser of its own: the run's shared browser carries what
        the other checks left in it (extra pages, an extension), which is not what a user has."""
        with session.variant() as browser:
            return self._memory_mb(browser)

    def _memory_mb(self, session: Session) -> float:
        for page in AD_PAGES:
            session.navigate(page)
        time.sleep(self.settle)
        tree = procmem.tree_rss_kb(session.browser_pid) if session.browser_pid else None
        if tree is None:
            raise RuntimeError("cannot read the process tree's memory (needs /proc and a browser pid)")
        return round(tree["total_kb"] / 1024.0, 1)

    def startup_ms(self, session: Session) -> tuple[float, float]:
        """(cold, warm): the median over the runs. Cold is a launch on an empty profile; warm is the
        next launch on that profile. The operating system's file cache is not dropped, so cold
        means an empty profile, not an empty disk cache."""
        cold, warm = [], []
        for _ in range(self.startup_runs):
            with session.new_profile() as profile:
                for bucket in (cold, warm):
                    start = time.monotonic()
                    with session.variant(profile=profile) as browser:
                        browser.navigate(STARTUP_PAGE)
                        bucket.append((time.monotonic() - start) * 1000.0)
        return median_ms(cold), median_ms(warm)

    def workspace_startup_ms(self, session: Session) -> tuple[float | None, str]:
        """(median ms, "") over the restarts of a profile with three Workspaces and WORKSPACE_TABS tabs, or
        (None, why) when it could not be measured or a restart loaded a tab of a Workspace it does not show."""
        flag = f"{TEST_WORKSPACES_FLAG}={','.join(WORKSPACE_IDS)}"
        times: list[float] = []
        with session.new_profile() as profile:
            with session.variant(extra_flags=(flag,), profile=profile) as browser:
                why = self._seed_workspace_tabs(browser)
                if why:
                    return None, why
            for _ in range(self.startup_runs):
                start = time.monotonic()
                with session.variant(extra_flags=(flag, RESTORE_FLAG), profile=profile) as browser:
                    # The restore is done when its tabs are in the browser; a page opened before that
                    # could get a window of its own, away from the restored one.
                    why = self._wait_restored(browser)
                    if why:
                        return None, why
                    browser.navigate(STARTUP_PAGE)
                    times.append((time.monotonic() - start) * 1000.0)
                    why = self._check_restored(browser)
                    if why:
                        return None, why
        return median_ms(times), ""

    def _seed_workspace_tabs(self, browser: Session) -> str:
        driver = self.workspace_driver(browser)
        why = driver.available()
        if why:
            return f"cannot open tabs in Workspaces: {why}"
        # The window shows the home Workspace; its tabs (chrome://workspace-test among them) carry its id.
        home = next((t.get("workspace") for t in driver.list() if t.get("workspace")), "")
        if not home:
            return "cannot tell the home Workspace from workspaceTest.list()"
        workspaces = (home, *WORKSPACE_IDS)
        urls = []
        for n in range(WORKSPACE_TABS):
            url = f"{browser.fixtures.base_url}{WORKSPACE_TAB_PAGE}{n}"
            driver.open_background(url, workspaces[n % len(workspaces)])
            urls.append(url)
        # The session must hold every page before the browser closes.
        def not_loaded() -> str:
            committed = {t.get("url") for t in driver.list()}
            missing = [u for u in urls if u not in committed]
            return f"{len(missing)} of {WORKSPACE_TABS} Workspace tabs did not load in time" if missing else ""
        return self._poll(not_loaded, interval=0.25)

    def _wait_restored(self, browser: Session) -> str:
        driver = self.workspace_driver(browser)

        def not_restored() -> str:
            restored = sum(1 for url in driver.page_urls() if WORKSPACE_TAB_PAGE in url)
            return "" if restored >= WORKSPACE_TABS else _restored_too_few(restored)
        return self._poll(not_restored, interval=0.05)

    def _poll(self, missing, interval: float) -> str:
        """Calls `missing` until it returns "" or the Workspace timeout has passed, and returns its last
        answer: "" when nothing is missing, else what is."""
        deadline = time.monotonic() + self.workspace_timeout
        while True:
            why = missing()
            if not why or time.monotonic() >= deadline:
                return why
            time.sleep(interval)

    def _check_restored(self, browser: Session) -> str:
        driver = self.workspace_driver(browser)
        why = driver.available()
        if why:
            return f"cannot read the restored tabs: {why}"
        tabs = [t for t in driver.list() if WORKSPACE_TAB_PAGE in (t.get("url") or "")]
        if len(tabs) < WORKSPACE_TABS:
            return _restored_too_few(len(tabs))
        loaded: dict[str, int] = {}
        for tab in tabs:
            if tab.get("workspace") in WORKSPACE_IDS and tab.get("pid"):
                loaded[tab["workspace"]] = loaded.get(tab["workspace"], 0) + 1
        if loaded:
            return ("the restart loaded tabs of Workspaces the window has not shown: " +
                    ", ".join(f"{ws}: {n}" for ws, n in sorted(loaded.items())))
        return ""

    def run_benchmark(self, session: Session, name: str) -> tuple[float | None, str]:
        """(score, "") or (None, why it could not be measured). Each benchmark gets a fresh browser
        on a fresh profile, with the page in front. In the run's shared browser the page was hidden
        (other checks leave pages and an extension behind): its timers were throttled, it got no
        animation frames, and the benchmarks never finished (issue #16)."""
        driver = self.drivers[name]
        vendor = session.fixtures.vendor_root
        page = driver["entry"].split("?", 1)[0]
        if vendor is None or not (vendor / name / page).is_file():
            return None, f"no local copy of {name} (expected {vendor / name / page if vendor else 'a vendor root'}); {FETCH_HINT}"
        with session.variant() as browser:
            return self._run_benchmark(browser, name, driver)

    def _run_benchmark(self, session: Session, name: str, driver: dict) -> tuple[float | None, str]:
        state = session.foreground()
        if state is not None:
            return None, f"{name}: the page is {state}, not visible, so its timers and animation frames are throttled"
        res = session.navigate_url(f"{session.fixtures.base_url}/vendor/{name}/{driver['entry']}")
        if res["error"]:
            return None, f"{name} did not load: {res['error']}"
        timeout = float(driver.get("timeout_s", 900))
        stall = float(driver.get("stall_s", 180))
        outcome = session.wait_progress(driver["done"], driver.get("progress", "0"), timeout=timeout,
                                        stall=stall, interval=1.0)
        if outcome == "stalled":
            return None, f"{name} made no progress for {stall:g} s"
        if outcome == "timeout":
            return None, f"{name} did not finish within {timeout:g} s"
        score = session.evaluate(driver["score"])
        if not isinstance(score, (int, float)) or isinstance(score, bool) or score <= 0:
            return None, f"{name} gave no usable score ({score!r}); the run errored"
        return round(float(score), 2), ""

    # -- the check ---------------------------------------------------------------------------------

    def run(self, session: Session) -> CheckResult:
        metrics: dict[str, float] = {}
        skipped: dict[str, str] = {}
        failed: dict[str, str] = {}
        metrics["memory_after_ad_pages_mb"] = self.memory_mb(session)
        metrics["startup_cold_ms"], metrics["startup_warm_ms"] = self.startup_ms(session)
        if self.workspace_startup:
            value, why = self.workspace_startup_ms(session)
            if value is None:
                failed[WORKSPACE_METRIC] = why
            else:
                metrics[WORKSPACE_METRIC] = value
        else:
            skipped[WORKSPACE_METRIC] = "a browser without Workspaces (workspace_startup=False)"
        for bench, metric in BENCHMARKS.items():
            if not self.benchmarks:
                skipped[metric] = "benchmarks switched off (--perf-skip-benchmarks)"
                continue
            value, why = self.run_benchmark(session, bench)
            if value is None:
                failed[metric] = why
            else:
                metrics[metric] = value
        doc = {"schema": perf.SCHEMA, "label": self.label, "binary": {"path": session.binary,
               "version": session.binary_version}, "started": datetime.now(timezone.utc).isoformat(timespec="seconds"),
               "metrics": metrics, "skipped": skipped, "failed": failed}
        (session.out_dir / "perf.json").write_text(json.dumps(doc, indent=1) + "\n")
        session.artifacts.append("perf.json")
        data = {"metrics": metrics, "skipped": skipped, "failed": failed}
        summary = ", ".join(f"{k}={v:g}" for k, v in metrics.items())
        if skipped:
            summary += f"; skipped on request: {', '.join(skipped)}"
        if failed:
            return CheckResult(self.name, "fail", summary + "; could not be measured: " + "; ".join(
                f"{k}: {v}" for k, v in failed.items()), data=data)
        if not self.baseline:
            return CheckResult(self.name, "pass", summary + "; no baseline given, nothing compared", data=data)
        try:
            base = perf.load(Path(self.baseline))
        except FileNotFoundError:
            if self.first_run:
                return CheckResult(self.name, "pass", summary + f"; first run, no baseline at {self.baseline} "
                                   "(--perf-first-run)", data=data)
            return CheckResult(self.name, "fail", summary + f"; no baseline at {self.baseline}, so nothing was "
                               "compared. Record one from a main build with --perf-record DIR, or pass "
                               "--perf-first-run for the very first run", data=data)
        except (OSError, ValueError) as exc:
            return CheckResult(self.name, "error", f"cannot read the baseline: {exc}", data=data)
        verdicts = perf.compare(doc, base)
        data["verdicts"] = verdicts
        bad = perf.failures(verdicts)
        if bad:
            return CheckResult(self.name, "fail", "regressed past threshold: " + "; ".join(
                perf.verdict_lines(bad)), data=data)
        return CheckResult(self.name, "pass", summary + "; within thresholds of the baseline", data=data)


def _chrome_workspace_driver(session: Session):
    from ..workspace_driver import ChromeDriver
    return ChromeDriver(session, None)
