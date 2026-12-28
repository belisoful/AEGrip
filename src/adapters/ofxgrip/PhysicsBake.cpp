// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/PhysicsBake.hpp>

#include <aegrip/adapters/ofxgrip/HostInstance.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

Error PhysicsBake::created(ImageEffect& effect)
{
	// The object of an effect lives as long as its host side, which owns the paths.
	const std::shared_ptr<PathService> paths(std::shared_ptr<void>(), &effect.host().paths());
	frames_ = std::make_unique<StoredFrames>(std::string(kPersistenceKey), paths, "physics");
	Bytes saved;
	bake_->load(*frames_, effect.host().state().load(kPersistenceKey, saved).ok() ? &saved : nullptr);
	return Error::none();
}

Error PhysicsBake::flush(ImageEffect& effect)
{
	if (!effect.host().canWrite() || frames_ == nullptr) {
		return Error::none();
	}
	const std::optional<Bytes> bytes = bake_->unsaved(*frames_);
	Error error = bytes ? effect.host().state().store(kPersistenceKey, *bytes) : Error::none();
	if (error) {
		bake_->notSaved();
	}
	return error;
}

AEGRIP_OFXGRIP_NAMESPACE_END
