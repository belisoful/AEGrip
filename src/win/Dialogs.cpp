// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows dialogs: the system's popup menu, and a dialog box built in memory. Neither needs a window
// class or a resource of the plug-in.
#include "ContentView.hpp"
#include "WindowThread.hpp"

#include <aegrip/core/Dialogs.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr WORD kEditId = 100;
/*! The system's classes in a dialog template. */
constexpr WORD kButtonClass = 0x0080;
constexpr WORD kEditClass = 0x0081;

/*! UTF-16 as UTF-8. */
std::string narrow(std::wstring_view text)
{
	const int length = static_cast<int>(text.size());
	const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
	std::string out(static_cast<std::size_t>(std::max(0, count)), '\0');
	if (count > 0) {
		WideCharToMultiByte(CP_UTF8, 0, text.data(), length, out.data(), count, nullptr, nullptr);
	}
	return out;
}

/*! Lines as an edit control reads them, which ends each one with two characters. */
std::wstring controlLines(const std::wstring& text)
{
	std::wstring out;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) {
			out += L'\r';
		}
		out += text[i];
	}
	return out;
}

std::wstring plainLines(const std::wstring& text)
{
	std::wstring out;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (text[i] != L'\r' || i + 1 == text.size() || text[i + 1] != L'\n') {
			out += text[i];
		}
	}
	return out;
}

/*! A dialog template in memory, measured in dialog units. */
class Template {
public:
	Template(const std::wstring& title, short width, short height, WORD controls)
	{
		add(DWORD{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER});
		add(DWORD{0});
		add(controls);
		place(0, 0, width, height);
		// No menu, and the dialog's usual class.
		add(WORD{0});
		add(WORD{0});
		add(title);
		add(WORD{9});
		add(L"Segoe UI");
	}

	void control(WORD type, WORD id, DWORD style, DWORD extendedStyle, const std::wstring& text, short x, short y, short width, short height)
	{
		// Each control starts at a multiple of four bytes.
		if (words_.size() % 2 != 0) {
			words_.push_back(0);
		}
		add(style | WS_CHILD | WS_VISIBLE);
		add(extendedStyle);
		place(x, y, width, height);
		add(id);
		add(WORD{0xFFFF});
		add(type);
		add(text);
		add(WORD{0});
	}

	/*! The template, at an address that is a multiple of four. */
	std::vector<DWORD> bytes() const
	{
		std::vector<DWORD> out((words_.size() + 1) / 2);
		std::copy(words_.begin(), words_.end(), reinterpret_cast<WORD*>(out.data()));
		return out;
	}

private:
	void add(WORD value) { words_.push_back(value); }
	void add(DWORD value)
	{
		words_.push_back(LOWORD(value));
		words_.push_back(HIWORD(value));
	}
	void add(const std::wstring& text)
	{
		for (const wchar_t c : text) {
			words_.push_back(static_cast<WORD>(c));
		}
		words_.push_back(0);
	}
	void place(short x, short y, short width, short height)
	{
		for (const short value : {x, y, width, height}) {
			words_.push_back(static_cast<WORD>(value));
		}
	}

	std::vector<WORD> words_;
};

struct TextAnswer {
	std::wstring text;
	bool accepted{false};
};

std::wstring textOf(HWND control)
{
	std::wstring text(static_cast<std::size_t>(std::max(0, GetWindowTextLengthW(control))) + 1, L'\0');
	text.resize(static_cast<std::size_t>(std::max(0, GetWindowTextW(control, text.data(), static_cast<int>(text.size())))));
	return text;
}

INT_PTR CALLBACK textProcedure(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_INITDIALOG) {
		SetWindowLongPtrW(dialog, DWLP_USER, lParam);
		const HWND edit = GetDlgItem(dialog, kEditId);
		// Zero is the largest limit. The usual one cuts a long text.
		SendMessageW(edit, EM_SETLIMITTEXT, 0, 0);
		SetWindowTextW(edit, reinterpret_cast<const TextAnswer*>(lParam)->text.c_str());
		SendMessageW(edit, EM_SETSEL, 0, -1);
		SetFocus(edit);
		// The focus is set, so the system leaves it.
		return FALSE;
	}
	if (message != WM_COMMAND) {
		return FALSE;
	}
	const WORD command = LOWORD(wParam);
	if (command != IDOK && command != IDCANCEL) {
		return FALSE;
	}
	auto* const answer = reinterpret_cast<TextAnswer*>(GetWindowLongPtrW(dialog, DWLP_USER));
	if (command == IDOK && answer != nullptr) {
		try {
			answer->text = textOf(GetDlgItem(dialog, kEditId));
			answer->accepted = true;
		} catch (...) {
			// Without the text there is no answer.
		}
	}
	EndDialog(dialog, command);
	return TRUE;
}

/*! The window a dialog belongs to, on this thread, or null. */
HWND ownerWindow() noexcept
{
	const HWND host = win::hostMainWindow();
	return host != nullptr && GetWindowThreadProcessId(host, nullptr) == GetCurrentThreadId() ? host : nullptr;
}

class WindowsDialogs final : public Dialogs {
public:
	std::optional<std::string> text(const TextPrompt& prompt) override
	{
		TextAnswer answer{controlLines(win::wide(prompt.text)), false};
		const short lines = prompt.multiline ? 80 : 14;
		Template form(win::wide(prompt.title), 220, static_cast<short>(lines + 36), 3);
		const DWORD multiline = ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL;
		form.control(kEditClass, kEditId, WS_BORDER | WS_TABSTOP | (prompt.multiline ? multiline : DWORD{ES_AUTOHSCROLL}), 0, L"", 7, 7, 206, lines);
		const short row = static_cast<short>(lines + 15);
		form.control(kButtonClass, IDOK, WS_TABSTOP | (prompt.multiline ? BS_PUSHBUTTON : BS_DEFPUSHBUTTON), 0, L"OK", 109, row, 50, 14);
		form.control(kButtonClass, IDCANCEL, WS_TABSTOP | BS_PUSHBUTTON, 0, L"Cancel", 163, row, 50, 14);
		const std::vector<DWORD> bytes = form.bytes();
		const INT_PTR result = DialogBoxIndirectParamW(win::thisModule(), reinterpret_cast<LPCDLGTEMPLATEW>(bytes.data()), ownerWindow(), &textProcedure, reinterpret_cast<LPARAM>(&answer));
		if (result != IDOK || !answer.accepted) {
			return std::nullopt;
		}
		return narrow(plainLines(answer.text));
	}

	std::optional<std::size_t> menu(const std::vector<ViewMenuItem>& items) override
	{
		const HWND owner = ownerWindow();
		if (owner == nullptr) {
			return std::nullopt;
		}
		const HMENU menu = win::makeViewMenu(items);
		POINT at{};
		GetCursorPos(&at);
		// Without the foreground a click beside the menu does not close it.
		SetForegroundWindow(owner);
		const int picked = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, owner, nullptr);
		DestroyMenu(menu);
		return picked > 0 && static_cast<std::size_t>(picked) <= items.size() ? std::optional(static_cast<std::size_t>(picked) - 1) : std::nullopt;
	}
};

}  // namespace

std::shared_ptr<Dialogs> makeWindowsDialogs()
{
	return std::make_shared<WindowsDialogs>();
}

AEGRIP_NAMESPACE_END
