// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ArbitraryData.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

using Shared = std::shared_ptr<const void>;

/*! What a handle leads to. */
struct Held {
	Shared value;
	/*! Stored bytes this version cannot read. `value` is then the default. They stay until an edit. */
	std::shared_ptr<const Bytes> unread;
};

/*! What a handle holds. */
struct Cell {
	static constexpr std::uint64_t kMark = 0x4145'4752'4950'4152;
	std::uint64_t mark{kMark};
	Held* held{nullptr};
};

/*! The cell of a handle, or one without a value. */
Cell cellIn(const PF_InData& in, PF_ArbitraryH handle)
{
	const LockedHandle locked(in, handle);
	Cell cell;
	if (locked.size() < sizeof cell) {
		return {};
	}
	std::memcpy(&cell, locked.data(), sizeof cell);
	return cell.mark == Cell::kMark ? cell : Cell{};
}

Error missing(const char* what)
{
	return Error::make(ErrorCode::HostCall, "The application sent an incomplete request.", what);
}

/*! The value of a handle, or the type's default for a handle without one. */
Shared valueOr(const PF_InData& in, PF_ArbitraryH handle, const ArbitraryType& type)
{
	Shared value = arbitraryIn(in, handle);
	return value != nullptr ? value : Shared(type.make());
}

/*! What a handle leads to, or the type's default. */
Held heldOr(const PF_InData& in, PF_ArbitraryH handle, const ArbitraryType& type)
{
	const Cell cell = cellIn(in, handle);
	return cell.held != nullptr ? *cell.held : Held{type.make(), nullptr};
}

Bytes flatBytes(const Held& held, const ArbitraryType& type)
{
	return held.unread != nullptr ? *held.unread : type.flatten(held.value.get());
}

PF_ArbitraryH newHeld(const PF_InData& in, Held held)
{
	auto owned = std::make_unique<Held>(std::move(held));
	Cell cell;
	cell.held = owned.get();
	const PF_ArbitraryH handle = newHandle(in, &cell, sizeof cell);
	static_cast<void>(owned.release());
	return handle;
}

/*! The size of a text with its end, as the host counts it. */
A_u_long textSize(const std::optional<std::string>& text) noexcept
{
	return text ? static_cast<A_u_long>(text->size() + 1) : 1;
}

}  // namespace

PF_ArbitraryH newArbitrary(const PF_InData& in, Shared value)
{
	return newHeld(in, {std::move(value), nullptr});
}

Shared arbitraryIn(const PF_InData& in, PF_ArbitraryH handle)
{
	const Cell cell = cellIn(in, handle);
	return cell.held == nullptr ? nullptr : cell.held->value;
}

void replaceArbitrary(const PF_InData& in, PF_ArbitraryH& handle, Shared value)
{
	const Cell cell = cellIn(in, handle);
	if (cell.held == nullptr) {
		handle = newArbitrary(in, std::move(value));
		return;
	}
	*cell.held = {std::move(value), nullptr};
}

