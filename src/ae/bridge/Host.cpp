// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Host.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <exception>
#include <new>
#include <string>

#if defined(__APPLE__)
#include <os/log.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <cstdio>
#endif

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

constexpr const char* kCodeKey = "code";

class SystemLog final : public LogService {
public:
	void log(LogLevel level, std::string_view message) override
	{
		const std::string text(message);
#if defined(__APPLE__)
		static const os_log_t sink = os_log_create("org.belisoful.aegrip", "effect");
		os_log_with_type(sink, level == LogLevel::Error ? OS_LOG_TYPE_ERROR : level == LogLevel::Debug ? OS_LOG_TYPE_DEBUG : OS_LOG_TYPE_DEFAULT, "%{public}s", text.c_str());
#elif defined(_WIN32)
		static_cast<void>(level);
		OutputDebugStringA(("AEGrip: " + text + "\n").c_str());
#else
		static_cast<void>(level);
		std::fprintf(stderr, "AEGrip: %s\n", text.c_str());
#endif
	}
};

}  // namespace

Error hostError(PF_Err code, const char* function)
{
	if (code == PF_Err_NONE) {
		return Error::none();
	}
	if (code == PF_Interrupt_CANCEL) {
		return Error::cancelled();
	}
	const ErrorCode kind = code == PF_Err_OUT_OF_MEMORY ? ErrorCode::Memory : ErrorCode::HostCall;
	return Error::make(kind, "The application reported an error.", function).with(kCodeKey, std::to_string(code));
}

PF_Err codeOf(const Error& error) noexcept
{
	switch (error.code()) {
	case ErrorCode::None:
		return PF_Err_NONE;
	case ErrorCode::Cancelled:
		return PF_Interrupt_CANCEL;
	case ErrorCode::Memory:
		return PF_Err_OUT_OF_MEMORY;
	case ErrorCode::HostCall:
		// The host gets its own code back.
		for (const auto& [key, value] : error.context()) {
			PF_Err code = PF_Err_NONE;
			if (key == kCodeKey && std::from_chars(value.data(), value.data() + value.size(), code).ec == std::errc() && code != PF_Err_NONE) {
				return code;
			}
		}
		break;
	default:
		break;
	}
	return PF_Err_INTERNAL_STRUCT_DAMAGED;
}

Error caught() noexcept
{
	try {
		try {
			throw;
		} catch (const AEGripException& failure) {
			return failure.error();
		} catch (const std::bad_alloc&) {
			return Error(ErrorCode::Memory, {});
		} catch (const std::exception& failure) {
			return Error::make(ErrorCode::Failed, "The effect failed.", failure.what());
		} catch (...) {
			return Error::make(ErrorCode::Failed, "The effect failed.", "an exception of an unknown type");
		}
	} catch (...) {
		return Error(ErrorCode::Memory, {});
	}
}

LogService& systemLog() noexcept
{
	static SystemLog log;
	return log;
}

PF_Handle newHandle(const PF_InData& in, const void* bytes, std::size_t size)
{
	const PF_Handle handle = in.utils->host_new_handle(size);
	void* memory = handle == nullptr ? nullptr : in.utils->host_lock_handle(handle);
	if (memory == nullptr) {
		disposeHandle(in, handle);
		throw AEGripException(hostError(PF_Err_OUT_OF_MEMORY, "host_new_handle"));
	}
	std::memcpy(memory, bytes, size);
	in.utils->host_unlock_handle(handle);
	return handle;
}

void copyText(std::string_view text, char* out, std::size_t capacity) noexcept
{
	std::size_t size = std::min(text.size(), capacity - 1);
	while (size > 0 && size < text.size() && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) {
		--size;
	}
	std::memcpy(out, text.data(), size);
	out[size] = '\0';
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
