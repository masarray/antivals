# AntiVals — Product Requirements v1.0
Status: engineering baseline proposed for owner review; not a release promise. 2026-12-03.
Research basis: [AMCE](AntiVals-AMCE-Blueprint.md), [Realtime architecture](AntiVals-Realtime-Architecture-v0.2.md), [Natural vocal integrity](AntiVals-Natural-Vocal-Signal-Integrity-v0.3.md). Requirements here govern product scope; ARD/TRD govern implementation and qualification. Prior research remains evidence and rationale, not duplicate normative parameter tables.

## Product outcome
A native monophonic vocal pitch corrector for live sound, streaming and DAW work: natural expression by default, intentional hard-tune available, lightweight, reliable and simple. A single independently maintained EngineCore supports VST3 first and optional ArSonMix native integration. No browser, cloud, mandatory GPU or per-instance heavy inference. No competitor source or asset copying. Preserve approved 1080x710 SVG master (blob 83294b1a7b15db89658d987b187004f52e18c34a). Any UI semantic change requires visual review; no redesign as part of DSP work.

## User journeys
Live singer: insert on dry mono vocal, select range/key/scale or explicitly Follow Music, choose Natural preset, adjust Speed/Amount, hear continuous corrected sound even if backing changes or UI closes. Recording engineer: automate parameters, save/reopen project, use reliable PDC; select Studio quality only if independently qualified. MIDI performer: route host events, explicitly choose pitch class or exact-note targets, release notes without stuck targets. Mixer engineer: select backing ChannelId, share analysis across vocal inserts, avoid routing music into vocal output. User who cannot identify a key: Listen proposes key with uncertainty, Apply explicit; Manual fallback persists. No silent mode changes.

## Requirement registry (P0 release blockers unless marked P1)
| ID | Priority | Requirement | Observable acceptance |
|---|---|---|---|
| P01 | P0 | Continuous audio | N output samples per N input, no unintentional silence or dropout from uncertain pitch, worker, GUI or invalid source; qualified bypass latency |
| P02 | P0 | Natural vocal | Correct note center while protecting modulation, consonants, transients, vocal identity and dynamics; listening plus metrics |
| P03 | P0 | Accurate musical targeting | Scale mask, concert tuning, octave continuity, note intent, genuine transitions; empty mask safe |
| P04 | P0 | Gain robustness | No systematic pitch change on identical gain-scaled valid signal; preserve dynamics; distinguish clipped source from float headroom |
| P05 | P0 | Live performance | Fixed reported latency, bounded RT work, no heap/locks/waits in process, measured low-spec hardware headroom |
| P06 | P0 | Simple controls | Speed, Amount, Sustain, Stabilizer; visible actual target/source and bypass; advanced controls progressive disclosure |
| P07 | P0 | MIDI | Host-routed targets, sample timing where supported, note release, channel, reset and fallback; separate MIDI Learn |
| P08 | P0 | Music guide | Manual, Listen, Follow Music; optional VST aux audio; lock, confidence, ambiguity, source change, manual fallback; chord soft prior only |
| P09 | P0 | Host correctness | Windows x64 VST3, parameter IDs, state versioning, automation, PDC, lifecycle, independent instances, offline deterministic |
| P10 | P0 | Native visual fidelity | SVG geometry, original typography/fallback, seven-segment digits, equal piano key widths; actual screenshot + geometry verification; accessibility |
| P11 | P0 | Maintainability | Pure core, one schema, explicit ownership, dependency direction, small interfaces, reproducible build, testable state, no duplicate engine |
| P12 | P1 | Native ArSonMix deployment | Pinned core, ChannelId direct reference, shared analysis, parity and existing mixer regression gates; separate release |
| P13 | P1 | Studio quality | Only if renderer/latency benefit demonstrated; bounded lookahead, distinct reported latency, no hidden mode switch |
| P14 | P0 | Distribution | License/rights approved; pinned dependencies and notices, no unapproved merge/release, artifact provenance |

## Parameter semantics before public ABI freeze
Speed 0–200 ms experimental (0 = fastest target command, not 0 latency); Amount 0–100% cents-domain strength (0 = aligned dry); Sustain signed proposed positive=relax sustained correction, negative=tighten (owner review required, differs from MetaTune); Stabilizer Off/Short/Mid/Long causal dwell policies, not a fixed 280 ms buffer. Defaults experiments only: Natural 45 ms/85%/+40/Short, Tight 12/100/+20/Short, Hard 0/100/0/Off. A4, range, root/scale/mask, source mode and bypass explicit. Advanced vibrato/gesture/formant controls only after evidence. IDs, normalized mapping, labels/units, defaults and migration frozen before adapter integration, not now. Do not change approved GUI's artwork; reconcile static labels/values and add source selector through approved layout delta before M4.
## Non-goals
Polyphonic vocal correction, source separation, automatic lyrics/score inference, harmonizer, graphical offline editor, proprietary clone, device control, network synchronization, unrelated stereo voices. Studio and ArSonMix integration cannot block qualification of independent VST3 but cannot be advertised until qualified. No claims of zero latency, universally perfect key recognition or artifact-free correction in every input condition.
## Success
P0 gates in TRD and qualification matrix pass on exact candidate; actual listening, Windows host and physical low-spec performance evidence required. A successful build alone is not success. If latency/naturalness tradeoff fails, narrow supported range or explicitly revise scope with owner; no quiet lowering of acceptance.
