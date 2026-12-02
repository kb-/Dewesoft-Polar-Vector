# PolarVector — DewesoftX native widget

PolarVector is a native x64 DewesoftX widget with a portable C++17 geometry and scale core. The implementation uses the installed Dewesoft Visual Studio widget template and SDK; generated vendor files and binaries stay in the ignored `build/native` directory. Development targets DewesoftX 2026.2, with DewesoftX 2026.1 as the intended minimum. See [native validation status](native/VALIDATION.md) for checks completed and host validation still outstanding.

## Build and register the native widget

Run from PowerShell on the SDK-equipped Windows development machine with the Dewesoft SDK environment variables configured:

```powershell
powershell -ExecutionPolicy Bypass -File native\build.ps1 -Configuration Release
```

Build outputs stay in `build\native\widget\<Configuration>\bin`. With Dewesoft closed, copy the `.vc` to the host's `Addons64` directory and register the deployed copy for the current Windows user. Use a PowerShell session with permission to write to the Dewesoft installation directory:

```powershell
$configuration = 'Release'  # Use Debug for the Visual Studio F5 workflow.
$destination = Join-Path $env:DEWESOFT_EXE_X64 'Addons64\PolarVector'
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$widget = Join-Path $destination 'PolarVector64.vc'
Copy-Item -LiteralPath "build\native\widget\$configuration\bin\PolarVector64.vc" -Destination $widget
& "$env:WINDIR\System32\regsvr32.exe" /n /i:user $widget
```

For host debugging, build and deploy `Debug`, open `build\native\widget\Debug\PolarVector.vcxproj` in Visual Studio 2022, select `Debug | x64`, and press F5. This starts the full DewesoftX host with the PolarVector class GUID enabled. After each native code change, stop Dewesoft and copy the new build to `Addons64` again before relaunching.

Create or load a setup, open a Measure display, and find **PolarVector** under **+ Widgets → All**. In the **Slots** panel, assign one **Complex scalar** channel. To try it without hardware, add `complex(3, 4)` in **Ch. setup → Math → Formula**. The arrow should point about 53° above the positive horizontal axis at a magnitude of 5.

Use `-Analyze` for MSVC Code Analysis and `-Tidy` for Visual Studio's Clang-Tidy target. See the [validation status](native/VALIDATION.md) for completed checks and limitations.

## Requirements and proposed defaults

- One complex-valued scalar channel, with single-value, synchronous or asynchronous timebase. Reject real-only channels and complex arrays/FFT vectors. Use actual SDK type metadata, not channel name or current numeric value.
- Measure: newest valid complex sample. Analyze: value at shared yellow cursor, not the last sample or a separate widget cursor. Single-value channels use the value supplied by the host. Read both components for the same sample or cursor time; do not combine independently changing samples. Verify validity, empty buffers, gaps and out-of-range behavior. No fabricated zero. For first release use discrete sample selection (no phase interpolation); verify host semantics for both timebases.
- Equal-axis circular polar grid, full 0–360 degrees, 0 at right, positive counterclockwise, major labels every 30 degrees and minor ticks every 10 degrees when space permits. Zero and 360 share one tick. Concentric radial rings with numeric labels in input channel units. Arrow from exact center to vector endpoint, large filled triangular arrowhead, configurable shaft thickness, arrowhead proportional to thickness and bounded by arrow length. Zero has no direction (center dot or no arrow); invalid input clears arrow and shows No data. Preserve aspect ratio when resizing.
- Native left properties panel: Scaling — Auto scale (default on), Maximum radius (positive finite value, editable when manual), standard-style axis edit and reset if supported; minimum radius fixed at zero. Coloring — Arrow color (initially channel display color; explicit override persists). Appearance — Arrow thickness (proposed 1–20 logical pixels, default 4). Save/load all settings and channel binding via native setup callbacks. In manual overrange, clip arrow at circle and clearly mark overrange; do not misrepresent magnitude. Proposed automatic scaling: 1/2/5 x powers of ten, immediate growth, shrink below 40% of current range, hold scale on zero, reset on source/session change. No full-recording scan.
- Use host theme and DPI; do not add a separate settings dialog or external rendering dependency. No history trail, multiple arrows, or additional math module in first release.

## Native integration checkpoints

1. Generate a fresh native C++ Widget plugin in VS 2022 with the existing Dewesoft SDK, x64, C++17. Verify empty widget build, registration and discovery in 2026.2. Build out of tree. Keep vendor-generated sources unmodified unless necessary and justified. SDK dependencies must be locally available and must not be published without permission.
2. Inspect real installed SDK headers/type library for complex channel type metadata, real/imaginary ComplexPresentation enumerators, current single-value reads and atomic paired sample access. Inspect the SDK's current-value wrapper for live buffer and Analyze cursor reading. Do not invent enum names or assume a no-data zero is valid. Confirm cursor update with host and compare to known reference channels. Keep SDK calls in an adapter.
3. Draw using native Canvas circle, line, polygon, font/pen/brush methods. Cache static geometry where useful. Use core/polar_vector.hpp for scale and geometry. Calculate arrow tip from real and imaginary values with equal scale. Avoid changing host cursor or reading all recorded data on redraw.
4. Use native visual property and setup callbacks and native color, integer, float and checkbox properties. Preserve settings per widget instance. Test property refresh without recursion.
5. Release x64 .vc installation and live/Analyze acceptance on 2026.2, then repeat against 2026.1 (minimum required). Check the same binary first; if needed isolate SDK/header/type-library adaptations and rebuild. Verify actual target host, not just compilation. Do not bundle unrelated SDK libraries or claim compatibility before testing.

## Acceptance

- Known complex samples: 1+0i, 0+1i, -1+0i, 0-1i, 3+4i, zero, invalid, missing, tiny/large finite values. Verify magnitude and orientation, no stale arrow.
- Live rotating complex signal with varying amplitude; compare both components to reference. Analyze same recording with cursor at known times and between samples. Test sync, async, single value, start/stop, file change, source swap, two independent instances.
- Auto scale grows and shrinks predictably; fixed radius does not move; manual overrange indicated; invalid values do not change scale. Color and thickness update immediately and persist across setup save/reopen. Resize, DPI, light/dark theme, small widget, no clipped labels where space permits. Verify image export if host supports it.
- Use MSVC warnings, unit tests, Clang-Format, Clang-Tidy, Cppcheck, ASan and MSVC analysis; use actual configured SDK and report blocked checks. No unrelated history stress tests.

## Portable checks

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Sources: [Dewesoft custom display widget tutorial](https://dewesoft.com/academy/online/develop/custom-display-widget-plugin), [common graph controls](https://manual.dewesoft.com/x/measure/viscontrol/commongraph), [analysis display data](https://manual.dewesoft.com/x/analyse/reviewdata/displaydata).
