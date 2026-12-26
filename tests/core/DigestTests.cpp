// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/Digest.hpp>

#include <gtest/gtest.h>

using namespace aegrip;

TEST(Digest, MatchesThePublishedSha256Vectors)
{
	EXPECT_EQ(hexDigest(sha256("")), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	EXPECT_EQ(hexDigest(sha256("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	EXPECT_EQ(hexDigest(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
	          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	EXPECT_EQ(hexDigest(sha256(std::string(1000000, 'a'))), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(Digest, MatchesTheRfc4231HmacVectors)
{
	EXPECT_EQ(hexDigest(hmacSha256(std::string(20, '\x0b'), "Hi There")), "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
	EXPECT_EQ(hexDigest(hmacSha256("Jefe", "what do ya want for nothing?")), "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
	EXPECT_EQ(hexDigest(hmacSha256(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First")),
	          "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
}

TEST(Digest, HexTextRoundTripsAndRejectsOtherText)
{
	const Sha256Digest digest = sha256("abc");
	Sha256Digest parsed{};
	ASSERT_TRUE(parseHexDigest(hexDigest(digest), parsed));
	EXPECT_TRUE(digestsEqual(digest, parsed));
	parsed[31] ^= 1;
	EXPECT_FALSE(digestsEqual(digest, parsed));
	EXPECT_FALSE(parseHexDigest("", parsed));
	EXPECT_FALSE(parseHexDigest(hexDigest(digest) + "0", parsed));
	EXPECT_FALSE(parseHexDigest(std::string(64, 'g'), parsed));
}
