# Natural phrase continuity — targeted candidate

Based on the exact ArSonMix embedded source snapshot cbd11c23359321d4736fc7778b8d7129dab8f73e.

- Joint lag hypotheses that are moderately periodic can carry an already established pitch only within a tighter measured trajectory; no fabricated F0 on missing evidence, no new lock from weak evidence, bounded conflict lifetime retained.
- Retain note identity through a brief ambiguous/consonant gap (45 ms maximum); the gap itself has no corrective authority and renders dry. A newly measured landing farther than 80 cents admits a new candidate, rather than dragging a singer toward an obsolete note.
- Stable measured landing suppresses stale correction while note dwell completes; the periodic center/vibrato and hard target paths retain their semantics.
- Separate acoustic epoch ownership from actual correction target validity. Losing the music guide does not restart a valid measured acoustic clock; the unavailable target schedules delayed dry. No new PCM lookahead, allocation or latency.

Targeted local C++ streaming, renderer, music-reference, musical-intelligence and acoustic-integrity suites passed at supported rates with 8 ms PDC unchanged. A private processed-output stress fixture showed fewer confidence transitions and fewer re-entry events, but these metrics and reprocessing cannot establish a live vocal A/B or identify the origin of already recorded transients. No private audio/trace is part of the repo. User physical acceptance remains pending.

Research context: DAFx 2023 Dynamic Pitch Warping for Expressive Vocal Retuning (https://dafx.de/paper-archive/details/sWdlau7ZOhe1JxhbaCEpPg): preserve expressive trajectories rather than quantizing every observation. Music-context authority remains separate from inferred vocal F0.
