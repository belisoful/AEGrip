// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ChannelPreset.hpp
	@brief Presets from a companion application, and to it.

	Introduced in AEGrip 0.1.0. The property `channel` of a manifest links the applied effects with a
	companion (`Channel`). The mailbox is the folder `PathService::channelDirectory`. A preset the companion
	leaves there applies at the user's next change of the effect, because Adobe takes a change of a parameter
	in a command only. `Effect::publishPreset` sends the values the other way.

	The other properties:

	- `channelApplyOnReceive` (default true) → waiting presets apply by themselves.
	- `channelHeartbeat` (seconds, default 15; 0 stops the thread) → the refresh interval.
	- `channelKeyframes` (default true) → an apply writes the keyframes a preset carries.
	- `channelStatus` (a parameter key) → the String or Status parameter that shows the link's status.
	- `channelBroadcastLifetime` (seconds, default one day; 0 leaves the removal to the sender) → how long a
	  preset for every effect stays in the inbox.

	FxGrip's `channelUndo` and `channelPickup` have no part here. The preset joins the user's change in the
	undo history, and no change happens outside a command.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/adapters/fxgrip/Preset.hpp>
#include <aegrip/ae/features/Channel.hpp>

#include <string>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! What a manifest states about its channel. */
struct ChannelOptions {
	/*! `receivesOnChange` is off, because the adapter gives the presets to the author's object. */
	ChannelSettings settings;
	bool applyOnReceive{true};
	bool keyframes{true};
	std::string statusKey;

	static ChannelOptions fromManifest(const EffectManifest& manifest);
};

/*! The preset a message carries. */
Error channelPreset(const ChannelMessage& message, Preset& out);

AEGRIP_FXGRIP_NAMESPACE_END
