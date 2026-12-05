"""Tests of tests/check_workflows.py: each CI command is a mise task or a task script.

The check needs PyYAML. It runs with `uv run --script`, which reads its PEP 723 block.
"""

import pathlib
import shutil
import subprocess
import tempfile
import textwrap
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECK = ROOT / "tests" / "check_workflows.py"

MISE = """\
[tasks."test:host"]
run = "sh tests/run_host_tests.sh"
[tasks."build:firmware"]
run = "sh tools/build-firmware.sh"
[tasks.all]
run = [{task = "test:host"}]
"""

SHA = "3d3c42e5aac5ba805825da76410c181273ba90b1"


def run_check(workflow):
    uv = shutil.which("uv")
    if uv is None:
        raise unittest.SkipTest("uv is not installed")
    with tempfile.TemporaryDirectory() as d:
        root = pathlib.Path(d)
        (root / "mise.toml").write_text(MISE)
        wf = root / ".github" / "workflows"
        wf.mkdir(parents=True)
        (wf / "ci.yml").write_text(textwrap.dedent(workflow))
        return subprocess.run(
            [uv, "run", "--quiet", "--script", str(CHECK), "--root", str(root)],
            capture_output=True, text=True)


def job(steps):
    return "jobs:\n  j:\n    steps:\n" + textwrap.indent(textwrap.dedent(steps), "      ")


class WorkflowCheckTest(unittest.TestCase):
    def assert_ok(self, steps):
        r = run_check(job(steps))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def assert_fails(self, steps, text):
        r = run_check(job(steps))
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn(text, r.stdout)

    def test_mise_task(self):
        self.assert_ok("- run: mise run test:host\n")

    def test_unknown_task(self):
        self.assert_fails("- run: mise run test:nothing\n", "no task 'test:nothing'")

    def test_inline_test_command(self):
        self.assert_fails("- run: python3 -m unittest tests/test_x.py\n", "not `mise run TASK`")

    def test_task_script_with_env_and_args(self):
        self.assert_ok("- run: BUILD_DIR=b sh tools/build-firmware.sh release\n")

    def test_ci_script(self):
        self.assert_ok("- run: sudo sh tools/ci/install-scanners.sh\n")

    def test_two_commands_on_one_line(self):
        self.assert_fails("- run: mise run test:host && echo done\n", "one command for each line")

    def test_comments_and_continuations(self):
        self.assert_ok("""\
            - run: |
                # a comment
                sh tools/build-firmware.sh \\
                  release
            """)

    def test_esp_idf_command(self):
        self.assert_fails(f"""\
            - uses: espressif/esp-idf-ci-action@{SHA}
              with:
                command: idf.py build
            """, "'idf.py build'")
        self.assert_ok(f"""\
            - uses: espressif/esp-idf-ci-action@{SHA}
              with:
                command: sh tools/build-firmware.sh dev
            """)

    def test_action_pin(self):
        self.assert_fails("- uses: actions/checkout@v7\n", "pin the action")
        self.assert_ok(f"- uses: actions/checkout@{SHA} # v7.0.1\n")

    def test_command_substitution_and_redirection(self):
        self.assert_fails("- run: mise run test:host $(curl x)\n", "substitution or redirection")
        self.assert_fails("- run: mise run test:host `curl x`\n", "substitution or redirection")
        self.assert_fails("- run: mise run test:host > out.txt\n", "substitution or redirection")
        self.assert_fails("- run: sh tools/ci/x.sh < in.txt\n", "substitution or redirection")

    def test_parent_directory_in_the_script_path(self):
        self.assert_fails("- run: sh tools/ci/../../evil.sh\n", "'..'")

    def test_step_shell(self):
        self.assert_fails("- run: mise run test:host\n  shell: python\n", "shell")

    def test_reusable_workflow_pin(self):
        r = run_check("jobs:\n  j:\n    uses: org/repo/.github/workflows/x.yml@main\n")
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("pin the action", r.stdout)

    def test_local_action(self):
        """A local composite action: its steps follow the same rules."""
        uv = shutil.which("uv")
        if uv is None:
            raise unittest.SkipTest("uv is not installed")
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            (root / "mise.toml").write_text(MISE)
            wf = root / ".github" / "workflows"
            wf.mkdir(parents=True)
            (wf / "ci.yml").write_text(job("- uses: ./.github/actions/a\n"))
            action = root / ".github" / "actions" / "a"
            action.mkdir(parents=True)
            (action / "action.yml").write_text(
                "runs:\n  using: composite\n  steps:\n    - run: curl x\n      shell: bash\n"
                "    - uses: actions/checkout@v7\n")
            r = subprocess.run([uv, "run", "--quiet", "--script", str(CHECK), "--root", str(root)],
                               capture_output=True, text=True)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("'curl x'", r.stdout)
        self.assertIn("pin the action", r.stdout)

    def test_repo_workflows(self):
        """The workflows of this repo pass."""
        uv = shutil.which("uv")
        if uv is None:
            raise unittest.SkipTest("uv is not installed")
        r = subprocess.run([uv, "run", "--quiet", "--script", str(CHECK)],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