Error answerArbitrary(const PF_InData& in, const ParamTable& params, PF_ArbParamsExtra& extra)
{
	const ParamSpec* spec = params.find(static_cast<ParameterId>(extra.id));
	if (spec == nullptr || spec->type != ParamType::Arbitrary) {
		return hostError(PF_Err_UNRECOGNIZED_PARAM_TYPE, "arbitrary data callback").with("id", std::to_string(extra.id));
	}
	const ArbitraryType& type = *spec->arbitrary;
	switch (extra.which_function) {
	case PF_Arbitrary_NEW_FUNC:
		if (extra.u.new_func_params.arbPH == nullptr) {
			return missing("no place for the new value");
		}
		*extra.u.new_func_params.arbPH = newArbitrary(in, type.make());
		return Error::none();
	case PF_Arbitrary_DISPOSE_FUNC: {
		const PF_ArbitraryH handle = extra.u.dispose_func_params.arbH;
		const std::unique_ptr<Held> owned(cellIn(in, handle).held);
		disposeHandle(in, handle);
		return Error::none();
	}
	case PF_Arbitrary_COPY_FUNC: {
		const auto& call = extra.u.copy_func_params;
		if (call.dst_arbPH == nullptr) {
			return missing("no place for the copy");
		}
		*call.dst_arbPH = newHeld(in, heldOr(in, call.src_arbH, type));
		return Error::none();
	}
	case PF_Arbitrary_FLAT_SIZE_FUNC: {
		const auto& call = extra.u.flat_size_func_params;
		if (call.flat_data_sizePLu == nullptr) {
			return missing("no place for the size");
		}
		*call.flat_data_sizePLu = static_cast<A_u_long>(flatBytes(heldOr(in, call.arbH, type), type).size());
		return Error::none();
	}
	case PF_Arbitrary_FLATTEN_FUNC: {
		const auto& call = extra.u.flatten_func_params;
		const Bytes bytes = flatBytes(heldOr(in, call.arbH, type), type);
		if (call.flat_dataPV == nullptr || call.buf_sizeLu < bytes.size()) {
			return missing("the memory is too small for the value");
		}
		std::memcpy(call.flat_dataPV, bytes.data(), bytes.size());
		return Error::none();
	}
	case PF_Arbitrary_UNFLATTEN_FUNC: {
		const auto& call = extra.u.unflatten_func_params;
		if (call.arbPH == nullptr) {
			return missing("no place for the value");
		}
		const auto* bytes = static_cast<const std::uint8_t*>(call.flat_dataPV);
		const std::span<const std::uint8_t> stored(bytes, bytes == nullptr ? 0 : static_cast<std::size_t>(call.buf_sizeLu));
		Result<std::shared_ptr<void>> value = type.unflatten(stored);
		if (value.ok()) {
			*call.arbPH = newArbitrary(in, value.value());
			return Error::none();
		}
		// A project still opens when one value is damaged or comes from a later release.
		systemLog().error(Error(value.error()).with("parameter", spec->name).describe());
		*call.arbPH = newHeld(in, {type.make(), stored.empty() ? nullptr : std::make_shared<const Bytes>(stored.begin(), stored.end())});
		return Error::none();
	}
	case PF_Arbitrary_INTERP_FUNC: {
		const auto& call = extra.u.interp_func_params;
		if (call.interpPH == nullptr) {
			return missing("no place for the value");
		}
		const Shared left = valueOr(in, call.left_arbH, type);
		const Shared right = valueOr(in, call.right_arbH, type);
		*call.interpPH = newArbitrary(in, type.interpolate(left.get(), right.get(), call.tF));
		return Error::none();
	}
	case PF_Arbitrary_COMPARE_FUNC: {
		const auto& call = extra.u.compare_func_params;
		if (call.compareP == nullptr) {
			return missing("no place for the result");
		}
		const Held a = heldOr(in, call.a_arbH, type);
		const Held b = heldOr(in, call.b_arbH, type);
		if (a.unread != nullptr || b.unread != nullptr) {
			*call.compareP = flatBytes(a, type) == flatBytes(b, type) ? PF_ArbCompare_EQUAL : PF_ArbCompare_NOT_EQUAL;
			return Error::none();
		}
		const std::partial_ordering order = type.compare(a.value.get(), b.value.get());
		*call.compareP = order == std::partial_ordering::equivalent ? PF_ArbCompare_EQUAL
			: order == std::partial_ordering::less              ? PF_ArbCompare_LESS
			: order == std::partial_ordering::greater           ? PF_ArbCompare_MORE
																: PF_ArbCompare_NOT_EQUAL;
		return Error::none();
	}
	case PF_Arbitrary_PRINT_SIZE_FUNC: {
		const auto& call = extra.u.print_size_func_params;
		if (call.print_sizePLu == nullptr) {
			return missing("no place for the size");
		}
		*call.print_sizePLu = textSize(type.toText(valueOr(in, call.arbH, type).get()));
		return Error::none();
	}
	case PF_Arbitrary_PRINT_FUNC: {
		const auto& call = extra.u.print_func_params;
		const std::optional<std::string> text = type.toText(valueOr(in, call.arbH, type).get());
		if (call.print_bufferPC == nullptr || call.print_sizeLu < textSize(text)) {
			return missing("the memory is too small for the text");
		}
		std::memcpy(call.print_bufferPC, text ? text->c_str() : "", textSize(text));
		return Error::none();
	}
	case PF_Arbitrary_SCAN_FUNC: {
		const auto& call = extra.u.scan_func_params;
		if (call.arbPH == nullptr) {
			return missing("no place for the value");
		}
		const std::string_view text(call.bufPC == nullptr ? "" : call.bufPC, call.bufPC == nullptr ? 0 : static_cast<std::size_t>(call.bytes_to_scanLu));
		// The host may count the end of the text.
		const std::shared_ptr<void> value = type.fromText(text.substr(0, text.find('\0')));
		if (value == nullptr) {
			return hostError(PF_Err_CANNOT_PARSE_KEYFRAME_TEXT, "scan");
		}
		*call.arbPH = newArbitrary(in, value);
		return Error::none();
	}
	default:
		return hostError(PF_Err_INVALID_CALLBACK, "arbitrary data callback");
	}
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
