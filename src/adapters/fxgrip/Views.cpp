// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Views.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

const Value* metaOf(const ParameterSpec& spec, const char* name)
{
	const auto found = spec.meta.find(name);
	return found == spec.meta.end() ? nullptr : &found->second;
}

bool flagOf(const ParameterSpec& spec, const char* name, bool otherwise)
{
	const Value* value = metaOf(spec, name);
	return value == nullptr ? otherwise : value->toBool(otherwise);
}

double numberOf(const ParameterSpec& spec, const char* name, double otherwise)
{
	const Value* value = metaOf(spec, name);
	const double number = value == nullptr ? otherwise : value->toDouble(otherwise);
	return number > 0 ? number : otherwise;
}

std::vector<std::string> partsOf(const std::string& text, const char* separators)
{
	std::vector<std::string> parts;
	for (std::size_t start = 0; start <= text.size();) {
		const std::size_t end = std::min(text.find_first_of(separators, start), text.size());
		if (end > start) {
			parts.push_back(text.substr(start, end - start));
		}
		start = end + 1;
	}
	return parts;
}

std::vector<std::string> listOf(const ParameterSpec& spec, const char* name, const char* separators)
{
	const Value* value = metaOf(spec, name);
	const std::string* text = value == nullptr ? nullptr : value->tryAs<std::string>();
	return text == nullptr ? std::vector<std::string>{} : partsOf(*text, separators);
}

std::size_t slotsOf(const ParameterSpec& spec)
{
	constexpr double kMostSlots = 16;
	const double labels = static_cast<double>(std::max<std::size_t>(1, liveImageStyleOf(spec).labels.size()));
	return static_cast<std::size_t>(std::clamp(numberOf(spec, "slots", labels), 1.0, kMostSlots));
}

}  // namespace

bool isView(ParameterType type) noexcept
{
	return type == ParameterType::WebView || type == ParameterType::VideoView || type == ParameterType::LiveImage;
}

MediaSource mediaSourceOf(const ParameterSpec& spec)
{
	const std::string* url = spec.defaultValue.tryAs<std::string>();
	const std::string address = url == nullptr ? std::string() : *url;
	MediaSource source = spec.type == ParameterType::VideoView ? MediaSource::video(address) : MediaSource::page(address);
	if (metaOf(spec, "whitelist") != nullptr) {
		source.whitelist = UrlWhitelist(listOf(spec, "whitelist", ", \t\r\n"));
	}
	source.autoplay = flagOf(spec, "autoplay", false);
	source.loop = flagOf(spec, "loop", false);
	return source;
}

WindowSize viewSizeOf(const ParameterSpec& spec)
{
	constexpr double kMostPoints = 4096;
	WindowSize size{480, 270};
	if (spec.type == ParameterType::WebView) {
		size = {480, 360};
	} else if (spec.type == ParameterType::LiveImage) {
		size = {240 * static_cast<double>(slotsOf(spec)), 160};
	}
	return {std::min(numberOf(spec, "width", size.width), kMostPoints), std::min(numberOf(spec, "height", size.height), kMostPoints)};
}

LiveImageStyle liveImageStyleOf(const ParameterSpec& spec)
{
	LiveImageStyle style;
	style.labels = listOf(spec, "labels", ",\r\n");
	style.showInfo = flagOf(spec, "showInfo", false);
	style.checkerboard = flagOf(spec, "checkerboard", true);
	return style;
}

std::shared_ptr<LiveImagePublisher> LiveImages::of(const ParameterSpec& spec)
{
	const std::lock_guard lock(mutex_);
	std::shared_ptr<LiveImagePublisher>& publisher = publishers_[spec.id];
	if (publisher == nullptr) {
		const int snapshot = static_cast<int>(std::min(numberOf(spec, "snapshotSize", LiveImageFeed::kDefaultSnapshotSize), 8192.0));
		publisher = std::make_shared<LiveImagePublisher>(std::make_shared<LiveImageFeed>(slotsOf(spec), snapshot));
	}
	return publisher;
}

Error presentView(const ParameterSpec& spec, InstanceWindow& window, const std::shared_ptr<LiveImagePublisher>& images)
{
	const WindowSize size = viewSizeOf(spec);
	NativeView view = spec.type == ParameterType::LiveImage ? makeContentView(std::make_shared<LiveImageView>(images == nullptr ? nullptr : images->feed(), liveImageStyleOf(spec)), size) : makeMediaView(mediaSourceOf(spec), size);
	if (view == nullptr) {
		return Error::make(ErrorCode::Unsupported, "This system shows no such view.", "no platform view was made").with("parameter", spec.key);
	}
	window.title = spec.label.empty() ? spec.key : spec.label;
	window.setContentView(std::move(view));
	return window.present(size);
}

AEGRIP_FXGRIP_NAMESPACE_END
