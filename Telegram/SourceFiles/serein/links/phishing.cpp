#include "serein/links/phishing.h"

#include "lang/lang_keys.h"

#include <QtCore/QChar>
#include <QtCore/QLatin1Char>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

#include <algorithm>
#include <array>
#include <vector>

namespace Serein::Links {
namespace {

constexpr auto kOfficial = std::array{
	u"telegram.org"_q,
	u"telegram.me"_q,
	u"telegram.dog"_q,
	u"t.me"_q,
	u"telegra.ph"_q,
	u"tdesktop.com"_q,
	u"fragment.com"_q,
	u"ton.org"_q,
	u"tonkeeper.com"_q,
	u"te.legra.ph"_q,
	u"graph.org"_q,
	u"telesco.pe"_q,
};

// WHY: Distance-1 hits like graph.com / ton.io / telescope.net are legit
// unrelated sites, so generic short labels (plus t.me) stay out of this
// typo table; only distinctive domains are checked for typosquats.
constexpr auto kSpoofable = std::array{
	u"telegram.org"_q,
	u"telegram.me"_q,
	u"telegram.dog"_q,
	u"telegra.ph"_q,
	u"tdesktop.com"_q,
	u"fragment.com"_q,
	u"tonkeeper.com"_q,
};

[[nodiscard]] int EditDistance(QStringView a, QStringView b) {
	auto previous = std::vector<int>(b.size() + 1, 0);
	auto current = std::vector<int>(b.size() + 1, 0);
	for (auto j = 0; j <= b.size(); ++j) {
		previous[j] = j;
	}
	for (auto i = 1; i <= a.size(); ++i) {
		current[0] = i;
		for (auto j = 1; j <= b.size(); ++j) {
			const auto cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
			current[j] = std::min({
				current[j - 1] + 1,
				previous[j] + 1,
				previous[j - 1] + cost,
			});
		}
		std::swap(previous, current);
	}
	return previous[b.size()];
}

[[nodiscard]] bool IsOfficial(const QString &host) {
	for (const auto &domain : kOfficial) {
		if (host == domain || host.endsWith(u"."_q + domain)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool HasMixedScript(const QString &host) {
	auto latin = false;
	auto other = false;
	for (const auto ch : host) {
		const auto script = ch.script();
		if (script == QChar::Script_Latin) {
			latin = true;
		} else if (script == QChar::Script_Cyrillic
			|| script == QChar::Script_Greek) {
			other = true;
		}
	}
	return latin && other;
}

[[nodiscard]] bool HasLoginLure(const QUrl &url) {
	const auto path = url.path().toLower();
	for (const auto &part : QStringView(path).split(QLatin1Char('/'))) {
		if (part == u"login"_q || part == u"auth"_q
			|| part == u"signin"_q || part == u"web"_q
			|| part == u"confirm"_q) {
			return true;
		}
	}
	const auto query = url.query().toLower();
	return query.contains(u"login"_q) || query.contains(u"auth"_q)
		|| query.contains(u"signin"_q) || query.contains(u"confirm"_q);
}

} // namespace

Risk Classify(const QString &url) {
	auto parsed = QUrl(url, QUrl::StrictMode);
	if (parsed.scheme().isEmpty()) {
		parsed = QUrl(u"https://"_q + url, QUrl::StrictMode);
	}
	auto host = parsed.host().toLower();
	while (host.endsWith(u'.')) {
		// WHY: A FQDN trailing dot makes telegram.org. a distance-1 spoof.
		host.chop(1);
	}
	if (host.startsWith(u"www."_q)) {
		host = host.mid(4);
	}
	if (host.isEmpty() || IsOfficial(host)) {
		return Risk::None;
	}
	const auto encoded = parsed.host(QUrl::FullyEncoded).toLower();
	if (encoded.contains(u"xn--"_q) || HasMixedScript(host)) {
		return Risk::Punycode;
	}
	// WHY: telegram.org.evil.com is the classic phishing shape and is not
	// an IsOfficial subdomain, so hosts starting with domain + '.' (for
	// ALL official domains, short ones included) are spoofs.
	for (const auto &domain : kOfficial) {
		if (host.startsWith(domain + u'.')) {
			return Risk::Spoof;
		}
	}
	for (const auto &domain : kSpoofable) {
		const auto distance = EditDistance(host, domain);
		if (distance >= 1 && distance <= 2) {
			return Risk::Spoof;
		}
	}
	if (HasLoginLure(parsed)) {
		return Risk::LoginLure;
	}
	return Risk::None;
}

QString WarningText(Risk risk) {
	switch (risk) {
	case Risk::Spoof:
		return tr::lng_serein_link_spoof(tr::now);
	case Risk::Punycode:
		return tr::lng_serein_link_punycode(tr::now);
	case Risk::LoginLure:
		return tr::lng_serein_link_login_lure(tr::now);
	case Risk::None:
		break;
	}
	return QString();
}

} // namespace Serein::Links
