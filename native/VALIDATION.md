# Native validation status

## Development environment

- DewesoftX 2026.2 SDK and native widget template, Visual Studio 2022, MSVC 14.41, Windows SDK 10.0.26100.0, x64, C++17.
- The Aggregated3D Visual Studio project was used to match SDK environment configuration, out-of-tree builds, and per-user `/n /i:user` registration. Its source and binary artifacts were not copied into this repository.
- `native/build.ps1` stages the installed widget template locally under ignored `build/native`, replaces the template COM identity with the identifiers in `native/com-identity.json`, and adds `native/plugin.cpp` and `native/plugin.h`.

## Checks run

- Native Debug and Release x64 builds passed. PolarVector's translation unit uses `/W4 /WX`. Both links emitted LNK4199 because the template lists `dsrtcoretypes-64-1.dll` as a delay loaded dependency and this widget makes no imports from it.
- Empty template Release smoke build: passed with distinct generated project names and fresh COM identifiers. The untouched template emitted C4267 (`size_t` to `int`) and LNK4199 warnings.
- Portable CMake Debug and Release builds and CTest: passed, 1/1 tests in each configuration, including smallest-subnormal and largest-finite-value cases.
- Clang-Format dry run: passed for the core, tests, and native adapter.
- Cppcheck on the portable core/tests and focused native `plugin.cpp`: passed. The focused scan suppressed unresolved SDK include and macro diagnostics; a whole staged SDK project scan reported warnings in generated Dewesoft template sources.
- MSVC Code Analysis on the current Release source: build passed with 15 warnings in generated SDK/template files; no errors. The current report does not count those generated-source warnings as PolarVector findings.
- Clang-Tidy: native adapter validation is blocked by the installed analysis toolchain. Visual Studio's target selects Clang 17 while inheriting Visual Studio 18/MSVC 14.51 headers, which require Clang 20; direct analysis also stops at the SDK's MSVC `#import` of `Dewesoft.exe`, which Clang does not support. A portable-core Clang-Tidy run did not finish within the available session and is not counted as passed.
- AddressSanitizer: the portable core test passed with LLVM 17 `clang-cl` and the ASan runtime imported by the test executable. The VS 14.41 STL container annotations were disabled because `stl_asan.lib` is not installed. ASan printed a non-fatal Windows interceptor warning (`interception_win: unhandled instruction`) before the test passed.

## DewesoftX 2026.2 host checks

- Registration from the build directory alone left PolarVector absent from the widget picker. Deploying the `.vc` to `Bin64\Addons64\PolarVector`, registering that copy, and starting Dewesoft with Visual Studio F5 made it discoverable. The widget could be placed without a channel and drew the grid with **No data**.
- The first Debug build hung on a channel change. A native stack showed Dewesoft's draw thread waiting inside the widget's `DisplaySyncAcquire` call. The fixed draw path uses one `GetScaledDataDoubleEx` call for a paired sample and avoids acquiring the host display lock. The initial synchronous property refresh also caused a host exception while entering thickness. The widget now defers property panel rebuilds until the editor is idle, and entering thickness `8` worked on retest.
- Measure in the corrected Debug build rendered `complex(3, 4)` with magnitude 5 and an angle of about 53°. Switching to the 0.25 Hz synchronous formula showed a rotating arrow. The slot was populated with the two complex scalars, filtering out the real analog channel.
- In Analyze, the Debug recording showed the arrow near 0°, 90°, and 180° at about 0, 1, and 2 seconds. Moving the shared yellow cursor manually changed the vector. The local `PolarVector Demo.dxs` includes the widget, `PV Rotate` slot binding and thickness `8`.

## Coverage still required

- The full 2026.2 acceptance matrix remains open, including asynchronous and between sample behavior, invalid inputs, color and radius changes, independent instances, DPI and theme checks, export, and high rate CPU measurement.
- DewesoftX 2026.1 is not installed in this environment. Test the same Release binary and repeat the host acceptance cases there before claiming 2026.1 support.

## Async cursor fix candidate (separate branch)

- Reported: asynchronous complex scalar `cplx` shows No data, while its synchronous conversion `cplx_sync` plots. The original async Analyze path imposed a separate timestamp-based search and strict resident timestamp bounds. This branch removes that path and uses the existing native `GetCurrentSamplePosition(channel)` for both timebases, mapping its presumed physical index into the direct-buffer copy convention. It retains the existing stored-channel and available-recording-range gates pending host evidence. There is no fallback to another sample, no independent real/imaginary reads, and no display-lock acquisition. Measure and single-value selection are unchanged.
- Debug output now uses `PV_SAMPLE` with rejection reasons, relevant values and COM HRESULTs. Consecutive identical reasons are rate-limited per thread. Successful async Analyze reads report native position, copy start, resident count, cursor and magnitude. The diagnostics contain no extra timestamp calls. In the debug line, `a/b/c` and `x/y/z` are ordered as named in the reason; for invalid native position, x is cursor and y is capacity. For invalid complex pair, x/y are real/imaginary. If the stored or available-range gate rejects the async channel, investigate that condition rather than removing the guard blindly.
- Focused portable mapping test: a local harness reproducing DirectBuffer and the new cursor mapping tests passed GCC C++17 with strict warnings and Clang C++17 with AddressSanitizer + UndefinedBehaviorSanitizer. The complete checked-in suite, Clang-Format, Clang-Tidy, Cppcheck, Windows SDK compilation, MSVC analysis and actual Dewesoft host tests were not run for this candidate (no SDK/Windows host, formatter/analyzers or direct Git checkout available in the execution environment). Previous validation above applies only to the baseline.
- Required before merge: build/deploy Debug x64, reproduce with cplx and cplx_sync, compare with native complex channel readings at actual yellow-cursor positions (exact sample, between samples, before first/after last, zoom/reload and wrapped buffer), and test Measure, single value and synchronous Analyze regressions. Confirm native cursor index units/validity for async; if it is unsupported or clamped incorrectly, use the actual SDK's documented cursor APIs with a coherent complex pair instead. Inspect PV_SAMPLE in VS Output if No data persists. Test Release and the minimum 2026.1 host, and run the project's quality checks. This is a candidate, not a confirmed fix.
