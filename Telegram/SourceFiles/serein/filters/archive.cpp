#include "serein/filters/archive.h"

#include "apiwrap.h"
#include "data/data_folder.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_user.h"
#include "history/history.h"
#include "main/main_session.h"
#include "serein/core/options.h"
#include "serein/schema/gen/settings/filters.h"

#include <QtCore/QStringList>

namespace Serein::Filters {
namespace {

[[nodiscard]] bool AlreadyRecorded(const QString &raw, const QString &id) {
	return raw.split(u',', Qt::SkipEmptyParts).contains(id);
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
	const auto folder = history->folder();
	if (folder && folder->id() == Data::Folder::kId) {
		return;
	}
	const auto id = QString::number(SerializePeerId(peer->id));
	const auto raw = options.Get(kArchivedNonContacts);
	if (AlreadyRecorded(raw, id)) {
		return;
	}
	history->session().api().toggleHistoryArchived(
		history,
		true,
		[=] {
			auto list = raw.split(u',', Qt::SkipEmptyParts);
			list.push_back(id);
			ForAccount(&history->session()).Set(
				kArchivedNonContacts, list.join(u','));
		});
}

} // namespace Serein::Filters
