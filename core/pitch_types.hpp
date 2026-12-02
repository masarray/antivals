#pragma once
namespace antivals {
struct PitchEstimate { double hz{}; double periodicity{}; bool voiced{}; };
struct Candidates { PitchEstimate yin, nsdf; };
}
