// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ProbeLog.hpp"

#include <aegrip/ae/host/SystemServices.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <mutex>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <pthread.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <process.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace probe {

namespace {

std::string quoted(std::string_view text)
{
	std::string out = "\"";
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			out += '\\';
			out += c;
		} else if (static_cast<unsigned char>(c) < 0x20) {
			char code[8];
			std::snprintf(code, sizeof code, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
			out += code;
		} else {
			out += c;
		}
	}
	return out + "\"";
}

std::string numberText(double value)
{
	if (!std::isfinite(value)) {
		return "null";
	}
	char text[40];
	std::snprintf(text, sizeof text, "%.10g", value);
	return text;
}

int processId() noexcept
{
#if defined(_WIN32)
	return _getpid();
#else
	return getpid();
#endif
}

/*! A small number for a thread, in the order of its first line. */
int threadNumber() noexcept
{
	static std::atomic<int> last{0};
	thread_local const int number = ++last;
	return number;
}

#if defined(_WIN32)
/*! The thread of global setup, or 0 before it. */
std::atomic<unsigned long> mainThread{0};
#endif

struct File {
	std::mutex mutex;
	std::FILE* file{nullptr};
	std::filesystem::path path;
	bool opened{false};
	std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};
};

File& log()
{
	// Never destroyed: the host can call a probe while the system unloads it.
	static File& file = *new File;
	return file;
}

}  // namespace

Fields& Fields::addNumber(std::string_view key, const std::string& text)
{
	body_ += body_.empty() ? "" : ",";
	body_ += quoted(key) + ":" + text;
	return *this;
}

Fields& Fields::add(std::string_view key, std::string_view value)
{
	return addNumber(key, quoted(value));
}

Fields& Fields::add(std::string_view key, bool value)
{
	return addNumber(key, value ? "true" : "false");
}

Fields& Fields::add(std::string_view key, double value)
{
	return addNumber(key, numberText(value));
}

Fields& Fields::add(std::string_view key, const void* value)
{
	char text[24];
	std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(value)));
	return addNumber(key, quoted(text));
}

Fields& Fields::add(std::string_view key, std::initializer_list<double> values)
{
	std::string text = "[";
	for (const double value : values) {
		text += (text.size() > 1 ? "," : "") + numberText(value);
	}
	return addNumber(key, text + "]");
}

void noteMainThread() noexcept
{
#if defined(_WIN32)
	mainThread = GetCurrentThreadId();
#endif
}

void openLog(const char* probe)
{
	File& to = log();
	{
		const std::lock_guard lock(to.mutex);
		if (to.opened) {
			return;
		}
		to.opened = true;
		std::error_code ignored;
		const std::filesystem::path folder = aegrip::SystemPaths("org.belisoful.aegrip.probes").logDirectory() / "Probes";
		std::filesystem::create_directories(folder, ignored);
		const std::time_t time = std::time(nullptr);
		char stamp[32];
		std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&time));
		to.path = folder / (std::string(probe) + "-" + stamp + "-" + std::to_string(processId()) + ".jsonl");
#if defined(_WIN32)
		to.file = _wfopen(to.path.c_str(), L"ab");
#else
		to.file = std::fopen(to.path.c_str(), "ab");
#endif
	}
	write("start", Fields().add("probe", probe).add("process", processId()).add("built", __DATE__ " " __TIME__).add("pointer_bytes", sizeof(void*)));
}

void write(std::string_view event, const Fields& fields)
{
	Fields line;
	line.add("event", event).add("ms", now()).add("thread", threadNumber());
#if defined(__APPLE__)
	line.add("main", pthread_main_np() != 0);
#elif defined(_WIN32)
	if (const unsigned long known = mainThread) {
		line.add("main", GetCurrentThreadId() == known);
	}
#endif
	const std::string text = "{" + line.body() + (fields.body().empty() ? "" : ",") + fields.body() + "}\n";
	File& to = log();
	const std::lock_guard lock(to.mutex);
	if (to.file != nullptr) {
		std::fwrite(text.data(), 1, text.size(), to.file);
		std::fflush(to.file);
	}
}

std::filesystem::path logFile()
{
	File& from = log();
	const std::lock_guard lock(from.mutex);
	return from.path;
}

double now() noexcept
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - log().start).count();
}

std::uint64_t footprint() noexcept
{
#if defined(__APPLE__)
	task_vm_info_data_t info{};
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
		return info.phys_footprint;
	}
#endif
	return 0;
}

}  // namespace probe
