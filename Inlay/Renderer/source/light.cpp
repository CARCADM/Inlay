#include "light.hpp"

#include <algorithm>
#include <stdexcept>

SceneLighting::LightId SceneLighting::addLight(const Light& light)
{
    if (nextId_ == 0)
        throw std::overflow_error("Scene light IDs are exhausted");
    lights_.push_back({nextId_, light});
    return nextId_++;
}

bool SceneLighting::removeLight(LightId id)
{
    const auto entry = std::find_if(lights_.begin(), lights_.end(),
                                    [id](const Entry& light) { return light.id == id; });
    if (entry == lights_.end()) return false;
    lights_.erase(entry);
    return true;
}

Light& SceneLighting::light(LightId id)
{
    return lights_[indexOf(id)].light;
}

const Light& SceneLighting::light(LightId id) const
{
    return lights_[indexOf(id)].light;
}

std::size_t SceneLighting::indexOf(LightId id) const
{
    // IDs only increase and removal preserves order. Animating many lights needs no secondary index.
    const auto found = std::lower_bound(lights_.begin(), lights_.end(), id,
        [](const Entry& entry, LightId value) { return entry.id < value; });
    if (found == lights_.end() || found->id != id)
        throw std::out_of_range("No light with that ID in this scene");
    return static_cast<std::size_t>(found - lights_.begin());
}
