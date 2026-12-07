"""Workspace isolation (issue #73): nothing crosses between two Workspaces.

Written before the feature. ADR 0006 chose one storage partition per Workspace in one profile; this
suite is the proof M5 had to satisfy. While Workspaces were being built a probe could be listed in
``EXPECTED_TO_FAIL``: the check then reported ``xfail`` and the run stayed green, and a listed probe that passed
made the check fail with ``xpass``. M5 is done (issue #348): the set is empty and the check passes.

What a probe does (the same shape every time, so a leak cannot hide behind a broken probe):

1. Write a unique token in Workspace X, in one tab.
2. Negative control: read it back in a second tab of X. It must be there, or the probe proves nothing.
3. Read in Workspace Y. The token must not be there.
4. Do the same with X and Y swapped ("both directions").

Since issue #348 nothing is expected to fail: every probe is judged for real, ``EXPECTED_TO_FAIL`` and
``WAIVED_ROWS`` are empty, and ``--workspaces-enforce`` is the default.

The browser side is a driver, a small contract that a test build of Aerie has to offer (see
``workspace_driver.py`` and docs/bench.md). Probes only use the ``Driver`` and ``Tab`` methods below,
so they run unchanged against a fake browser in the unit tests.

``ADR_ROWS`` names the row of ADR 0006's shared-state table that each probe proves. A test reads the
ADR and fails if a row marked "split" has no probe and no entry in ``WAIVED_ROWS``.
"""

from __future__ import annotations

import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Protocol

from ..session import CheckResult, Session
from . import register

WS_A, WS_B = "ws1", "ws2"
TEST_FLAG = "--aerie-test-workspaces"
# Chromium ignores Strict-Transport-Security for localhost and *.localhost (crbug.com/41251622), and the
# hsts probe's hosts are *.localhost names (other names get the HTTPS-only warning page instead of http).
# Without this flag the hsts probe's control can never pass.
HSTS_FLAG = "--disable-features=IgnoreHSTSForLocalhost"
VISITED_RGB, UNVISITED_RGB = (255, 0, 0), (0, 0, 255)   # link.html: a:visited and a:link
CACHE_DELAY_MS = 300
PERMISSION = "notifications"


class Tab(Protocol):
    workspace: str
    pid: int | None

    def call(self, fn: str, *args: Any) -> Any: ...          # ``wsProbe[fn](*args)`` on probe.html, awaited
    def navigate(self, url: str) -> dict: ...                # {"error": str | None}
    def reload(self) -> None: ...
    def link_colour(self) -> tuple[int, int, int] | None: ...  # dominant colour of link.html's link
    def window_open_noopener(self, path: str) -> "Tab": ...
    def close(self) -> None: ...


class Driver(Protocol):
    def available(self) -> str | None: ...                   # None, or why the driver cannot be used
    def open(self, url: str, workspace: str) -> Tab: ...
    def move(self, tab: Tab, workspace: str) -> Tab: ...     # the moved tab is a NEW tab (ADR constraint)
    def open_external(self, url: str) -> Tab: ...            # a link handed over by another app
    def activate_workspace(self, workspace: str) -> None: ...
    def set_permission(self, origin: str, name: str, value: str, workspace: str) -> None: ...
    def history(self, workspace: str) -> list[str]: ...      # URLs in that Workspace's history
    def omnibox(self, workspace: str, text: str) -> list[str]: ...  # URLs the omnibox suggests there
    def resolve(self, workspace: str, host: str) -> None: ...       # warm-up only: starts that Workspace's resolver
    def host_cache_id(self, workspace: str) -> str: ...      # text that names the host cache that Workspace uses
    def client_cert_choice(self, workspace: str, host: str, port: int) -> bool: ...  # does that session remember a choice?
    def preload_state(self) -> dict: ...                      # {"preloading": bool, "preconnect_allowed": bool}


@dataclass
class Site:
    origin: str                      # http://localhost:<port>
    host: str                        # localhost
    port: int
    tls_port: int | None = None      # the https twin of the site, for HSTS
    client_cert_port: int | None = None  # an https listener that requests a client certificate
    tls_error: str | None = None

    def url(self, path: str) -> str:
        return self.origin + path


@dataclass
class ProbeResult:
    ok: bool
    detail: str
    observed: dict = field(default_factory=dict)


class World:
    """What a probe may use: the driver, the site, the fixture log and fresh tokens."""

    def __init__(self, driver: Driver, site: Site, paths: Callable[[], list[str]], profile_path: Path | None,
                 netlog_text: Callable[[], str] = lambda: "") -> None:
        self.driver, self.site, self._paths, self.profile_path = driver, site, paths, profile_path
        self.netlog_text = netlog_text   # the NetLog written so far (it is whole only after the browser exits)
        self._tabs: list[Tab] = []
        self._n = 0

    def token(self, label: str) -> str:
        self._n += 1
        return f"{label}-{self._n}"

    def hits(self, fragment: str) -> int:
        """Requests the fixture server has logged whose path contains ``fragment``."""
        return sum(1 for path in self._paths() if fragment in path)

    def requests_to(self, path: str) -> int:
        """Requests the fixture server has logged for exactly ``path`` (with its query)."""
        return sum(1 for logged in self._paths() if logged == path)

    def open(self, path_or_url: str, workspace: str) -> Tab:
        url = self.site.url(path_or_url) if path_or_url.startswith("/") else path_or_url
        tab = self.driver.open(url, workspace)
        self._tabs.append(tab)
        return tab

    def probe_tab(self, workspace: str) -> Tab:
        return self.open("/ws/probe.html", workspace)

    def adopt(self, tab: Tab) -> Tab:
        self._tabs.append(tab)
        return tab

    def close_tabs(self) -> None:
        tabs, self._tabs = self._tabs, []
        for tab in tabs:
            try:
                tab.close()
            except Exception:  # noqa: BLE001 - a tab that is already gone must not hide the verdict
                pass

    def login_both(self) -> None:
        """User A in Workspace 1 and user B in Workspace 2 (cookie and localStorage). Every probe that
        needs the logins does this again, because the probes before it write other tokens in the same stores."""
        for ws, user in ((WS_A, "A"), (WS_B, "B")):
            tab = self.probe_tab(ws)
            tab.call("put", "cookie", user)
            tab.call("put", "localStorage", user)


