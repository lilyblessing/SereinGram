#pragma once

class History;

namespace Serein::Filters {

// WHY: Archiving is a best-effort side effect. Failures stay silent so a
// folder-state problem can never break message filtering.
void MaybeArchiveNonContact(not_null<History*> history);

} // namespace Serein::Filters
