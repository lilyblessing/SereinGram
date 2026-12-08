#include "serein/filters/model.h"
#include "serein/tests/require.h"

#include <doctest/doctest.h>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>

#include <iostream>
#include <array>
#include <tuple>

namespace {

QJsonObject Rule(const QString &pattern, const QString &action) {
	return {
		{ u"id"_q, u"00000000-0000-0000-0000-000000000001"_q },
		{ u"title"_q, u"test"_q },
		{ u"pattern"_q, pattern },
		{ u"replacement"_q, u"bar"_q },
		{ u"action"_q, action },
		{ u"enabled"_q, true },
		{ u"caseInsensitive"_q, false },
		{ u"reversed"_q, false },
	};
}

QJsonObject LegacyDefaults() {
	return {
		{ u"version"_q, 1 },
		{ u"enabled"_q, false },
		{ u"filterOutgoing"_q, false },
		{ u"hideBlocked"_q, false },
		{ u"stripZalgo"_q, false },
		{ u"hiddenAuthors"_q, QJsonArray() },
		{ u"excludedPeers"_q, QJsonArray() },
		{ u"rules"_q, QJsonArray() },
	};
}

QByteArray Config(const QJsonObject &rule) {
	auto config = LegacyDefaults();
	config.insert(u"enabled"_q, true);
	config.insert(u"rules"_q, QJsonArray{ rule });
	return QJsonDocument(config).toJson(QJsonDocument::Compact);
}

} // namespace

void TestFilterScopes() {
	using namespace Serein::Filters;
	auto scoped = Rule(u"foo"_q, u"replace"_q);
	scoped.insert(u"peers"_q, QJsonArray{ u"42"_q });
	auto config = QJsonDocument::fromJson(Config(scoped)).object();
	config.insert(u"version"_q, 2);
	const auto raw = QJsonDocument(config).toJson(QJsonDocument::Compact);
	Require(Validate(raw), "chat scoped rule rejected");
	Require(Apply(raw, { u"foo"_q }, {}, u"42"_q, false, false).text.text
			== u"bar"_q,
		"chat scoped rule skipped in its chat");
	Require(Apply(raw, { u"foo"_q }, {}, u"7"_q, false, false).text.text
			== u"foo"_q,
		"chat scoped rule applied in another chat");
	Require(Apply(raw, { u"foo"_q }, {}, u"42"_q, false, false, {}, {},
			u"42:7"_q).text.text == u"bar"_q,
		"chat scoped rule skipped inside a topic of its chat");
	auto topicRule = Rule(u"foo"_q, u"replace"_q);
	topicRule.insert(u"peers"_q, QJsonArray{ u"42:7"_q });
	auto topicConfig = QJsonDocument::fromJson(Config(topicRule)).object();
	topicConfig.insert(u"version"_q, 2);
	const auto topicRaw = QJsonDocument(topicConfig).toJson(
		QJsonDocument::Compact);
	Require(Validate(topicRaw), "topic scoped rule rejected");
	const auto inTopic = [&](const QString &topic) {
		return Apply(topicRaw, { u"foo"_q }, {}, u"42"_q, false, false, {},
			{}, topic).text.text;
	};
	Require(inTopic(u"42:7"_q) == u"bar"_q
		&& inTopic(u"42:8"_q) == u"foo"_q
		&& inTopic(QString()) == u"foo"_q,
		"topic scoped rule applied outside its topic");
	topicRule.insert(u"peers"_q, QJsonArray{ u"42:0"_q });
	auto badTopic = QJsonDocument::fromJson(Config(topicRule)).object();
	badTopic.insert(u"version"_q, 2);
	Require(!Validate(QJsonDocument(badTopic).toJson(QJsonDocument::Compact)),
		"malformed topic scope accepted");
	const auto upgraded = ReadRules(Config(Rule(u"foo"_q, u"mask"_q)));
	Require(upgraded && upgraded->rules.size() == 1
		&& upgraded->rules[0].peers.empty(),
		"version 1 filter rules not upgraded");
	auto missing = QJsonDocument::fromJson(Config(Rule(u"foo"_q, u"mask"_q)))
		.object();
	missing.insert(u"version"_q, 2);
	Require(!Validate(QJsonDocument(missing).toJson(QJsonDocument::Compact)),
		"version 2 rule without peers accepted");
	scoped.insert(u"peers"_q, QJsonArray{ u"0"_q });
	auto badPeer = QJsonDocument::fromJson(Config(scoped)).object();
	badPeer.insert(u"version"_q, 2);
	Require(!Validate(QJsonDocument(badPeer).toJson(QJsonDocument::Compact)),
		"malformed chat scope accepted");

	const auto list = ReadRuleList(QJsonDocument(QJsonObject{
		{ u"version"_q, 1 },
		{ u"rules"_q, QJsonArray{ Rule(u"foo"_q, u"hide"_q) } },
	}).toJson(QJsonDocument::Compact));
	Require(list && list->size() == 1, "version 1 rule list not imported");
	Require(ReadRuleList(WriteRuleList(*list)) == list,
		"rule list does not round trip");
	Require(!ReadRuleList(QJsonDocument(QJsonObject{
		{ u"version"_q, 1 },
		{ u"rules"_q, QJsonArray{ Rule(u"("_q, u"hide"_q) } },
	}).toJson(QJsonDocument::Compact)), "rule list with a broken regex accepted");
	Require(!ReadRuleList("{\"version\":1}"), "rule list without rules accepted");
}