DIRECTIONS = ((WS_A, WS_B), (WS_B, WS_A))


def _fail(detail: str, **observed) -> ProbeResult:
    return ProbeResult(False, detail, observed)


def _ok(detail: str, **observed) -> ProbeResult:
    return ProbeResult(True, detail, observed)


def _control_failed(what: str) -> ProbeResult:
    return _fail(f"negative control failed: {what}, so the probe cannot see the state it looks for")


# ---------------------------------------------------------------- probes


def _surface_probe(surface: str, *, same_tab: bool = False) -> Callable[[World], ProbeResult]:
    """Write a token in X; X must read it back (control); Y must not read it."""

    def probe(world: World) -> ProbeResult:
        seen_by = {}
        for x, y in DIRECTIONS:
            token = world.token(f"{surface}-{x}")
            writer = world.probe_tab(x)
            writer.call("put", surface, token)
            if same_tab:
                writer.reload()
                reader = writer
            else:
                reader = world.probe_tab(x)
            if reader.call("get", surface) != token:
                return _control_failed(f"{x} could not read back its own {surface}")
            other = world.probe_tab(y).call("get", surface)
            seen_by[f"{x}->{y}"] = other
            if other == token:
                return _fail(f"{surface} written in {x} was readable in {y}", **seen_by)
        return _ok(f"{surface} written in one Workspace is not readable in the other, both ways", **seen_by)

    return probe


def _broadcast_channel(world: World) -> ProbeResult:
    for x, y in DIRECTIONS:
        name, token = world.token("bc"), world.token(f"bc-{x}")
        poster, same, other = world.probe_tab(x), world.probe_tab(x), world.probe_tab(y)
        same.call("bcListen", name)
        other.call("bcListen", name)
        poster.call("bcPost", name, token)
        if token not in same.call("bcReceived", name):
            return _control_failed(f"a second tab of {x} did not get the BroadcastChannel message")
        if token in other.call("bcReceived", name):
            return _fail(f"a BroadcastChannel message from {x} reached {y}")
    return _ok("BroadcastChannel messages stay inside their Workspace, both ways")


def _web_locks(world: World) -> ProbeResult:
    for x, y in DIRECTIONS:
        name = world.token("lock")
        holder, same, other = world.probe_tab(x), world.probe_tab(x), world.probe_tab(y)
        holder.call("lockHold", name)
        if same.call("lockTry", name):
            return _control_failed(f"a second tab of {x} could take a Web Lock that {x} holds")
        if not other.call("lockTry", name):
            return _fail(f"a Web Lock held in {x} was held in {y} too")
    return _ok("a Web Lock held in one Workspace can be taken in the other, both ways")


def _shared_worker(world: World) -> ProbeResult:
    for x, y in DIRECTIONS:
        name = world.token(f"worker-{x}")  # a worker name per direction: the first one is still alive
        first, second, other = world.probe_tab(x), world.probe_tab(x), world.probe_tab(y)
        a, b = first.call("sharedCounter", name), second.call("sharedCounter", name)
        if not (isinstance(a, int) and b == a + 1):
            return _control_failed(f"two tabs of {x} did not share one SharedWorker (counts {a}, {b})")
        c = other.call("sharedCounter", name)
        if c != 1:
            return _fail(f"{y} joined the SharedWorker of {x} (its connection count was {c}, not 1)")
    return _ok("a SharedWorker serves one Workspace only, both ways")


def _blob_urls(world: World) -> ProbeResult:
    for x, y in DIRECTIONS:
        token = world.token(f"blob-{x}")
        maker, same, other = world.probe_tab(x), world.probe_tab(x), world.probe_tab(y)
        url = maker.call("blobMake", token)
        if same.call("blobRead", url) != token:
            return _control_failed(f"a second tab of {x} could not read {x}'s blob URL")
        if other.call("blobRead", url) == token:
            return _fail(f"a blob URL made in {x} was readable in {y}")
    return _ok("a blob URL made in one Workspace is not readable in the other, both ways")


DOM_SURFACES: tuple[tuple[str, Callable[[World], ProbeResult]], ...] = (
    ("localStorage", _surface_probe("localStorage")),
    ("sessionStorage", _surface_probe("sessionStorage", same_tab=True)),
    ("indexedDB", _surface_probe("indexedDB")),
    ("opfs", _surface_probe("opfs")),
    ("broadcastChannel", _broadcast_channel),
    ("webLocks", _web_locks),
    ("sharedWorker", _shared_worker),
    ("blobUrl", _blob_urls),
)


