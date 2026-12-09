"""Shared pieces of the hardening checks.

Every check splits into ``observe(session)`` (drive the browser, return plain JSON data) and
``judge(obs)`` (a pure function from that data to a verdict). The unit tests feed ``judge``
recorded observations: a passing one, a failing one and one where the negative control
failed. The negative control is what proves a check can fail at all, so each check runs it
for real in the same Bench run (in the same browser, or in a ``Session.variant``).
"""

from __future__ import annotations

from typing import Any

from ...session import CheckResult, Session

FIXTURE_TITLE = "Aerie Bench Fixture"
Verdict = tuple[str, str]  # (status, detail)


class HardeningCheck:
    """Base class. Subclasses set ``name``, ``control``, ``negative_control`` and implement
    ``observe`` and ``judge``."""

    name = ""
    control = ""           # id in tools/aerie_hardening/controls.json, or "all"
    negative_control = ""  # one sentence: how this check proves it can fail
    seeds_helium_services = False

    def observe(self, session: Session) -> dict:
        raise NotImplementedError

    @staticmethod
    def judge(obs: dict) -> Verdict:
        raise NotImplementedError

    def run(self, session: Session) -> CheckResult:
        obs = self.observe(session)
        status, detail = self.judge(obs)
        return CheckResult(self.name, status, detail, data=obs)


def site(session: Session, name: str) -> str:
    """Origin of a fixture site that is its own site and is exempt from HTTPS-only mode."""
    return f"http://{name}.localhost:{session.fixtures.port}"


def plain_site(session: Session, name: str) -> str:
    """Origin of a fixture site that HTTPS-only mode does NOT exempt."""
    return f"http://{name}.bench.test:{session.fixtures.port}"


def fixture_hits(session: Session, host: str, path_prefix: str = "") -> list[dict]:
    """Requests the fixture server saw for one Host header value (name:port)."""
    return [r for r in session.fixtures.snapshot()
            if r["host"] == host and r["path"].startswith(path_prefix)]


def page_value(session: Session, expression: str, timeout: float = 15.0) -> Any:
    """Wait until ``window.__done`` is set, then return ``expression``."""
    if not session.wait_for("window.__done === true", timeout=timeout):
        return {"error": "timeout waiting for the fixture page"}
    return session.evaluate(expression)


# Looks inside every shadow root. Prepended to the settings page probes.
DEEP_JS = """
function deepQuery(root, sel) {
  const hit = root.querySelector(sel);
  if (hit) return hit;
  for (const el of root.querySelectorAll('*')) {
    if (el.shadowRoot) {
      const inner = deepQuery(el.shadowRoot, sel);
      if (inner) return inner;
    }
  }
  return null;
}
function deepQueryAll(root, sel, out) {
  out = out || [];
  out.push(...root.querySelectorAll(sel));
  for (const el of root.querySelectorAll('*')) {
    if (el.shadowRoot) deepQueryAll(el.shadowRoot, sel, out);
  }
  return out;
}
"""

INTERSTITIAL_JS = """(() => {
  const proceed = document.querySelector('#proceed-button');
  const wrapper = document.querySelector('.interstitial-wrapper');
  let type = null;
  try { type = (typeof loadTimeData !== 'undefined') ? loadTimeData.getString('type') : null; } catch (e) {}
  return {title: document.title, href: location.href,
          interstitial: !!(proceed && wrapper), type: type,
          proceed_visible: !!(proceed && !proceed.classList.contains('hidden'))};
})()"""


def classify(nav_error: str | None, state: dict | None) -> str:
    """One word for what a navigation ended in: interstitial, loaded, net_error or other."""
    state = state or {}
    if state.get("interstitial"):
        return "interstitial"
    if nav_error:
        return "net_error"
    if state.get("title") == FIXTURE_TITLE:
        return "loaded"
    return "other"


# A failed navigation (also the HTTPS-only warning page, which is a navigation cancelled with
# ERR_BLOCKED_BY_CLIENT) ends in an error document at chrome-error://chromewebdata/. CDP answers
# Page.navigate with the error before that document is in place, so a probe sent at once can read the page
# that was there before (issue #305). The URL alone does not prove the error document is new: after
# back-to-back failed navigations the previous page is a chrome-error page too. So navigate_state marks the
# current document before it navigates, and after a failure waits for an error document that has finished
# loading and does not carry the mark. A newly committed document has a new window, without the mark.
STALE_DOCUMENT_FLAG = "__aerieBenchStaleDocument"
MARK_DOCUMENT_JS = f"window.{STALE_DOCUMENT_FLAG} = true"
ERROR_PAGE_JS = (f"!window.{STALE_DOCUMENT_FLAG} && location.href === 'chrome-error://chromewebdata/' "
                 "&& document.readyState === 'complete'")
ERROR_PAGE_WAIT = 10.0


def navigate_state(session: Session, url: str) -> dict:
    """Navigate and describe the result: {url, outcome, error, state, error_page}. ``error_page`` is None
    after a navigation with no net error; after one, it says whether a new error document appeared before
    the state was read."""
    try:
        session.evaluate(MARK_DOCUMENT_JS)
    except Exception:  # a page that refuses script: the wait below then checks the URL and load state only
        pass
    nav = session.navigate_url(url)
    error_page = None
    if nav["error"] and nav["error"].startswith("net::"):
        error_page = bool(session.wait_for(ERROR_PAGE_JS, timeout=ERROR_PAGE_WAIT))
    try:
        state = session.evaluate(INTERSTITIAL_JS)
    except Exception as exc:  # an error page that refuses script is still data
        state = {"title": None, "interstitial": False, "script_error": str(exc)}
    return {"url": url, "outcome": classify(nav["error"], state), "error": nav["error"], "state": state,
            "error_page": error_page}
