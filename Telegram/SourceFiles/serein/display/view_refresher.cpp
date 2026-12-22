#include "serein/hooks/display/view_refresher.h"

#include "serein/hooks/filters/blocked_peers.h"

#include "serein/core/options.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_session.h"

#include <algorithm>
#include <array>
#include <vector>

namespace Serein {

void ViewRefresher::Attach(not_null<Main::Session*> session) {
	Serein::Hooks::Filters::EnsureLocalBlocked(session);
	ForDevice().changes(
	) | rpl::filter([](std::string_view key) {
		return RegisteredOptions().HasFlag(key, Flag::RefreshMessageView);
	}
	) | rpl::on_next([session](std::string_view) {
		Refresh(session->data());
	}, session->lifetime());
	ForAccount(session).changes(
	) | rpl::filter([](std::string_view key) {
		return RegisteredOptions().HasFlag(key, Flag::RefreshMessageView);
	}
	) | rpl::on_next([session](std::string_view) {
		Refresh(session->data());
	}, session->lifetime());
}

void ViewRefresher::Refresh(Data::Session &data) {
	auto ids = std::vector<FullMsgId>();
	for (const auto &peer : data._messages) {
		for (const auto &message : peer.second) {
			if (message.second->mainView()) {
				ids.push_back(message.second->fullId());
			}
		}
	}
	for (const auto id : ids) {
		if (const auto item = data.message(id); item && item->mainView()) {
			data.requestItemViewRefresh(item);
			if (const auto refreshed = data.message(id);
				refreshed && refreshed->mainView()) {
				data.requestItemResize(refreshed);
			}
		}
	}
}

void ViewRefresher::RefreshAffected(
		Data::Session &data,
		not_null<PeerData*> peer) {
	auto ids = std::vector<FullMsgId>();
	for (const auto &peerMessages : data._messages) {
		for (const auto &message : peerMessages.second) {
			const auto item = message.second;
			const auto forwarded = item->Get<HistoryMessageForwarded>();
			const auto sources = std::array<PeerData*, 3>{
				item->from().get(),
				forwarded ? forwarded->originalSender : nullptr,
				item->viaBot(),
			};
			if (std::find(sources.begin(), sources.end(), peer.get())
					!= sources.end() && item->mainView()) {
				ids.push_back(item->fullId());
			}
		}
	}
	for (const auto id : ids) {
		if (const auto item = data.message(id); item && item->mainView()) {
			data.requestItemViewRefresh(item);
			if (const auto refreshed = data.message(id);
				refreshed && refreshed->mainView()) {
				data.requestItemResize(refreshed);
			}
		}
	}
}

} // namespace Serein
