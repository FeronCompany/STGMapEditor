#include "scene/SkeletalMeshComponent.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "render/Rasterizer.h"

namespace cec {
namespace core {

namespace detail_skeletal_component {

Mat4 localMatrix(const BoneTransform& pose) {
    Mat4 rotation;
    const Quat q = normalizeQuat(pose.rotation);
    const Vec3 x = q.rotate(Vec3(1.0f, 0.0f, 0.0f));
    const Vec3 y = q.rotate(Vec3(0.0f, 1.0f, 0.0f));
    const Vec3 z = q.rotate(Vec3(0.0f, 0.0f, 1.0f));
    rotation.m[0][0] = x.x; rotation.m[1][0] = x.y; rotation.m[2][0] = x.z;
    rotation.m[0][1] = y.x; rotation.m[1][1] = y.y; rotation.m[2][1] = y.z;
    rotation.m[0][2] = z.x; rotation.m[1][2] = z.y; rotation.m[2][2] = z.z;
    return Mat4::translation(pose.translation) * rotation * Mat4::scaling(pose.scale);
}

}  // namespace detail_skeletal_component
using namespace detail_skeletal_component;

SkeletalMeshComponent::SkeletalMeshComponent() = default;

const char* SkeletalMeshComponent::typeKey() const { return "skeletal_mesh"; }

std::shared_ptr<Component> SkeletalMeshComponent::clone() const {
    auto copy = std::make_shared<SkeletalMeshComponent>();
    copyBaseInto(*copy);
    copy->StaticMeshComponent::inheritFromParent(*this);
    copy->skeletal_asset_ = skeletal_asset_;
    copy->animation_ = animation_;
    copy->animation_asset_id_ = animation_asset_id_;
    copy->animation_clip_ = animation_clip_;
    copy->animation_time_ = animation_time_;
    copy->animation_speed_ = animation_speed_;
    copy->animation_loop_ = animation_loop_;
    copy->animation_playing_ = animation_playing_;
    copy->rebuildAnimationJointMap();
    return copy;
}

void SkeletalMeshComponent::inheritFromParent(const Component& parent) {
    StaticMeshComponent::inheritFromParent(parent);
    const SkeletalMeshComponent* skeletal = dynamic_cast<const SkeletalMeshComponent*>(&parent);
    if (!skeletal) {
        skeletal_asset_.reset();
        animation_.reset();
        animation_asset_id_.clear();
        animation_joint_map_.clear();
        return;
    }
    skeletal_asset_ = skeletal->skeletal_asset_;
    animation_ = skeletal->animation_;
    animation_asset_id_ = skeletal->animation_asset_id_;
    animation_clip_ = skeletal->animation_clip_;
    animation_time_ = skeletal->animation_time_;
    animation_speed_ = skeletal->animation_speed_;
    animation_loop_ = skeletal->animation_loop_;
    animation_playing_ = skeletal->animation_playing_;
    rebuildAnimationJointMap();
}

void SkeletalMeshComponent::setSkeletalResource(std::shared_ptr<const SkeletalMeshAsset> resource,
                                                const std::string& id) {
    skeletal_asset_ = std::move(resource);
    StaticMeshComponent::setMeshResource(skeletal_asset_ ? skeletal_asset_->geometry : nullptr, id);
    rebuildAnimationJointMap();
}

void SkeletalMeshComponent::setAnimationResource(std::shared_ptr<const SkeletalAnimationAsset> animation,
                                                 const std::string& id) {
    const bool same = !id.empty() && id == animation_asset_id_;
    const std::string previous_clip = same ? animationClipName() : std::string();
    animation_ = std::move(animation);
    animation_asset_id_ = animation_ ? id : std::string();
    if (!same) {
        animation_clip_ = 0;
        animation_time_ = 0.0f;
        if (!previous_clip.empty() && animation_) {
            for (size_t i = 0; i < animation_->clips.size(); ++i) {
                if (animation_->clips[i].name == previous_clip) {
                    animation_clip_ = static_cast<int>(i);
                    break;
                }
            }
        }
    }
    setAnimationClip(animation_clip_);
    rebuildAnimationJointMap();
}

void SkeletalMeshComponent::clearAnimationResource() {
    animation_.reset();
    animation_asset_id_.clear();
    animation_joint_map_.clear();
    animation_clip_ = 0;
    animation_time_ = 0.0f;
}

void SkeletalMeshComponent::rebuildAnimationJointMap() {
    animation_joint_map_.clear();
    if (!animation_) return;
    animation_joint_map_.assign(animation_->joint_names.size(), -1);
    if (!skeletal_asset_) return;
    std::unordered_map<std::string, int> lookup;
    for (size_t i = 0; i < skeletal_asset_->joints.size(); ++i) {
        lookup.emplace(skeletal_asset_->joints[i].name, static_cast<int>(i));
    }
    for (size_t i = 0; i < animation_->joint_names.size(); ++i) {
        auto found = lookup.find(animation_->joint_names[i]);
        if (found != lookup.end()) animation_joint_map_[i] = found->second;
    }
}

std::string SkeletalMeshComponent::animationClipName() const {
    if (!animation_ || animation_clip_ < 0 || animation_clip_ >= static_cast<int>(animation_->clips.size()))
        return {};
    return animation_->clips[static_cast<size_t>(animation_clip_)].name;
}

void SkeletalMeshComponent::setAnimationClip(int index) {
    if (!animation_ || animation_->clips.empty()) {
        animation_clip_ = 0;
        animation_time_ = 0.0f;
        return;
    }
    animation_clip_ = std::clamp(index, 0, static_cast<int>(animation_->clips.size()) - 1);
    animation_time_ = 0.0f;
}

float SkeletalMeshComponent::animationDuration() const {
    if (!animation_ || animation_clip_ < 0 || animation_clip_ >= static_cast<int>(animation_->clips.size()))
        return 0.0f;
    return std::max(0.0f, animation_->clips[static_cast<size_t>(animation_clip_)].duration);
}

void SkeletalMeshComponent::setAnimationTime(float time) {
    animation_time_ = std::isfinite(time) ? std::clamp(time, 0.0f, animationDuration()) : 0.0f;
}

void SkeletalMeshComponent::advanceAnimation(float dt) {
    if (!animation_playing_ || !animation_ || dt <= 0.0f || !std::isfinite(dt)) return;
    const float duration = animationDuration();
    if (duration <= 1e-6f) {
        animation_time_ = 0.0f;
        return;
    }
    float next = animation_time_ + dt * animation_speed_;
    if (animation_loop_) {
        next = std::fmod(next, duration);
        if (next < 0.0f) next += duration;
        animation_time_ = next;
    } else {
        animation_time_ = std::clamp(next, 0.0f, duration);
        if (animation_time_ >= duration || animation_time_ <= 0.0f) animation_playing_ = false;
    }
}

bool SkeletalMeshComponent::sampleSkinMatrices(std::vector<Mat4>* out) const {
    if (!out) return false;
    if (!skeletal_asset_ || skeletal_asset_->joints.empty()) return false;
    const size_t joint_count = skeletal_asset_->joints.size();
    std::vector<BoneTransform> locals(joint_count);
    for (size_t i = 0; i < joint_count; ++i) {
        const SkeletonJoint& joint = skeletal_asset_->joints[i];
        locals[i].translation = joint.rest_translation;
        locals[i].rotation = joint.rest_rotation;
        locals[i].scale = joint.rest_scale;
    }
    if (animation_ && !animation_->clips.empty()) {
        std::vector<BoneTransform> sampled;
        sampleSkeletalAnimation(*animation_, animation_clip_, animation_time_, &sampled);
        for (size_t i = 0; i < animation_joint_map_.size() && i < sampled.size(); ++i) {
            const int skeleton_joint = animation_joint_map_[i];
            if (skeleton_joint >= 0 && static_cast<size_t>(skeleton_joint) < joint_count)
                locals[static_cast<size_t>(skeleton_joint)] = sampled[i];
        }
    }
    std::vector<Mat4> worlds(joint_count);
    out->assign(joint_count, Mat4());
    for (size_t i = 0; i < joint_count; ++i) {
        const int parent = skeletal_asset_->joints[i].parent;
        const Mat4 local = localMatrix(locals[i]);
        worlds[i] = parent >= 0 && static_cast<size_t>(parent) < i ? worlds[static_cast<size_t>(parent)] * local : local;
        (*out)[i] = worlds[i] * skeletal_asset_->joints[i].inverse_bind;
    }
    return true;
}

bool SkeletalMeshComponent::buildDeformedMesh(Mesh* out) const {
    if (!out || !skeletal_asset_ || !skeletal_asset_->geometry) return false;
    const Mesh& rest = skeletal_asset_->geometry->mesh;
    *out = rest;
    std::vector<Mat4> skin;
    if (!sampleSkinMatrices(&skin)) return false;
    if (skeletal_asset_->skin_weights.size() != rest.vertices.size()) return false;
    for (size_t i = 0; i < rest.vertices.size(); ++i) {
        const SkinWeight& weights = skeletal_asset_->skin_weights[i];
        float sum = 0.0f;
        for (float weight : weights.weights) sum += weight;
        if (sum <= 1e-8f) continue;
        Vec3 position(0.0f);
        Vec3 normal(0.0f);
        Vec3 tangent(0.0f);
        for (int k = 0; k < 4; ++k) {
            const float weight = weights.weights[k];
            if (weight <= 0.0f || weights.joints[k] >= skin.size()) continue;
            const Mat4& matrix = skin[weights.joints[k]];
            position += matrix.transformPoint(rest.vertices[i].position) * weight;
            normal += matrix.transformVector(rest.vertices[i].normal) * weight;
            tangent += matrix.transformVector(rest.vertices[i].tangent.xyz()) * weight;
        }
        Vertex& vertex = out->vertices[i];
        vertex.position = position * (1.0f / sum);
        if (length(normal) > 1e-8f) vertex.normal = normalize(normal);
        if (length(tangent) > 1e-8f) vertex.tangent = Vec4(normalize(tangent), rest.vertices[i].tangent.w);
    }
    out->revision = static_cast<int>(nextRenderId());
    return true;
}

}  // namespace core
}  // namespace cec
