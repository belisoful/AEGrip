// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "HostThreads.hpp"

#include <algorithm>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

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

HostThreads::HostThreads(const PF_InData& in, const HostProfile& profile) noexcept
: in_(in), ownThreads_(profile.has(Quirk::NoIterateFloatOrGeneric)), iterate_(ownThreads_ ? nullptr : in.pica_basicP), outer_(std::exchange(mayAsk, this))
{
}

HostThreads::~HostThreads()
{
	mayAsk = outer_;
}

unsigned HostThreads::cpuCount()
{
	return ownThreads_ || iterate_ ? std::max(1u, std::thread::hardware_concurrency()) : 1;
}

Error HostThreads::parallelFor(unsigned count, const std::function<void(unsigned, unsigned)>& work)
{
	if (ownThreads_ && count > 1 && !inLoop) {
		return onOwnThreads(count, work);
	}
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

Error HostThreads::onOwnThreads(unsigned count, const std::function<void(unsigned, unsigned)>& work)
{
	// This thread alone may ask whether to stop, so it always gets a part.
	std::atomic<unsigned> next{1};
	std::atomic<bool> failed{false};
	const auto run = [&](unsigned index) noexcept {
		const Scoped<bool> looping(inLoop, true);
		try {
			for (; index < count; index = next++) {
				work(index, count);
			}
		} catch (...) {
			failed = true;
		}
	};
	std::vector<std::thread> threads;
	const unsigned helpers = std::min(count, cpuCount()) - 1;
	threads.reserve(helpers);
	try {
		while (threads.size() < helpers) {
			threads.emplace_back([&] { run(next++); });
		}
	} catch (const std::system_error&) {
		// The threads that started do the work of the others.
		systemLog().info("The system gives no more threads.");
	}
	run(0);
	for (std::thread& thread : threads) {
		thread.join();
	}
	return failed ? Error::make(ErrorCode::Failed, "The effect failed.", "an exception left a loop of the render") : Error::none();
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