void TestSharedRules() {
	using namespace Serein::Filters;
	const auto shared = std::vector<FilterRule>{ FilterRule{
		.id = u"00000000-0000-0000-0000-000000000002"_q,
		.title = u"shared"_q,
		.pattern = u"spam"_q,
		.replacement = u"ham"_q,
		.enabled = true,
		.action = u"replace"_q,
	} };
	Require(ValidRuleList(WriteRuleList(shared))
		&& ValidRuleList({})
		&& !ValidRuleList("{"), "wrong rule list validation");
	auto enabled = LegacyDefaults();
	enabled.insert(u"enabled"_q, true);
	const auto on = QJsonDocument(enabled).toJson(QJsonDocument::Compact);
	const auto off = QJsonDocument(LegacyDefaults()).toJson(
		QJsonDocument::Compact);
	const auto text = TextWithEntities{ u"spam"_q };
	const auto apply = [&](const QByteArray &raw) {
		return Apply(raw, text, {}, u"7"_q, false, false, {}, shared)
			.text.text;
	};
	Require(apply(on) == u"ham"_q, "shared rule skipped");
	Require(apply(off) == u"spam"_q, "shared rule ran with filtering off");
	Require(apply(Config(Rule(u"spam"_q, u"replace"_q))) == u"bar"_q,
		"shared rules ran before local ones");
}