def _dom_storage(world: World) -> ProbeResult:
    """Row 2: localStorage, sessionStorage, IndexedDB, file system (OPFS), BroadcastChannel,
    Web Locks, SharedWorker and blob URLs. WebSQL was removed from Chromium, so there is nothing to probe."""
    failed, passed = [], []
    for name, probe in DOM_SURFACES:
        res = probe(world)
        (passed if res.ok else failed).append(name if res.ok else f"{name}: {res.detail}")
    if failed:
        return _fail("; ".join(failed), passed=passed, failed=failed)
    return _ok("every DOM storage surface is isolated, both ways: " + ", ".join(passed), passed=passed)


def _service_worker(world: World) -> ProbeResult:
    for x, y in DIRECTIONS:
        scope = world.site.url(f"/ws/{x}/")
        registered = world.probe_tab(x).call("swRegister", f"/ws/{x}/")
        if registered != scope:
            return _control_failed(f"{x} could not register a service worker (scope {registered!r})")
        if scope not in world.probe_tab(x).call("swScopes"):
            return _control_failed(f"a second tab of {x} did not list {x}'s service worker")
        if scope in world.probe_tab(y).call("swScopes"):
            return _fail(f"the service worker registered in {x} is listed in {y}")
    return _ok("a service worker registered in one Workspace is not listed in the other, both ways")


def _http_cache(world: World) -> ProbeResult:
    """The standard cache probe: a cached resource is fast and answers ``only-if-cached`` in X;
    in Y the same URL is slow, misses ``only-if-cached`` and reaches the server again."""
    seen = {}
    for x, y in DIRECTIONS:
        ident = world.token(f"cache-{x}")
        path = f"/ws/cached?id={ident}"
        tab = world.probe_tab(x)
        cold = tab.call("fetchCached", ident, CACHE_DELAY_MS)["ms"]
        warm = tab.call("fetchCached", ident, CACHE_DELAY_MS)["ms"]
        if world.hits(path) != 1 or tab.call("fetchOnlyIfCached", ident, CACHE_DELAY_MS) != "hit" \
                or warm > CACHE_DELAY_MS * 0.5:
            return _control_failed(f"{x} did not serve a cached resource from its own cache "
                                   f"(server hits {world.hits(path)}, warm {warm:.0f} ms)")
        other = world.probe_tab(y)
        verdict = other.call("fetchOnlyIfCached", ident, CACHE_DELAY_MS)
        timed = other.call("fetchCached", ident, CACHE_DELAY_MS)["ms"]
        hits = world.hits(path)
        seen[f"{x}->{y}"] = {"cold_ms": cold, "warm_ms": warm, "only_if_cached": verdict, "probe_ms": timed,
                             "server_hits": hits}
        if verdict == "hit":
            return _fail(f"{y} answered a fetch only-if-cached from the cache of {x}", **seen)
        if hits != 2 or timed < CACHE_DELAY_MS * 0.8:
            return _fail(f"{y} fetched a resource {x} had cached without reaching the server "
                         f"(server hits {hits}, {timed:.0f} ms)", **seen)
    return _ok("a resource cached in one Workspace is a cache miss in the other (by timing and by "
               "only-if-cached), both ways", **seen)


def code_cache_dirs(user_data_dir: Path) -> set[Path]:
    """Every ``Code Cache`` directory under the partition directories of the Bench's profile. The Bench
    passes the user data dir; the profile is its ``Default`` directory (``<profile>/Storage/ext``)."""
    root = Path(user_data_dir) / "Default" / "Storage" / "ext"
    return {p for p in root.rglob("Code Cache") if p.is_dir()} if root.is_dir() else set()


def _code_cache(world: World) -> ProbeResult:
    """A layout check: every Workspace partition has its own ``Code Cache`` directory on disk. It does
    not read the cache entries."""
    if world.profile_path is None:
        return _fail("the Bench did not give the check the profile path")
    # Count every partition's directory, not only new ones: earlier probes already opened both
    # Workspaces, so their partitions (and maybe their Code Cache directories) exist by now.
    for ws in (WS_A, WS_B):
        for _ in range(3):
            world.probe_tab(ws).call("loadScript")
    dirs = sorted(code_cache_dirs(world.profile_path))
    owners = {d.parent for d in dirs}
    if len(owners) < 2:
        return _fail(f"{len(owners)} Workspace partition(s) have their own Code Cache directory; two are needed",
                     dirs=[str(d) for d in dirs])
    return _ok(f"two Workspaces have two Code Cache directories ({len(owners)} partitions)",
               dirs=[str(d) for d in dirs])


def _hsts(world: World) -> ProbeResult:
    """X learns HSTS for a host over https; an http request in X is upgraded (control) and in Y it is not.
    An upgrade shows as a request the fixture server never saw: the http port does not speak TLS."""
    site = world.site
    if site.tls_port is None:
        return _fail(f"the https fixture is not available: {site.tls_error or 'TLS was not enabled'}")
    for x, y in DIRECTIONS:
        host = f"hsts-{x}.localhost"
        setter = world.probe_tab(x)
        setter.call("hstsSet", f"https://{host}:{site.tls_port}/ws/hsts")
        for who, expect_upgrade in ((x, True), (y, False)):
            ident = world.token(f"hsts-{who}")
            world.probe_tab(who).navigate(f"http://{host}:{site.port}/ws/ping?id={ident}")
            reached = world.hits(f"/ws/ping?id={ident}") > 0
            if expect_upgrade and reached:
                return _control_failed(f"{x} did not upgrade http://{host} after its own HSTS header")
            if not expect_upgrade and not reached:
                return _fail(f"{y} upgraded http://{host} to https after {x} got an HSTS header for it")
    return _ok("an HSTS header seen in one Workspace does not upgrade requests in the other, both ways")


