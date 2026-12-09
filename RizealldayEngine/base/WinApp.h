#pragma once
#include <Windows.h>
#include <cstdint>
#include <string>
#include <functional>
#include <vector>

class WinApp
{
public:
	static constexpr int32_t kClientWidth = 1280;
	static constexpr int32_t kClientHeight = 720;

	static WinApp* GetInstance();

	static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

	/// Create game window
	void CreateGameWindow(const char* title = "Rizeallday Engine", int width = kClientWidth, int height = kClientHeight);

	/// Terminate game window
	void TerminateGameWindow();

	/// Process Windows messages (returns true when WM_QUIT received)
	bool ProcessMessage();

	/// Called on WM_CLOSE (window X button, Alt+F4). Return true to close now, false to keep the window
	/// open (e.g. to ask about unsaved changes first). Pass nullptr to always close.
	void SetCloseRequestHandler(std::function<bool()> handler) { closeRequestHandler_ = std::move(handler); }
	/// Same decision as WM_CLOSE, usable from menus: quits when the handler allows it
	void RequestClose();

	/// Files / folders dropped from Explorer onto the window (UTF-8 paths). Pass nullptr to stop accepting drops.
	void SetFileDropHandler(std::function<void(const std::vector<std::string>&)> handler);

	/// Runs fn at the next ProcessMessage, outside any frame: moving or resizing the window there resizes the swap chain
	/// (WM_SIZE) while no command list uses its back buffers
	void RunBetweenFrames(std::function<void()> fn) { betweenFrames_.push_back(std::move(fn)); }

	/// Borderless window over the whole monitor (on), or back to the window it was before (off). Call between frames
	/// (RunBetweenFrames or a window message): the swap chain resizes through WM_SIZE.
	void SetBorderlessFullscreen(bool on);
	bool IsBorderlessFullscreen() const { return fullscreen_; }
	/// F11 and Alt+Enter switch SetBorderlessFullscreen (exported games; the editor leaves it off)
	void EnableFullscreenKeys(bool enable) { fullscreenKeys_ = enable; }

	HWND GetHWND() const { return hwnd_; }
	HINSTANCE GetHInstance() const { return wc_.hInstance; }
	int GetClientWidth() const;
	int GetClientHeight() const;

private:
	WinApp() = default;
	~WinApp() = default;
	WinApp(const WinApp&) = delete;
	WinApp& operator=(const WinApp&) = delete;

	HWND hwnd_ = nullptr;
	WNDCLASS wc_ = {};
	std::function<bool()> closeRequestHandler_;
	std::vector<std::function<void()>> betweenFrames_;
	std::function<void(const std::vector<std::string>&)> fileDropHandler_;
	bool fullscreen_ = false;
	bool fullscreenKeys_ = false;
	LONG_PTR windowedStyle_ = 0;
	WINDOWPLACEMENT windowedPlacement_{ sizeof(WINDOWPLACEMENT) };
};
