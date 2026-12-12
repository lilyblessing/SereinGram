#pragma once

#include "api/api_blocked_peers.h"
#include "data/data_peer_id.h"

#include <gsl/pointers>

#include <rpl/lifetime.h>

#include <unordered_set>

namespace Data {
class PeerData;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Serein::Filters {

class LocalBlocked final {
public:
	[[nodiscard]] static LocalBlocked &For(not_null<Main::Session*> session);

	[[nodiscard]] bool Contains(PeerId id) const;
	[[nodiscard]] bool Contains(not_null<PeerData*> peer) const;

private:
	using Set = std::unordered_set<PeerId>;

	explicit LocalBlocked(not_null<Main::Session*> session);

	void Start();
	void Watch();
	void LoadFrom(const Api::BlockedPeers::Slice &first);
	void NextPage(int offset, int total, uint64 generation);
	void Apply(Set ids);
	void Add(PeerId id);
	void Remove(PeerId id);
	void Refresh(Set changed) const;

	const not_null<Main::Session*> _session;
	Set _ids;
	Set _pending;
	rpl::lifetime _lifetime;
	uint64 _generation = 0;
	bool _watching = false;

};

} // namespace Serein::Filters
