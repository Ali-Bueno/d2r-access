#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace D2RAccess::BuffChime {
// A5 to D5, a falling fifth below the brighter rising attack-reach cue.
inline constexpr double HighHz = 880, LowHz = 587.33;
inline constexpr unsigned HighMs = 90, LowMs = 150;

inline std::vector<int16_t> Render(unsigned rate) {
	constexpr double AttackSeconds = 0.004, DecaySeconds = 0.055, ReleaseSeconds = 0.012;
	constexpr double Overtone = 0.2, Level = 0.28, PcmPeak = 32767;
	std::vector<int16_t> samples;
	samples.reserve(rate * (HighMs + LowMs) / 1000);
	const auto note = [&](double hz, unsigned ms) {
		const unsigned count = rate * ms / 1000;
		for (unsigned i = 0; i < count; ++i) {
			const double time = static_cast<double>(i) / rate;
			const double remaining = static_cast<double>(count - i - 1) / rate;
			const double fade = std::min({1.0, time / AttackSeconds, remaining / ReleaseSeconds});
			const double phase = 2 * std::numbers::pi * hz * time;
			const double tone = std::sin(phase) + Overtone * std::sin(2 * phase);
			samples.push_back(static_cast<int16_t>(PcmPeak * Level * fade * std::exp(-time / DecaySeconds) * tone));
		}
	};
	note(HighHz, HighMs);
	note(LowHz, LowMs);
	return samples;
}
}
