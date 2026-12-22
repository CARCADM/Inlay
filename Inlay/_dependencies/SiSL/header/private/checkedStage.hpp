#pragma once

#include "private/types.hpp"
#include "sisl.hpp"
#include <utility>

namespace sisl::detail {

// Analysis keys point into the owned statement vectors. Move the tree and
// its analysis together so paired compilation can reuse the validated types.
struct CheckedStage {
    explicit CheckedStage(Shader tree) : shader(std::move(tree)), analysis(analyze(shader)) {}
    CheckedStage(CheckedStage&&) = default;
    CheckedStage& operator=(CheckedStage&&) = default;

    Shader shader;
    Analysis analysis;
};

StageSource emitStage(const CheckedStage& stage, Target target, const Shader* vertex = nullptr);

} // namespace sisl::detail