TEST_CASE("Filters") {
	using namespace Serein::Filters;
	TestFilterScopes();
	TestSharedRules();
	Require(Validate({}), "empty filter config rejected");
	const auto replace = Config(Rule(u"foo"_q, u"replace"_q));
	Require(Validate(replace), "valid filter config rejected");
	const auto replaced = Apply(replace, { u"foo foo"_q }, {}, {}, false, false);
	Require(replaced.text.text == u"bar bar"_q && replaced.matches == 2,
		"replacement or match count incorrect");
	const auto hidden = Apply(Config(Rule(u"foo"_q, u"hide"_q)),
		{ u"foo"_q }, {}, {}, false, false);
	Require(hidden.hidden, "hide action did not hide locally");
	const auto escapedPattern = QRegularExpression::escape(u"a.b"_q);
	const auto escapedRaw = Config(Rule(escapedPattern, u"hide"_q));
	const auto dotMatch = Apply(escapedRaw,
		{ u"a.b"_q }, {}, {}, false, false);
	Require(dotMatch.hidden, "escaped selection did not match itself");
	const auto notMatch = Apply(escapedRaw,
		{ u"axb"_q }, {}, {}, false, false);
	Require(!notMatch.hidden && notMatch.text.text == u"axb"_q,
		"escaped selection matched a different character");
	Require(!Validate(Config(Rule(u"("_q, u"hide"_q))),
		"invalid regex accepted");
	const auto excessive = Apply(Config(Rule(u"a"_q, u"replace"_q)),
		{ QString(300, u'a') }, {}, {}, false, false);
	Require(!excessive.error.isEmpty() && excessive.text.text == QString(300, u'a'),
		"match budget did not preserve original text");
	auto clock = QElapsedTimer();
	clock.start();
	const auto adversarial = Apply(
		Config(Rule(u"(a+)+$"_q, u"hide"_q)),
		{ QString(16000, u'a') + u"X"_q }, {}, {}, false, false);
	Require(clock.elapsed() < 500,
		"adversarial regex exceeded bounded test duration");
	Require(!adversarial.hidden && !adversarial.error.isEmpty(),
		"regex work limit did not report an actionable failure");
	const auto rule = Rule(u"foo"_q, u"mask"_q);
	const auto withRule = [&](const QJsonObject &changed) {
		return Validate(Config(changed));
	};
	const auto withField = [&](const QString &key, const QJsonValue &value) {
		auto changed = rule;
		changed.insert(key, value);
		return withRule(changed);
	};
	const auto withConfig = [&](const QString &key, const QJsonValue &value) {
		auto config = QJsonDocument::fromJson(Config(rule)).object();
		if (value.isUndefined()) {
			config.remove(key);
		} else {
			config.insert(key, value);
		}
		return Validate(QJsonDocument(config).toJson(QJsonDocument::Compact));
	};
	Require(!withConfig(u"stripZalgo"_q, QJsonValue::Undefined),
		"filter config without a key accepted");
	Require(!withConfig(u"extra"_q, 1), "filter config with an unknown key accepted");
	Require(!withConfig(u"version"_q, 2), "unknown filter version accepted");
	Require(!withField(u"action"_q, u"drop"_q), "unknown filter action accepted");
	Require(!withField(u"reversed"_q, true), "reversed mask rule accepted");
	auto reversedHide = Rule(u"foo"_q, u"hide"_q);
	reversedHide.insert(u"reversed"_q, true);
	Require(withRule(reversedHide), "reversed hide rule rejected");
	Require(Validate(Config(Rule(u"foo"_q, u"remove"_q))),
		"remove action rejected");
	const auto removed = Apply(Config(Rule(u"foo"_q, u"remove"_q)),
		{ u"foo"_q }, {}, {}, false, false);
	Require(removed.hidden && removed.removed && removed.text.text == u"foo"_q,
		"remove action did not remove locally");
	// True whole-element removal (Element::isHidden lever) relies on the
	// invariant removed => hidden: the view only consults the remove flag
	// inside the hidden branch.
	Require(removed.hidden && removed.removed,
		"remove result not flagged for whole-element removal");
	const auto searchableRemoved = Apply(Config(Rule(u"boom"_q, u"remove"_q)),
		{ u"harmless body"_q }, {}, {}, false, false, u"\nboom"_q);
	Require(searchableRemoved.hidden && searchableRemoved.removed
		&& searchableRemoved.text.text == u"harmless body"_q,
		"remove via searchable did not flag whole-message removal");
	auto reversedRemove = Rule(u"foo"_q, u"remove"_q);
	reversedRemove.insert(u"reversed"_q, true);
	Require(withRule(reversedRemove), "reversed remove rule rejected");
	const auto kept = Apply(Config(reversedRemove),
		{ u"foo"_q }, {}, {}, false, false);
	Require(!kept.hidden && !kept.removed,
		"reversed remove hid the matching message");
	const auto stripped = Apply(Config(reversedRemove),
		{ u"spam"_q }, {}, {}, false, false);
	Require(stripped.hidden && stripped.removed,
		"reversed remove kept a non-matching message");
	Require(!withField(u"pattern"_q, u"("_q), "invalid regex accepted");
	Require(!withField(u"id"_q, u"00000000-0000-0000-0000-00000000000A"_q),
		"uppercase rule id accepted");
	Require(!withField(u"id"_q, u"00000000-0000-0000-0000-000000000000"_q),
		"nil rule id accepted");
	Require(!withField(u"title"_q, QString()), "empty rule title accepted");
	Require(!withField(u"title"_q, QString(129, u'x')), "long rule title accepted");
	Require(withField(u"replacement"_q, QString()), "empty replacement rejected");
	auto partial = rule;
	partial.remove(u"enabled"_q);
	Require(!withRule(partial), "rule without enabled accepted");
	Require(withConfig(u"hiddenAuthors"_q, QJsonArray{ u"123"_q }),
		"valid hidden author rejected");
	for (const auto &bad : { u"0"_q, u"01"_q, u"-5"_q, u"99999999999999999999"_q }) {
		Require(!withConfig(u"hiddenAuthors"_q, QJsonArray{ bad }),
			"invalid hidden author accepted");
	}
	Require(!withConfig(u"excludedPeers"_q, QJsonArray{ u"7"_q, u"7"_q }),
		"duplicate excluded peers accepted");
	Require(!withConfig(u"excludedPeers"_q, QJsonArray{ 7 }),
		"numeric excluded peer accepted");
	Require(!withConfig(u"rules"_q, QJsonArray{ rule, rule }),
		"duplicate rule ids accepted");
	std::cout << "PASS: Serein filter budgets and projection" << std::endl;
}

