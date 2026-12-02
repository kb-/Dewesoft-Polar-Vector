# PolarVector development

- Develop initially on DewesoftX 2026.2 with Visual Studio 2022 and the existing native C++ Widget SDK, C++17 x64. DewesoftX 2026.1 is the mandatory minimum supported host, not yet validated. Prefer one Release binary for both hosts.
- Follow README.md requirements and acceptance tests. Proposed UI and scaling defaults are adjustable; do not broaden scope.
- Keep portable math/geometry separate from native SDK integration. Create fresh COM identifiers. Never copy another plugin's COM identity. Inspect actual SDK headers/type libraries before using APIs; no invented declarations or silent fallback values. Read real and imaginary parts from the same sample.
- Use native channel selection, drawing, current yellow cursor and property controls. Preserve settings per instance. Do not copy private source or proprietary SDK material into this public repository without authorization.
- Build and run portable CMake/CTest tests for core changes. Add regression tests for defects and edge cases. For native code, validate Debug/Release x64, MSVC warnings and analysis, Clang-Format, Clang-Tidy, Cppcheck, AddressSanitizer and appropriate unit tests. Do not mark checks passed unless actually executed. Document any blockers. Verify live and Analyze behavior, setup persistence, and compatibility on the actual 2026.1 and 2026.2 hosts before claiming release support.
