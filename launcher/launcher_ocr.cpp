#include "launcher_ocr.h"

#include "launcher_log.h"
#include "launcher_system.h"

#include <delayimp.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <thread>
#include <tuple>
#include <utility>

namespace D2RAccess::Launcher::Ocr {
namespace {

using namespace winrt::Windows::Graphics::Imaging;
using winrt::Windows::Media::Ocr::OcrEngine;

// Delay-loaded (CMakeLists.txt) so a system without them still runs the launcher; loaded here first.
constexpr const char* WinRtDlls[] = {D2R_ACCESS_WINRT_DLLS};

constexpr int           BytesPerPixel = 4;
constexpr std::uint8_t  Opaque        = 0xFF;
constexpr const wchar_t* FallbackLanguage = L"en-US"; // the link screen's address and code are Latin

struct Text {
	std::vector<std::string> lines;
	std::vector<OcrWord>     words;
};

int g_maxDimension = 0; // OcrEngine::MaxImageDimension, read once

// A fresh multithreaded apartment for WinRT, whatever the launcher's thread has; false when it failed.
bool InApartment(const std::function<void()>& work) {
	bool done = false;
	std::thread worker([&] {
		bool joined = false;
		try {
			winrt::init_apartment(winrt::apartment_type::multi_threaded);
			joined = true;
			work();
			done = true;
		} catch (const winrt::hresult_error& error) {
			Log::Line(std::format("OCR error 0x{:08X}", static_cast<std::uint32_t>(error.code())));
		} catch (...) {
			Log::Line("OCR error");
		}
		if (joined) winrt::uninit_apartment();
	});
	worker.join();
	return done;
}

OcrEngine CreateEngine() {
	if (auto engine = OcrEngine::TryCreateFromUserProfileLanguages()) return engine;
	const winrt::Windows::Globalization::Language english{FallbackLanguage};
	return OcrEngine::IsLanguageSupported(english) ? OcrEngine::TryCreateFromLanguage(english) : nullptr;
}

// The window's client area from the screen, shrunk to fit what the engine takes.
std::optional<Pixels> Capture(HWND window) {
	RECT  client{};
	POINT origin{};
	if (!GetClientRect(window, &client) || !ClientToScreen(window, &origin)) return std::nullopt;
	const int width = client.right, height = client.bottom;
	if (width <= 0 || height <= 0) return std::nullopt;
	const double scale = std::min(1.0, static_cast<double>(g_maxDimension) / std::max(width, height));
	Pixels pixels{std::max(1, static_cast<int>(width * scale)), std::max(1, static_cast<int>(height * scale)), {}};

	BITMAPINFO info{};
	info.bmiHeader = {sizeof(BITMAPINFOHEADER), pixels.width, -pixels.height, 1, BytesPerPixel * 8, BI_RGB};
	const HDC screen = GetDC(nullptr);
	const HDC memory = CreateCompatibleDC(screen);
	void*     bits   = nullptr;
	const HBITMAP bitmap = memory ? CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
	bool copied = false;
	if (bitmap) {
		const HGDIOBJ previous = SelectObject(memory, bitmap);
		SetStretchBltMode(memory, HALFTONE);
		SetBrushOrgEx(memory, 0, 0, nullptr);
		copied = StretchBlt(memory, 0, 0, pixels.width, pixels.height, screen, origin.x, origin.y, width, height, SRCCOPY | CAPTUREBLT) != FALSE;
		GdiFlush();
		if (copied) {
			const auto* begin = static_cast<const std::uint8_t*>(bits);
			pixels.bgra.assign(begin, begin + static_cast<std::size_t>(pixels.width) * pixels.height * BytesPerPixel);
		}
		SelectObject(memory, previous);
		DeleteObject(bitmap);
	}
	if (memory) DeleteDC(memory);
	ReleaseDC(nullptr, screen);
	if (!copied) return std::nullopt;
	// GDI leaves the alpha byte at zero, which the engine would take as transparent.
	for (std::size_t i = BytesPerPixel - 1; i < pixels.bgra.size(); i += BytesPerPixel) pixels.bgra[i] = Opaque;
	return pixels;
}

Text Recognize(const Pixels& pixels) {
	const auto size = static_cast<std::uint32_t>(pixels.bgra.size());
	winrt::Windows::Storage::Streams::Buffer buffer(size);
	std::memcpy(buffer.data(), pixels.bgra.data(), size);
	buffer.Length(size);
	SoftwareBitmap bitmap(BitmapPixelFormat::Bgra8, pixels.width, pixels.height, BitmapAlphaMode::Premultiplied);
	bitmap.CopyFromBuffer(buffer);
	Text text;
	for (const auto& line : CreateEngine().RecognizeAsync(bitmap).get().Lines()) {
		text.lines.push_back(winrt::to_string(line.Text()));
		for (const auto& word : line.Words()) {
			const auto r = word.BoundingRect();
			text.words.push_back({winrt::to_string(word.Text()), {static_cast<int>(r.X), static_cast<int>(r.Y),
				static_cast<int>(std::ceil(r.X + r.Width)), static_cast<int>(std::ceil(r.Y + r.Height))}});
		}
	}
	return text;
}

// The code re-read from its own letters, packed, with how many letters there were; empty off the link screen.
std::pair<std::string, std::size_t> RereadCode(const Pixels& screen, const std::vector<OcrWord>& words) {
	const auto row    = FindCodeRow(words);
	const auto packed = row ? PackCode(screen, *row, g_maxDimension) : std::nullopt;
	if (!packed) return {};
	std::string code;
	for (const auto& line : Recognize(packed->pixels).lines) code += line;
	return {code, packed->letters};
}

}

bool Available() {
	static const bool available = [] {
		if (System::UnderWine()) {
			Log::Line("OCR: off under Wine");
			return false;
		}
		for (const char* dll : WinRtDlls) {
			if (FAILED(__HrLoadAllImportsForDll(dll))) {
				Log::Line(std::format("OCR: {} could not be loaded", dll));
				return false;
			}
		}
		// C++/WinRT caches the engine's factory: the apartment it came from must outlive every reading.
		using IncrementMta = HRESULT(WINAPI*)(void** cookie); // CoIncrementMTAUsage, looked up: Windows 8 and later
		const auto increment = reinterpret_cast<IncrementMta>(GetProcAddress(GetModuleHandleW(L"ole32.dll"), "CoIncrementMTAUsage"));
		void* cookie = nullptr;
		if (!increment || FAILED(increment(&cookie))) {
			Log::Line("OCR: no multithreaded apartment");
			return false;
		}
		std::string language;
		const bool  ready = InApartment([&] {
			const OcrEngine engine = CreateEngine();
			if (!engine) return;
			language       = winrt::to_string(engine.RecognizerLanguage().LanguageTag());
			g_maxDimension = static_cast<int>(OcrEngine::MaxImageDimension());
		}) && g_maxDimension > 0;
		Log::Line(ready ? std::format("OCR: ready, {}", language) : "OCR: no recognizer language installed");
		return ready;
	}();
	return available;
}

std::optional<Reading> ReadWindow(HWND window) {
	if (!Available()) return std::nullopt;
	const auto pixels = Capture(window);
	if (!pixels) return std::nullopt;
	Reading reading;
	const bool read = InApartment([&] {
		Text text = Recognize(*pixels);
		reading.lines = std::move(text.lines);
		std::tie(reading.code, reading.codeLetters) = RereadCode(*pixels, text.words);
	});
	if (!read) return std::nullopt;
	return reading;
}

}
