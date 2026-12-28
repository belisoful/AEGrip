// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The build links this program with an effect and runs it once. It writes the effect's PiPL resource: the
// source for Rez on the Mac, and the bytes for Windows. A wrong declaration fails the build here, with
// every problem named.
#include "Flags.hpp"

#include <aegrip/ae/bridge/EntryPoint.hpp>

#include <cstdio>
#include <exception>
#include <fstream>
#include <string>

namespace {

bool write(const char* path, const std::string& bytes)
{
	std::ofstream file(path, std::ios::binary);
	file << bytes;
	file.close();
	return static_cast<bool>(file);
}

}  // namespace

int main(int argc, char** argv)
{
	if (argc != 3) {
		std::fprintf(stderr, "usage: %s <file.r> <file.pipl>\n", argv[0]);
		return 2;
	}
	try {
		std::vector<aegrip::Error> problems;
		const auto declaration = aegrip::EffectDeclaration::make(aegripMakeEffect(), problems);
		if (declaration == nullptr) {
			for (const aegrip::Error& problem : problems) {
				std::fprintf(stderr, "error: %s\n", problem.describe().c_str());
			}
			return 1;
		}
		const bool written = write(argv[1], aegrip::bridge::piplSource(*declaration, aegrip::EffectModule::kEntryName))
		                     && write(argv[2], aegrip::bridge::windowsPipl(*declaration, aegrip::EffectModule::kEntryName));
		return written ? 0 : 1;
	} catch (const std::exception& failure) {
		std::fprintf(stderr, "error: %s\n", failure.what());
		return 1;
	}
}
