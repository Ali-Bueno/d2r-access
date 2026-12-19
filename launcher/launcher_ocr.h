#pragma once

#include "link_code.h"

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

// Windows' own OCR of the game window, for the screens of the unmodded game the launcher must read
// (docs/launcher.md, "Account linking").
namespace D2RAccess::Launcher::Ocr {

struct Reading {
	std::vector<std::string> lines;           // top to bottom, UTF-8
	std::string              code;            // the link code re-read from its letters; empty off the link screen
	std::size_t              codeLetters = 0; // how many letters the code showed
};

// Whether Windows OCR can run here; checked once, the reason logged. Never under Wine.
bool Available();
// The window's client area as on screen now; nothing when the capture or the recognition fails.
// The window must be in front.
std::optional<Reading> ReadWindow(HWND window);

}
