#include "Scene.hpp"
#include "private/model.hpp"

#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace {
Vector blend(Vector a, Vector b, float t)
{
    const auto v = glm::mix(a.toGlm(), b.toGlm(), t);
    return {v.x, v.y, v.z};
}

Quaternion blend(Quaternion a, Quaternion b, float t)
{
    const auto q = glm::normalize(glm::slerp(glm::quat(a.w, a.x, a.y, a.z),
                                             glm::quat(b.w, b.x, b.y, b.z), t));
    return {q.w, q.x, q.y, q.z};
}

template<class T>
T sample(const std::vector<ModelRig::Key<T>>& keys, float time, T rest)
{
    if (keys.empty()) return rest;
    const auto next = std::upper_bound(keys.begin(), keys.end(), time,
        [](float seconds, const auto& key) { return seconds < key.time; });
    if (next == keys.begin()) return next->value;
    const auto& previous = *(next - 1);
    if (next == keys.end() || previous.step) return previous.value;
    return blend(previous.value, next->value, (time - previous.time) / (next->time - previous.time));
}

void sampleClip(const ModelRig::Clip& clip, float time, std::vector<Transform>& poses)
{
    for (const auto& track : clip.tracks) {
        auto& pose = poses[track.node];
        pose.position = sample(track.positions, time, pose.position);
        pose.rotation = sample(track.rotations, time, pose.rotation);
        pose.scale = sample(track.scales, time, pose.scale);
    }
}

void checkTime(float value)
{
    if (!std::isfinite(value) || value < 0)
        throw std::invalid_argument("Animation time and speed must be finite and nonnegative");
}

float advance(float time, double delta, float duration, bool loop)
{
    if (!duration) return 0;
    if (loop) return static_cast<float>(std::fmod(time + delta, duration));
    return static_cast<float>(std::min(time + delta, static_cast<double>(duration)));
}
}

struct Animator::State {
    Scene& scene;
    std::vector<Entity> nodes;
    std::shared_ptr<const ModelRig> rig;
    const ModelRig::Clip* active = nullptr;
    const ModelRig::Clip* outgoing = nullptr;
    float time = 0, outgoingTime = 0;
    float rate = 1;
    float elapsed = 0, fade = 0;
    bool loop = true, playing = false;
    std::vector<Transform> poses, source;
};

Animator::Animator(Scene& scene, const std::vector<Entity>& nodes, std::shared_ptr<const ModelRig> rig)
    : state_(new State{scene, nodes, std::move(rig)})
{
    state_->poses = state_->rig->rest;
    refreshSkin();
}

Animator::~Animator() = default;

std::vector<std::string> Animator::clips() const
{
    std::vector<std::string> result;
    for (const auto& clip : state_->rig->clips) result.push_back(clip.name);
    return result;
}

std::string Animator::current() const
{
    return state_->active ? state_->active->name : std::string{};
}

float Animator::duration() const noexcept
{
    return state_->active ? state_->active->duration : 0;
}

float Animator::time() const noexcept { return state_->time; }
float Animator::speed() const noexcept { return state_->rate; }
bool Animator::playing() const noexcept { return state_->playing; }
bool Animator::looping() const noexcept { return state_->loop; }
void Animator::pause() noexcept { state_->playing = false; }
void Animator::setLooping(bool enabled) noexcept { state_->loop = enabled; }

void Animator::setSpeed(float speed)
{
    checkTime(speed);
    state_->rate = speed;
}

void Animator::resume()
{
    if (!state_->active) throw std::logic_error("Select a clip before resuming");
    state_->playing = true;
}

void Animator::play(const std::string& name)
{
    crossFade(name, 0);
}

void Animator::crossFade(const std::string& name, float seconds)
{
    checkTime(seconds);
    auto& s = *state_;
    const auto& clips = s.rig->clips;
    const auto next = std::find_if(clips.begin(), clips.end(),
        [&](const auto& clip) { return clip.name == name; });
    if (next == clips.end()) throw std::invalid_argument("Unknown animation clip: " + name);

    // Interrupted fades start from the current blended pose without a discontinuity.
    s.outgoing = s.playing && !s.fade ? s.active : nullptr;
    s.outgoingTime = s.time;
    if (seconds > 0) s.source = s.poses;
    s.elapsed = 0;
    s.fade = seconds;
    s.active = &*next;
    s.playing = true;
    s.time = 0;
    evaluate();
    refreshSkin();
}

void Animator::stop()
{
    auto& s = *state_;
    s.playing = false;
    s.active = s.outgoing = nullptr;
    s.time = s.fade = 0;
    evaluate();
    refreshSkin();
}

void Animator::seek(float seconds)
{
    checkTime(seconds);
    if (!state_->active) throw std::logic_error("Select a clip before seeking");
    state_->fade = 0;
    state_->time = std::min(seconds, duration());
    evaluate();
    refreshSkin();
}

void Animator::update(float seconds)
{
    auto& s = *state_;
    if (!s.playing || !seconds) return;
    const double delta = static_cast<double>(seconds) * s.rate;
    s.time = advance(s.time, delta, duration(), s.loop);
    if (s.fade > 0) {
        s.elapsed += seconds;
        if (s.elapsed >= s.fade) s.fade = 0;
        else if (s.outgoing)
            s.outgoingTime = advance(s.outgoingTime, delta, s.outgoing->duration, s.loop);
    }
    if (!s.loop && s.time >= duration() && !s.fade) s.playing = false;
    evaluate();
}

void Animator::evaluate()
{
    auto& s = *state_;
    s.poses = s.rig->rest;
    if (s.active) sampleClip(*s.active, s.time, s.poses);
    if (s.fade > 0) {
        if (s.outgoing) {
            s.source = s.rig->rest;
            sampleClip(*s.outgoing, s.outgoingTime, s.source);
        }
        const float t = s.elapsed / s.fade;
        for (const auto i : s.rig->targets) {
            auto& pose = s.poses[i];
            const auto& from = s.source[i];
            pose.position = blend(from.position, pose.position, t);
            pose.rotation = blend(from.rotation, pose.rotation, t);
            pose.scale = blend(from.scale, pose.scale, t);
        }
    }
    s.scene.applyAnimation(s.nodes.front(), s.nodes, s.rig->targets, s.poses);
}

void Animator::refreshSkin()
{
    auto& s = *state_;
    for (const auto& skin : s.rig->skins) {
        const auto id = s.nodes.at(skin.mesh);
        if (!s.scene.alive(id) || !s.scene.hasMesh(id)) continue;
        const auto& pose = s.scene.transform(id);
        if (!pose.scale.x || !pose.scale.y || !pose.scale.z)
            throw std::invalid_argument("Skinned meshes require nonzero scale");
        // Convert joint world poses back into the mesh space consumed by all draw passes.
        const auto inverseMesh = glm::inverse(pose.matrix());
        std::vector<glm::mat4> palette;
        palette.reserve(skin.joints.size());
        for (const auto& joint : skin.joints) {
            const auto bone = s.nodes.at(joint.node);
            if (!s.scene.alive(bone)) throw std::logic_error("Skinned mesh lost a joint");
            palette.push_back(inverseMesh * s.scene.transform(bone).matrix() * joint.inverseBind);
        }
        s.scene.mesh(id).setPalette(std::move(palette));
    }
}
