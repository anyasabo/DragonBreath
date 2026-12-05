#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["pyyaml==6.0.4"]
# ///
"""Check that CI runs the same commands as a local run (roadmap B0, D28).

    uv run --script tests/check_workflows.py [--root DIR]

Each command line of a workflow step must be one of these:

- `mise run TASK [ARGS]`, where TASK is a task of mise.toml.
- A call of a task script: a script that a task of mise.toml runs. Example: the ESP-IDF
  container step runs `sh tools/build-firmware.sh release`, as `mise run build:firmware
  release` does.
- A call of a script in tools/ci/. These scripts do only the CI parts: they install a tool
  that mise does not have, or they write the job summary or the release.

A command can start with `VAR=value` assignments and `sudo`. The interpreter `sh`, `bash`
or `python3` is optional. The command lines are the `run:` text of each step, and the
`command:` text of each step that uses espressif/esp-idf-ci-action (it runs in the
ESP-IDF container, which has no mise). Blank lines and comments do not count.

Each `uses:` must name a commit SHA (40 hex digits), not a tag or a branch. A local
action (`./PATH`) and a Docker image with a digest are also allowed.
"""

import argparse
import pathlib
import re
import shlex
import sys
import tomllib

import yaml

ASSIGNMENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*=")
INTERPRETERS = {"sh", "bash", "python3"}
SHA_PIN = re.compile(r"^[^@\s]+@[0-9a-f]{40}$")
DOCKER_DIGEST = re.compile(r"^docker://[^@\s]+@sha256:[0-9a-f]{64}$")


def load_tasks(mise_toml: pathlib.Path) -> tuple[set[str], set[str]]:
    """Return the task names of mise.toml and the scripts that the tasks run."""
    config = tomllib.loads(mise_toml.read_text())
    tasks = config.get("tasks", {})
    scripts: set[str] = set()
    for task in tasks.values():
        run = task.get("run", [])
        for line in [run] if isinstance(run, str) else run:
            if not isinstance(line, str):  # {task = "..."}: a call of a task
                continue
            for word in shlex.split(line):
                if "/" in word and pathlib.PurePosixPath(word).suffix in (".sh", ".py"):
                    scripts.add(word)
    return set(tasks), scripts


def command_lines(text: str) -> list[str]:
    """Split a shell text into its commands: join continued lines, drop blanks and comments."""
    lines: list[str] = []
    current = ""
    for raw in text.splitlines():
        line = raw.strip()
        if current:
            line = current + " " + line
            current = ""
        if line.endswith("\\"):
            current = line[:-1].strip()
            continue
        if line and not line.startswith("#"):
            lines.append(line)
    if current:
        lines.append(current)
    return lines


def check_command(line: str, tasks: set[str], scripts: set[str]) -> str | None:
    """Return None if the command is allowed, else the reason."""
    try:
        words = shlex.split(line, comments=True)
    except ValueError as e:
        return f"cannot parse ({e})"
    if any(op in words for op in ("&&", "||", "|", ";")) or any(
        w.endswith(";") for w in words
    ):
        return "one command for each line: put a list of commands in a task script"
    while words and ASSIGNMENT.match(words[0]):
        words.pop(0)
    if words and words[0] == "sudo":
        words.pop(0)
    if not words:
        return "no command"
    if words[0] == "mise":
        if len(words) >= 3 and words[1] == "run":
            if words[2] in tasks:
                return None
            return f"mise.toml has no task {words[2]!r}"
        return "only `mise run TASK` is allowed"
    if words[0] in INTERPRETERS:
        words.pop(0)
    if not words:
        return "no script"
    script = words[0].removeprefix("./")
    if script in scripts:
        return None
    if script.startswith("tools/ci/"):
        return None
    return "not `mise run TASK`, a task script or a script in tools/ci/"


def check_uses(uses: str) -> str | None:
    if uses.startswith("./") or SHA_PIN.match(uses) or DOCKER_DIGEST.match(uses):
        return None
    return "pin the action by its commit SHA"


def check_workflow(path: pathlib.Path, tasks: set[str], scripts: set[str]) -> list[str]:
    doc = yaml.safe_load(path.read_text())
    errors: list[str] = []
    for job_name, job in (doc.get("jobs") or {}).items():
        for i, step in enumerate(job.get("steps") or []):
            where = f"{path.name}: job {job_name}, step {step.get('name') or i + 1}"
            uses = step.get("uses")
            texts = []
            if uses:
                reason = check_uses(uses)
                if reason:
                    errors.append(f"{where}: {uses}: {reason}")
                if uses.startswith("espressif/esp-idf-ci-action@"):
                    texts.append(str((step.get("with") or {}).get("command", "")))
            if "run" in step:
                texts.append(str(step["run"]))
            for text in texts:
                for line in command_lines(text):
                    reason = check_command(line, tasks, scripts)
                    if reason:
                        errors.append(f"{where}: {line!r}: {reason}")
    return errors


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=pathlib.Path,
                        default=pathlib.Path(__file__).resolve().parents[1])
    args = parser.parse_args(argv)
    tasks, scripts = load_tasks(args.root / "mise.toml")
    workflows = sorted((args.root / ".github" / "workflows").glob("*.y*ml"))
    errors: list[str] = []
    for wf in workflows:
        errors += check_workflow(wf, tasks, scripts)
    for e in errors:
        print(e)
    print(f"workflows: {len(workflows)} files, {len(tasks)} tasks, {len(errors)} errors")
    return 1 if errors or not workflows else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
