// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/ChannelPreset.hpp>

#include <algorithm>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

ChannelOptions ChannelOptions::fromManifest(const EffectManifest& manifest)
{
	const auto seconds = [&](const char* key, double otherwise) {
		const auto found = manifest.properties.find(key);
		return found == manifest.properties.end() ? otherwise : std::max(0.0, found->second.toDouble(otherwise));
	};
	ChannelOptions out;
	out.settings.receivesOnChange = false;
	out.settings.heartbeatInterval = seconds("channelHeartbeat", out.settings.heartbeatInterval);
	out.settings.broadcastLifetime = seconds("channelBroadcastLifetime", out.settings.broadcastLifetime);
	if (out.settings.heartbeatInterval > 0) {
		out.settings.presenceWindow = out.settings.heartbeatInterval * 3;
	}
	out.applyOnReceive = manifest.property("channelApplyOnReceive", true);
	out.keyframes = manifest.property("channelKeyframes", true);
	if (const auto found = manifest.properties.find("channelStatus"); found != manifest.properties.end() && found->second.is<std::string>()) {
		out.statusKey = found->second.as<std::string>();
	}
	return out;
}

Error channelPreset(const ChannelMessage& message, Preset& out)
{
	Preset preset;
	if (Error error = Preset::fromPlist(message.payload, preset)) {
		return error;
	}
	out = std::move(preset);
	return Error::none();
}

AEGRIP_FXGRIP_NAMESPACE_END
