# AntiVals — Traceability, Test & Release Plan v1.0
All unexecuted gates remain OPEN. PASS only for defined test, machine, source and configuration. A stage can be implemented but not qualified. Distinguish synthetic, corpus, listening, field, host, and code-review evidence.

| Gate | PRD | Stage | Required evidence / provisional acceptance |
|---|---|---|---|
| Q01 | P03,P04 | M1a | Same frame input YIN/NSDF; clean pitch max <5c on initial matrix, gain delta <0.01c; reject silence/DC/nonfinite/invalid size; record actual maxima |
| Q02 | P05,P11 | M1a | Fixed-capacity SPSC empty/full/FIFO/stress; Linux build+ASan/UBSan/LSan; Windows compiler/CTest; no RT production claim |
| Q03 | P03,P05 | M1b/c | Streaming partition invariance, no alloc, bounded hop workload, 70–1000Hz supported evidence, clean synthetic median <=2c/p95<=5c, corpus RPA>=95% clean at 50c, octave<=1%, voicing recall>=95%/false alarm<=5%; report challenged strata |
| Q04 | P02,P03,P07 | M2 | Natural center <=10c, modulation retention 80–120%, hard residual <=20% intended; rapid notes, slides, note-off/sustain/reset; same event timeline replay |
| Q05 | P08,P12 | M2b | Key high-confidence precision exploratory >=95% supported held-out tracks, coverage, acquisition time, false locks, modulation/stale/fallback, stereo anti-phase; no hard chord restriction |
| Q06 | P01,P02,P04 | M3 | Oracle epochs and nonunity waveform, no holes/unwritten samples/NaN/Inf/duration drift, no hidden gain, gain invariance -48 to +12dBFS, belting and clipping robustness, F1/F2 exploratory <=5%, steady RMS exploratory <=1dB; artifact listening |
| Q07 | P02,P05 | M3 | Compare renderer latency/quality/CPU at matched goals; Live <=10ms aspirational, exact PDC dry impulse and voiced timing measured; exception approval; randomized matched-loudness listening against licensed comparators |
| Q08 | P05,P09,P11 | M4/5 | RT instrumentation, 44.1/48/96k blocks 32–1024 irregular, 1/4/8/16 instances, P99.9/max/headroom, fault injection/worker stall, sanitizer concurrency, 8h soak, no unintended xrun |
| Q09 | P06,P10 | M4 | Native actual screenshots + geometry 100/125/150/200%, fixed anchors <=1 logical px, equal piano white keys, centered icons/digits, no clipping, interaction and accessibility, memory <=30MiB target at 100% |
| Q10 | P09,P14 | M4/5 | VST validator/pluginval strictness 10, host scan/state/automation/PDC/reload/offline, physical ArSonMix and REAPER; license/notice/pinned dependencies/artifact SHA |
| Q11 | P12 | M4b | Shared source analysis, graph order/lifecycle, pinned core parity, source loss, mixer regression without altering canonical audio continuity |
| Q12 | P01–P14 applicable | M5 | Owner review, exact-head CI, physical low-spec tests, independent listening, provenance, no pending mandatory gates |

Test hierarchy: unit -> deterministic synthetic -> oracle renderer -> recorded corpus -> adapter -> actual field. Use singer/track-disjoint calibration vs evaluation; no threshold fitting to held-out set. Report false abstention/coverage and percentile distributions, not only averages. Audio benchmark uses level matching only for listening; raw output gain retained in metrics. ASan/UBSan/LSan, TSan separate, RTSan when compiler supports it (https://clang.llvm.org/docs/RealtimeSanitizer.html). No sanitizer timing as release perf. Fault inject invalid input, saturation, missing note, queue full, stale context and editor closure. No actual human listening or hardware results fabricated.
Evidence manifest: commit, tested file/blob hashes, compiler version/options, OS/CPU, rates/blocks, test seed and corpus/license/split, inputs/outputs SHA, observed metrics/units, failure reason, gate ID and status. Prior detailed test rationale in v0.1–v0.3 research documents.
