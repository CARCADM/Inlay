#pragma once

#include <memory>

namespace windowPresentation {
/** @brief Renderer-owned attachments for a single window, valid until the context closes. */
struct FrameTarget {
    virtual ~FrameTarget() = default;
    virtual bool linearColor() const noexcept = 0;
    virtual void bind() const = 0;
    virtual void finish() const = 0;
};

bool linearColor() noexcept;
void setDeviceCleanup(void (*release)()) noexcept;
/** @brief Release shared texture storage before the last context is destroyed. */
void setTextureCleanup(void (*release)()) noexcept;
/** @brief Release remaining mesh allocations before destroying the shared context. */
void setGeometryCleanup(void (*release)()) noexcept;

using PrepareTarget = void (*)(std::unique_ptr<FrameTarget>&, int, int);
void setFramePipeline(PrepareTarget prepare, void (*reset)()) noexcept;

/** @brief Defer the background until the camera is ready and release its resources before context teardown. */
void setBackground(void (*draw)(), void (*release)()) noexcept;
void drawBackgroundIfPending();
/** @brief Set the engine-internal draw callback for the selected drawable target before its swap. */
void setBeforeSwap(void (*draw)()) noexcept;
}