TEST_CASE("FiltersCache") {
	using namespace Serein::Filters;
	Require(CachedRules({}).has_value()
		&& CachedRules({})->rules.empty()
		&& !CachedRules({})->enabled,
		"empty cached config rejected");
	const auto rawA = Config(Rule(u"foo"_q, u"replace"_q));
	const auto rawB = Config(Rule(u"bar"_q, u"replace"_q));
	const auto a = CachedRules(rawA);
	Require(a && a->rules.size() == 1 && a->rules[0].pattern == u"foo"_q,
		"cached parse of the first config failed");
	const auto b = CachedRules(rawB);
	Require(b && b->rules.size() == 1 && b->rules[0].pattern == u"bar"_q,
		"cached parse of the second config failed");
	const auto a2 = CachedRules(rawA);
	Require(a2 && a2->rules[0].pattern == u"foo"_q,
		"cache cross-contaminated configs");
	Require(Apply(rawA, { u"foo"_q }, {}, {}, false, false).text.text
			== u"bar"_q,
		"cached config did not apply");
	const auto distinct = [](int index) {
		auto rule = Rule(u"foo"_q, u"replace"_q);
		rule.insert(u"title"_q, QString::number(index));
		return Config(rule);
	};
	auto cachedClock = QElapsedTimer();
	cachedClock.start();
	for (auto i = 0; i != 200; ++i) {
		Require(CachedRules(rawA).has_value(), "cached lookup failed");
	}
	const auto cachedMs = cachedClock.elapsed();
	auto freshClock = QElapsedTimer();
	freshClock.start();
	for (auto i = 0; i != 200; ++i) {
		Require(CachedRules(distinct(i)).has_value(), "fresh parse failed");
	}
	const auto freshMs = freshClock.elapsed();
	Require(cachedMs < freshMs,
		"cached parses were not faster than fresh parses");
	std::cout << "PASS: Serein filter rules cache" << std::endl;
}

TEST_CASE("FiltersNonContacts") {
	using namespace Serein::Filters;
	const auto config = [](bool on, const QString &action, int version) {
		auto root = LegacyDefaults();
		root.insert(u"version"_q, version);
		root.insert(u"enabled"_q, true);
		root.insert(u"hideBlockedAction"_q, u"hide"_q);
		root.insert(u"hiddenAuthorsAction"_q, u"hide"_q);
		root.insert(u"hideBlockedReplacement"_q, QString());
		root.insert(u"hiddenAuthorsReplacement"_q, QString());
		root.insert(u"hiddenPlaceholder"_q, QString());
		root.insert(u"hideNonContacts"_q, on);
		root.insert(u"nonContactsAction"_q, action);
		return QJsonDocument(root).toJson(QJsonDocument::Compact);
	};
	const auto apply = [&](const QByteArray &raw, bool isContact) {
		return Apply(raw, { u"hello"_q }, {}, u"7"_q, false, false,
			QString(), {}, QString(), isContact);
	};
	const auto on = config(true, u"hide"_q, 5);
	const auto off = config(false, u"hide"_q, 5);
	Require(Validate(on), "v5 non-contact config rejected");
	Require(apply(on, true).text.text == u"hello"_q
		&& !apply(on, true).hidden,
		"contact message was filtered");
	Require(apply(on, false).hidden,
		"non-contact message was not filtered");
	Require(!apply(off, false).hidden,
		"non-contact rule fired while disabled");
	Require(Apply(on, { u"hello"_q }, {}, u"7"_q, false, false).text.text
			== u"hello"_q,
		"legacy call site without isContact was filtered");
	for (const auto &[action, hidden, removed, substituted] : std::array{
		std::tuple(u"hide"_q, true, false, false),
		std::tuple(u""_q, true, false, false),
		std::tuple(u"mask"_q, true, false, true),
		std::tuple(u"replace"_q, true, false, true),
		std::tuple(u"remove"_q, true, true, false),
	}) {
		const auto result = apply(config(true, action, 5), false);
		Require(result.hidden == hidden && result.removed == removed
			&& result.substituted == substituted,
			"wrong result flags for non-contact action");
	}
	const auto legacy = config(true, u"hide"_q, 4);
	auto legacyDoc = QJsonDocument::fromJson(legacy).object();
	legacyDoc.remove(u"hideNonContacts"_q);
	legacyDoc.remove(u"nonContactsAction"_q);
	const auto legacyRaw = QJsonDocument(legacyDoc).toJson(
		QJsonDocument::Compact);
	const auto upgraded = ReadRules(legacyRaw);
	Require(upgraded && !upgraded->hideNonContacts
		&& upgraded->nonContactsAction == u"hide"_q,
		"version 4 config did not upgrade to v5 defaults");
	Require(Validate(legacyRaw),
		"version 4 config rejected by v5 codec");
	Require(!Validate(config(true, u"drop"_q, 5)),
		"invalid non-contact action accepted");
	std::cout << "PASS: Serein non-contact filter matrix" << std::endl;
}
