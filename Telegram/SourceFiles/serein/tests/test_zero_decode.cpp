#include "serein/hooks/media/zero_decode.h"
#include "serein/tests/require.h"

#include <doctest/doctest.h>

namespace {

constexpr auto kUnknown = 0;
constexpr auto kContact = 1;
constexpr auto kNotContact = 2;

} // namespace

TEST_CASE("ZeroDecodePolicy") {
	using Serein::Hooks::Media::BlockRule;
	Require(!BlockRule(false, false, false, kNotContact, true, false),
		"group chat media was blocked");
	Require(!BlockRule(true, true, false, kNotContact, true, false),
		"own saved media was blocked");
	Require(!BlockRule(true, false, true, kNotContact, true, false),
		"service media was blocked");
	Require(!BlockRule(true, false, false, kUnknown, true, false),
		"unknown contact status was blocked");
	Require(!BlockRule(true, false, false, kUnknown, false, false),
		"not-yet-loaded peer was blocked");
	Require(!BlockRule(true, false, false, kContact, true, false),
		"contact media was blocked");
	Require(!BlockRule(true, false, false, kContact, false, false),
		"unloaded contact media was blocked");
	Require(!BlockRule(true, false, false, kNotContact, false, false),
		"unloaded peer media was blocked");
	Require(BlockRule(true, false, false, kNotContact, true, false),
		"known non-contact media was not blocked");
	Require(BlockRule(true, false, false, kUnknown, false, true),
		"minimal unknown peer media was not blocked");
}
