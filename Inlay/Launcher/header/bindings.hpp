#pragma once

#include "Inlay.hpp"

#include <lua.hpp>
#include <list>
#include <optional>
#include <unordered_map>
#include <vector>

/** @brief Own one script scene. Keep the window alive until after this and the Lua state are released. */
struct Bindings {
    Window* window = nullptr;
    Window* selected = nullptr;
    std::list<Window> secondary;
    struct CameraState {
        Transform transform;
        glm::mat4 projection;
    };
    struct FrameTarget {
        Window* window;
        std::optional<CameraState> view;
    };
    std::vector<FrameTarget> targets;
    bool updating = false;
    bool drawing = false;
    bool useSceneLights = false;
    glm::vec4 background{0.55f, 0.72f, 0.88f, 1.0f};
    Scene entities;
    Viewer camera;
    SceneLighting lights;
    SceneShadows shadows;
    bool shadowsPrepared = false;
    ShaderCompiler shaders;
    std::unordered_map<lua_Integer, Renderer> meshes;
    lua_Integer nextMesh = 1;

    /** @brief Install globals before loading Main. The state borrows this scene until lua_close. */
    void install(lua_State* state);
    /** @brief Select a live target, clearing it only on first use in an update. */
    void select(Window& target);
    /** @brief Remember an explicit camera for this window's deferred draws in the current frame. */
    void recordCamera();
    /** @brief Clear the primary target after polling. Retire closed secondary windows. */
    void beginFrame();
    /** @brief Swap each drawn target once. Return whether any frame was presented. */
    bool present();
};
