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

// WHY: Media in non-contact private chats must never download or decode.
// The predicate is synchronous so no peer loading can race a decode start.
[[nodiscard]] bool BlockRule(
	bool isUser,
	bool isSelf,
	bool isService,
	int contactStatus,
	bool isLoaded,
	bool isMinimal);
[[nodiscard]] bool BlockForPeer(not_null<PeerData*> peer);
[[nodiscard]] bool BlockNonContactMedia(
	not_null<Data::Session*> session,
	const Data::FileOrigin &origin,
	const HistoryItem *item = nullptr);
[[nodiscard]] bool BlockNonContactAudio(
	not_null<DocumentData*> audio,
	FullMsgId contextId);

} // namespace Serein::Hooks::Media
