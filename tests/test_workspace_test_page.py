"""chrome://workspace-test exists only in test builds, behind --aerie-test-workspaces (issue #343)."""

import re
import unittest
from pathlib import Path

from aerie_build import helium

ROOT = Path(__file__).resolve().parent.parent
PAGE = ROOT / "overlay/chrome/browser/ui/webui/aerie_workspace_test"
PATCHES = ROOT / "patches/workspaces"


class TestPageGateTest(unittest.TestCase):
    def test_the_page_is_served_only_with_the_switch(self):
        text = (PAGE / "aerie_workspace_test_ui.cc").read_text()
        body = re.search(r"IsWebUIEnabled\([^)]*\)\s*\{(.*?)\n\}", text, re.S).group(1)
        self.assertIn("HasSwitch(", body)
        self.assertIn("kTestWorkspacesSwitch", body)
        self.assertNotIn("return true", body)

    def test_the_switch_is_the_one_the_bench_passes(self):
        service = (ROOT / "overlay/chrome/browser/aerie_tab_model/tab_model_service.h").read_text()
        self.assertIn('kTestWorkspacesSwitch[] = "aerie-test-workspaces"', service)
        from aerie_bench.checks import workspace_isolation
        self.assertEqual(workspace_isolation.TEST_FLAG, "--aerie-test-workspaces")

    def test_the_registration_is_compiled_out_without_the_buildflag(self):
        patch = (PATCHES / "0004-register-the-workspace-test-page-in-test-builds.patch").read_text()
        self.assertIn("#if BUILDFLAG(AERIE_TEST_WORKSPACES)", patch)
        self.assertIn("if (aerie_test_workspaces)", patch)

    def test_the_host_cache_and_client_certificate_hooks_are_in_the_series_and_used_by_the_page(self):
        name = "workspaces/0036-add-test-hooks-for-the-host-cache-and-client-certificate-choice.patch"
        self.assertIn(name, (ROOT / "patches/series").read_text().splitlines())
        patch = (ROOT / "patches" / name).read_text()
        for hook in ("AerieSeedHostCacheForTesting", "AerieGetHostCacheHostsForTesting",
                     "AerieRememberClientCertChoiceForTesting", "AerieHasClientCertChoiceForTesting"):
            self.assertIn(hook, patch)
            self.assertIn(hook, (PAGE / "aerie_workspace_test_ui.cc").read_text(), hook)
        self.assertNotIn("HandleNotYet", (PAGE / "aerie_workspace_test_ui.cc").read_text())

    def test_the_preload_state_asks_the_profile_not_a_constant(self):
        text = (PAGE / "aerie_workspace_test_ui.cc").read_text()
        self.assertIn("prefetch::IsSomePreloadingEnabled", text)
        self.assertIn("predictors::IsPreconnectAllowed", text)

    def test_the_page_sources_are_built_only_in_test_builds(self):
        gn = (PAGE / "BUILD.gn").read_text()
        self.assertIn("aerie_test_workspaces", gn)

    def test_an_official_build_turns_the_flag_off_and_a_normal_build_on(self):
        official = helium.gn_args("safe_browsing_mode=0\n", "b=2\n", "x64", None, official=True)
        normal = helium.gn_args("safe_browsing_mode=0\n", "b=2\n", "x64", None)
        self.assertIn("aerie_test_workspaces = false", official.splitlines())
        self.assertIn("aerie_test_workspaces = true", normal.splitlines())

    def test_build_release_turns_the_test_page_off_and_a_plain_build_leaves_it_on(self):
        import os
        import tempfile
        from unittest import mock
        from aerie_build import cli, pipeline
        for argv, want in ((["build", "--release"], "1"), (["build"], None)):
            with tempfile.TemporaryDirectory() as root, \
                    mock.patch.dict(os.environ, {}, clear=False), \
                    mock.patch.object(pipeline, "build", return_value=Path("/x/aerie")):
                os.environ.pop(pipeline.OFFICIAL_BUILD_ENV, None)
                cli.main([*argv[:1], "--build-root", root, *argv[1:]])
                self.assertEqual(os.environ.get(pipeline.OFFICIAL_BUILD_ENV), want, argv)

    def test_configure_refuses_a_release_build_that_would_keep_the_page(self):
        pipe = (ROOT / "tools/aerie_build/pipeline.py").read_text()
        self.assertIn("a release build must have aerie_test_workspaces = false", pipe)

    def test_the_docs_tell_a_release_to_use_the_release_flag(self):
        text = (ROOT / "docs/ci.md").read_text()
        self.assertIn("./aerie build --release", text)
        self.assertIn("aerie_test_workspaces = false", text)

    def test_the_test_page_handlers_log_nothing_about_partitions(self):
        for path in list(PAGE.glob("*.cc")) + list(
                (ROOT / "overlay/chrome/browser/aerie_tab_model").glob("workspace_hook.cc")) + list(
                (ROOT / "overlay/components/aerie_workspaces").glob("*.cc")):
            if path.name.endswith("unittest.cc"):
                continue
            self.assertNotRegex(path.read_text(), r"\b(LOG|VLOG|DLOG)\(", path.name)

    def test_no_new_network_endpoint_is_documented_for_workspaces(self):
        text = (ROOT / "docs/network-endpoints.md").read_text().lower()
        self.assertNotIn("workspace", text)


if __name__ == "__main__":
    unittest.main()
