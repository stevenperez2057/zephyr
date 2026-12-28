# Runtime PM can report a child active after TURN_ON fails

In [Zephyr PR #130953](https://github.com/zephyrproject-rtos/zephyr/pull/130953) at [fec20df43239](https://github.com/nxp-upstream/zephyr/commit/fec20df432395bd363277e7ac2d98cc3d566b86b), a failed power-on can cause `pm_device_runtime_get(child)` to return `-EAGAIN` while `pm_device_runtime_disable(child)` succeeds and marks the same child active.

## Reproduction

1. Start with a suspended parent and an off child. Enable runtime PM on both.
2. Disable runtime PM on the parent. Its resume succeeds, but the child's `TURN_ON` callback returns `-EIO`. The child is now suspended with `PM_DEVICE_FLAG_TURN_ON_FAILED` set.
3. Disable runtime PM on the child. The new regression test calls this directly, without an intervening get.

The [disable path](https://github.com/nxp-upstream/zephyr/blob/fec20df432395bd363277e7ac2d98cc3d566b86b/subsys/pm/device_runtime.c#L884-L914) skips the readiness check when the parent has already left runtime PM. The proposed change lets [runtime_claim_domain()](https://github.com/nxp-upstream/zephyr/blob/fec20df432395bd363277e7ac2d98cc3d566b86b/subsys/pm/device_runtime.c#L232-L258) check readiness for a parent with PM data. A disabled parent needs no new reference.

## Windows host results

The test is `test_disable_after_turn_on_failure_on_disabled_domain` in `tests/subsys/pm/power_domain/src/main.c`.

| Test configuration | Unchanged PR | With the proposed fix |
| --- | --- | --- |
| Regular | FAIL — returned 0, child active | PASS — returned `-EAGAIN`, child suspended |
| ISR-safe | FAIL — returned 0, child active | PASS — returned `-EAGAIN`, child suspended |
| Power domains disabled | Skipped | Skipped |

After the fix, the child keeps runtime PM enabled, with zero usage and no parent claim. After a successful power cycle, retrying the operation succeeds. The 24 existing PR tests across three configurations produced 51 passes, 21 expected skips and no failures on either implementation.

**Test scope.** These are host results from the actual PM C files and test callbacks compiled with MSVC 19.52. A local adapter supplied device dependencies, kernel primitives and cooperative scheduling. Separate Windows-blocked diagnostics are excluded. No hardware or QEMU results are claimed. For the separate Zephyr simulator check, see the [Actions runs on the fork](https://github.com/stevenperez2057/zephyr/actions) and look for **Verify PM 130953**.

To check in a full Zephyr workspace, apply the regression-test hunk alone first, then add the implementation change and repeat the command with a fresh output directory. The [suite](https://github.com/nxp-upstream/zephyr/blob/fec20df432395bd363277e7ac2d98cc3d566b86b/tests/subsys/pm/power_domain/tests.yaml) targets `native_sim`.

```sh
python3 scripts/twister -T tests/subsys/pm/power_domain -p native_sim
```
