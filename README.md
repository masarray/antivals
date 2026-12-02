# AntiVals
Native musical vocal pitch correction — research and development, not a released plugin.

Read [PRD](docs/PRD.md), [ARD](docs/ARD.md), [TRD](docs/TRD.md) and [Qualification](docs/Qualification.md). Current code is an experimental fixed-frame pitch lab and SPSC primitive. No audio correction or VST3 binary yet. No third-party dependency needed.

Build: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`, `cmake --build build --config Release`, `ctest --test-dir build -C Release --output-on-failure`. See [M1a evidence](docs/evidence/M1a.md). The approved SVG stays in assets/ui. No merge/release without approval.
