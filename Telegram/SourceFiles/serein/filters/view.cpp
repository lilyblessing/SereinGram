#include "serein/hooks/filters/view.h"

#include "serein/filters/archive.h"
#include "serein/filters/blocked_peers.h"
#include "serein/filters/hidden_messages.h"
#include "serein/filters/model.h"
#include "serein/filters/reveal.h"

#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_groups.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"

#include <QtCore/QCache>

#include <array>

namespace Serein::Filters {
namespace {

struct Cached {
	FullMsgId id;
	QByteArray config;
	QByteArray shared;
	TextWithEntities source;
	QString searchable;
	QString author;
	QString peer;
	QString topic;
	bool blocked = false;
	bool outgoing = false;
	bool isContact = false;
	Result result;
};

QCache<quintptr, Cached> &Results() {
	static auto result = QCache<quintptr, Cached>(4096);
	return result;
}

[[nodiscard]] const std::vector<FilterRule> &SharedRules(
		const QByteArray &raw) {
	static auto cachedRaw = QByteArray();
	static auto cachedRules = std::vector<FilterRule>();
	if (raw != cachedRaw) {
		cachedRaw = raw;
		cachedRules = ReadRuleList(raw).value_or(std::vector<FilterRule>());
	}
	return cachedRules;
}

QString Searchable(not_null<HistoryItem*> item) {
	auto result = QString();
	const auto append = [&](const QString &text) {
		if (result.size() <= 16384) {
			result += text.left(16385 - result.size());
		}
	};
	const auto add = [&](not_null<HistoryItem*> part) {
		const auto &original = part->originalText();
		append(original.text);
		for (const auto &entity : original.entities) {
			if (entity.type() == EntityType::CustomUrl) {
				append(u"\n"_q + entity.data());
			}
		}
		if (const auto markup = part->Get<HistoryMessageReplyMarkup>()) {
			for (const auto &row : markup->data.rows) {
				for (const auto &button : row) {
					append(u"\n"_q + button.text + u" "_q
						+ QString::fromUtf8(button.data));
				}
			}
		}
	};
	if (const auto group = item->history()->owner().groups().find(item)) {
		for (const auto &part : group->items) {
			append(u"\n"_q);
			add(part);
		}
	} else {
		add(item);
	}
	return result;
}

[[nodiscard]] Result Project(
		HistoryItem *item,
		const TextWithEntities &source) {
	if (!item
		|| item->isService()
		|| item->sereinOriginalShown()
		|| Revealed(item->history())) {
		return { .text = source };
	}
	const auto raw = ForAccount(&item->history()->session()).Get(kRules);
	if (raw.isEmpty()) {
		return { .text = source };
	}
	const auto config = CachedRules(raw);
	const auto shared = ForDevice().Get(kSubscribedRules);
	const auto forwarded = item->Get<HistoryMessageForwarded>();
	const auto sources = std::array<PeerData*, 3>{
		item->from().get(),
		forwarded ? forwarded->originalSender : nullptr,
		item->viaBot(),
	};
	const auto &hiddenAuthors = HiddenAuthorSet(raw);
	auto author = QString();
	auto blocked = false;
	const auto &localBlocked = LocalBlocked::For(&item->history()->session());
	for (const auto source : sources) {
		if (!source) {
			continue;
		}
		// WHY: the peer cache alone misses historical blocks (Unknown state).
		blocked = blocked || localBlocked.Contains(source)
			|| source->isBlocked();
		const auto id = QString::number(SerializePeerId(source->id));
		if (hiddenAuthors.contains(id)) {
			author = id;
		}
	}
	const auto peer = item->history()->peer;
	const auto user = peer->asUser();
	// WHY: unknown, group, self and bot peers count as contacts, so neither
	// a not-yet-loaded contact list nor chats with a bot or with Saved
	// Messages can hide innocent messages.
	const auto isContact = !user
		|| user->isSelf()
		|| user->isBot()
		|| user->isServiceUser()
		|| user->isRepliesChat()
		|| user->isFreezeAppealChat()
		|| user->isInaccessible()
		|| user->contactStatus() != UserData::ContactStatus::NotContact;
	const auto peerId = QString::number(SerializePeerId(peer->id));
	const auto topicRoot = item->topicRootId();
	const auto topic = (topicRoot && peer->isForum())
		? (peerId + u':' + QString::number(topicRoot.bare))
		: QString();
	const auto searchable = Searchable(item);
	const auto key = reinterpret_cast<quintptr>(item);
	if (const auto cached = Results().object(key);
		cached && cached->id == item->fullId()
		&& cached->config == raw
		&& cached->shared == shared
		&& cached->source.text == source.text
		&& cached->source.entities == source.entities
		&& cached->searchable == searchable
		&& cached->author == author && cached->peer == peerId
		&& cached->topic == topic
		&& cached->blocked == blocked && cached->outgoing == item->out()
		&& cached->isContact == isContact) {
		return cached->result;
	}
	const auto result = Apply(raw, source, author, peerId, blocked,
		item->out(), searchable, SharedRules(shared), topic, isContact);
	Results().insert(key, new Cached{
		.id = item->fullId(),
		.config = raw,
		.shared = shared,
		.source = source,
		.searchable = searchable,
		.author = author,
		.peer = peerId,
		.topic = topic,
		.blocked = blocked,
		.outgoing = item->out(),
		.isContact = isContact,
		.result = result,
	});
	if (!result.error.isEmpty()) {
		LOG(("Serein filter: %1 (message %2).")
			.arg(result.error, QString::number(item->id.bare)));
	}
	if (result.hidden && !isContact) {
		MaybeArchiveNonContact(item->history());
	}
	return result;
}

[[nodiscard]] bool HiddenLocally(not_null<HistoryItem*> item) {
	const auto raw = ForAccount(&item->history()->session()).Get(
		kHiddenMessages);
	if (raw.isEmpty()) {
		return false;
	}
	static auto cachedRaw = QString();
	static auto cachedSet = QSet<QString>();
	if (!raw.isSharedWith(cachedRaw)) {
		if (raw != cachedRaw) {
			cachedSet = HiddenMessageSet(raw);
		}
		cachedRaw = raw;
	}
	return cachedSet.contains(HiddenMessageToken(
		SerializePeerId(item->history()->peer->id),
		item->id.bare));
}

[[nodiscard]] TextWithEntities HiddenLocallyText() {
	return { tr::lng_serein_message_hidden_locally(tr::now) };
}

} // namespace

[[nodiscard]] TextWithEntities DisplayText(const Result &result) {
	if (!result.hidden) {
		return result.text;
	}
	if (result.removed) {
		return { u" "_q };
	}
	if (result.substituted) {
		return result.substitution;
	}
	return result.placeholder.isEmpty()
		? TextWithEntities{ tr::lng_serein_filter_hidden(tr::now) }
		: TextWithEntities{ result.placeholder };
}

} // namespace Serein::Filters

