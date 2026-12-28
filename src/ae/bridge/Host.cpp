// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Host.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <exception>
#include <new>
#include <string>


AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

constexpr const char* kCodeKey = "code";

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

std::vector<A_UTF16Char> toUtf16(std::string_view utf8)
{
	std::vector<A_UTF16Char> out;
	for (std::size_t i = 0; i < utf8.size();) {
		const auto first = static_cast<unsigned char>(utf8[i++]);
		const int more = first < 0x80 ? 0 : first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : -1;
		std::uint32_t code = more == 0 ? first : first & (0x3F >> std::max(more, 0));
		int found = 0;
		while (found < more && i < utf8.size() && (static_cast<unsigned char>(utf8[i]) & 0xC0) == 0x80) {
			code = code << 6 | (static_cast<unsigned char>(utf8[i++]) & 0x3F);
			++found;
		}
		if (more < 0 || found < more || code > 0x10FFFF) {
			code = 0xFFFD;
		}
		if (code >= 0x10000) {
			out.push_back(static_cast<A_UTF16Char>(0xD800 + ((code - 0x10000) >> 10)));
			code = 0xDC00 + ((code - 0x10000) & 0x3FF);
		}
		out.push_back(static_cast<A_UTF16Char>(code));
	}
	out.push_back(0);
	return out;
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
