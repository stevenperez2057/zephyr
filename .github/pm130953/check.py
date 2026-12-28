#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the same Zephyr regression against two versions in a disposable CI checkout."""

import json
import os
from pathlib import Path
import subprocess
import sys

BASE = "fec20df432395bd363277e7ac2d98cc3d566b86b"
IMPLEMENTATION = "subsys/pm/device_runtime.c"
TEST_FILE = "tests/subsys/pm/power_domain/src/main.c"
NEW_TEST = "disable_after_turn_on_failure_on_disabled_domain"
SCENARIOS = {
    "pm.power_domain": "Regular",
    "pm.power_domain.isr_safe": "ISR-safe",
    "pm.power_domain.no_pm_device_power_domain": "Power domains disabled",
}


def git(*args):
    return subprocess.check_output(["git", *args])


def run(label):
    output = "twister-" + label
    if Path(output).exists():
        raise RuntimeError(f"Refusing to reuse {output}")
    print(f"::group::Twister {label}", flush=True)
    result = subprocess.run([
        "west", "twister", "-p", "native_sim", "-T", "tests/subsys/pm/power_domain",
        "--outdir", output, "--inline-logs",
    ], env=dict(os.environ, ZEPHYR_BASE=str(Path.cwd())))
    print("::endgroup::", flush=True)
    return Path(output) / "twister.json", result.returncode


def inspect(report, rc, *, before):
    suites = json.loads(report.read_text(encoding="utf-8"))["testsuites"]
    cases = {}
    targets = {}
    for suite in suites:
        if suite["status"] == "filtered":
            continue
        scenario = suite["name"].split("/")[-1]
        if (scenario not in SCENARIOS or scenario in targets or
                suite["platform"].split("/")[0] != "native_sim"):
            raise RuntimeError(f"{report} has an unexpected scenario or platform: {suite['name']}")
        disabled = scenario.endswith(".no_pm_device_power_domain")
        expected = "skipped" if disabled else ("failed" if before else "passed")
        if suite["status"] != ("failed" if expected == "failed" else "passed"):
            raise RuntimeError(f"Unexpected suite status in {report}: {scenario} {suite['status']}")
        if len(suite["testcases"]) != 25:
            raise RuntimeError(f"Expected all 24 existing tests and one regression in {scenario}")
        for case in suite["testcases"]:
            name, status = case["identifier"], case["status"]
            if (scenario, name) in cases:
                raise RuntimeError(f"Duplicate case in {report}: {name}")
            cases[scenario, name] = status
            if name.endswith(NEW_TEST):
                if scenario in targets or status != expected:
                    raise RuntimeError(f"Unexpected result in {report}: {name} {status}")
                targets[scenario] = status
            elif status not in ("passed", "skipped"):
                raise RuntimeError(f"Another test did not pass in {report}: {name} {status}")
        if not any(c["status"] == "passed" and not c["identifier"].endswith(NEW_TEST)
                   for c in suite["testcases"]):
            raise RuntimeError(f"No original tests passed in {scenario}")
    if targets.keys() != SCENARIOS.keys() or (rc != 0) != before:
        raise RuntimeError(f"Could not confirm all three scenarios in {report} (exit {rc})")
    return targets, {k: v for k, v in cases.items() if not k[1].endswith(NEW_TEST)}


def compare(control, fixed):
    old, original = inspect(*control, before=True)
    new, current = inspect(*fixed, before=False)
    if original != current:
        raise RuntimeError("The list of original test results differs between the two runs.")
    rows = [
        "## Zephyr PR #130953 on native_sim", "",
        "Both runs include the same regression test. The control uses the PM source at "
        f"`{BASE[:12]}`.", "",
        "| Regression test | Original PR | Proposed fix |",
        "| --- | --- | --- |",
    ]
    rows.extend(f"| {label} | {old[key]} | {new[key]} |" for key, label in SCENARIOS.items())
    passed = sum(v == "passed" for v in current.values())
    rows.extend(["", f"Original tests across the three configurations had {passed} passes "
                 f"and {len(current) - passed} skips in both runs."])
    return "\n".join(rows) + "\n"


def main():
    if os.environ.get("GITHUB_ACTIONS") != "true" or sys.platform != "linux":
        raise RuntimeError("Run this check in the disposable Linux GitHub Actions checkout.")
    git("merge-base", "--is-ancestor", BASE, "HEAD")
    changed = set(git("diff", "--name-only", BASE, "HEAD").decode().splitlines())
    expected = {IMPLEMENTATION, TEST_FILE, ".github/pm130953/check.py",
                ".github/pm130953/PR130953-test-results.md", ".github/workflows/pm-130953.yml"}
    if changed != expected:
        raise RuntimeError("Unexpected changes relative to the reviewed PR.")
    for path, blob in [(IMPLEMENTATION, "87a896079f808f5582485b4feb108f6c132c5dd1"),
                       (TEST_FILE, "68aa328e49f934520e2929129c70a14461846da5")]:
        if git("hash-object", path).decode().strip() != blob:
            raise RuntimeError(f"Unexpected contents in {path}")
    src = Path(IMPLEMENTATION)
    patched = src.read_bytes()
    original = git("show", f"{BASE}:{IMPLEMENTATION}")
    try:
        src.write_bytes(original)
        control = run("control")
    finally:
        src.write_bytes(patched)
    fixed = run("fixed")
    summary = compare(control, fixed)
    print(summary)
    with Path(os.environ["GITHUB_STEP_SUMMARY"]).open("a", encoding="utf-8") as stream:
        stream.write(summary)


if __name__ == "__main__":
    main()
