#include "scene/SoundSourceComponent.h"

#include <algorithm>
#include <cmath>

#include "audio/SoundSystem.h"
#include "scene/Actor.h"

namespace cec {
namespace core {

const char* soundPlaybackModeKey(SoundPlaybackMode mode) {
    return mode == SoundPlaybackMode::Global ? "global" : "range";
}

SoundPlaybackMode soundPlaybackModeFromKey(const std::string& key) {
    return key == "global" ? SoundPlaybackMode::Global : SoundPlaybackMode::Range;
}

SoundSourceComponent::SoundSourceComponent() = default;

SoundSourceComponent::~SoundSourceComponent() { SoundSystem::instance().stop(this); }

const char* SoundSourceComponent::typeKey() const { return "sound_source"; }

std::shared_ptr<Component> SoundSourceComponent::clone() const {
    auto copy = std::make_shared<SoundSourceComponent>();
    copyBaseInto(*copy);
    copy->audio_asset_ = audio_asset_;
    copy->playback_mode_ = playback_mode_;
    copy->volume_ = volume_;
    copy->start_offset_ = start_offset_;
    copy->start_delay_ = start_delay_;
    copy->pitch_ = pitch_;
    copy->min_distance_ = min_distance_;
    copy->max_distance_ = max_distance_;
    copy->attenuation_exponent_ = attenuation_exponent_;
    copy->auto_play_ = auto_play_;
    copy->loop_ = loop_;
    return copy;
}

void SoundSourceComponent::setVolume(float volume) { volume_ = std::clamp(volume, 0.0f, 1.0f); }

void SoundSourceComponent::setStartOffset(float seconds) { start_offset_ = std::max(0.0f, seconds); }

void SoundSourceComponent::setStartDelay(float seconds) { start_delay_ = std::max(0.0f, seconds); }

void SoundSourceComponent::setPitch(float pitch) { pitch_ = std::clamp(pitch, 0.25f, 4.0f); }

void SoundSourceComponent::setMinDistance(float distance) { min_distance_ = std::max(0.0f, distance); }

void SoundSourceComponent::setMaxDistance(float distance) { max_distance_ = std::max(0.0f, distance); }

void SoundSourceComponent::setAttenuationExponent(float exponent) {
    attenuation_exponent_ = std::clamp(exponent, 0.1f, 8.0f);
}

float SoundSourceComponent::effectiveGain(const Vec3& listener_position) const {
    const float base = std::clamp(volume_, 0.0f, 1.0f);
    if (playback_mode_ == SoundPlaybackMode::Global) return base;
    Vec3 position(0.0f);
    if (owner()) position = worldTransformMatrix(*owner()).transformPoint(Vec3(0.0f));
    const float distance = length(position - listener_position);
    const float inner = std::max(0.0f, min_distance_);
    const float outer = std::max(0.0f, max_distance_);
    if (outer <= inner + 1e-4f) return distance <= outer ? base : 0.0f;
    if (distance <= inner) return base;
    if (distance >= outer) return 0.0f;
    const float t = (distance - inner) / (outer - inner);
    return base * std::pow(std::max(0.0f, 1.0f - t), std::clamp(attenuation_exponent_, 0.1f, 8.0f));
}

void SoundSourceComponent::stereoGains(const Vec3& listener_position, const Vec3& listener_right, float* left_gain,
                                       float* right_gain) const {
    if (left_gain) *left_gain = 1.0f;
    if (right_gain) *right_gain = 1.0f;
    if (playback_mode_ != SoundPlaybackMode::Range) return;
    Vec3 position(0.0f);
    if (owner()) position = worldTransformMatrix(*owner()).transformPoint(Vec3(0.0f));
    const Vec3 offset = position - listener_position;
    const float distance = length(offset);
    const float right_length = length(listener_right);
    float pan = 0.0f;
    if (distance > 1e-5f && right_length > 1e-5f) {
        pan = std::clamp(dot(offset, listener_right) / (distance * right_length), -1.0f, 1.0f);
    }
    const float angle = (pan + 1.0f) * kPi * 0.25f;
    const float center_normalizer = 1.41421356f;
    if (left_gain) *left_gain = std::clamp(std::cos(angle) * center_normalizer, 0.0f, 1.0f);
    if (right_gain) *right_gain = std::clamp(std::sin(angle) * center_normalizer, 0.0f, 1.0f);
}

bool SoundSourceComponent::playOnce() { return SoundSystem::instance().play(*this, false); }

bool SoundSourceComponent::playLoop() { return SoundSystem::instance().play(*this, true); }

void SoundSourceComponent::stop() { SoundSystem::instance().stop(this); }

bool SoundSourceComponent::isPlaying() const { return SoundSystem::instance().isPlaying(this); }

}  // namespace core
}  // namespace cec