def _http_auth(world: World) -> ProbeResult:
    for x, y in DIRECTIONS:
        tag = world.token(x).replace("-", "_")  # the credentials are cached per path: one directory for each direction
        world.open(f"http://u:p@{world.site.host}:{world.site.port}/ws/auth/{tag}/login", x)
        if not world.probe_tab(x).call("authProbe", tag):
            return _control_failed(f"{x} did not send the HTTP credentials it had just entered")
        if world.probe_tab(y).call("authProbe", tag):
            return _fail(f"{y} sent HTTP basic credentials that were entered in {x}")
    return _ok("HTTP basic credentials entered in one Workspace are not sent in the other, both ways")


def _permissions(world: World) -> ProbeResult:
    """ADR decision D2, gap G2: a grant made in X reads ``default`` or ``prompt`` in Y."""
    origin = world.site.origin
    for x, y in DIRECTIONS:
        world.driver.set_permission(origin, PERMISSION, "allow", x)
        try:
            own = world.probe_tab(x).call("permission")
            other = world.probe_tab(y).call("permission")
        finally:
            world.driver.set_permission(origin, PERMISSION, "default", x)
        if own != "granted":
            return _control_failed(f"{x} did not read its own {PERMISSION} grant (reads {own!r})")
        if other not in ("default", "prompt"):
            return _fail(f"a {PERMISSION} grant made in {x} reads {other!r} in {y}; it must read default or prompt")
    return _ok("a permission granted in one Workspace reads default or prompt in the other, both ways")


FINGERPRINT_DIFFERS = ("canvas", "audio")  # a hash: two seeds give two values. Core count has 3 values, so it may match.


def _fingerprint(world: World) -> ProbeResult:
    """Issue #121: fingerprinting seeds are keyed on the Workspace as well as the site, so the same site
    looks like two browsers. Control: the same site twice in one Workspace gives equal values (the seed is
    stable, so a difference between Workspaces is the partition and not noise that changes on every read).
    Then the other Workspace must differ in canvas and audio, both ways. With protection off every
    Workspace shows the real values, so the probe fails there too; run it with protection on."""
    seen = {}
    for x, y in DIRECTIONS:
        first, again = world.probe_tab(x).call("fingerprint"), world.probe_tab(x).call("fingerprint")
        if not first.get("canvas") or not first.get("audio"):
            return _control_failed(f"{x} could not compute a canvas and audio value (got {first!r})")
        if first != again:
            return _control_failed(f"the same site gave different values twice in {x} ({first!r} then {again!r})")
        other = world.probe_tab(y).call("fingerprint")
        seen[f"{x}"], seen[f"{y} (read after {x})"] = first, other
        same = [k for k in FINGERPRINT_DIFFERS if other.get(k) == first.get(k)]
        if same:
            return _fail(f"{x} and {y} show the same {' and '.join(same)} value for one site", **seen)
    return _ok("one site shows equal values twice in a Workspace and different canvas and audio values "
               "in the other, both ways", **seen)


def _history(world: World) -> ProbeResult:
    """ADR decision D1, gap G8: history and :visited styling are per Workspace (issue #345)."""
    for x, y in DIRECTIONS:
        tag = world.token(f"hist{x}")
        visited = world.site.url(f"/ws/page.html?v={tag}")
        # A page makes the visit, as a click does: a typed visit has no source page for the visited-link table.
        source = world.probe_tab(x)
        source.call("visit", visited)
        if not _wait_history(world, x, tag):
            return _control_failed(f"{x}'s history does not show a page visited in {x}")
        if any(tag in u for u in world.driver.history(y)):
            return _fail(f"a page visited in {x} is in {y}'s history")
        # Visited-link state reaches the renderer a moment after the visit, so look for a while. The page shows a
        # link to itself, which the browser styles as visited on the page that was visited.
        colour_x = _wait_colour(source.link_colour, VISITED_RGB)
        if not _near(colour_x, VISITED_RGB):
            return _control_failed(f"a link to a page visited in {x} was not styled :visited in {x} (colour {colour_x})")
        colour_y = world.open(f"/ws/link.html?target={visited}", y).link_colour()
        if not _near(colour_y, UNVISITED_RGB):
            return _fail(f"a link to a page visited in {x} is styled :visited in {y} (colour {colour_y})")
    return _ok("history and :visited styling stay inside their Workspace, both ways")


def _omnibox(world: World) -> ProbeResult:
    """ADR decision D1, gap G8: omnibox suggestions are per Workspace (issue #346)."""
    for x, y in DIRECTIONS:
        tag = world.token(f"omni{x}")
        world.open(world.site.url(f"/ws/page.html?v={tag}"), x)
        if not any(tag in u for u in world.driver.omnibox(x, tag)):
            return _control_failed(f"{x}'s omnibox does not suggest a page visited in {x}")
        if any(tag in u for u in world.driver.omnibox(y, tag)):
            return _fail(f"a page visited in {x} is suggested by {y}'s omnibox")
    return _ok("omnibox suggestions stay inside their Workspace, both ways")


