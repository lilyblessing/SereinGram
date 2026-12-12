#pragma once

#include "base/basic_types.h"

class DocumentData;
class HistoryItem;
class PeerData;
struct FullMsgId;

namespace Data {
struct FileOrigin;
class Session;
} // namespace Data

namespace Serein::Hooks::Media {

// WHY: these mirror UserData::ContactStatus for the header-only policy below;
// zero_decode.cpp static_asserts them against the real enum, so a change in
// the upstream enum breaks the app build instead of silently inverting rules.
constexpr auto kUnknownStatus = 0;
constexpr auto kContactStatus = 1;
constexpr auto kNotContactStatus = 2;

// WHY: Media in non-contact private chats must never download or decode.
// The predicate is synchronous so no peer loading can race a decode start.
// Header-only so the unit test does not need the data-layer translation unit.
[[nodiscard]] inline bool BlockRule(
		bool isUser,
		bool isSelf,
		bool isService,
		int contactStatus,
		bool isLoaded) {
	if (!isUser || isSelf || isService) {
		return false;
	}
	if (contactStatus == kUnknownStatus) {
		return !isLoaded;
	}
	if (!isLoaded) {
		return false;
	}
	return contactStatus == kNotContactStatus;
}

[[nodiscard]] bool BlockForPeer(not_null<PeerData*> peer);
[[nodiscard]] bool BlockNonContactMedia(
	not_null<Data::Session*> session,
	const Data::FileOrigin &origin,
	const HistoryItem *item = nullptr);
[[nodiscard]] bool BlockNonContactAudio(
	not_null<DocumentData*> audio,
	FullMsgId contextId);

} // namespace Serein::Hooks::Media
