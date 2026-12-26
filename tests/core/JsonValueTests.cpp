// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <core/JsonValue.hpp>

#include <gtest/gtest.h>

using namespace aegrip;
using Json = nlohmann::json;

namespace {

Value read(const char* text)
{
	Value value;
	EXPECT_TRUE(json::readValue(Json::parse(text), value)) << text;
	return value;
}

}  // namespace

TEST(JsonValue, ReadsScalarsAndStrings)
{
	EXPECT_EQ(read("null"), Value());
	EXPECT_EQ(read("true"), Value(true));
	EXPECT_EQ(read("7"), Value(7));
	EXPECT_EQ(read("0.5"), Value(0.5));
	EXPECT_EQ(read("\"text\""), Value(std::string("text")));
}

TEST(JsonValue, ReadsPointsAndColorsInBothForms)
{
	EXPECT_EQ(read("[1, 2]"), Value(Point2D{1, 2}));
	EXPECT_EQ(read("{\"x\": 1, \"y\": 2}"), Value(Point2D{1, 2}));
	EXPECT_EQ(read("[1, 2, 3]"), Value(Point3D{1, 2, 3}));
	EXPECT_EQ(read("[1, 0, 0.5, 1]"), Value(RGBA{1, 0, 0.5, 1}));
	EXPECT_EQ(read("{\"red\": 1, \"green\": 0, \"blue\": 0.5}"), Value(RGB{1, 0, 0.5}));
	EXPECT_EQ(read("{\"r\": 1, \"g\": 0, \"b\": 0.5, \"a\": 0.25}"), Value(RGBA{1, 0, 0.5, 0.25}));
}

TEST(JsonValue, RejectsOtherShapes)
{
	Value value;
	for (const char* text : {"[]", "[1]", "[1, 2, 3, 4, 5]", "[1, \"2\"]", "{}", "{\"x\": 1}"}) {
		EXPECT_FALSE(json::readValue(Json::parse(text), value)) << text;
	}
}

TEST(JsonValue, ReadsNumberLists)
{
	std::vector<double> numbers;
	ASSERT_TRUE(json::readDoubles(Json::parse("3"), numbers));
	EXPECT_EQ(numbers, (std::vector<double>{3}));
	ASSERT_TRUE(json::readDoubles(Json::parse("[1, 2.5]"), numbers));
	EXPECT_EQ(numbers, (std::vector<double>{1, 2.5}));
	EXPECT_FALSE(json::readDoubles(Json::parse("[1, true]"), numbers));
	EXPECT_FALSE(json::readDoubles(Json::parse("\"1\""), numbers));
}