def _near(colour, want, tolerance: int = 48) -> bool:
    return colour is not None and all(abs(a - b) <= tolerance for a, b in zip(colour, want))


HISTORY_WAIT_S = 8.0


def _wait_history(world: World, ws: str, tag: str) -> bool:
    """The visit is written when the page commits, a moment after the tab exists."""
    deadline = time.monotonic() + HISTORY_WAIT_S
    while True:
        if any(tag in u for u in world.driver.history(ws)):
            return True
        if time.monotonic() >= deadline:
            return False
        time.sleep(0.25)


def _wait_colour(read, want, seconds: float = 4.0):
    deadline = time.monotonic() + seconds
    while True:
        colour = read()
        if _near(colour, want) or time.monotonic() >= deadline:
            return colour
        time.sleep(0.25)


def _renderer_process(world: World) -> ProbeResult:
    a, b = world.probe_tab(WS_A), world.probe_tab(WS_B)
    if a.pid is None or b.pid is None:
        return _control_failed("the driver did not report the renderer process of a tab")
    if a.pid == b.pid:
        return _fail(f"{WS_A} and {WS_B} share the renderer process {a.pid}")
    return _ok(f"the two Workspaces are in two renderer processes ({a.pid}, {b.pid})")


def _two_logins(world: World) -> ProbeResult:
    """Story 92: user A in Workspace 1 and user B in Workspace 2, one window, nothing crossing."""
    world.login_both()
    for ws, user in ((WS_A, "A"), (WS_B, "B")):
        who = world.probe_tab(ws).call("whoami")
        if who.get("cookie") != user or who.get("localStorage") != user:
            return _fail(f"{ws} should be logged in as {user} and shows {who}")
    return _ok("two logins to one site, in two Workspaces of one window, each see only their own")


def _tab_move(world: World) -> ProbeResult:
    """Story 95: a tab moved to the other Workspace uses that Workspace's login after reload."""
    world.login_both()
    for src, dst, user in ((WS_A, WS_B, "B"), (WS_B, WS_A, "A")):
        tab = world.probe_tab(src)
        tab.call("put", "sessionStorage", "carried")
        moved = world.adopt(world.driver.move(tab, dst))
        moved.reload()
        who = moved.call("whoami")
        if moved.workspace != dst:
            return _fail(f"the tab moved to {dst} reports Workspace {moved.workspace!r}")
        if who.get("cookie") != user or who.get("localStorage") != user:
            return _fail(f"a tab moved from {src} to {dst} should be logged in as {user} and shows {who}")
        if who.get("sessionStorage"):
            return _fail(f"a tab moved from {src} to {dst} kept its sessionStorage")
        if moved.call("hasOpener"):
            return _fail(f"a tab moved from {src} to {dst} still has window.opener")
    return _ok("a tab moved to the other Workspace uses that Workspace's login, with no opener and no sessionStorage")


def _external_link(world: World) -> ProbeResult:
    """Story 94 (decision D4): a link from another app opens a new tab in the active Workspace."""
    world.login_both()
    for ws, user in ((WS_B, "B"), (WS_A, "A")):
        world.driver.activate_workspace(ws)
        tab = world.adopt(world.driver.open_external(world.site.url("/ws/probe.html")))
        if tab.workspace != ws:
            return _fail(f"a link opened from outside Aerie landed in {tab.workspace!r}, the active Workspace is {ws}")
        who = tab.call("whoami")
        if who.get("cookie") != user:
            return _fail(f"a link opened from outside Aerie in {ws} should see user {user} and shows {who}")
    return _ok("a link opened from outside Aerie lands in the active Workspace, with that Workspace's login")


def _dns(world: World) -> ProbeResult:
    """Row 7: two Workspaces do not share a host cache. Each Workspace first resolves a name through its own
    resolver, a warm-up that only starts the resolver (nothing reads its answer and it leaves no cache entry), and
    the test page then says which host cache that Workspace's network context uses. The same Workspace must name
    the same cache twice (control: the answer is stable, so a difference is two caches and not noise) and the
    other Workspace must name another. So a pass shows distinct host-cache identities, no more. The probe cannot
    look for the name in the cache: the Bench's resolver rules answer every name but loopback with "not found", and
    a loopback name is served without the host cache, so no lookup the Bench can make leaves an entry."""
    seen = {}
    for x, y in DIRECTIONS:
        host = f"{world.token(f'dns-{x}')}.localhost"
        world.driver.resolve(x, host)
        first, again = world.driver.host_cache_id(x), world.driver.host_cache_id(x)
        if not first or first != again:
            return _control_failed(f"the host cache of {x} was named {first!r} and then {again!r}")
        other = world.driver.host_cache_id(y)
        seen[x], seen[y] = first, other
        if not other or other == first:
            return _fail(f"{x} and {y} use the same host cache ({first})" if other else f"{y} has no host cache", **seen)
    return _ok("the two Workspaces' network contexts have distinct host-cache identities", **seen)


def _wait(read: Callable[[], Any], seconds: float = 5.0):
    """The first true answer of ``read``, or its last answer when the time is up."""
    deadline = time.monotonic() + seconds
    while True:
        value = read()
        if value or time.monotonic() >= deadline:
            return value
        time.sleep(0.2)


