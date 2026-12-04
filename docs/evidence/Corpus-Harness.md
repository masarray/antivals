# M1c exploratory corpus harness
The same streaming analyzer feeds a PCM16 trace executable. Python evaluates the official Vocadito v3 archive, verifies its published MD5, checks all 40 tracks, records per-track and aggregate metrics, and compares causal end-time vs half-history alignment. The latter is diagnostic only, not a live result. No threshold tuning is performed here. No audio corpus is committed or redistributed. Dataset attribution: Bittner et al. (2021), CC BY 4.0, https://doi.org/10.5281/zenodo.5578807.

Local smoke test on a synthetic 220 Hz fixture: 191 voiced observations, all correct. This is not real-vocal evidence. Real-corpus metrics must be obtained from exact-head CI report; absence/failure is not a qualification pass. This harness excludes annotated F0 outside 70–1000 Hz, reports unmatched observations, and evaluates only emitted observations, not startup omissions. Qualification Q03 remains open until causal accuracy, coverage and challenging vocal cases are assessed. No correction output exists yet.

The Windows diagnostic artifact contains standalone test/trace executables, not a VST3. CI records the revision and SHA-256. No release or merge.
