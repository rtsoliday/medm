# Test Display Authoring Guide

This file documents the pattern used for `test_Slider.adl`,
`test_ScaleMonitor.adl`, `test_Meter.adl`, and `run_local_ioc.sh` so other
widget test screens can follow the same approach.

## Goals

- Make MEDM vs QtEDM visual differences easy to spot.
- Make behavior differences reproducible in execute mode.
- Keep a deterministic local IOC setup for manual testing.

## ADL Layout Pattern

Use a two-section layout in each widget test screen.

- Section A: visual matrix
- Section B: behavior checks

### Section A (visual matrix)

- Build a compact matrix that varies one or more display attributes:
  - direction/orientation
  - label mode
  - color mode (`static`, `alarm`, `discrete` as applicable)
  - decoration style
- Include a wide range of widget sizes:
  - tiny (font stress)
  - medium (typical usage)
  - large (label/value clipping and scaling stress)
  - narrow vertical where relevant
- Add text headers/row labels so the intent of each row/column is explicit.

### Section B (behavior checks)

- Add text instructions directly in the ADL for manual execute-mode tests.
- Include at least:
  - writable reference widgets
  - or explicit external PV-write steps when the widget is monitor-only
  - `ChoiceButton` controls where appropriate for fast visibility/state toggles
  - disconnected/non-connected widget behavior where relevant
  - alarm-rendering probes where relevant
  - stress geometry widgets
- Add an explicit A/B baseline row where only one variable changes.
  - Example from slider screen: same channel, colors, limits, and precision;
    only `direction` differs.
  - This supports strict visual diffing and isolates regressions.

### ChoiceButton usage (when appropriate)

Use `ChoiceButton` widgets when they improve repeatable execute-mode testing,
especially for visibility logic (`if zero`, `if not zero`, `calc`) and
discrete/alarm color transitions.

- Place `ChoiceButton` controls near the behavior probes they drive.
- Use dedicated control channels (for example, `cb:*`) for toggles instead of
  overloading unrelated matrix PVs.
- Add short on-screen text that names the `ChoiceButton` PVs to toggle.
- Keep manual test instructions explicit about what each toggle validates.
- For monitor-only widget harnesses, `ChoiceButton` widgets may be added as
  auxiliary probes when they reduce manual `cavput` churn; document this in
  Section B text.

## Manual Test Text Conventions

Write short, action-oriented test instructions in the ADL, such as:

- drag/click behavior
- keyboard behavior
- right-click/context dialog behavior
- increment/step behavior
- clipping/overlap/alignment checks

For sliders specifically, call out:

- right-click dialog parity with MEDM in execute mode
- increment changes via preset choices and direct text entry
- no dialog open for disconnected/non-writable cases (match MEDM behavior)

For scale monitors specifically, call out:

- monitor-only behavior (no embedded control widgets in the screen)
- external PV-write steps (for example, `cavput`) used to drive updates
- fill/tick/value redraw parity under repeated value changes

## IOC Initialization Pattern (`run_local_ioc.sh`)

Use deterministic PV initialization before manual testing.

### Required CA environment

Before PV writes, set and export:

- `EPICS_CA_ADDR_LIST=127.0.0.1`
- `EPICS_CA_AUTO_ADDR_LIST=NO`
- `EPICS_CAS_INTF_ADDR_LIST=127.0.0.1`, so the test IOC listens only on
  loopback
- the matching PVA settings (`EPICS_PVA_ADDR_LIST=127.0.0.1`,
  `EPICS_PVA_AUTO_ADDR_LIST=NO`, `EPICS_PVAS_INTF_ADDR_LIST=127.0.0.1`)

Use the numeric loopback address rather than `localhost`, and unset
`EPICS_CA_NAME_SERVERS` and `EPICS_PVA_NAME_SERVERS`, so isolation does not
depend on name resolution or site configuration.

In script form, use a helper (`set_local_ca_env`) and call it before starting
the IOC and before `cavput` initialization loops. The shared suite setup in
`tests/lib/qtedm_test_env.sh` applies the same settings and also clears
`EPICS_DISPLAY_PATH`, `QTEDM_ARCHIVER_URL`, `QTEDM_ARCHIVER_PROVIDER`,
`QTEDM_PLUGIN_PATH`, `QTEDM_NO_PROPERTY_HOSTS`, and `MEDM_EXEC_LIST`.

### Normal test PV initialization

Use a retry loop (20 retries, small delay) to avoid startup races.

- Keep a per-widget list like:
  - `pv value lopr hopr prec`
- Keep widget-specific initialization blocks in `run_local_ioc.sh`.
  - `set_slider_test_pvs` for `slider:test:*`
  - `set_scale_monitor_test_pvs` for `scale:test:*`
  - `set_meter_test_pvs` for `meter:*`
- Write all fields in one `cavput -list=...` call when possible.
- Log a clear success/warning message.

### Required synchronization when editing `tests/*.adl`

Any update to a test ADL file in `tests/` must include the matching
`run_local_ioc.sh` updates in the same change.

- If you add, rename, or remove PVs in `tests/test_*.adl`, update the matching
  widget initialization array in `run_local_ioc.sh`.
- If you add `ChoiceButton` probe channels, initialize deterministic startup
  values for those channels in the same widget helper.
- If you change meter/slider/scale limits or precision defaults in a parity
  harness, update the `LOPR`/`HOPR`/`PREC` initialization values to match.
- If you add a new widget test ADL, add a corresponding
  `set_<widget>_test_pvs` helper and call it from the startup sequence.
- Keep alarm probe channels in sync with ADL references when they are used for
  INVALID/UDF rendering checks.

### Expression channel harnesses

Expression-channel screens have both source PV names and soft-PV names, so keep
these rules in mind:

- `tests/test_ExpressionChannel.adl` is the current reference harness.
- IOC/visual prefix rewriting covers `chan=`, `variable=`, and
  `channelA` through `channelD`. This keeps source PVs and generated soft-PV
  names isolated per test run.
- Downstream widgets should subscribe using the expression channel's
  `variable` name, not by repeating its calc expression.
- If a new expression-channel screen introduces new IOC-backed source PVs,
  update `run_local_ioc.sh` in the same change.
- Reusing existing deterministic PVs is acceptable when the new screen does not
  require additional IOC initialization.

### Alarm probe initialization

When you want a predictable alarm-color test without changing IOC internals:

- Use dedicated probe channels not used by normal value initialization.
  - Slider example: `weirdChan`, `ZzzButton`
- Set metadata fields only (`LOPR`, `HOPR`, `PREC`).
- Do not write the base value for those channels.
  - This keeps startup `UDF/INVALID` state available for alarm rendering tests.

## Running Without Cross-IOC Collisions

If another IOC may already be running, use a unique PV prefix:

`tests/run_local_ioc.sh --pv-prefix <unique>: ...`

This avoids collisions and makes test behavior repeatable.

## Applying This Pattern To Other Widgets

For each widget test file:

- Add Section A visual matrix with varied geometry and styles.
- Add Section B behavior checklist with explicit manual actions.
- Add `ChoiceButton` toggles when they improve repeatable visibility/state
  testing and keep their channels synchronized with IOC initialization.
- Add one-variable-only A/B baseline row.
- Extend `run_local_ioc.sh` widget init arrays for values/limits/precision.
  This is required for every `tests/test_*.adl` change, not optional.
- Add dedicated alarm probe channels if alarm-style parity is important.
- If the screen is monitor-only (for example, `test_ScaleMonitor.adl`), keep it
  monitor-only and use external PV writes for behavior checks.