def _client_cert(world: World) -> ProbeResult:
    """Row 10: the certificate choice made for a server in X is remembered in X and not in Y. The choice is made
    by a real handshake: the fixture's second https listener asks for a client certificate, the profile has none,
    and the browser goes on without one and remembers that for the server in the session of the Workspace that
    asked. (The OS certificate store itself is shared by design and is not probed.) A server name per direction,
    because a choice is kept per server."""
    port = world.site.client_cert_port
    if port is None:
        return _fail("the https listener that asks for a client certificate is not available: "
                     f"{world.site.tls_error or 'TLS was not enabled'}")
    for x, y in DIRECTIONS:
        host = f"cert-{world.token(x)}.localhost"
        world.open(f"https://{host}:{port}/ws/ping?id={host}", x)
        if not _wait(lambda: world.driver.client_cert_choice(x, host, port)):
            return _control_failed(f"{x} did not remember a certificate choice after a handshake with {host}")
        if world.driver.client_cert_choice(y, host, port):
            return _fail(f"the certificate choice made in {x} for {host} is remembered in {y}")
    return _ok("a client certificate choice made by a handshake in one Workspace is not remembered in the other, both ways")


def _noopener(world: World) -> ProbeResult:
    """Gap G6: ``window.open(..., 'noopener')`` from a Workspace tab stays in that Workspace."""
    world.login_both()
    for ws, user in ((WS_A, "A"), (WS_B, "B")):
        child = world.adopt(world.probe_tab(ws).window_open_noopener("/ws/probe.html"))
        who = child.call("whoami")
        if child.workspace != ws or who.get("cookie") != user:
            return _fail(f"a noopener window from {ws} opened in {child.workspace!r} and sees {who}")
    return _ok("a noopener window opened from a Workspace tab stays in that Workspace")


PRELOAD_SUFFIX = ".workspace-probe.test"
PRELOAD_WAIT_S = 10.0   # at most this long for the control name to reach the NetLog (the proof that the window elapsed)
PRELOAD_GRACE_S = 1.0   # then this much longer: a hint that is followed shows within moments of the page's own request


def _preload(world: World) -> ProbeResult:
    """Gap G5 (row 18): preloading and DNS prefetch are off, so nothing speculative runs, and the loading
    predictor, which always uses the default partition, is not allowed to preconnect. Two parts. Now: the driver
    reports the browser's own state, and a page in each Workspace carries a link prefetch and a speculation-rules
    prefetch (the PrefetchManager path), which must not reach the server. After the browser exits
    (``judge_preload``): the NetLog never mentions the name that a DNS prefetch and a preconnect named, while it
    does mention a name the page really asked for (the control). The probe waits until the control name is in the
    NetLog written so far, which shows that the page's requests have been made, then a grace period."""
    state = world.driver.preload_state()
    if not isinstance(state, dict) or "preloading" not in state or "preconnect_allowed" not in state:
        return _control_failed("the driver did not report whether preloading and preconnect are allowed")
    if state["preloading"]:
        return _fail("preloading is on: a link prefetch, a DNS prefetch and a preconnect would be followed")
    if state["preconnect_allowed"]:
        return _fail("preconnect is allowed: the loading predictor would preconnect with the default partition, "
                     "outside every Workspace")
    ident = world.token("preload")
    # The page adds the suffix: its own address is in the NetLog and must not spell either name in full.
    hint, control = f"hint-{ident}", f"control-{ident}"
    ids = {ws: f"{ident}-{ws}" for ws in (WS_A, WS_B)}
    for ws, one in ids.items():
        world.open(f"/ws/preload.html?id={one}&hint={hint}&control={control}", ws)
    seen = _wait(lambda: control + PRELOAD_SUFFIX in world.netlog_text(), PRELOAD_WAIT_S)
    if not seen:
        return _control_failed(f"the NetLog did not show the name the page asked for within {PRELOAD_WAIT_S:.0f} s, "
                               "so the page's requests may not have been made yet")
    time.sleep(PRELOAD_GRACE_S)
    # The two names the page hints, exactly: the link prefetch target and the speculation-rules target ("-sr").
    targets = [f"/ws/preload-target?id={one}{suffix}" for one in ids.values() for suffix in ("", "-sr")]
    prefetched = {path: n for path in targets if (n := world.requests_to(path))}
    if any(prefetched.values()):
        return _fail(f"a link prefetch or a speculation-rules prefetch from a Workspace page reached the server: "
                     f"{prefetched}")
    return _ok("pending: judged from the NetLog after the browser exits",
               hint_host=hint + PRELOAD_SUFFIX, control_host=control + PRELOAD_SUFFIX)


def judge_preload(netlog_text: str, complete: bool, observed: dict) -> ProbeResult:
    """No NetLog event names the hinted host, and some event names the control host, or "nothing named it"
    would hold for a log that records nothing. A DNS prefetch, a preconnect and a lookup of a name all put the
    name in the log (a refused name too: the Bench's resolver answers net::ERR_NAME_NOT_RESOLVED)."""
    if not complete:
        return _fail("the NetLog is incomplete, so a DNS prefetch cannot be ruled out")
    if observed["control_host"] not in netlog_text:
        return _control_failed("the NetLog has no event for the name the page asked for, so it cannot show a DNS prefetch")
    if observed["hint_host"] in netlog_text:
        return _fail(f"{observed['hint_host']} is in the NetLog: a DNS prefetch or a preconnect was followed")
    return _ok("a DNS prefetch and a preconnect named a host and the NetLog never mentions it; it does mention the "
               "name the page asked for (the control)", **observed)


