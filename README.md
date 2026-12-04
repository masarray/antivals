# AntiVals
Native musical vocal pitch correction — research and development, not a released plugin.

Read [PRD](docs/PRD.md), [ARD](docs/ARD.md), [TRD](docs/TRD.md) and [Qualification](docs/Qualification.md). Current code includes fixed-frame and streaming pitch analyzers, a bounded SPSC primitive, provisional parameter schema, musical source arbitration, and an offline corpus harness. No audio correction or VST3 binary yet. No third-party dependency needed.

Build: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`, `cmake --build build --config Release`, `ctest --test-dir build -C Release --output-on-failure`. See [M1a](docs/evidence/M1a.md), [M1b](docs/evidence/M1b.md), [corpus harness](docs/evidence/Corpus-Harness.md) and [native UI reference](docs/Native-UI-Reference.md). The approved SVG stays in assets/ui. No merge/release without approval.
