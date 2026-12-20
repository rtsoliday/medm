# Darwin arm64 Qt5 visual references

These references were captured and reviewed on 2026-11-03 with Qt 5.15.19,
the offscreen platform, and Fusion style. They cover native font rasterization
and Qt5 control/style differences from the Qt6 references in `../Darwin-arm64/`.
The review found matching widget geometry, values, alarm states, and layering;
table scrollbar rendering also differs between Qt major versions.

Only the fourteen cases that exceeded the existing tolerances have separate
images here. Slider continues to use the shared Darwin arm64 reference.
Comparison tolerances and the Qt6 references are unchanged.

`make -C qtedm test-visual QT_VERSION=5` passes `QTEDM_VISUAL_QT_MAJOR=5`
to select these images automatically. The runner falls back to the platform
reference, then the generic reference, when a Qt-specific image is absent.
For a direct script invocation, set `QTEDM_VISUAL_QT_MAJOR=5` as well.
`QTEDM_VISUAL_GOLDEN_VARIANT` remains an explicit override.

Run the visual suite again after updating references to check repeatability.
