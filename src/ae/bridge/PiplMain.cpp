// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The build links this program with an effect and runs it once. It writes the source of the effect's
// PiPL resource. A wrong declaration fails the build here, with every problem named.
#include "Flags.hpp"

#include <aegrip/ae/bridge/EntryPoint.hpp>

#include <cstdio>
#include <exception>
#include <fstream>

int main(int argc, char** argv)
{
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <file.r>\n", argv[0]);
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
		std::ofstream file(argv[1], std::ios::binary);
		file << aegrip::bridge::piplSource(*declaration, aegrip::EffectModule::kEntryName);
		file.close();
		return file ? 0 : 1;
	} catch (const std::exception& failure) {
		std::fprintf(stderr, "error: %s\n", failure.what());
		return 1;
	}
}
