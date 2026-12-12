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
	Require(!BlockRule(false, false, false, kNotContact, true),
		"group chat media was blocked");
	Require(!BlockRule(true, true, false, kNotContact, true),
		"own saved media was blocked");
	Require(!BlockRule(true, false, true, kNotContact, true),
		"service media was blocked");
	Require(!BlockRule(true, false, false, kUnknown, true),
		"fully loaded unknown peer media was blocked");
	Require(!BlockRule(true, false, false, kContact, true),
		"contact media was blocked");
	Require(!BlockRule(true, false, false, kContact, false),
		"unloaded contact media was blocked");
	Require(!BlockRule(true, false, false, kNotContact, false),
		"unloaded peer media was blocked");
	Require(BlockRule(true, false, false, kNotContact, true),
		"known non-contact media was not blocked");
	Require(BlockRule(true, false, false, kUnknown, false),
		"not fully loaded unknown (minimal) peer media was not blocked");
}
