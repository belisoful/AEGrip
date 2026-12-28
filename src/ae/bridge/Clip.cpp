// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Clip.hpp"

#include <numeric>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

#if defined(AEGRIP_HAS_PPRO_SDK)

namespace {

/*! A string of the host, disposed with the object. */
class HostString {
public:
	explicit HostString(const PrSDKStringSuite& strings) : strings_(strings) {}
	~HostString() { strings_.DisposeString(&string_); }
	HostString(const HostString&) = delete;
	HostString& operator=(const HostString&) = delete;

	PrSDKString* out() noexcept { return &string_; }
	std::string text() const
	{
		csSDK_uint32 size = 0;
		// The first call only tells the size, the terminating zero included.
		strings_.CopyToUTF8String(&string_, nullptr, &size);
		if (size == 0) {
			return {};
		}
		std::string text(size, '\0');
		if (strings_.CopyToUTF8String(&string_, reinterpret_cast<prUTF8Char*>(text.data()), &size) != suiteError_NoError) {
			return {};
		}
		text.resize(text.find('\0') == std::string::npos ? text.size() : text.find('\0'));
		return text;
	}

private:
	const PrSDKStringSuite& strings_;
	PrSDKString string_{};
};

/*! The frames per second of a frame that lasts `ticks`. */
Rational rateOf(PrTime ticksPerSecond, PrTime ticks)
{
	if (ticksPerSecond <= 0 || ticks <= 0) {
		return {0, 1};
	}
	const PrTime common = std::gcd(ticksPerSecond, ticks);
	return {ticksPerSecond / common, ticks / common};
}

}  // namespace

std::optional<ClipInfo> clipInfo(const PF_InData& in, const HostProfile& profile)
{
	if (!profile.supports(Capability::ClipInfo)) {
		return std::nullopt;
	}
	const Suite<PF_UtilitySuite> utility(in);
	const Suite<PrSDKStringSuite> strings(in);
	const Suite<PrSDKTimeSuite> time(in);
	PrTime ticksPerSecond = 0;
	if (!utility || !strings || !time || time->GetTicksPerSecond(&ticksPerSecond) != suiteError_NoError) {
		return std::nullopt;
	}
	ClipInfo clip;
	A_long start = 0;
	A_long duration = 0;
	A_long trackStart = 0;
	A_long mediaFrame = 0;
	PF_TimeDisplay display = PF_TimeDisplay_Invalid;
	PrTime sequenceTime = 0;
	HostString name(*strings.operator->());
	const auto ref = in.effect_ref;
	const bool known = utility->GetClipName(ref, FALSE, name.out()) == PF_Err_NONE && utility->GetClipSpeed(ref, &clip.speed) == PF_Err_NONE &&
	                   utility->GetClipStart(ref, &start) == PF_Err_NONE && utility->GetClipDuration(ref, &duration) == PF_Err_NONE &&
	                   utility->GetTrackItemStart(ref, &trackStart) == PF_Err_NONE && utility->GetMediaTimecode(ref, &mediaFrame, &display) == PF_Err_NONE &&
	                   utility->GetSequenceTime(ref, &sequenceTime) == PF_Err_NONE;
	if (!known) {
		return std::nullopt;
	}
	clip.name = name.text();
	clip.start = start;
	clip.duration = duration;
	clip.trackStart = trackStart;
	clip.mediaFrame = mediaFrame;
	clip.dropFrame = display == PF_TimeDisplay_30Drop || display == PF_TimeDisplay_60Drop;
	clip.sequenceTime = HostTime(sequenceTime, ticksPerSecond);
	// A color matte or a title has neither a file nor a rate.
	HostString file(*strings.operator->());
	if (utility->GetFileName(ref, file.out()) == PF_Err_NONE) {
		clip.fileName = file.text();
	}
	PrTime ticksPerFrame = 0;
	if (utility->GetMediaFrameRate(ref, &ticksPerFrame) == PF_Err_NONE) {
		clip.mediaFrameRate = rateOf(ticksPerSecond, ticksPerFrame);
	}
	return clip;
}

#else

std::optional<ClipInfo> clipInfo(const PF_InData&, const HostProfile&)
{
	return std::nullopt;
}

#endif

void dependOnClipName(const PF_InData& in)
{
	const Suite<PF_UtilitySuite> utility(in);
	if (utility) {
		// A refusal leaves an old name in cached frames, which is no reason to refuse the effect.
		utility->EffectDependsOnClipName(in.effect_ref, TRUE);
	}
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
