// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Memory.hpp"

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>

namespace minihost {

namespace {

/*! A handle points at this block, whose first member is the pointer to the memory. */
struct Block {
	char* memory;
	std::size_t size;
	int locks;
};

struct State {
	std::mutex mutex;
	std::set<const Block*> live;
	std::vector<std::string> broken;
};

State& state()
{
	static State& shared = *new State;
	return shared;
}

/*! The block of a handle, or null and a broken rule. The caller holds the mutex. */
Block* find(PF_Handle handle, const char* function)
{
	State& host = state();
	Block* block = reinterpret_cast<Block*>(handle);
	if (host.live.count(block) == 0) {
		host.broken.push_back(std::string(function) + " got a handle that does not exist");
		return nullptr;
	}
	return block;
}

PF_Handle create(A_u_longlong size)
{
	auto* block = new Block{static_cast<char*>(std::malloc(size == 0 ? 1 : size)), static_cast<std::size_t>(size), 0};
	std::memset(block->memory, 0xCD, block->size);
	const std::lock_guard lock(state().mutex);
	state().live.insert(block);
	return reinterpret_cast<PF_Handle>(block);
}

void* lockHandle(PF_Handle handle)
{
	const std::lock_guard lock(state().mutex);
	Block* block = find(handle, "host_lock_handle");
	if (block == nullptr) {
		return nullptr;
	}
	++block->locks;
	return block->memory;
}

void unlockHandle(PF_Handle handle)
{
	const std::lock_guard lock(state().mutex);
	Block* block = find(handle, "host_unlock_handle");
	if (block == nullptr) {
		return;
	}
	if (block->locks == 0) {
		state().broken.push_back("host_unlock_handle got a handle that is not locked");
		return;
	}
	if (--block->locks == 0) {
		auto* moved = static_cast<char*>(std::malloc(block->size == 0 ? 1 : block->size));
		std::memcpy(moved, block->memory, block->size);
		std::memset(block->memory, 0xDD, block->size);
		std::free(block->memory);
		block->memory = moved;
	}
}

void disposeHandle(PF_Handle handle)
{
	const std::lock_guard lock(state().mutex);
	Block* block = find(handle, "host_dispose_handle");
	if (block == nullptr) {
		return;
	}
	if (block->locks != 0) {
		state().broken.push_back("host_dispose_handle got a locked handle");
	}
	state().live.erase(block);
	std::free(block->memory);
	delete block;
}

A_u_longlong sizeOf(PF_Handle handle)
{
	const std::lock_guard lock(state().mutex);
	const Block* block = find(handle, "host_get_handle_size");
	return block == nullptr ? 0 : block->size;
}

}  // namespace

void broken(const std::string& rule)
{
	const std::lock_guard lock(state().mutex);
	state().broken.push_back(rule);
}

std::vector<std::string> takeBrokenRules()
{
	const std::lock_guard lock(state().mutex);
	return std::exchange(state().broken, {});
}

const _PF_UtilCallbacks& handleFunctions()
{
	static const _PF_UtilCallbacks functions = [] {
		_PF_UtilCallbacks table{};
		table.host_new_handle = &create;
		table.host_lock_handle = &lockHandle;
		table.host_unlock_handle = &unlockHandle;
		table.host_dispose_handle = &disposeHandle;
		table.host_get_handle_size = &sizeOf;
		return table;
	}();
	return functions;
}

PF_Handle newHandle(const std::vector<std::uint8_t>& bytes, std::size_t spare)
{
	const PF_Handle handle = create(bytes.size() + spare);
	std::memcpy(*handle, bytes.data(), bytes.size());
	return handle;
}

std::vector<std::uint8_t> bytesOf(PF_Handle handle)
{
	const auto size = static_cast<std::size_t>(sizeOf(handle));
	const auto* memory = reinterpret_cast<const std::uint8_t*>(*handle);
	return {memory, memory + size};
}

void dispose(PF_Handle handle)
{
	disposeHandle(handle);
}

std::size_t liveHandles()
{
	const std::lock_guard lock(state().mutex);
	return state().live.size();
}

}  // namespace minihost
