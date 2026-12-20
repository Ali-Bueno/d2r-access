#include "link_code.h"

#include "launcher_logic.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace D2RAccess::Launcher {
namespace {

// Measured on the link screen at 1080p (docs/launcher.md, "Account linking"): gold letters on near-black,
// read right at every width from 1280 to 2560 once packed at these proportions of the letter height.
constexpr double GlyphThreshold = 0.5;  // a column is part of a letter above this share of the brightest
constexpr double LetterGap      = 0.25; // gap between packed letters
constexpr double LetterReach    = 2.5;  // widest dark gap between two letters of the code (measured about 1.3)
constexpr double Margin         = 0.5;  // dark border around them
constexpr double TargetHeight   = 58;   // letter height in pixels; at 20 or less OCR misses letters
constexpr int    BytesPerPixel  = 4;

int Luminance(const Pixels& image, int x, int y) {
	const auto* p = &image.bgra[(static_cast<std::size_t>(y) * image.width + x) * BytesPerPixel];
	return (114 * p[0] + 587 * p[1] + 299 * p[2]) / 1000; // ITU-R BT.601 weights, BGR order
}

int Middle(const Box& box) { return (box.top + box.bottom) / 2; }

// The runs of columns whose brightest pixel stands out: one per letter. OCR can drop a whole letter
// from its words, so the runs continue past the row while the next letter is near enough.
std::vector<std::pair<int, int>> LetterColumns(const Pixels& screen, const Box& row) {
	const int height = row.bottom - row.top;
	std::vector<int> brightest(static_cast<std::size_t>(screen.width), 0);
	for (int x = 0; x < screen.width; ++x)
		for (int y = std::max(0, row.top); y < std::min(screen.height, row.bottom); ++y)
			brightest[x] = std::max(brightest[x], Luminance(screen, x, y));
	const int left = std::clamp(row.left, 0, screen.width), right = std::clamp(row.right, left, screen.width);
	const int peak = left == right ? 0 : *std::max_element(brightest.begin() + left, brightest.begin() + right);
	std::vector<std::pair<int, int>> runs;
	for (int x = 0, start = -1; x <= screen.width; ++x) {
		const bool lit = x < screen.width && peak > 0 && brightest[x] > peak * GlyphThreshold;
		if (lit && start < 0) start = x;
		if (!lit && start >= 0) runs.emplace_back(std::exchange(start, -1), x);
	}
	const auto inRow = [&](const std::pair<int, int>& run) { return run.second > left && run.first < right; };
	const auto first = std::ranges::find_if(runs, inRow);
	if (first == runs.end()) return {};
	auto begin = first, end = std::find_if_not(first, runs.end(), inRow);
	const double reach = height * LetterReach;
	while (begin != runs.begin() && begin->first - std::prev(begin)->second <= reach) --begin;
	while (end != runs.end() && end->first - std::prev(end)->second <= reach) ++end;
	return {begin, end};
}

// Bilinear sample of one channel at a fractional source position.
std::uint8_t Sample(const Pixels& image, double x, double y, int channel) {
	const int x0 = std::clamp(static_cast<int>(x), 0, image.width - 1), y0 = std::clamp(static_cast<int>(y), 0, image.height - 1);
	const int x1 = std::min(x0 + 1, image.width - 1), y1 = std::min(y0 + 1, image.height - 1);
	const double fx = std::clamp(x - x0, 0.0, 1.0), fy = std::clamp(y - y0, 0.0, 1.0);
	auto at = [&](int px, int py) { return image.bgra[(static_cast<std::size_t>(py) * image.width + px) * BytesPerPixel + channel]; };
	const double top = at(x0, y0) * (1 - fx) + at(x1, y0) * fx, bottom = at(x0, y1) * (1 - fx) + at(x1, y1) * fx;
	return static_cast<std::uint8_t>(std::lround(top * (1 - fy) + bottom * fy));
}

Pixels Scaled(const Pixels& image, double scale) {
	Pixels out{std::max(1, static_cast<int>(image.width * scale)), std::max(1, static_cast<int>(image.height * scale)), {}};
	out.bgra.resize(static_cast<std::size_t>(out.width) * out.height * BytesPerPixel);
	for (int y = 0; y < out.height; ++y)
		for (int x = 0; x < out.width; ++x)
			for (int c = 0; c < BytesPerPixel; ++c)
				out.bgra[(static_cast<std::size_t>(y) * out.width + x) * BytesPerPixel + c] = Sample(image, (x + 0.5) / scale - 0.5, (y + 0.5) / scale - 0.5, c);
	return out;
}

}

std::optional<Box> FindCodeRow(const std::vector<OcrWord>& words) {
	const auto address = std::ranges::find_if(words, [](const OcrWord& word) { return IsLinkAddress(word.text); });
	if (address == words.end()) return std::nullopt;
	const OcrWord* nearest = nullptr;
	for (const OcrWord& word : words)
		if (Middle(word.box) < address->box.top && (!nearest || word.box.bottom > nearest->box.bottom)) nearest = &word;
	if (!nearest) return std::nullopt;
	Box row = nearest->box;
	for (const OcrWord& word : words) {
		if (Middle(word.box) < nearest->box.top || Middle(word.box) >= nearest->box.bottom) continue;
		row = {std::min(row.left, word.box.left), std::min(row.top, word.box.top), std::max(row.right, word.box.right), std::max(row.bottom, word.box.bottom)};
	}
	return row;
}

std::optional<PackedCode> PackCode(const Pixels& screen, const Box& row, int maxDimension) {
	const int height = row.bottom - row.top;
	if (height <= 0) return std::nullopt;
	const auto columns = LetterColumns(screen, row);
	if (columns.empty()) return std::nullopt;
	const int gap = static_cast<int>(height * LetterGap), margin = static_cast<int>(height * Margin);
	Pixels packed{2 * margin, height + 2 * margin, {}};
	for (const auto& [start, end] : columns) packed.width += end - start + gap;
	packed.bgra.assign(static_cast<std::size_t>(packed.width) * packed.height * BytesPerPixel, 0);
	for (std::size_t i = BytesPerPixel - 1; i < packed.bgra.size(); i += BytesPerPixel) packed.bgra[i] = 0xFF; // opaque black
	int x = margin;
	for (const auto& [start, end] : columns) {
		for (int y = 0; y < height; ++y) {
			const int sourceY = row.top + y;
			if (sourceY < 0 || sourceY >= screen.height) continue;
			const auto* from = &screen.bgra[(static_cast<std::size_t>(sourceY) * screen.width + start) * BytesPerPixel];
			std::copy(from, from + static_cast<std::size_t>(end - start) * BytesPerPixel,
			          &packed.bgra[(static_cast<std::size_t>(margin + y) * packed.width + x) * BytesPerPixel]);
		}
		x += end - start + gap;
	}
	const double scale = std::min(TargetHeight / height, static_cast<double>(maxDimension) / std::max(packed.width, packed.height));
	return PackedCode{Scaled(packed, scale), columns.size()};
}

std::string AcceptCode(const std::vector<std::string>& candidates, std::size_t letters) {
	for (const std::string& candidate : candidates) {
		const auto code = AsCode(candidate);
		if (code && code->size() == letters) return *code;
	}
	return {};
}

}
