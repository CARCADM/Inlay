#pragma once

#include "private/backend.hpp"

namespace graphics {
// Called by both the material and shadow passes after their program is bound.
void drawGeometry(const MeshDraw& draw);
}
