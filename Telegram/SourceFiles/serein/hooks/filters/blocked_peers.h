#pragma once

#include <gsl/pointers>

namespace Main {
class Session;
} // namespace Main

namespace Serein::Hooks::Filters {

void EnsureLocalBlocked(not_null<Main::Session*> session);

} // namespace Serein::Hooks::Filters
