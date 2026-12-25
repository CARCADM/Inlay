#pragma once

#include "renderer.hpp"

#include <optional>
#include <memory>
#include <string>
#include <vector>

/** @brief Immutable animation and skin data indexed by the model's node order. */
struct ModelRig {
    template<class T> struct Key {
        float time;
        T value;
        bool step;
    };
    struct Track {
        std::size_t node;
        std::vector<Key<Vector>> positions, scales;
        std::vector<Key<Quaternion>> rotations;
    };
    struct Clip {
        std::string name;
        float duration;
        std::vector<Track> tracks;
    };
    struct Joint {
        std::size_t node;
        glm::mat4 inverseBind;
    };
    struct Skin {
        std::size_t mesh;
        std::vector<Joint> joints;
    };
    std::vector<Transform> rest;
    std::vector<Clip> clips;
    std::vector<Skin> skins;
    std::vector<std::size_t> targets;
};

/** @brief Parent-first import result. Entry zero is a placement root. */
struct ModelNode {
    std::string name;
    Transform local;
    std::size_t parent;
    std::optional<Renderer> mesh;
    std::shared_ptr<const ModelRig> rig{}; // Only the placement root owns the rig.
};

/** @brief Decode model assets without exposing importer types to Gameplay. */
struct ModelImporter {
    static std::vector<ModelNode> load(const std::string& filename);
};
