#pragma once

#include <QtCore/QString>

namespace Serein::Links {

enum class Risk {
	None,
	Spoof,
	Punycode,
	LoginLure,
};

[[nodiscard]] Risk Classify(const QString &url);
[[nodiscard]] QString WarningText(Risk risk);

} // namespace Serein::Links
