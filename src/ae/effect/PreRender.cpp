// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/effect/PreRender.hpp>

#include <aegrip/ae/effect/Effect.hpp>

#include <algorithm>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace {

/*! A mistake in the effect's code. The bridge's catch boundary reports it. */
[[noreturn]] void misuse(std::string why)
{
	throw AEGripException(Error::make(ErrorCode::Render, "The effect failed.", std::move(why)));
}

}  // namespace

PreRender::PreRender(const EffectDeclaration& declaration, const Instance& instance, const RenderInfo& info, PreRenderHost& host)
: declaration_(declaration), host_(host), snapshot_(std::make_shared<RenderSnapshot>())
{
	snapshot_->info_ = info;
	snapshot_->params_ = &declaration.params();
	snapshot_->instanceId_ = instance.id();
	snapshot_->sequenceType_ = instance.type();
	snapshot_->sequence_ = instance.share();
}

Result<std::shared_ptr<const RenderSnapshot>> PreRender::run(const EffectDeclaration& declaration, const Instance& instance, const RenderInfo& info, PreRenderHost& host)
{
	PreRender pre(declaration, instance, info, host);
	if (Error error = pre.readAll()) {
		return error;
	}
	if (Error error = declaration.effect().preRender(pre)) {
		return error;
	}
	if (!pre.hasResult_) {
		misuse("preRender stated no output. Call resultFrom or setResult");
	}
	return std::shared_ptr<const RenderSnapshot>(std::move(pre.snapshot_));
}

Error PreRender::readAll()
{
	for (const ParamSpec& spec : declaration_.params().specs()) {
		if (!spec.hasValue()) {
			continue;
		}
		try {
			snapshot_->values_[spec.id] = read(spec.id, info().time);
		} catch (const AEGripException& failure) {
			return failure.error();
		}
	}
	return Error::none();
}

ParamValue PreRender::read(ParameterId id, HostTime time)
{
	const ParamSpec* spec = declaration_.params().find(id);
	if (spec == nullptr) {
		misuse("the parameter " + std::to_string(id) + " is not declared");
	}
	requireOtherTimes(time);
	const Point2D layerSize{static_cast<double>(info().layerWidth), static_cast<double>(info().layerHeight)};
	if (!spec->isOfferedBy(profile())) {
		return spec->initialValue(layerSize);
	}
	ParamValue out;
	if (Error error = host_.read(*spec, declaration_.params().indexOf(id), time, out)) {
		throw AEGripException(error.with("parameter", spec->name));
	}
	if (spec->type == ParamType::Arbitrary) {
		return out.arbitrary != nullptr ? out : spec->initialValue(layerSize);
	}
	Result<Value> accepted = spec->accept(out.value);
	if (!accepted.ok()) {
		throw AEGripException(accepted.error());
	}
	out.value = std::move(accepted.value());
	return out;
}

void PreRender::requireOtherTimes(HostTime time) const
{
	// The host caches a frame by what it knows the frame reads, so an undeclared read gives stale frames.
	if (time != info().time && !declaration_.descriptor().readsOtherTimes) {
		misuse("the effect reads another time, and its descriptor does not state readsOtherTimes");
	}
}

LayerExtent PreRender::checkOut(LayerRequest name, ParameterId layer, const PixelRect& area, HostTime time)
{
	if (name.number < 1) {
		misuse("a layer request has a number below 1");
	}
	if (snapshot_->layer(name) != nullptr) {
		misuse("the layer request " + std::to_string(name.number) + " is made twice");
	}
	requireOtherTimes(time);
	int index = 0;
	if (layer != kParameterIdRoot) {
		index = declaration_.params().indexOf(layer);
		if (index < 0) {
			misuse("the layer parameter " + std::to_string(layer) + " is not declared");
		}
	}
	LayerCheckout checkout{name, layer, time, area, {}};
	Result<LayerExtent> answer = host_.checkOut(checkout, index);
	if (!answer.ok()) {
		throw AEGripException(answer.error());
	}
	checkout.extent = answer.value();
	snapshot_->layers_.push_back(checkout);
	return checkout.extent;
}

void PreRender::resultFrom(LayerRequest name, double grownBy)
{
	const LayerCheckout* checkout = snapshot_->layer(name);
	if (checkout == nullptr) {
		misuse("resultFrom names a layer that is not requested");
	}
	setResult(checkout->extent.available.grownBy(grownBy), checkout->extent.largest.grownBy(grownBy));
}

void PreRender::setResult(const PixelRect& result, const PixelRect& largest)
{
	snapshot_->result_ = result.intersect(requested());
	if (!largest.contains(snapshot_->result_)) {
		misuse("the largest output does not contain the output of this request");
	}
	snapshot_->largest_ = largest;
	hasResult_ = true;
}

void PreRender::mix(const Bytes& bytes)
{
	if (!declaration_.descriptor().mixesDependencies) {
		misuse("the effect uses dependsOn, and its descriptor does not state mixesDependencies");
	}
	if (Error error = host_.mixDependency(bytes)) {
		throw AEGripException(std::move(error));
	}
}

AEGRIP_NAMESPACE_END
