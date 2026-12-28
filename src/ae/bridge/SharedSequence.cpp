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
	/*! The handles that own the data. The host's count also holds the short references of renders. */
	int owners{0};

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
	/*! Adds an owner. Null when the last owner has gone and only a render still reads. */
	SharedBytes join()
	{
		const std::lock_guard lock(mutex);
		if (owners == 0) {
			return nullptr;
		}
		++owners;
		return bytes;
	}
	/*! Adds an owner whose bytes count when there is no other one. Returns the other one's bytes. */
	SharedBytes offer(SharedBytes own)
	{
		const std::lock_guard lock(mutex);
		if (owners++ > 0) {
			return bytes;
		}
		bytes.swap(own);
		return nullptr;
	}
	bool leave()
	{
		const std::lock_guard lock(mutex);
		return --owners == 0;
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
void release(const PrSDKOpaqueEffectDataSuite& suite, EffectNumber number) noexcept
{
	OpaqueEffectDataType* last = nullptr;
	suite.ReleaseOpaqueEffectData(number, &last);
	delete fromHost(last);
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

void SharedSequence::publish(SharedBytes bytes) const
{
	if (!number_) {
		return;
	}
	const Reference reference(suite_.required(), *number_);
	if (reference.get() != nullptr) {
		reference.get()->replace(std::move(bytes));
	}
}

SharedBytes SharedSequence::join() const
{
	if (!number_) {
		return nullptr;
	}
	Reference reference(suite_.required(), *number_);
	SharedBytes bytes = reference.get() == nullptr ? nullptr : reference.get()->join();
	if (bytes != nullptr) {
		reference.keep();
	}
	return bytes;
}

SharedBytes SharedSequence::offer(SharedBytes bytes) const
{
	if (!number_) {
		return nullptr;
	}
	auto mine = std::make_unique<Shared>();
	OpaqueEffectDataType* registered = toHost(mine.get());
	require(suite_.required().RegisterOpaqueEffectData(*number_, &registered), "RegisterOpaqueEffectData");
	Shared* const shared = fromHost(registered);
	if (shared == nullptr) {
		throw AEGripException(Error::make(ErrorCode::HostCall, "The application reported an error.", "RegisterOpaqueEffectData gave no data"));
	}
	if (shared == mine.get()) {
		static_cast<void>(mine.release());
	}
	return shared->offer(std::move(bytes));
}

bool SharedSequence::leave() const
{
	if (!number_) {
		return false;
	}
	// The short reference keeps the data while the owner goes.
	const Reference reference(suite_.required(), *number_);
	if (reference.get() == nullptr) {
		return false;
	}
	const bool isLast = reference.get()->leave();
	release(*suite_.operator->(), *number_);
	return isLast;
}

#else

SharedSequence::SharedSequence(const PF_InData&, const HostProfile&) {}
SharedSequence::SharedSequence(SPBasicSuite*, std::optional<EffectNumber>) {}
SharedBytes SharedSequence::read() const { return nullptr; }
void SharedSequence::publish(SharedBytes) const {}
SharedBytes SharedSequence::join() const { return nullptr; }
SharedBytes SharedSequence::offer(SharedBytes) const { return nullptr; }
bool SharedSequence::leave() const { return false; }

#endif

}  // namespace bridge

AEGRIP_NAMESPACE_END
