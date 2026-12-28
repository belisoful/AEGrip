// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Windows dialogs. A second thread plays the user, because both wait inside the call.
#include "WinTestHost.hpp"

#include <aegrip/core/Dialogs.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace aegrip;

namespace {

/*! The first visible window of this process with the class, or null when none comes in time. */
HWND waitForWindow(const wchar_t* className)
{
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (std::chrono::steady_clock::now() < end) {
		HWND window = nullptr;
		while ((window = FindWindowExW(nullptr, window, className, nullptr)) != nullptr) {
			DWORD process = 0;
			GetWindowThreadProcessId(window, &process);
			if (process == GetCurrentProcessId() && IsWindowVisible(window)) {
				return window;
			}
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	ADD_FAILURE() << "the window did not open";
	return nullptr;
}

constexpr const wchar_t* kDialog = L"#32770";
constexpr const wchar_t* kMenu = L"#32768";

HWND editIn(HWND dialog)
{
	return FindWindowExW(dialog, nullptr, L"Edit", nullptr);
}

class DialogsWinTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		shown = dialogs();
		ASSERT_NE(shown, nullptr);
	}
	/*! The dialog's answer while `user` acts on it from another thread. */
	std::optional<std::string> ask(const TextPrompt& prompt, const std::function<void(HWND)>& user)
	{
		std::thread other([&user] {
			if (const HWND dialog = waitForWindow(kDialog)) {
				user(dialog);
			}
		});
		std::optional<std::string> answer = shown->text(prompt);
		other.join();
		return answer;
	}

	WinTestHost host;
	std::shared_ptr<Dialogs> shown;
};

}  // namespace

TEST_F(DialogsWinTest, TheTextComesBackUnchanged)
{
	const std::string text = "Gl\xC3\xBC" "ck \xF0\x9F\x8E\xAC & more";
	EXPECT_EQ(ask({"Title", text, false}, [](HWND dialog) { SendMessageW(dialog, WM_COMMAND, IDOK, 0); }), text);
	const std::string lines = "one\ntwo\n\nfour";
	EXPECT_EQ(ask({"Title", lines, true}, [](HWND dialog) { SendMessageW(dialog, WM_COMMAND, IDOK, 0); }), lines);
}

TEST_F(DialogsWinTest, TheUsersTextComesBack)
{
	EXPECT_EQ(ask({"Title", "old", false},
	              [](HWND dialog) {
		              SendMessageW(editIn(dialog), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"new"));
		              SendMessageW(dialog, WM_COMMAND, IDOK, 0);
	              }),
	          "new");
}

TEST_F(DialogsWinTest, ALongTextIsNotCut)
{
	const std::string text(100000, 'x');
	EXPECT_EQ(ask({"Title", text, true}, [](HWND dialog) { SendMessageW(dialog, WM_COMMAND, IDOK, 0); }), text);
}

TEST_F(DialogsWinTest, CancelAndTheCloseButtonGiveNothing)
{
	EXPECT_EQ(ask({"Title", "old", false}, [](HWND dialog) { SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0); }), std::nullopt);
	EXPECT_EQ(ask({"Title", "old", true}, [](HWND dialog) { SendMessageW(dialog, WM_SYSCOMMAND, SC_CLOSE, 0); }), std::nullopt);
}

TEST_F(DialogsWinTest, TheMenuAnswersTheRowOfTheList)
{
	const std::vector<ViewMenuItem> rows{{"First", true, nullptr}, {"", true, nullptr}, {"Third", true, nullptr}};
	std::thread other([this] {
		if (waitForWindow(kMenu) != nullptr) {
			// The menu's loop reads the keys of its owner. The second row is a separator, which the arrow skips.
			for (const int key : {VK_DOWN, VK_DOWN, VK_RETURN}) {
				PostMessageW(host.window(), WM_KEYDOWN, static_cast<WPARAM>(key), 0);
			}
		}
	});
	EXPECT_EQ(shown->menu(rows), std::optional<std::size_t>(2));
	other.join();
}

TEST_F(DialogsWinTest, AClosedMenuAnswersNothing)
{
	std::thread other([this] {
		if (waitForWindow(kMenu) != nullptr) {
			PostMessageW(host.window(), WM_KEYDOWN, VK_ESCAPE, 0);
		}
	});
	EXPECT_EQ(shown->menu({{"First", true, nullptr}}), std::nullopt);
	other.join();
}
