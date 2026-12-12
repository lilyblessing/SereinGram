// Generated from proto/serein/settings/v1/filters.proto by tools/serein/codegen; do not edit.
#pragma once

#include "base/basic_types.h"
#include "lang/lang_keys.h"
#include "serein/schema/gen/settings/filters.h"
#include "serein/settings/rows.h"
#include "styles/style_menu_icons.h"
#include "styles/style_serein.h"

#include <array>

namespace Serein::Filters {

inline const auto kToggleRows = std::array<ToggleRow, 1>{ {
	{
		.option = &kArchiveNonContacts,
		.title = tr::lng_serein_archive_non_contacts,
		.id = u"serein/filters/archive-non-contacts"_q,
		.keywords = { u"archive"_q, u"non-contact"_q, u"privacy"_q },
		.icon = &st::menuIconArchive,
		.tile = &st::settingsIconBg2,
		.about = tr::lng_serein_archive_non_contacts_about,
	},
} };

struct CustomRows {
	CustomRow filters;
	CustomRow ruleSubscription;
	CustomRow hiddenMessages;
	CustomRow keywordAlerts;
};

inline void AddLayout(
		::Settings::Builder::SectionBuilder &builder,
		const CustomRows &custom) {
	custom.filters();
	custom.ruleSubscription();
	custom.hiddenMessages();
	custom.keywordAlerts();
	AddToggle(builder, kToggleRows[0]);
}

inline constexpr auto kSubpageTitle = &tr::lng_serein_rules;
inline constexpr auto kSubpageAbout = &tr::lng_serein_page_filters_about;
inline const auto kSubpageIcon = &st::menuIconTagFilter;
inline const auto kSubpageTile = &st::settingsIconBg2;

inline void AddSubpageButton(
		::Settings::Builder::SectionBuilder &builder,
		::Settings::Type section) {
	AddPageButton(builder, {
		.title = (*kSubpageTitle)(),
		.section = section,
		.icon = kSubpageIcon,
		.tile = kSubpageTile,
		.keywords = { u"filter"_q, u"link"_q },
		.about = *kSubpageAbout,
	});
}

} // namespace Serein::Filters
