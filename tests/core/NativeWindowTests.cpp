// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/InstanceWindow.hpp>
#include <aegrip/core/NativeWindow.hpp>

#include <gtest/gtest.h>

#include <thread>
#include <vector>

using namespace aegrip;

namespace {

/*! The window the fake factory made last, as the platform would hold it. */
struct WindowRecord {
	WindowRequest request;
	std::function<void()> closed;
	NativeView content;
	int shows{0};
	int resizes{0};
	bool open{false};
};
WindowRecord gRecord;
int gMade{0};

class FakeWindow final : public NativeWindow {
public:
	~FakeWindow() override { gRecord.open = false; }
	void show() override { ++gRecord.shows; }
	void resize(const WindowSize& size, const std::optional<WindowSize>& maximumSize) override
	{
		++gRecord.resizes;
		gRecord.request.size = size;
		gRecord.request.maximumSize = maximumSize;
	}
	void* parentView() const noexcept override { return &gRecord; }
	void setContent(NativeView view) override { gRecord.content = std::move(view); }
};

std::unique_ptr<NativeWindow> makeFakeWindow(const WindowRequest& request, std::function<void()> closed)
{
	++gMade;
	gRecord = WindowRecord{request, std::move(closed), nullptr, 0, 0, true};
	return std::make_unique<FakeWindow>();
}

std::unique_ptr<NativeWindow> makeNoWindow(const WindowRequest&, std::function<void()>)
{
	return nullptr;
}

/*! The user's click on the close box. The platform moves the handler out before it runs. */
void userCloses()
{
	const std::function<void()> closed = std::move(gRecord.closed);
	closed();
}

class GlowWindow final : public InstanceWindow {
public:
	std::string effectName() const override { return "Glow"; }
};

class InstanceWindowTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		gMade = 0;
		gRecord = {};
		setNativeWindowFactory(&makeFakeWindow);
	}
	void TearDown() override
	{
		window.reset();
		setNativeWindowFactory(nullptr);
	}

	std::unique_ptr<GlowWindow> window{std::make_unique<GlowWindow>()};
};

NativeView viewOver(int& value)
{
	return NativeView(&value, [](void*) {});
}

}  // namespace

TEST_F(InstanceWindowTest, PresentingInstallsTheContentAndShowsTheWindow)
{
	int view = 0;
	window->setContentView(viewOver(view));
	EXPECT_EQ(window->parentView(), nullptr);
	ASSERT_FALSE(window->present({320, 200}));
	EXPECT_TRUE(window->presented());
	EXPECT_EQ(window->parentView(), &gRecord);
	EXPECT_EQ(gRecord.content.get(), &view);
	EXPECT_EQ(gRecord.request.size, (WindowSize{320, 200}));
	EXPECT_FALSE(gRecord.request.maximumSize);
	EXPECT_EQ(gRecord.shows, 1);
}

TEST_F(InstanceWindowTest, AWindowWithoutATitleTakesTheEffectsName)
{
	ASSERT_FALSE(window->present({320, 200}));
	EXPECT_EQ(gRecord.request.title, "Glow");
	window->close();
	window->title = "Curves";
	ASSERT_FALSE(window->present({320, 200}));
	EXPECT_EQ(gRecord.request.title, "Curves");
}

TEST_F(InstanceWindowTest, AResizableWindowCarriesBothSizes)
{
	ASSERT_FALSE(window->present({320, 200}, {640, 400}));
	EXPECT_EQ(gRecord.request.size, (WindowSize{320, 200}));
	EXPECT_EQ(gRecord.request.maximumSize, (WindowSize{640, 400}));
}

TEST_F(InstanceWindowTest, PresentingAgainShowsTheSameWindow)
{
	ASSERT_FALSE(window->present({320, 200}));
	ASSERT_FALSE(window->present({640, 400}));
	EXPECT_EQ(gMade, 1);
	EXPECT_EQ(gRecord.shows, 2);
}

