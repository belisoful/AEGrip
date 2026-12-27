// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "SharedSequence.hpp"

#include <mutex>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

[[maybe_unused]] std::optional<EffectNumber> numberOf(const PF_InData& in, const HostProfile& profile)
{
	if (!profile.supports(Capability::SharedEffectData)) {
		return std::nullopt;
	}
	const Suite<PF_UtilitySuite4> utility(in);
	A_long number = 0;
	if (!utility || utility->GetFilterInstanceID(in.effect_ref, &number) != PF_Err_NONE) {
		return std::nullopt;
	}
	return number;
}

}  // namespace

#if defined(AEGRIP_HAS_PPRO_SDK)

namespace {

/*! What the host's pointer leads to. The host leaves the guarding to the effect. The lock covers the
    exchange of one pointer and no call of the host. */
struct Shared {
	std::mutex mutex;
	SharedBytes bytes;

	SharedBytes read()
	{
		const std::lock_guard lock(mutex);
		return bytes;
	}
	void replace(SharedBytes next)
	{
		const std::lock_guard lock(mutex);
		bytes.swap(next);
	}
};

OpaqueEffectDataType* toHost(Shared* shared) noexcept
{
	return reinterpret_cast<OpaqueEffectDataType*>(shared);
}

Shared* fromHost(OpaqueEffectDataType* data) noexcept
{
	return reinterpret_cast<Shared*>(data);
}

/*! Gives a reference back and frees the data after the last one. */
bool release(const PrSDKOpaqueEffectDataSuite& suite, EffectNumber number) noexcept
{
	OpaqueEffectDataType* last = nullptr;
	suite.ReleaseOpaqueEffectData(number, &last);
	delete fromHost(last);
	return last != nullptr;
}

/*! A reference while the object lives. */
class Reference {
public:
	Reference(const PrSDKOpaqueEffectDataSuite& suite, EffectNumber number) : suite_(suite), number_(number)
	{
		OpaqueEffectDataType* found = nullptr;
		require(suite.AcquireOpaqueEffectData(number, &found), "AcquireOpaqueEffectData");
		shared_ = fromHost(found);
	}
	~Reference()
	{
		if (shared_ != nullptr) {
			release(suite_, number_);
		}
	}
	Reference(const Reference&) = delete;
	Reference& operator=(const Reference&) = delete;

	/*! The data, or null when no copy registered any. */
	Shared* get() const noexcept { return shared_; }
	/*! Keeps the reference past this object's life. */
	void keep() noexcept { shared_ = nullptr; }

private:
	const PrSDKOpaqueEffectDataSuite& suite_;
	EffectNumber number_;
	Shared* shared_{nullptr};
};

}  // namespace

SharedSequence::SharedSequence(const PF_InData& in, const HostProfile& profile) : SharedSequence(in.pica_basicP, numberOf(in, profile)) {}

SharedSequence::SharedSequence(SPBasicSuite* basic, std::optional<EffectNumber> number) : suite_(number ? basic : nullptr), number_(suite_ ? number : std::nullopt) {}

SharedBytes SharedSequence::read() const
{
	if (!number_) {
		return nullptr;
	}
	const Reference reference(suite_.required(), *number_);
	return reference.get() == nullptr ? nullptr : reference.get()->read();
}

void SharedSequence::publish(Bytes bytes) const
{
	if (!number_) {
		return;
	}
	const Reference reference(suite_.required(), *number_);
	if (reference.get() != nullptr) {
		reference.get()->replace(std::make_shared<const Bytes>(std::move(bytes)));
	}
}

SharedBytes SharedSequence::join() const
{
	if (!number_) {
		return nullptr;
	}
	Reference reference(suite_.required(), *number_);
	if (reference.get() == nullptr) {
		return nullptr;
	}
	SharedBytes bytes = reference.get()->read();
	reference.keep();
	return bytes;
}

SharedBytes SharedSequence::offer(Bytes bytes) const
{
	if (!number_) {
		return nullptr;
	}
	auto mine = std::make_unique<Shared>();
	mine->bytes = std::make_shared<const Bytes>(std::move(bytes));
	OpaqueEffectDataType* registered = toHost(mine.get());
	require(suite_.required().RegisterOpaqueEffectData(*number_, &registered), "RegisterOpaqueEffectData");
	if (registered == toHost(mine.get())) {
		return mine.release()->read();
	}
	return registered == nullptr ? nullptr : fromHost(registered)->read();
}

bool SharedSequence::leave() const
{
	return number_ && release(suite_.required(), *number_);
}

#else

SharedSequence::SharedSequence(const PF_InData&, const HostProfile&) {}
SharedSequence::SharedSequence(SPBasicSuite*, std::optional<EffectNumber>) {}
SharedBytes SharedSequence::read() const { return nullptr; }
void SharedSequence::publish(Bytes) const {}
SharedBytes SharedSequence::join() const { return nullptr; }
SharedBytes SharedSequence::offer(Bytes) const { return nullptr; }
bool SharedSequence::leave() const { return false; }

#endif

}  // namespace bridge

AEGRIP_NAMESPACE_END
