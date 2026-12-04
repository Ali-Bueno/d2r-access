#pragma once

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

// Windows' own OCR of the game window, for the screens of the unmodded game the launcher must read
// (docs/launcher.md, "Account linking").
namespace D2RAccess::Launcher::Ocr {

// Whether Windows OCR can run here; checked once, the reason logged. Never under Wine.
bool Available();
// The text lines of the window's client area as on screen now, top to bottom (UTF-8); nothing when the
// capture or the recognition fails. The window must be in front.
std::optional<std::vector<std::string>> ReadWindow(HWND window);

}
