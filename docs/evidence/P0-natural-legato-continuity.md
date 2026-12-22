# Natural vocal legato note authority recovery

The previous integrated source `2b40b1b94d6c47065a8d1c66e4bc3ddd16898910` reproduced a several-semitone
pull toward an obsolete held note when continuous vibrato carried through
legato note changes. A periodic gesture flag could suppress the note transition
release while the slow note-center EMA moved away. The correction command
then saturated against the *previous* note.

Preserve the singer's current pitch when a substantially closer admissible
center is still being confirmed. Retire obsolete correction smoothly (at the
existing transition time scale). Admit the new measured vibrato midpoint
once coherent opposite half-cycle evidence and center agreement permit;
continue normal correction after the landing. Restrictive scales and explicit
MIDI authority remain intact. No PDC, pitch tracker, grain renderer, preset,
schema, host or UI change.

An independently generated 6s harmonic phrase (F3, A3, G3, F3, G3, A3,
F4, C4, A#3, F3, continuous 5Hz vibrato and +22c detune) at 48k, default
Natural 45ms/85%, short stabilizer, measured the previous maximum command
399.8c, 493 out of 1200 5ms samples exceeding 100c, versus 51.6c and zero
such samples in the candidate. The renderer still had one >3dB 8ms level
dip on both; no >6dB dip, emergency bridge or renderer fault observed.
Both report 384 samples PDC. This is measured command/PCM continuity, not
subjective listening or proof of no audible crackle.

The added core regression also requires settled-note correction, actual wet
PCM, and no renderer faults at 44.1/48/96k. The scoped CI compares the
unchanged previous pin and candidate on the published Vocadito corpus at 8ms
delay. No private user recording is stored or distributed. The existing
full research/Windows/VST3 qualification workflow and its gates are not
modified. Physical microphone A/B/listening remains essential.
