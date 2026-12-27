// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "SmartRender.hpp"

#include <algorithm>
#include <thread>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

/*! The render whose abort call this thread may make, or null. */
thread_local const HostThreads* mayAsk = nullptr;
/*! Whether the thread runs a part of a loop. */
thread_local bool inLoop = false;

/*! Sets a thread's value and puts the old one back. */
template <typename T>
class Scoped {
public:
	Scoped(T& place, T value) noexcept : place_(place), old_(std::exchange(place, value)) {}
	~Scoped() { place_ = old_; }
	Scoped(const Scoped&) = delete;
	Scoped& operator=(const Scoped&) = delete;

private:
	T& place_;
	T old_;
};

struct Loop {
	const HostThreads* threads;
	const std::function<void(unsigned, unsigned)>* work;
};

/*! One pass of the host's loop. `RenderFrame` and the kernel engine catch what their work throws. This
    catch keeps any other exception out of the host. */
PF_Err pass(void* context, A_long thread, A_long index, A_long count)
{
	const Loop& loop = *static_cast<const Loop*>(context);
	const Scoped<const HostThreads*> ask(mayAsk, thread == 0 ? loop.threads : nullptr);
	const Scoped<bool> looping(inLoop, true);
	try {
		(*loop.work)(static_cast<unsigned>(index), static_cast<unsigned>(count));
	} catch (...) {
		return PF_Err_INTERNAL_STRUCT_DAMAGED;
	}
	return PF_Err_NONE;
}

}  // namespace

HostThreads::HostThreads(const PF_InData& in) noexcept : in_(in), iterate_(in), outer_(std::exchange(mayAsk, this)) {}

HostThreads::~HostThreads()
{
	mayAsk = outer_;
}

unsigned HostThreads::cpuCount()
{
	return iterate_ ? std::max(1u, std::thread::hardware_concurrency()) : 1;
}

Error HostThreads::parallelFor(unsigned count, const std::function<void(unsigned, unsigned)>& work)
{
	if (!iterate_ || count < 2) {
		for (unsigned index = 0; index < count; ++index) {
			work(index, count);
		}
		return Error::none();
	}
	// This thread waits, or works under an index of the host's. It asks only when that index is 0.
	const Scoped<const HostThreads*> ask(mayAsk, nullptr);
	Loop loop{this, &work};
	return hostError(iterate_->iterate_generic(static_cast<A_long>(count), &loop, &pass), "iterate_generic");
}

bool HostThreads::isSpawnedThread()
{
	return inLoop;
}

bool HostThreads::aborted()
{
	if (mayAsk == this && !aborted_.load(std::memory_order_relaxed) && in_.inter.abort(in_.effect_ref) != PF_Err_NONE) {
		aborted_.store(true, std::memory_order_relaxed);
	}
	return aborted_.load(std::memory_order_relaxed);
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
