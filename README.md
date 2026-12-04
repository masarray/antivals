# AntiVals
Native musical vocal pitch correction — research and development, not a released plugin.

Read [PRD](docs/PRD.md), [ARD](docs/ARD.md), [TRD](docs/TRD.md) and [Qualification](docs/Qualification.md). Current code includes fixed-frame and streaming pitch analyzers, a bounded SPSC primitive, provisional parameter schema, musical source arbitration, and an offline corpus harness. No audio correction or VST3 binary yet. No third-party dependency needed.

Build: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`, `cmake --build build --config Release`, `ctest --test-dir build -C Release --output-on-failure`. See [M1a](docs/evidence/M1a.md), [M1b](docs/evidence/M1b.md), [corpus harness](docs/evidence/Corpus-Harness.md) and [native UI reference](docs/Native-UI-Reference.md). The approved SVG stays in assets/ui. No merge/release without approval.

## License

SPDX-License-Identifier: AGPL-3.0-only

The AntiVals project-authored source code and original project-owned GUI artwork in this repository, including the project-owned elements of `assets/ui/AntiVals-ui.svg`, are licensed under the [GNU Affero General Public License, version 3 only](LICENSE).

This grant applies only to material the AntiVals rights holders are authorized to license. Third-party components and materials (including fonts, SDKs, build tools, and evaluation corpora, whether incorporated, referenced, or fetched separately) retain their own terms and notices. This grant does not relicense those materials or assert permission to redistribute them. Preserve the applicable third-party notices when building or distributing AntiVals.
