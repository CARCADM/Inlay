#pragma once

namespace windowPresentation {
/** @brief Set the engine-internal draw callback for the selected drawable target before its swap. */
void setBeforeSwap(void (*draw)()) noexcept;
}
