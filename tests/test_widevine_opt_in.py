"""Widevine opt-in (#7): Bench check, local-state seeding, source gate and repo wiring.

Nothing here starts a browser. The check splits into observe() (drives the browser) and judge()
(pure), like the hardening checks; finalize() reads the NetLog.
"""

import json
import re
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from aerie_bench import checks, profile
from aerie_bench.checks import widevine_opt_in as wv
from aerie_build import treegate

REPO = Path(__file__).resolve().parent.parent

FRESH_OK = {"key_system": {"available": False, "error": "NotSupportedError"}, "listed": False}
CONTROL_OK = {"listed": True}
GOOD = {"main": FRESH_OK, "control": CONTROL_OK}


class JudgeTest(unittest.TestCase):
    def obs(self, main=None, control=None, online=None):
        o = {"main": main or dict(FRESH_OK), "control": control or dict(CONTROL_OK)}
        if online is not None:
            o["online"] = online
        return o

    def test_fresh_profile_without_widevine_passes(self):
        status, detail = wv.judge(self.obs())
        self.assertEqual(status, "pass", detail)
        self.assertIn("absent", detail)

    def test_widevine_available_on_a_fresh_profile_fails(self):
        status, detail = wv.judge(self.obs(main={"key_system": {"available": True}, "listed": False}))
        self.assertEqual(status, "fail")
        self.assertIn("fresh profile", detail)

    def test_widevine_listed_in_components_on_a_fresh_profile_fails(self):
        status, detail = wv.judge(self.obs(main={**FRESH_OK, "listed": True}))
        self.assertEqual(status, "fail")
        self.assertIn("components", detail)

    def test_negative_control_must_show_widevine_when_opted_in(self):
        status, detail = wv.judge(self.obs(control={"listed": False}))
        self.assertEqual(status, "fail")
        self.assertIn("negative control failed", detail)

    def test_page_that_could_not_ask_is_not_a_pass(self):
        status, detail = wv.judge(self.obs(main={"key_system": {"error": "TypeError"}, "listed": False}))
        self.assertEqual(status, "fail")
        self.assertIn("did not answer", detail)

    def test_online_run_requires_widevine_after_opt_in(self):
        self.assertEqual(wv.judge(self.obs(online={"available": True}))[0], "pass")
        status, detail = wv.judge(self.obs(online={"available": False, "error": "NotSupportedError"}))
        self.assertEqual(status, "fail")
        self.assertIn("opted in", detail)


    def test_update_request_body_must_name_only_widevine(self):
        ok = self.obs(online={"available": True})
        ok["online_app_ids"] = {"ids": [wv.WIDEVINE_APP_ID], "readable": 1}
        self.assertEqual(wv.judge(ok)[0], "pass")
        bad = self.obs(online={"available": True})
        bad["online_app_ids"] = {"ids": [wv.WIDEVINE_APP_ID, "hfnkpimlhhgieaddgfemjhofmfblmnib"], "readable": 1}
        status, detail = wv.judge(bad)
        self.assertEqual(status, "fail")
        self.assertIn("hfnkpimlhhgieaddgfemjhofmfblmnib", detail)

    def test_an_unreadable_update_body_is_not_a_pass(self):
        o = self.obs(online={"available": True})
        o["online_app_ids"] = {"ids": [], "readable": 0}
        status, detail = wv.judge(o)
        self.assertEqual(status, "fail")
        self.assertIn("could not read", detail)

    def test_widevine_app_id_is_the_pinned_one(self):
        hdr = (REPO / "overlay/components/aerie_widevine/widevine_opt_in.h").read_text()
        self.assertIn(f'kWidevineAppId[] = "{wv.WIDEVINE_APP_ID}"', hdr)

    def test_toggle_in_a_running_browser_must_list_widevine_like_the_seeded_pref(self):
        o = self.obs()
        o["toggle"] = {"before": False, "pref": True, "listed": True}
        self.assertEqual(wv.judge(o)[0], "pass")
        for bad in ({"before": True, "pref": True, "listed": True},
                    {"before": False, "pref": False, "listed": True},
                    {"before": False, "pref": True, "listed": False}):
            o["toggle"] = bad
            status, detail = wv.judge(o)
            self.assertEqual(status, "fail", bad)
            self.assertIn("toggle", detail)


