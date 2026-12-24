# Natural FollowMusic phrase continuity, 2026-12-24

Explicit owner regression: the processed wet stereo recording has less audible
"krutuk" when backing music is absent. There is no unmixed dry microphone
stem; privately supplied recordings were not uploaded to this repository.
Actual host reference is selected OTHER ChannelId post-FX/pre-fader, read-only
and separate from sung PCM. FollowMusic with no qualified guide is delayed
dry, so less artifact without music does not identify the cause by itself.

Exact 11cd0d baseline NoteIntent, continuously measured MIDI 68.15 with
5 Hz +/-0.18-semitone modulation, Speed 45ms, Amount 85%, Sustain +40,
Stabilizer Mid: C-major plus borrowed E-major G# initially holds note 68
and -13.67c command. When borrowed G# is withdrawn at 1.000s, the current
implementation picks A immediately; command becomes +60.58c at 1.050s
and +67.27c at 1.100s. Restoring G# at 1.150s does not restore the old
identity until 1.260s. This measured control error is separate from
ordinary acoustic F0 octave ambiguity.

The production change narrowly separates source authority from currently
measured singer phrase identity. Natural mode only, same guide epoch and
measured near-center pitch: a contraction/absence withdraws wet authority
immediately and gently relaxes the command while retaining only identity
for at most 180ms. Re-admission can resume the held note directly; actual
new sung pitch, new source epoch, a different non-subset scale, user mode
change, bypass and Hard mode are not delayed. Sustained contraction is
accepted after bounded grace. No new lookahead, memory buffer or worker,
no longer guide TTL, no manual fallback, no retained invalid correction
target. Existing shared guide mask and expiry policy unchanged.

Independent actual EngineCore technical-signal probe at 44.1/48/96 kHz:
the transient +67.27c pull becomes -9.35 to -1.77c while dry, held note
reacquires when readmitted, sustained contraction switches after 180ms.
No renderer faults/seams; PDC 353/384/768 samples (8ms) unchanged. Maximum
5ms RMS dip baseline 2.44/1.42/1.32dB vs candidate 2.93/1.63/.57dB;
small mixed local-level tradeoff, no proof every crackle disappears.
Physical singing A/B with selected music reference remains pending.

Global context: de Cheveigne and Kawahara, YIN DOI 10.1121/1.1458024;
Mauch and Dixon, pYIN ICASSP 2014; DAFx 2023 Dynamic Pitch Warping for
Expressive Vocal Retuning; Essentia official HPCP/Key and ChordsDetection
docs. This change preserves causal measured vocal phrasing and explicit
tonal authority, not a claim of implementing these complete systems.
