# M6C research candidate: measured landmarks, envelope reconstruction, planned release
Baseline 0279d3128779d105e86a1f5f76bdcdeae8c43d2c, isolated dev/m6c-acoustic-research.
References: Drugman et al., quantitative GCI review DOI 10.1109/TASL.2011.2170835; McAulay/Quatieri sinusoidal analysis/synthesis (MIT Lincoln Laboratory); spectral envelope transformation in singing voice DOI 10.3390/app6110368. Independent bounded implementation; acoustic slope landmark is not an EGG-confirmed GCI.
- Measured local slope peaks near preceding mark trajectory; fallback to prediction. No extra lookahead.
- Explicit 128-point cycle FFT, log-envelope interpolation at corrected harmonic frequencies, source phase retained, bounded gains, strong periodicity/density/peak admission. Aperiodic/sparse/uncertain cycles retain time-domain renderer. No claim of full-band residual preservation or arbitrary pitch-range coverage.
- Schedule wet release using already available delayed control history, instead of first encountering the new generation at the output boundary. Emergency fallback remains for actual unexpected loss.
- Paired same-corpus comparison now uses exact preceding M6C executable, reports precise severe dip track/time, mark/release/envelope counts and existing RMS/non-regression. Formant peak <=5% is a separate target, not asserted merely from regression pass.
- Candidate branch only; do not promote to PR #2 if evidence regresses. Physical ASIO/listening remains outside automated CI.
