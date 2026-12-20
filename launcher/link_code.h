#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The account-linking code read again from its own letters: the game spaces them so wide that OCR splits
// the code apart and misreads letters (docs/launcher.md, "Account linking").
namespace D2RAccess::Launcher {

// A BGRA image, rows top to bottom.
struct Pixels {
	int                       width  = 0;
	int                       height = 0;
	std::vector<std::uint8_t> bgra;
};

// A rectangle in image pixels; right and bottom are exclusive.
struct Box {
	int left = 0, top = 0, right = 0, bottom = 0;
	bool operator==(const Box&) const = default;
};

struct OcrWord {
	std::string text;
	Box         box;
};

// The code's letters side by side at an ordinary gap, enlarged for OCR, and how many letters were found.
struct PackedCode {
	Pixels      pixels;
	std::size_t letters = 0;
};

// The row of words nearest above the address word: the code, however OCR split it.
std::optional<Box> FindCodeRow(const std::vector<OcrWord>& words);
// The bright letters in the row, packed; nothing when none stand out. Fits in maxDimension pixels.
std::optional<PackedCode> PackCode(const Pixels& screen, const Box& row, int maxDimension);
// The first candidate that reads as a code with exactly one character per letter found; else empty.
std::string AcceptCode(const std::vector<std::string>& candidates, std::size_t letters);

}
