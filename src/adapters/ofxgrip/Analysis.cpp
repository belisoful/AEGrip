// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/Analysis.hpp>

#include <aegrip/adapters/ofxgrip/HostInstance.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include <cmath>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

class CalledPass final : public AnalysisPass {
public:
	explicit CalledPass(Analysis::AnalyzeFrame analyze) : analyze_(std::move(analyze)) {}
	Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override { return analyze_(frame, time, frameIndex, record, store); }

private:
	Analysis::AnalyzeFrame analyze_;
};

}  // namespace

Error Analysis::created(ImageEffect& effect)
{
	host_ = &effect.host();
	// The object of an effect lives as long as its host side, which owns the paths.
	const std::shared_ptr<PathService> paths(std::shared_ptr<void>(), &effect.host().paths());
	frames_ = std::make_unique<StoredFrames>(std::string(aegrip::Analysis::kStateKey), paths, "analysis");
	return Error::none();
}

std::shared_ptr<const FrameData> Analysis::data() const
{
	Bytes stored;
	return host_ != nullptr && host_->state().load(frames_->key(), stored).ok() ? frames_->read(stored) : nullptr;
}

std::optional<Bytes> Analysis::recordAt(Time time) const
{
	const std::shared_ptr<const FrameData> records = data();
	return records == nullptr ? std::nullopt : records->latestAtOrBefore(static_cast<long>(std::floor(time + 1e-9)));
}

AnalysisResult Analysis::run(ImageEffect& effect, const AnalysisRequest& request, AnalyzeFrame analyze)
{
	CalledPass pass(std::move(analyze));
	return run(effect, request, pass);
}

AnalysisResult Analysis::run(ImageEffect& effect, const AnalysisRequest& request, AnalysisPass& pass)
{
	AnalysisResult result;
	HostInstance& host = effect.host();
	if (request.clip != kClipSource) {
		result.error = Error::make(ErrorCode::Unsupported, "Adobe's hosts give an effect the frames of its own layer alone").with("clip", request.clip);
		return result;
	}
	const Result<AnalysisInput> input = host.analysisInput();
	if (!input) {
		result.error = input.error();
		return result;
	}
	const std::shared_ptr<const FrameData> before = request.clearFirst ? nullptr : data();
	FrameData records = before == nullptr ? frames_->make() : frames_->copy(*before);
	if (const double rate = host.time().frameRate(); rate > 0) {
		records.frameDuration = 1 / rate;
	}
	aegrip::AnalysisRequest asked;
	asked.first = request.first;
	if (request.last >= request.first) {
		asked.last = request.last;
	}
	asked.step = request.step;
	asked.backward = request.backward;
	result = aegrip::runAnalysis(input.value(), asked, pass, records);
	if (!result.error) {
		result.error = host.state().store(frames_->key(), StoredFrames::encode(records));
	}
	return result;
}

AEGRIP_OFXGRIP_NAMESPACE_END
