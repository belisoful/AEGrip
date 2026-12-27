// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostThreads.hpp
	@brief The threads a software render runs on, and the host's abort check.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/host/HostProfile.hpp>

#include <atomic>
#include <functional>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The host's threads and its abort check, for one render.

	Adobe allows the abort call on one thread at a time: the render's own, and while the host's threads
	run, the one with index 0. The other threads read the last answer.

	A host without a usable loop (Q-PPRO-008) gets threads of AEGrip's own. The render's thread works
	among them, and it alone asks. */
class HostThreads final : public ThreadingService {
public:
	HostThreads(const PF_InData& in, const HostProfile& profile) noexcept;
	~HostThreads() override;
	HostThreads(const HostThreads&) = delete;
	HostThreads& operator=(const HostThreads&) = delete;

	unsigned cpuCount() override;
	Error parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work) override;
	bool isSpawnedThread() override;
	bool aborted();

private:
	Error onOwnThreads(unsigned count, const std::function<void(unsigned index, unsigned count)>& work);

	const PF_InData& in_;
	/*! Whether the loop runs on threads made here. */
	bool ownThreads_;
	Suite<PF_Iterate8Suite2> iterate_;
	std::atomic<bool> aborted_{false};
	/*! What this thread was allowed to ask before, for a render inside a render. */
	const HostThreads* outer_;
};

}  // namespace bridge

AEGRIP_NAMESPACE_END
