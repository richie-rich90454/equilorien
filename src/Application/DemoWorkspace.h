#pragma once

#include "Core/Result.h"

namespace equilorien::application {

class Workspace;

// Fills a freshly created workspace with a small demonstration set (courses,
// assessments, responsibilities, calendar entries, a planned session, a
// participant, a scenario and a reminder) through the real workspace APIs.
// Nothing is fabricated in the interface: the pages show exactly these stored
// records. Returns the number of records written, and refuses a read-only
// workspace.
[[nodiscard]] core::Result<int> populateDemonstrationWorkspace(Workspace& workspace);

} // namespace equilorien::application
