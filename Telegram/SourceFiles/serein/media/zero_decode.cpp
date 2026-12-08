#include "serein/hooks/media/zero_decode.h"

#include "base/variant.h"
#include "data/data_document.h"
#include "data/data_file_origin.h"
#include "data/data_msg_id.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"

namespace Serein::Hooks::Media {
namespace {

constexpr auto kUnknownStatus = 0;
constexpr auto kContactStatus = 1;
constexpr auto kNotContactStatus = 2;

static_assert(int(UserData::ContactStatus::Unknown) == kUnknownStatus);
static_assert(int(UserData::ContactStatus::Contact) == kContactStatus);
static_assert(int(UserData::ContactStatus::NotContact) == kNotContactStatus);

} // namespace

bool BlockRule(
		bool isUser,
		bool isSelf,
		bool isService,
		int contactStatus,
		bool isLoaded,
		bool isMinimal) {
	if (!isUser || isSelf || isService) {
		return false;
	}
	if (contactStatus == kUnknownStatus) {
		// WHY: Minimal peers never receive contact info (setIsContact runs
		// for non-minimal users only), so Unknown is a permanent bypass:
		// block minimal strangers until a full load resolves the status.
		return isMinimal;
	}
	if (!isLoaded) {
		return false;
	}
	return contactStatus == kNotContactStatus;
}

bool BlockForPeer(not_null<PeerData*> peer) {
	const auto user = peer->asUser();
	return user && BlockRule(
		true,
		user->isSelf(),
		user->isServiceUser(),
		int(user->contactStatus()),
		user->isLoaded(),
		!user->isMinimalLoaded());
}

bool BlockNonContactMedia(
		not_null<Data::Session*> session,
		const Data::FileOrigin &origin,
		const HistoryItem *item) {
	if (item) {
		return BlockForPeer(item->history()->peer);
	}
	if (v::is<Data::FileOriginMessage>(origin.data)) {
		const auto id = v::get<FullMsgId>(origin.data);
		if (const auto found = session->message(id)) {
			return BlockForPeer(found->history()->peer);
		}
		return BlockForPeer(session->peer(id.peer));
	}
	if (v::is<Data::FileOriginPeerPhoto>(origin.data)) {
		return BlockForPeer(session->peer(
			v::get<Data::FileOriginPeerPhoto>(origin.data).peerId));
	}
	if (v::is<Data::FileOriginFullUser>(origin.data)) {
		return BlockForPeer(session->peer(
			v::get<Data::FileOriginFullUser>(origin.data).userId));
	}
	if (v::is<Data::FileOriginUserPhoto>(origin.data)) {
		return BlockForPeer(session->peer(
			v::get<Data::FileOriginUserPhoto>(origin.data).userId));
	}
	if (v::is<Data::FileOriginCloudDraft>(origin.data)) {
		return BlockForPeer(session->peer(
			v::get<Data::FileOriginCloudDraft>(origin.data).peerId));
	}
	return false;
}

bool BlockNonContactAudio(
		not_null<DocumentData*> audio,
		FullMsgId contextId) {
	if (const auto item = audio->session().data().message(contextId)) {
		return BlockForPeer(item->history()->peer);
	}
	return false;
}

} // namespace Serein::Hooks::Media