namespace Serein::Hooks::Filters {

bool Hidden(HistoryItem *item) {
	return item && (Serein::Filters::HiddenLocally(item)
		|| Serein::Filters::Project(
			item,
			item->translatedTextWithLocalEntities()).hidden);
}

bool Removed(HistoryItem *item) {
	return item
		&& Serein::Filters::Project(
			item,
			item->translatedTextWithLocalEntities()).removed;
}

TextWithEntities DisplayText(
		HistoryItem *item,
		const TextWithEntities &source) {
	using namespace Serein::Filters;
	if (item && HiddenLocally(item)) {
		return HiddenLocallyText();
	}
	auto result = Serein::Filters::DisplayText(Project(item, source));
	if (item && !item->out()) {
		// WHY: Same scope as non-contact hiding (Apply): the private-chat
		// peer, not the sender — links of non-contact group members stay
		// intact.
		const auto user = item->history()->peer->asUser();
		if (user && user->contactStatus()
			== UserData::ContactStatus::NotContact) {
			auto hadUrl = false;
			for (auto i = int(result.entities.size()); i > 0; --i) {
				const auto type = result.entities[i - 1].type();
				if (type == EntityType::Url || type == EntityType::CustomUrl) {
					result.entities.erase(result.entities.begin() + (i - 1));
					hadUrl = true;
				}
			}
			if (hadUrl) {
				result.text += u"\n"_q
					+ tr::lng_serein_link_from_non_contact(tr::now);
			}
		}
	}
	return result;
}

TextWithEntities ReplyText(
		HistoryItem *quoted,
		const TextWithEntities &text) {
	return DisplayText(quoted, text);
}

bool HidesNonContacts(PeerData *peer) {
	if (!peer) {
		return false;
	}
	return Serein::Filters::HidesNonContacts(
		ForAccount(&peer->session()).Get(Serein::Filters::kRules));
}

bool HiddenPeer(PeerData *peer) {
	if (!peer) {
		return false;
	}
	const auto raw = ForAccount(&peer->session()).Get(
		Serein::Filters::kRules);
	const auto config = raw.isEmpty()
		? std::nullopt
		: Serein::Filters::CachedRules(raw);
	if (!config || !config->enabled) {
		return false;
	}
	if ((peer->isBlocked()
			|| Serein::Filters::LocalBlocked::For(&peer->session()).Contains(peer))
		&& config->hideBlocked) {
		return true;
	}
	const auto id = QString::number(SerializePeerId(peer->id));
	return Serein::Filters::HiddenAuthorSet(raw).contains(id);
}

bool HiddenSender(HistoryItem *item) {
	if (!item || item->isService()) {
		return false;
	}
	const auto raw = ForAccount(&item->history()->session()).Get(
		Serein::Filters::kRules);
	const auto config = raw.isEmpty()
		? std::nullopt
		: Serein::Filters::CachedRules(raw);
	if (!config || !config->enabled) {
		return false;
	}
	const auto forwarded = item->Get<HistoryMessageForwarded>();
	const auto sources = std::array<PeerData*, 3>{
		item->from().get(),
		forwarded ? forwarded->originalSender : nullptr,
		item->viaBot(),
	};
	const auto &hiddenAuthors = Serein::Filters::HiddenAuthorSet(raw);
	const auto contains = [&](const QString &id) {
		return hiddenAuthors.contains(id);
	};
	for (const auto source : sources) {
		if (source
			&& contains(QString::number(SerializePeerId(source->id)))) {
			return true;
		}
	}
	return false;
}

} // namespace Serein::Hooks::Filters
