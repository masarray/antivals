# Preserve measured vocal fundamental through transient harmonic consensus

Base: `27f5ecd8b96afe2d1ec87be534b312d0c9da3997` (the exact integrated ArSonMix pin at analysis time).

YIN/NSDF consensus can briefly select an octave-related candidate even when
the joint lag evidence still contains a valid fundamental near the active
trajectory. Previously the 4-frame octave confirmation always returned
unvoiced for the first three 5ms observations. That withdrew musical and
acoustic authority and restarted the renderer's voiced generation, although
the same observation still measured the established pitch.

Reuse the existing bounded measured-continuation search during those first
three frames. On an admitted nearby candidate, preserve the actual measured
F0 and pending competing octave counter. If no admissible measured evidence
exists, keep the previous dry abstention behavior. Four consecutive competing
octave observations still cause the new octave to win. Do not extrapolate
into silence or add lookahead, buffers, smoothing delay, or allocation.

A direct causal detector/intent/renderer test injects 1-, 2-, and 3-frame
harmonic-consensus pulses into continuous known-pitch PCM; every injected
frame contains an actual known fundamental candidate. Compare sample equality
against an otherwise identical clean-evidence path, sustained wet coverage and
renderer faults at 44.1/48/96 kHz. Explicitly test real octave confirmation,
no evidence abstention and fault reset. Existing core regressions remain intact.
This controlled test demonstrates the effect of the identified tracker decision;
it does not assert that any octave ambiguity in a user's processed wet/mixed
recording originated at this decision, or guarantee subjective audio parity.

References: de Cheveigné and Kawahara, YIN, DOI 10.1121/1.1458024; Mauch and
Dixon, pYIN, ICASSP 2014 (causal continuity concept, not a claim of implementing
pYIN's HMM); DAFx 2023 Dynamic Pitch Warping for Expressive Vocal Retuning.
No private audio uploaded. Physical microphone listening remains pending.

Independent local replay of the owner's supplied processed wet-mid (not the
unavailable dry mic stem) through exact base and candidate observed 2,942
detector frames, prior-supported octave suppression 6 -> 0, total octave
suppression 7 -> 1, voiced frames 1,971 -> 1,977. This is decision-level
evidence only; reprocessing an already wet recording did not independently
demonstrate better waveform quality. The user audio is not in this repository.

In an independently generated continuous 222.8Hz harmonic burst fixture with
brief odd-harmonic attenuation, the real StreamingPitch/TemporalPitch
pipeline at 44.1/48/96k previously showed 51 measured-prior-supported misses
per rate; candidate 0. An integrated EngineCore test now renders this exact
fixture and independently checks actual measured prior support and retains
wet output. Existing controlled evidence test also passed all three rates:
6 injected consensus frames, output identical to clean evidence, no faults,
and full post-prime wet output. Exact focused core CI validates both.