class AcceptLabelTest(unittest.TestCase):
    def test_the_label_is_the_accept_string_of_the_grdp(self):
        self.assertEqual(wv.accept_label(), "Turn on Widevine")

    def test_it_is_not_the_decline_or_the_body(self):
        label = wv.accept_label()
        self.assertNotIn("No thanks", label)
        self.assertLess(len(label), 40)

    def test_a_grdp_without_the_message_is_an_error(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "x.grdp"
            path.write_text("<grit-part></grit-part>")
            with self.assertRaises(ValueError):
                wv.accept_label(path)


ACCEPTED = {"before": False, "infobar": True, "pressed": True, "pref": True, "listed": True}


class AcceptJudgeTest(unittest.TestCase):
    def verdict(self, accept):
        return wv.judge({**GOOD, "accept": accept})

    def test_pressing_the_button_and_listing_widevine_passes(self):
        status, detail = self.verdict(ACCEPTED)
        self.assertEqual(status, "pass")
        self.assertIn("accepting the prompt", detail)

    def test_no_accept_subcase_is_still_a_pass(self):
        self.assertEqual(wv.judge(GOOD)[0], "pass")

    def test_negative_control_a_button_never_pressed_means_no_opt_in(self):
        status, detail = self.verdict({**ACCEPTED, "pressed": False, "pref": False, "listed": False})
        self.assertEqual(status, "fail")
        self.assertIn("never pressed", detail)

    def test_a_pref_that_is_on_without_a_press_is_not_the_prompt(self):
        status, detail = self.verdict({**ACCEPTED, "pressed": False})
        self.assertEqual(status, "fail")
        self.assertIn("never pressed", detail)

    def test_a_press_that_leaves_the_pref_off_fails(self):
        status, detail = self.verdict({**ACCEPTED, "pref": False, "listed": False})
        self.assertEqual(status, "fail")
        self.assertIn("did not turn the pref on", detail)

    def test_a_pref_on_that_does_not_list_widevine_fails(self):
        status, detail = self.verdict({**ACCEPTED, "listed": False})
        self.assertEqual(status, "fail")
        self.assertIn("chrome://components", detail)

    def test_no_infobar_fails(self):
        status, detail = self.verdict({**ACCEPTED, "infobar": False, "pressed": False, "pref": False,
                                       "listed": False})
        self.assertEqual(status, "fail")
        self.assertIn("never appeared", detail)

    def test_a_pref_already_on_before_proves_nothing(self):
        status, detail = self.verdict({**ACCEPTED, "before": True})
        self.assertEqual(status, "fail")
        self.assertIn("already on", detail)

    def test_an_error_fails_with_its_text(self):
        status, detail = self.verdict({"before": False, "infobar": False, "pressed": False,
                                       "error": "UiDevToolsError: no port"})
        self.assertEqual(status, "fail")
        self.assertIn("UiDevToolsError: no port", detail)


class FakeUi:
    """Stands in for UiDevTools: the button shows up after ``appears_after`` looks."""

    def __init__(self, appears_after=0, label_seen=None):
        self.looks, self.appears_after, self.pressed, self.closed = 0, appears_after, [], False
        self.asked = label_seen if label_seen is not None else []

    def find_by_text(self, text):
        self.asked.append(text)
        self.looks += 1
        return (7, {"Width": "100"}) if self.looks > self.appears_after else None

    def press(self, node_id, props):
        self.pressed.append(node_id)

    def close(self):
        self.closed = True


class AcceptDriverTest(unittest.TestCase):
    def setUp(self):
        for name in ("SETTLE_SECONDS", "INFOBAR_POLL_SECONDS"):
            self.addCleanup(setattr, wv, name, getattr(wv, name))
            setattr(wv, name, 0)

    def drive(self, ui, answers, wait=0.3):
        # answers: the pref before, the pref after the press, the components list text
        browser = ScriptedSession(answers)
        got = wv.accept_prompt(browser, Path("/nonexistent"), connect=lambda path: ui, wait=wait)
        return got, browser

    def test_opens_the_drm_fixture_presses_the_accept_label_and_reads_the_state(self):
        ui = FakeUi()
        got, browser = self.drive(ui, [False, True, "Widevine Content Decryption Module"])
        self.assertEqual(ui.asked, ["Turn on Widevine"])
        self.assertEqual(ui.pressed, [7])
        self.assertTrue(ui.closed)
        self.assertEqual(got, {"before": False, "infobar": True, "pressed": True, "pref": True, "listed": True})
        self.assertIn("/drm.html", browser.navigated)
        self.assertIn("chrome://components", browser.navigated)

    def test_waits_for_the_infobar(self):
        ui = FakeUi(appears_after=2)
        got, _ = self.drive(ui, [False, True, "Widevine"])
        self.assertTrue(got["pressed"])
        self.assertEqual(ui.looks, 3)

    def test_no_button_means_nothing_pressed_and_no_opt_in_is_read(self):
        ui = FakeUi(appears_after=10 ** 6)
        got, _ = self.drive(ui, [False, False], wait=0.6)
        self.assertEqual((got["infobar"], got["pressed"], got["pref"]), (False, False, False))
        self.assertEqual(ui.pressed, [])
        self.assertEqual(wv.judge({**GOOD, "accept": got})[0], "fail")

    def test_a_ui_devtools_error_is_reported_not_raised(self):
        def boom(path):
            raise wv.ui_devtools.UiDevToolsError("no port")
        browser = ScriptedSession([False, False])
        got = wv.accept_prompt(browser, Path("/nonexistent"), connect=boom, wait=0.1)
        self.assertIn("no port", got["error"])
        self.assertFalse(got["pressed"])


class BodyReaderTest(unittest.TestCase):
    @staticmethod
    def doc(body: bytes, host="update.googleapis.com", mode=True):
        import base64
        ev = [{"type": 1, "source": {"id": 7, "type": 2}, "params": {"bytes": base64.b64encode(body).decode()}}] if mode else []
        return {"constants": {"logEventTypes": {"SSL_SOCKET_BYTES_SENT": 1}, "logSourceType": {"SOCKET": 2}},
                "events": ev}

    def test_app_ids_come_from_the_bytes_sent_on_the_requests_socket(self):
        from aerie_bench import netlog
        body = b'POST /service/update2/json HTTP/1.1\r\n\r\n{"request":{"apps":[{"appid":"aaa"},{"appid": "bbb"}]}}'
        parsed = netlog.load(json.dumps(self.doc(body)))
        self.assertEqual(parsed.sent[7], body)
        rec = {"host": "update.googleapis.com", "sockets": [7]}
        ids, readable = netlog.request_app_ids([rec, {"host": "other.example", "sockets": [7]}], parsed.sent,
                                               "update.googleapis.com")
        self.assertEqual((ids, readable), ({"aaa", "bbb"}, 1))

    def test_xml_appid_attribute_is_read_too(self):
        from aerie_bench import netlog
        ids, _ = netlog.request_app_ids([{"host": "h", "sockets": [7]}], {7: b'<app appid="xyz" version="1"/>'}, "h")
        self.assertEqual(ids, {"xyz"})

    def test_no_bytes_means_nothing_readable(self):
        from aerie_bench import netlog
        parsed = netlog.load(json.dumps(self.doc(b"", mode=False)))
        self.assertEqual(netlog.request_app_ids([{"host": "h", "sockets": [7]}], parsed.sent, "h"), (set(), 0))


class NetlogTest(unittest.TestCase):
    def rec(self, host, url=None):
        return {"host": host, "url": url or f"https://{host}/x", "urls": [url or f"https://{host}/x"],
                "external": True}

    def test_blocked_dummy_hosts_are_not_a_fetch(self):
        self.assertEqual(wv.escaped_requests([self.rec("update.9oo91eapis.qjz9zk")]), [])

    def test_real_host_is_a_fetch(self):
        out = wv.escaped_requests([self.rec("dl.example.com")])
        self.assertEqual([r["host"] for r in out], ["dl.example.com"])

    def test_loopback_is_ignored(self):
        r = self.rec("127.0.0.1")
        r["external"] = False
        self.assertEqual(wv.escaped_requests([r]), [])

    def test_finalize_fails_on_a_widevine_request_even_to_a_dummy_host(self):
        res = SimpleNamespace(status="pass", detail="ok", name="widevine_opt_in", data={})
        session = SimpleNamespace(netlog=[self.rec("a.qjz9zk", "https://a.qjz9zk/widevine-cdm.crx")])
        out = wv.WidevineOptIn().finalize(session, checks_result(res))
        self.assertEqual(out.status, "fail")

    def test_finalize_keeps_a_pass(self):
        session = SimpleNamespace(netlog=[self.rec("a.qjz9zk")])
        out = wv.WidevineOptIn().finalize(session, checks_result(SimpleNamespace(
            status="pass", detail="ok", name="widevine_opt_in", data={})))
        self.assertEqual(out.status, "pass")


class HostOutcomesTest(unittest.TestCase):
    """The hosts the opted-in browser reached, as the request policy judged each hop (#280)."""

    @staticmethod
    def rec(*urls, net_error=None, external=True):
        from urllib.parse import urlsplit
        return {"host": urlsplit(urls[0]).hostname, "url": urls[0], "urls": list(urls),
                "net_error": net_error, "external": external}

    def test_counts_requests_per_host_and_marks_them_allowed(self):
        got = wv.host_outcomes([self.rec("https://update.googleapis.com/service/update2/json"),
                                self.rec("https://update.googleapis.com/service/update2/json"),
                                self.rec("http://localhost:1/x", external=False)])
        self.assertEqual(got, [{"host": "update.googleapis.com", "requests": 2, "allowed": 2, "refused": 0}])

    def test_every_redirect_hop_is_a_request_to_its_own_host(self):
        got = wv.host_outcomes([self.rec("https://redirector.gvt1.com/edgedl/a.crx",
                                         "https://r1---sn-abc.gvt1.com/edgedl/a.crx")])
        self.assertEqual(got, [{"host": "r1---sn-abc.gvt1.com", "requests": 1, "allowed": 1, "refused": 0},
                               {"host": "redirector.gvt1.com", "requests": 1, "allowed": 1, "refused": 0}])

    def test_a_policy_refusal_marks_only_the_last_hop_refused(self):
        got = wv.host_outcomes([self.rec("https://dl.google.com/a.crx", "https://x.gvt1.com/a.crx", net_error=-22),
                                self.rec("https://dl.google.com/b.crx", net_error=-22)])
        self.assertEqual(got, [{"host": "dl.google.com", "requests": 2, "allowed": 1, "refused": 1},
                               {"host": "x.gvt1.com", "requests": 1, "allowed": 0, "refused": 1}])

    def test_another_net_error_is_not_a_policy_refusal(self):
        got = wv.host_outcomes([self.rec("https://dl.google.com/a.crx", net_error=-105)])
        self.assertEqual(got, [{"host": "dl.google.com", "requests": 1, "allowed": 1, "refused": 0}])

    def test_the_pass_detail_names_each_host_with_its_count_and_outcome(self):
        o = {"main": dict(FRESH_OK), "control": dict(CONTROL_OK), "online": {"available": True},
             "online_hosts": ["dl.google.com", "update.googleapis.com"],
             "online_host_outcomes": [{"host": "dl.google.com", "requests": 3, "allowed": 2, "refused": 1},
                                      {"host": "update.googleapis.com", "requests": 2, "allowed": 2, "refused": 0}]}
        status, detail = wv.judge(o)
        self.assertEqual(status, "pass")
        self.assertIn("dl.google.com: 3 request(s), 2 allowed, 1 refused", detail)
        self.assertIn("update.googleapis.com: 2 request(s), 2 allowed, 0 refused", detail)


def checks_result(ns):
    from aerie_bench.session import CheckResult
    return CheckResult(ns.name, ns.status, ns.detail, data=ns.data)


class ScriptedSession:
    """evaluate() answers from a queue; variant() hands out a second scripted session."""

    def __init__(self, answers, variant=None):
        self.answers, self.variant_session, self.variants = list(answers), variant, []
        self.fixtures = SimpleNamespace(port=1)
        self.out_dir = Path(tempfile.mkdtemp())
        self.navigated = []

    def navigate(self, path):
        self.navigated.append(path)

    def navigate_url(self, url, wait=None):
        self.navigated.append(url)
        return {"error": None}

    def evaluate(self, expression, await_promise=False, user_gesture=False):
        answer = self.answers.pop(0)
        if "button-check-update" in expression and answer and getattr(self, "on_check_update", None):
            self.on_check_update()
        return answer

    def wait_for(self, expression, timeout=15.0, interval=0.25):
        return True

    def new_profile(self):
        outer = self

        class Prof:
            def __enter__(self_):
                outer.profile = SimpleNamespace(path=Path(tempfile.mkdtemp()))
                return outer.profile

            def __exit__(self_, *a):
                return False
        return Prof()

    def variant(self, extra_flags=(), prefs=None, profile=None):
        self.variants.append(prefs)
        self.variant_flags = getattr(self, "variant_flags", []) + [tuple(extra_flags)]
        if profile is not None and self.variant_session is not None and len(self.variants) == 4:
            # the first online launch "downloads" Widevine once Check for update is pressed: the installer
            # writes the hint file
            self.variant_session.on_check_update = lambda: (
                (profile.path / "WidevineCdm").mkdir(exist_ok=True),
                (profile.path / "WidevineCdm" / wv.HINT_FILE).write_text("{}"))
        outer = self

        class Ctx:
            def __enter__(self_):
                return outer.variant_session

            def __exit__(self_, *a):
                return False
        return Ctx()


class ObserveTest(unittest.TestCase):
    @staticmethod
    def rec(host):
        return {"host": host, "url": f"https://{host}/x", "urls": [f"https://{host}/x"], "external": True}

    def setUp(self):
        old, wv.SETTLE_SECONDS = wv.SETTLE_SECONDS, 0
        self.addCleanup(setattr, wv, "SETTLE_SECONDS", old)

    @staticmethod
    def check(**kwargs):
        check = wv.WidevineOptIn(**kwargs)
        check.ui_connect = lambda path: FakeUi()
        return check

    def test_control_variant_is_seeded_with_the_local_state_opt_in(self):
        main = ScriptedSession([{"available": False, "error": "NotSupportedError"}, "CRLSet Subresource Filter"])
        control = ScriptedSession(["Widevine Content Decryption Module 0.0.0.0", False, None, True, "Widevine",
                                   False, True, "Widevine"])
        main.variant_session = control
        obs = self.check().observe(main)
        self.assertEqual(obs["main"], {"key_system": {"available": False, "error": "NotSupportedError"},
                                       "listed": False})
        self.assertEqual(obs["control"], {"listed": True})
        # the control launch is seeded; the toggle launch starts from a fresh profile and flips the pref
        self.assertEqual(main.variants, [{profile.LOCAL_STATE_KEY: {"aerie": {"widevine": {"enabled": True}}}}, None, None])
        self.assertEqual(obs["toggle"], {"before": False, "pref": True, "listed": True})
        self.assertEqual(obs["accept"], {"before": False, "infobar": True, "pressed": True, "pref": True,
                                         "listed": True})
        # the accept launch has UI DevTools, on a profile of its own; no other launch has it
        self.assertEqual([f for f in main.variant_flags if "--enable-ui-devtools=0" in f],
                         [tuple(wv.ui_devtools.FLAGS)])
        self.assertIn("chrome://settings/", control.navigated)
        self.assertNotIn("online", obs)

    def test_online_option_restarts_after_the_download_and_asks_for_widevine(self):
        main = ScriptedSession([{"available": False}, "CRLSet"])
        control = ScriptedSession(["Widevine", False, None, True, "Widevine", False, True, "Widevine",
                                   True, {"available": False}, {"available": True}])
        control.netlog = [self.rec("update.googleapis.com"), self.rec("edgedl.me.gvt1.com"),
                          self.rec("update.googleapis.com"), {"host": "localhost", "external": False}]
        control.netlog[0]["sockets"] = [5]
        control.netlog_sent = {5: b'{"request":{"apps":[{"appid":"%s"}]}}' % wv.WIDEVINE_APP_ID.encode()}
        main.variant_session = control
        obs = self.check(online_seconds=30).observe(main)
        self.assertEqual(obs["online_app_ids"], {"ids": [wv.WIDEVINE_APP_ID], "readable": 2})
        self.assertEqual(obs["online"], {"available": True})
        self.assertTrue(obs["online_downloaded"])
        # the opted-in launch asks for Widevine on demand, as the Check for update button does: Google
        # throttles a background check ("noupdate", "bandwidth limit") but serves an on-demand one
        self.assertEqual(obs["online_update_requests"], 1)
        self.assertIn("chrome://components", control.navigated)
        self.assertEqual(obs["online_hosts"], ["edgedl.me.gvt1.com", "update.googleapis.com"])
        # one variant session stands in for both launches, so each request is counted twice
        self.assertEqual(obs["online_host_outcomes"],
                         [{"host": "edgedl.me.gvt1.com", "requests": 2, "allowed": 2, "refused": 0},
                          {"host": "update.googleapis.com", "requests": 4, "allowed": 4, "refused": 0}])
        # control launch, toggle launch, then the online launch (opted in), then its restart (prefs kept in the profile)
        self.assertEqual(len(main.variants), 5)
        self.assertIsNone(main.variants[4])
        for flags in main.variant_flags[-2:]:
            self.assertIn("--host-resolver-rules=MAP *.bench.test 127.0.0.1", flags)
            self.assertIn("--net-log-capture-mode=Everything", flags)
            self.assertIn("--disable-quic", flags)
            self.assertFalse(any(f.startswith("--log-net-log=") for f in flags))

    def test_online_option_reports_a_download_that_never_finished(self):
        main = ScriptedSession([{"available": False}, "CRLSet"])
        main.variant_session = ScriptedSession(["Widevine", False, None, True, "Widevine", False, True, "Widevine"]
                                               + [False] * 50)
        main.variant_session.netlog = []
        main.variant = lambda *a, **k: _NullCtx(main.variant_session)  # never writes the hint
        obs = self.check(online_seconds=0.1).observe(main)
        self.assertFalse(obs["online_downloaded"])
        self.assertFalse(obs["online"]["available"])


class _NullCtx:
    def __init__(self, value):
        self.value = value

    def __enter__(self):
        return self.value

    def __exit__(self, *a):
        return False


class RegistryTest(unittest.TestCase):
    def test_registered_with_a_negative_control_and_no_services_seed(self):
        cls = checks.get("widevine_opt_in")
        self.assertFalse(cls.seeds_helium_services)
        self.assertGreater(len(cls.negative_control), 30)


class LocalStateSeedTest(unittest.TestCase):
    def test_local_state_key_goes_to_local_state_not_preferences(self):
        with tempfile.TemporaryDirectory() as root:
            with profile.fresh_profile(Path(root)) as p:
                p.seed_prefs({"a": 1, profile.LOCAL_STATE_KEY: {"aerie": {"widevine": {"enabled": True}}}})
                prefs = json.loads((p.path / "Default" / "Preferences").read_text())
                state = json.loads((p.path / "Local State").read_text())
        self.assertEqual(prefs, {"a": 1})
        self.assertEqual(state, {"aerie": {"widevine": {"enabled": True}}})

    def test_no_local_state_file_unless_asked(self):
        with tempfile.TemporaryDirectory() as root:
            with profile.fresh_profile(Path(root)) as p:
                p.seed_prefs({"a": 1})
                self.assertFalse((p.path / "Local State").exists())


REG_OK = """void RegisterComponentsForUpdate() {
#if BUILDFLAG(ENABLE_WIDEVINE_CDM_COMPONENT)
  // Aerie: Widevine is opt-in.
  aerie_widevine::RegisterWhenEnabled(
      g_browser_process->local_state(),
      base::BindRepeating(&RegisterWidevineCdmComponent, cus));
#endif  // BUILDFLAG(ENABLE_WIDEVINE_CDM_COMPONENT)
}
"""
CFG_OK = """std::vector<GURL> ChromeConfigurator::UpdateUrl() const {
  return {aerie_widevine::ComponentUpdateUrl(g_browser_process->local_state(),
                                    helium::GetComponentUpdateURL(GetProfilePrefs()))};
}

std::vector<GURL> ChromeConfigurator::PingUrl() const {
  return {aerie_widevine::ComponentUpdateUrl(g_browser_process->local_state(),
                                    helium::GetComponentUpdateURL(GetProfilePrefs()))};
}

bool ChromeConfigurator::ShouldSendToServer(const std::string& app_id,
                                            const GURL& url) const {
  return aerie_widevine::ShouldSendToUpdateServer(app_id, url);
}
"""
CHECKER = "components/update_client/update_checker.cc"
CHECKER_OK = """    if (!config_->ShouldSendToServer(app_id, url)) {
      continue;
    }
"""
PINGER = "components/update_client/ping_manager.cc"
PINGER_OK = """  if (!config_->ShouldSendToServer(component.app_id, url)) {
    return;
  }
"""
INSTALLER = "chrome/browser/component_updater/widevine_cdm_component_installer.cc"
INSTALLER_OK = """const uint8_t kWidevineSha2Hash[] = {
    0xe8, 0xce, 0xcf, 0x42, 0x06, 0xd0, 0x93, 0x49, 0x6d, 0xd9, 0x89,
    0xe1, 0x41, 0x04, 0x86, 0x4a};
"""
REG = "chrome/browser/component_updater/registration.cc"
CFG = "chrome/browser/component_updater/chrome_component_updater_configurator.cc"


class GateTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.root = Path(self._tmp.name)

    def write(self, rel, text):
        p = self.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)

    def test_gate_is_in_the_run_list(self):
        self.assertIn(treegate.check_widevine_opt_in, treegate.GATES)

    def test_good_tree_passes(self):
        self.write(REG, REG_OK)
        self.write(CFG, CFG_OK)
        self.write(CHECKER, CHECKER_OK)
        self.write(PINGER, PINGER_OK)
        self.write(INSTALLER, INSTALLER_OK)
        self.assertEqual(treegate.check_widevine_opt_in(self.root, require=True), [])

    def test_update_check_and_ping_must_leave_out_apps_the_embedder_refuses(self):
        for rel, ok in ((CHECKER, CHECKER_OK), (PINGER, PINGER_OK)):
            self.write(rel, ok)
            self.assertEqual(treegate.check_widevine_opt_in(self.root), [], rel)
            self.write(rel, "void F() {}\n")
            out = treegate.check_widevine_opt_in(self.root)
            self.assertEqual([f.gate for f in out], ["widevine_opt_in"], rel)
            self.assertIn("ShouldSendToServer", out[0].message)
            self.write(rel, ok)

    def test_the_configurator_must_answer_through_the_opt_in(self):
        self.write(CFG, CFG_OK.replace("aerie_widevine::ShouldSendToUpdateServer", "Id"))
        out = treegate.check_widevine_opt_in(self.root)
        self.assertEqual([f.gate for f in out], ["widevine_opt_in"])
        self.assertIn("ShouldSendToServer", out[0].message)

    def test_unconditional_registration_fails(self):
        self.write(REG, REG_OK + "\nvoid F() { RegisterWidevineCdmComponent(cus); }\n")
        out = treegate.check_widevine_opt_in(self.root)
        self.assertEqual([f.gate for f in out], ["widevine_opt_in"])
        self.assertIn("unconditionally", out[0].message)

    def test_missing_gate_call_fails(self):
        self.write(REG, "void RegisterComponentsForUpdate() {}\n")
        self.assertEqual(len(treegate.check_widevine_opt_in(self.root)), 1)

    def test_update_url_must_go_through_the_opt_in_for_both_urls(self):
        self.write(CFG, CFG_OK.replace("aerie_widevine::ComponentUpdateUrl", "Id", 1))
        out = treegate.check_widevine_opt_in(self.root)
        self.assertEqual([f.gate for f in out], ["widevine_opt_in"])

    def test_the_pinned_signing_key_hash_must_stay(self):
        self.write(INSTALLER, INSTALLER_OK)
        self.assertEqual(treegate.check_widevine_opt_in(self.root), [])
        self.write(INSTALLER, INSTALLER_OK.replace("0xe8", "0xe9"))
        out = treegate.check_widevine_opt_in(self.root)
        self.assertEqual([f.gate for f in out], ["widevine_opt_in"])
        self.assertIn("signing key", out[0].message)

    def test_the_app_id_constant_must_match_the_pinned_hash(self):
        hdr = "components/aerie_widevine/widevine_opt_in.h"
        ok = 'inline constexpr char kWidevineAppId[] = "oimompecagnajdejgnnjijobebaeigek";\n'
        self.write(hdr, ok)
        self.assertEqual(treegate.check_widevine_opt_in(self.root), [])
        self.write(hdr, ok.replace("oimomp", "oimomq"))
        out = treegate.check_widevine_opt_in(self.root)
        self.assertEqual([f.gate for f in out], ["widevine_opt_in"])
        self.assertIn("kWidevineAppId", out[0].message)

    def test_missing_files_skipped_unless_required(self):
        self.assertEqual(treegate.check_widevine_opt_in(self.root), [])
        self.assertEqual(len(treegate.check_widevine_opt_in(self.root, require=True)), 5)


if __name__ == "__main__":
    unittest.main()
