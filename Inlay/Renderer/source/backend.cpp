#include "private/backend.hpp"
#include "private/backendSelection.hpp"
#include "private/dx11/device.hpp"
#include "private/opengl/device.hpp"

graphics::Device& graphics::device()
{
    if (backendSelection::active() == GraphicsBackend::DX11) {
        static Direct3D11 direct3D;
        return direct3D;
    }
    static OpenGL openGL;
    return openGL;
}