TEST_F(InstanceWindowTest, PresentingWithOtherSizesResizesTheOpenWindow)
{
	ASSERT_FALSE(window->present({320, 200}));
	ASSERT_FALSE(window->present({320, 200}));
	EXPECT_EQ(gRecord.resizes, 0);
	ASSERT_FALSE(window->present({320, 200}, {640, 400}));
	EXPECT_EQ(gRecord.resizes, 1);
	EXPECT_EQ(gRecord.request.maximumSize, (WindowSize{640, 400}));
	ASSERT_FALSE(window->present({480, 320}));
	EXPECT_EQ(gRecord.resizes, 2);
	EXPECT_EQ(gRecord.request.size, (WindowSize{480, 320}));
	EXPECT_FALSE(gRecord.request.maximumSize);
	EXPECT_EQ(window->present({0, 320}).code(), ErrorCode::Unsupported);
	EXPECT_EQ(gRecord.resizes, 2);
	EXPECT_TRUE(window->presented());
}

TEST_F(InstanceWindowTest, AHostWithoutWindowsReportsUnsupported)
{
	setNativeWindowFactory(&makeNoWindow);
	EXPECT_EQ(window->present({320, 200}).code(), ErrorCode::Unsupported);
	EXPECT_FALSE(window->presented());
}

TEST_F(InstanceWindowTest, AnEmptySizeOpensNothing)
{
	EXPECT_TRUE(window->present({0, 200}));
	EXPECT_TRUE(window->present({320, 200}, {640, 0}));
	EXPECT_EQ(gMade, 0);
}

TEST_F(InstanceWindowTest, SettingTheContentSwapsItInAnOpenWindow)
{
	int first = 0;
	int second = 0;
	window->setContentView(viewOver(first));
	ASSERT_FALSE(window->present({320, 200}));
	window->setContentView(viewOver(second));
	EXPECT_EQ(gRecord.content.get(), &second);
	window->setContentView(nullptr);
	EXPECT_EQ(gRecord.content, nullptr);
}

TEST_F(InstanceWindowTest, ClosingReportsWhetherAWindowWasOpen)
{
	bool notified = false;
	window->onClosed = [&] { notified = true; };
	EXPECT_FALSE(window->close());
	ASSERT_FALSE(window->present({320, 200}));
	EXPECT_TRUE(window->close());
	EXPECT_FALSE(window->presented());
	EXPECT_FALSE(gRecord.open);
	EXPECT_FALSE(notified);
}

TEST_F(InstanceWindowTest, TheUsersCloseClearsTheStateAndKeepsTheContent)
{
	int view = 0;
	int notified = 0;
	window->onClosed = [&] { ++notified; };
	window->setContentView(viewOver(view));
	ASSERT_FALSE(window->present({320, 200}));
	userCloses();
	EXPECT_EQ(notified, 1);
	EXPECT_FALSE(window->presented());
	EXPECT_FALSE(gRecord.open);
	ASSERT_FALSE(window->present({320, 200}));
	EXPECT_EQ(gRecord.content.get(), &view);
}

TEST_F(InstanceWindowTest, TheClosedHandlerMayPresentAgain)
{
	window->onClosed = [&] {
		window->onClosed = nullptr;
		EXPECT_FALSE(window->present({100, 100}));
	};
	ASSERT_FALSE(window->present({320, 200}));
	userCloses();
	EXPECT_TRUE(window->presented());
	EXPECT_EQ(gMade, 2);
	EXPECT_EQ(gRecord.request.size, (WindowSize{100, 100}));
}

TEST_F(InstanceWindowTest, TheObjectsEndClosesTheWindow)
{
	ASSERT_FALSE(window->present({320, 200}));
	window.reset();
	EXPECT_FALSE(gRecord.open);
}

#if defined(__APPLE__)
TEST_F(InstanceWindowTest, PresentingOffTheMainThreadIsRefused)
{
	Error error;
	std::thread([&] { error = window->present({320, 200}); }).join();
	EXPECT_EQ(error.code(), ErrorCode::WrongPhase);
	EXPECT_EQ(gMade, 0);
}
#else
TEST(NativeWindowTest, NoWindowOpensWithoutAProvider)
{
	EXPECT_EQ(makeNativeWindow({"", {320, 200}, std::nullopt}, nullptr), nullptr);
}
#endif

TEST(NativeWindowTest, ANullViewWrapsToNull)
{
	EXPECT_EQ(retainNativeView(nullptr), nullptr);
}
