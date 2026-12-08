#include "serein/filters/archive.h"

#include "apiwrap.h"
#include "base/weak_ptr.h"
#include "crl/crl.h"
#include "data/data_folder.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_user.h"
#include "history/history.h"
#include "main/main_session.h"
#include "serein/core/options.h"
#include "serein/filters/model.h"
#include "serein/schema/gen/settings/filters.h"

#include <QtCore/QStringList>

#include <crl/crl_time.h>

#include <map>

namespace Serein::Filters {
namespace {

[[nodiscard]] bool AlreadyRecorded(const QString &raw, const QString &id) {
	return raw.split(u',', Qt::SkipEmptyParts).contains(id);
}

constexpr auto kInFlightTimeout = crl::time(15 * 1000);

// WHY: A second toggleHistoryArchived() cancels the first request, whose
// done callback never runs (apiwrap.cpp:492-494), and a failure calls no
// callback either: entries carry a retry deadline. Main thread only.
std::map<PeerId, crl::time> &ArchivesInFlight() {
	static auto result = std::map<PeerId, crl::time>();
	return result;
}

} // namespace

void MaybeArchiveNonContact(not_null<History*> history) {
	const auto peer = history->peer;
	const auto user = peer->asUser();
	if (!user || user->isSelf() || user->isServiceUser()
		|| user->contactStatus() != UserData::ContactStatus::NotContact) {
		return;
	}
	auto &options = ForAccount(&history->session());
	if (!options.Get(kArchiveNonContacts)) {
		return;
	}
	// WHY: A message hidden by hideBlocked or hidden authors must not turn
	// into a server-side folders.editPeerFolders synced to every device:
	// archive only when "hide all non-contacts" is actually enabled.
	const auto rulesRaw = options.Get(kRules);
	const auto config = rulesRaw.isEmpty()
		? std::nullopt
		: CachedRules(rulesRaw);
	if (!config || !config->enabled || !config->hideNonContacts) {
		return;
	}
	const auto folder = history->folder();
	if (folder && folder->id() == Data::Folder::kId) {
		return;
	}
	const auto id = QString::number(SerializePeerId(peer->id));
	const auto raw = options.Get(kArchivedNonContacts);
	if (AlreadyRecorded(raw, id)) {
		return;
	}
	const auto peerId = peer->id;
	auto &inFlight = ArchivesInFlight();
	const auto now = crl::now();
	for (auto i = inFlight.begin(); i != inFlight.end();) {
		if (i->second < now) {
			i = inFlight.erase(i);
		} else {
			++i;
		}
	}
	if (inFlight.contains(peerId)) {
		return;
	}
	inFlight.emplace(peerId, now + kInFlightTimeout);
	const auto session = &history->session();
	const auto guard = base::make_weak(session);
	session->api().toggleHistoryArchived(
		history,
		true,
		[guard, session, peerId, id] {
			crl::on_main(guard, [=] {
				ArchivesInFlight().erase(peerId);
				// WHY: Two concurrent archive callbacks must not overwrite
				// each other's ids: re-read the current value instead of
				// the stale snapshot taken at request time.
				auto &opts = ForAccount(session);
				auto list = opts.Get(kArchivedNonContacts)
					.split(u',', Qt::SkipEmptyParts);
				if (!list.contains(id)) {
					list.push_back(id);
				}
				Expects(opts.Set(kArchivedNonContacts, list.join(u',')));
			});
		});
}

} // namespace Serein::Filters