# The sockets probe only creates traffic here; ``finalize`` judges it from the NetLog.
def _sockets_traffic(world: World) -> ProbeResult:
    for ws in (WS_A, WS_B, WS_A, WS_B):
        tab = world.probe_tab(ws)
        for _ in range(3):
            tab.call("ping", ws)
    return _ok("pending: judged from the NetLog after the browser exits")


@dataclass(frozen=True)
class Probe:
    id: str
    title: str
    adr_rows: tuple[str, ...]      # rows of ADR 0006's shared-state table
    run: Callable[[World], ProbeResult]


PROBES: tuple[Probe, ...] = (
    Probe("two_logins", "story 92: two logins in one window", (), _two_logins),
    Probe("cookies", "cookies", ("1",), _surface_probe("cookie")),
    Probe("dom_storage", "localStorage, sessionStorage, IndexedDB, OPFS, BroadcastChannel, Web Locks, "
          "SharedWorker, blob URLs", ("2",), _dom_storage),
    Probe("cache_storage", "Cache Storage", ("3",), _surface_probe("cacheStorage")),
    Probe("http_cache", "HTTP cache (timing and only-if-cached)", ("4",), _http_cache),
    Probe("code_cache", "code cache directories", ("4b",), _code_cache),
    Probe("service_workers", "service workers", ("5",), _service_worker),
    Probe("hsts", "HSTS", ("6",), _hsts),
    Probe("dns", "DNS host cache", ("7",), _dns),
    Probe("sockets", "no connection reuse across Workspaces (NetLog)", ("8",), _sockets_traffic),
    Probe("http_auth", "HTTP auth cache", ("9",), _http_auth),
    Probe("client_cert", "client certificate choices", ("10",), _client_cert),
    Probe("permissions", "permission grants (D2, G2)", ("11",), _permissions),
    Probe("fingerprint", "fingerprinting seeds keyed on the Workspace too (#121)", (), _fingerprint),
    Probe("history", "history and :visited styling (D1, G8)", ("12",), _history),
    Probe("omnibox", "omnibox suggestions (D1, G8)", ("12",), _omnibox),
    Probe("preload", "preloading and DNS prefetch off, no loading predictor (G5)", ("18",), _preload),
    Probe("renderer_process", "one renderer process per Workspace", ("17",), _renderer_process),
    Probe("tab_move", "story 95: a moved tab uses the new Workspace's login", (), _tab_move),
    Probe("external_link", "story 94: an external link lands in the active Workspace", ("22",), _external_link),
    Probe("noopener", "noopener window stays in its Workspace", ("21",), _noopener),
)
PROBE_IDS = tuple(p.id for p in PROBES)

# ADR rows marked "split" that this suite cannot probe, with the reason. Empty: every split row has a probe.
WAIVED_ROWS: dict[str, str] = {}

# Probes that may still fail, and why. Empty since issue #348: the partition (#343), the permission split (#344),
# history (#345), the omnibox (#346) and the test hooks for the host cache and the client certificate choice
# (#348) closed every probe. A leak that a probe finds is a bug to fix, not an entry for this set.
EXPECTED_TO_FAIL: frozenset[str] = frozenset()

# Probes that only make traffic while the browser runs; ``finalize`` judges them from the NetLog after it exits.
PENDING_PROBES = ("sockets", "preload")


# ---------------------------------------------------------------- sockets (after exit)


def judge_sockets(records: list[dict], complete: bool) -> ProbeResult:
    """No socket carried a request of both Workspaces. Control: inside one Workspace sockets are
    reused, otherwise "no shared socket" would hold for any browser that never reuses one."""
    by_ws: dict[str, list[list[int]]] = {WS_A: [], WS_B: []}
    for r in records:
        url = r.get("url", "")
        for ws in by_ws:
            if f"/ws/ping?w={ws}" in url:
                by_ws[ws].append(r.get("sockets", []))
    if not complete:
        return _fail("the NetLog is incomplete, so socket reuse cannot be judged")
    for ws, socks in by_ws.items():
        if not socks or not any(socks):
            return _fail(f"the NetLog has no socket for the requests of {ws} ({len(socks)} requests)")
    used = {ws: {s for socks in lst for s in socks} for ws, lst in by_ws.items()}
    for ws, lst in by_ws.items():
        if len(used[ws]) >= len(lst):
            return _control_failed(f"{ws} used {len(used[ws])} sockets for {len(lst)} requests, none reused")
    shared = sorted(used[WS_A] & used[WS_B])
    if shared:
        return _fail(f"socket(s) {shared} carried requests of both {WS_A} and {WS_B}", shared=shared)
    return _ok(f"{WS_A} used {len(used[WS_A])} socket(s) and {WS_B} {len(used[WS_B])}, none in common; "
               "sockets were reused inside each Workspace")


def _netlog_text(session: Session) -> str:
    """The NetLog file as text, for a probe that looks for one name anywhere in it."""
    text = getattr(session, "netlog_text", None)
    if text is not None:
        return text
    path = getattr(session, "netlog_path", None)
    try:
        return Path(path).read_text(errors="replace") if path else ""
    except OSError:
        return ""


# ---------------------------------------------------------------- the check


