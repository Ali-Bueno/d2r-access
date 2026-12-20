#include "link_code.h"
#include "test_support.h"

#include <utility>

using namespace D2RAccess::Launcher;

namespace {

// Word boxes as Windows OCR gave them for a real link screen at 1920x1080, code WSWFVS.
const std::vector<OcrWord> SplitCode = {
	{"To", {651, 401, 672, 420}}, {"code.", {1222, 401, 1270, 420}},
	{"w", {804, 515, 838, 544}}, {"SVVFV", {874, 515, 1071, 544}},
	{"blizzard.com/link", {873, 609, 1048, 633}},
	{"s", {1100, 515, 1121, 544}},
};
// The columns the six letters cover on that screen, then the dialog's two gold borders.
constexpr std::pair<int, int> Letters[] = {{804, 838}, {874, 895}, {930, 964}, {1001, 1018}, {1048, 1070}, {1100, 1121}};
constexpr std::pair<int, int> Borders[] = {{523, 530}, {1390, 1397}};
constexpr std::uint8_t Background = 12, Gold = 178;
constexpr int MaxDimension = 10'000;

Pixels Screen() {
	Pixels screen{1920, 1080, std::vector<std::uint8_t>(1920u * 1080u * 4, Background)};
	auto paint = [&](const std::pair<int, int>& columns) {
		for (int y = 515; y < 544; ++y)
			for (int x = columns.first; x < columns.second; ++x)
				for (int c = 0; c < 3; ++c) screen.bgra[(static_cast<std::size_t>(y) * screen.width + x) * 4 + c] = Gold;
	};
	for (const auto& columns : Letters) paint(columns);
	for (const auto& columns : Borders) paint(columns);
	return screen;
}

void CodeRow() {
	Check(FindCodeRow(SplitCode) == Box{804, 515, 1121, 544}, "the split code is one row, the letter after the address included");
	Check(!FindCodeRow({{"Press", {0, 0, 50, 20}}}), "no address, no row");
	Check(!FindCodeRow({{"blizzard.com/link", {0, 0, 50, 20}}}), "nothing above the address");
}

void Packing() {
	const auto packed = PackCode(Screen(), {804, 515, 1121, 544}, MaxDimension);
	Check(packed && packed->letters == 6, "one letter per bright run of columns, the dialog borders left out");
	const auto dropped = PackCode(Screen(), {804, 515, 1070, 544}, MaxDimension);
	Check(dropped && dropped->letters == 6, "a last letter missing from the OCR words is still packed");
	Check(packed && packed->pixels.height == 114 && packed->pixels.width > packed->pixels.height, "enlarged to the reading height, margins included");
	const auto small = PackCode(Screen(), {804, 515, 1121, 544}, 100);
	Check(small && small->pixels.width <= 100 && small->pixels.height <= 100, "never past the engine's largest image");
	Check(!PackCode(Pixels{1920, 1080, std::vector<std::uint8_t>(1920u * 1080u * 4, 0)}, {804, 515, 1121, 544}, MaxDimension), "nothing bright, nothing packed");
}

void Acceptance() {
	Check(AcceptCode({"WSWFVS", "SVVFV"}, 6) == "WSWFVS", "the re-read code when it has one character per letter");
	Check(AcceptCode({"WSVVFVS", "SVVFV"}, 6).empty(), "a W read as VV is refused rather than spoken wrong");
	Check(AcceptCode({"", "AB3X9KQ2"}, 8) == "AB3X9KQ2", "the plain line when the re-read gave nothing");
	Check(AcceptCode({"WSWFVS"}, 0).empty(), "no letters found, no code");
}

}

int main() {
	CodeRow();
	Packing();
	Acceptance();
	Passed();
	return 0;
}
