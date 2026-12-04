#pragma once

#include <windows.h>

namespace startup {

enum class Registration { None, CurrentExe, OtherCommand };

LSTATUS read(Registration& registration);
LSTATUS setEnabled(bool enabled);

}  // namespace startup
