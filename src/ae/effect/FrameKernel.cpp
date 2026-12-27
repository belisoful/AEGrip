// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/effect/FrameKernel.hpp>

#include <aegrip/core/KernelValues.hpp>

#include <string>

AEGRIP_NAMESPACE_BEGIN

namespace {

[[noreturn]] void misuse(std::string why)
{
	throw AEGripException(Error::make(ErrorCode::Render, "The effect failed.", std::move(why)));
}

template <typename Bindings>
void requireValues(const Bindings& bindings, const KernelValueMap& values)
{
	for (const auto& binding : bindings) {
		if (values.count(binding.id) == 0) {
			misuse("the kernel gets no value for " + binding.key);
		}
	}
}

}  // namespace

FrameKernel::FrameKernel(const EmbeddedKernel& kernel) : builds_(kernel)
{
	if (Error error = KernelMetadata::scan(builds_.record().slangSource, metadata_)) {
		throw AEGripException(error.with("kernel", builds_.record().name));
	}
}

Error FrameKernel::run(const RenderFrame& frame, std::initializer_list<Input> inputs, std::initializer_list<LayerRequest> sources) const
{
	const KernelBuild* build = builds_.find(frame.output().host().api);
	if (build == nullptr) {
		return Error::make(ErrorCode::MissingHostFeature, "The effect cannot render on this device.", "the kernel has no build for the frame's API").with("kernel", builds_.record().name);
	}
	KernelValueMap values;
	for (const Input& input : inputs) {
		const KernelBinding* binding = metadata_.bindingForKey(input.first);
		if (binding == nullptr) {
			misuse("the kernel has no key " + std::string(input.first));
		}
		Value value = input.second;
		// Adobe counts y down, and a kernel counts it up.
		if (const Point2D* point = value.tryAs<Point2D>(); point != nullptr && binding->pixelUnits) {
			value = Value(Point2D{point->x, frame.info().layerHeight - point->y});
		}
		values[binding->id] = std::move(value);
	}
	requireValues(build->plan.members, values);
	requireValues(build->plan.constants, values);

	const double scale = frame.info().downsample.x;
	KernelDispatch dispatch;
	dispatch.layout = &build->layout;
	dispatch.implementation = build->implementation;
	dispatch.plan = &build->plan;
	dispatch.cacheKey = "aegrip." + builds_.record().name;
	dispatch.uniforms = packKernelUniforms(build->layout, build->plan, values, scale, {1, 1});  // The host scales points itself.
	dispatch.constants = packKernelConstants(build->plan, values, scale);
	frame.bind(dispatch, sources);
	return KernelEngine::shared().run(dispatch);
}

AEGRIP_NAMESPACE_END
