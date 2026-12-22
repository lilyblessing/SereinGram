#include "serein/filters/blocked_peers.h"

#include "serein/hooks/display/view_refresher.h"
#include "serein/hooks/filters/blocked_peers.h"

#include "serein/core/options.h"
#include "serein/filters/model.h"
#include "serein/schema/gen/settings/filters.h"

#include "apiwrap.h"
#include "crl/crl.h"
#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "main/main_session.h"

#include <algorithm>
#include <map>
#include <memory>

namespace Serein::Filters {

LocalBlocked &LocalBlocked::For(not_null<Main::Session*> session) {
	static auto states = std::map<
		not_null<Main::Session*>,
		std::unique_ptr<LocalBlocked>>();
	if (const auto i = states.find(session); i != end(states)) {
		return *i->second;
	}
	const auto i = states.emplace(
		session,
		std::unique_ptr<LocalBlocked>(new LocalBlocked(session))).first;
	session->lifetime().add([=] { states.erase(session); });
	return *i->second;
}

LocalBlocked::LocalBlocked(not_null<Main::Session*> session)
: _session(session) {
	// WHY: keep RPC setup off the session-construction and projection stacks.
	crl::on_main(session, [=] { Start(); });
}

void LocalBlocked::Start() {
	_session->changes().peerUpdates(Data::PeerUpdate::Flag::IsBlocked)
		| rpl::on_next([=](const Data::PeerUpdate &update) {
			if (update.peer->isBlocked()) {
				Add(update.peer->id);
			} else {
				Remove(update.peer->id);
			}
		}, _lifetime);

	ForAccount(_session).Value(kRules)
		| rpl::on_next([=](const QByteArray &raw) {
			const auto config = CachedRules(raw);
			if (config && config->enabled && config->hideBlocked) {
				Watch();
			}
		}, _lifetime);
}

void LocalBlocked::Watch() {
	if (_watching) {
		return;
	}
	_watching = true;
	// WHY: the single-flight request is released before slice() fires, so
	// chaining the remaining pages from this first page is safe.
	_session->api().blockedPeers().slice()
		| rpl::on_next([=](const Api::BlockedPeers::Slice &first) {
			LoadFrom(first);
		}, _lifetime);
}

void LocalBlocked::LoadFrom(const Api::BlockedPeers::Slice &first) {
	const auto generation = ++_generation;
	_pending.clear();
	for (const auto &item : first.list) {
		_pending.emplace(item.id);
	}
	NextPage(int(first.list.size()), first.total, generation);
}

void LocalBlocked::NextPage(int offset, int total, uint64 generation) {
	if (generation != _generation) {
		return;
	}
	if (offset >= total) {
		Apply(std::move(_pending));
		return;
	}
	_session->api().blockedPeers().request(
		offset,
		[=](Api::BlockedPeers::Slice slice) {
			if (generation != _generation) {
				return;
			}
			for (const auto &item : slice.list) {
				_pending.emplace(item.id);
			}
			// WHY: advance by the received count, not the reported total,
			// because TLToSlice may report a larger count than the list.
			const auto next = offset + std::max(1, int(slice.list.size()));
			NextPage(next, std::max(total, slice.total), generation);
		});
}

void LocalBlocked::Apply(Set ids) {
	if (_ids == ids) {
		return;
	}
	auto changed = Set();
	for (const auto &id : _ids) {
		if (ids.find(id) == ids.end()) {
			changed.emplace(id);
		}
	}
	for (const auto &id : ids) {
		if (_ids.find(id) == _ids.end()) {
			changed.emplace(id);
		}
	}
	_ids = std::move(ids);
	if (!changed.empty()) {
		Refresh(std::move(changed));
	}
}

void LocalBlocked::Add(PeerId id) {
	if (_ids.find(id) != _ids.end()) {
		return;
	}
	_ids.emplace(id);
	if (const auto peer = _session->data().peerLoaded(id)) {
		ViewRefresher::RefreshAffected(_session->data(), peer);
	}
}

void LocalBlocked::Remove(PeerId id) {
	if (!_ids.erase(id)) {
		return;
	}
	if (const auto peer = _session->data().peerLoaded(id)) {
		ViewRefresher::RefreshAffected(_session->data(), peer);
	}
}

void LocalBlocked::Refresh(Set changed) const {
	if (changed.empty()) {
		return;
	}
	// WHY: a bulk load can change hundreds of peers; one full pass is far
	// cheaper than rescanning every message once per changed peer.
	ViewRefresher::Refresh(_session->data());
}

bool LocalBlocked::Contains(PeerId id) const {
	return _ids.find(id) != _ids.end();
}

bool LocalBlocked::Contains(not_null<PeerData*> peer) const {
	return Contains(peer->id);
}

} // namespace Serein::Filters

namespace Serein::Hooks::Filters {

void EnsureLocalBlocked(not_null<Main::Session*> session) {
	[[maybe_unused]] const auto &ensured
		= Serein::Filters::LocalBlocked::For(session);
}

} // namespace Serein::Hooks::Filters