def _verdict(probes: dict[str, dict], enforce: bool) -> tuple[str, str]:
    failing = [i for i, p in probes.items() if p["raw"] != "pass"]
    if enforce:
        if failing:
            return "fail", f"{len(failing)} of {len(probes)} isolation probes failed: {', '.join(failing)}"
        return "pass", f"all {len(probes)} isolation probes pass: nothing crosses between two Workspaces"
    xpass = [i for i, p in probes.items() if p["expected_to_fail"] and p["raw"] == "pass"]
    unexpected = [i for i, p in probes.items() if not p["expected_to_fail"] and p["raw"] != "pass"]
    xfail = [i for i, p in probes.items() if p["expected_to_fail"] and p["raw"] != "pass"]
    if xpass or unexpected:
        parts = []
        if xpass:
            parts.append(f"xpass: {', '.join(xpass)} now pass; remove them from EXPECTED_TO_FAIL")
        if unexpected:
            parts.append(f"failed and not expected to: {', '.join(unexpected)}")
        return "fail", "; ".join(parts)
    if xfail:
        return "xfail", (f"expected to fail until Workspaces exist (M5): {len(xfail)} of {len(probes)} probes "
                         "do not pass yet")
    return "pass", f"all {len(probes)} isolation probes pass and none is marked expected to fail"


@register
class WorkspaceIsolation:
    name = "workspace_isolation"
    seeds_helium_services = False
    negative_control = ("Every probe first reads its token back inside the Workspace that wrote it (a second "
                        "tab, or the same tab after a reload), and a socket, cache or HSTS probe that cannot "
                        "see reuse inside one Workspace fails, so a leak cannot hide behind a blind probe.")

    def __init__(self, enforce: bool = True, driver_factory: Callable | None = None) -> None:
        self.enforce = enforce
        self._driver_factory = driver_factory
        self.tls_pin: str | None = None
        self.tls_error: str | None = None
        self._probes: dict[str, dict] = {}

    def browser_flags(self, server) -> tuple[str, ...]:
        """The test switch, trust for the fixture's self-signed certificate (public key pin only), and
        HSTS for *.localhost."""
        flags = [TEST_FLAG]
        try:
            self.tls_pin = server.enable_tls()
            flags += [f"--ignore-certificate-errors-spki-list={self.tls_pin}", HSTS_FLAG]
        except RuntimeError as exc:
            self.tls_error = str(exc)
        return tuple(flags)

    def _site(self, session: Session) -> Site:
        from urllib.parse import urlsplit
        parts = urlsplit(session.fixtures.base_url)

        def https_port(name: str) -> int | None:
            """A port of the fixture's https listeners, or None when TLS did not start."""
            try:
                return getattr(session.fixtures, name)
            except (RuntimeError, AttributeError):
                return None

        return Site(origin=f"http://localhost:{parts.port}", host="localhost", port=parts.port,
                    tls_port=https_port("tls_port"), client_cert_port=https_port("client_cert_port"),
                    tls_error=self.tls_error)

    def _driver(self, session: Session, site: Site) -> Driver:
        if self._driver_factory:
            return self._driver_factory(session, site)
        from ..workspace_driver import ChromeDriver
        return ChromeDriver(session, site)

    def run(self, session: Session) -> CheckResult:
        site = self._site(session)
        driver = self._driver(session, site)
        why = driver.available()
        world = World(driver, site, lambda: [r["path"] for r in session.fixtures.snapshot()],
                      getattr(session, "profile_path", None), lambda: _netlog_text(session))
        for probe in PROBES:
            if why:
                res = _fail(f"the Workspace test driver is not available: {why}")
            else:
                try:
                    res = probe.run(world)
                except Exception as exc:  # noqa: BLE001 - a CDP failure is a failed probe, the rest still run
                    res = _fail(f"{type(exc).__name__}: {exc}")
                finally:
                    world.close_tabs()
            self._probes[probe.id] = self._entry(probe, res)
        return self._result(why)

    def _entry(self, probe: Probe, res: ProbeResult) -> dict:
        # "pending": the probe only made traffic; finalize judges it from the NetLog. Until then it counts as failed.
        return {"title": probe.title, "adr_rows": list(probe.adr_rows), "raw": "pass" if res.ok else "fail",
                "pending": probe.id in PENDING_PROBES and res.ok, "detail": res.detail, "observed": res.observed,
                "expected_to_fail": probe.id in EXPECTED_TO_FAIL}

    def _result(self, driver_problem: str | None = None) -> CheckResult:
        probes = {i: dict(p) for i, p in self._probes.items()}
        for p in probes.values():
            if p["pending"]:
                p["raw"] = "fail"
        status, detail = _verdict(probes, self.enforce)
        for p in probes.values():
            p["status"] = p["raw"] if self.enforce else (
                ("xpass" if p["raw"] == "pass" else "xfail") if p["expected_to_fail"]
                else p["raw"])
        data = {"enforce": self.enforce, "probes": probes, "expected_to_fail": sorted(EXPECTED_TO_FAIL),
                "waived_rows": WAIVED_ROWS, "driver_problem": driver_problem}
        return CheckResult(self.name, status, detail, data=data)

    def finalize(self, session: Session, result: CheckResult) -> CheckResult:
        pending = [i for i in PENDING_PROBES if i in self._probes and self._probes[i]["pending"]]
        if not pending:
            return result
        for ident in pending:
            if ident == "sockets":
                res = judge_sockets(session.netlog, session.netlog_complete)
            else:
                res = judge_preload(_netlog_text(session), session.netlog_complete, self._probes[ident]["observed"])
            self._probes[ident].update(raw="pass" if res.ok else "fail", pending=False, detail=res.detail,
                                       observed=res.observed)
        return self._result(result.data.get("driver_problem"))
