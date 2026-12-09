#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace algol::ui {

enum class TextEffectIn : uint8_t {
    FadeIn,
    Typewriter,
    StarfieldRise,
    SlideUpFade,
    GlowReveal
};

enum class TextEffectOut : uint8_t {
    FadeOut,
    Crossfade,
    DissolveStars,
    SlideOutFade
};

struct TransitionSlide {
    std::string id{};
    TextEffectIn effectIn = TextEffectIn::FadeIn;
    TextEffectOut effectOut = TextEffectOut::FadeOut;
    uint32_t durationMs = 5500;
    uint32_t typingSpeedMs = 30;
    std::string text{};
};

struct TransitionFrameState {
    bool active = false;
    size_t slideIndex = 0;
    float alpha = 1.0f;
    float yOffsetPx = 0.0f;
    float glowIntensity = 0.0f;
    std::string visibleText{};
};

class TransitionPlayer {
public:
    void load(std::vector<TransitionSlide> slides, bool skippable = true) {
        slides_ = std::move(slides);
        skippable_ = skippable;
        currentIndex_ = 0;
        elapsedMs_ = 0;
        finished_ = slides_.empty();
    }

    void tick(uint32_t deltaMs) {
        if (finished_ || slides_.empty()) return;
        elapsedMs_ += deltaMs;
        if (elapsedMs_ >= slides_[currentIndex_].durationMs) {
            elapsedMs_ = 0;
            currentIndex_++;
            if (currentIndex_ >= slides_.size()) {
                finished_ = true;
            }
        }
    }

    bool skip() noexcept {
        if (!skippable_) return false;
        finished_ = true;
        return true;
    }

    bool isFinished() const noexcept { return finished_; }

    TransitionFrameState evaluate() const {
        TransitionFrameState st{};
        if (finished_ || currentIndex_ >= slides_.size()) {
            st.active = false;
            return st;
        }
        const auto& s = slides_[currentIndex_];
        st.active = true;
        st.slideIndex = currentIndex_;

        constexpr float kFadeWindowMs = 700.0f;
        const float tIn = std::clamp(elapsedMs_ / kFadeWindowMs, 0.0f, 1.0f);
        const float remaining = static_cast<float>(s.durationMs - std::min(elapsedMs_, s.durationMs));
        const float tOut = std::clamp(remaining / kFadeWindowMs, 0.0f, 1.0f);
        st.alpha = std::min(tIn, tOut);

        if (s.effectIn == TextEffectIn::Typewriter) {
            const uint32_t step = std::max(1u, s.typingSpeedMs);
            const size_t chars = std::min(s.text.size(), static_cast<size_t>(elapsedMs_ / step));
            st.visibleText = s.text.substr(0, chars);
            st.alpha = tOut;
        } else {
            st.visibleText = s.text;
            if (s.effectIn == TextEffectIn::StarfieldRise || s.effectIn == TextEffectIn::SlideUpFade) {
                st.yOffsetPx = (1.0f - tIn) * 28.0f;
            } else if (s.effectIn == TextEffectIn::GlowReveal) {
                st.glowIntensity = 1.0f - tIn * 0.6f;
            }
        }
        return st;
    }

private:
    std::vector<TransitionSlide> slides_{};
    bool skippable_ = true;
    size_t currentIndex_ = 0;
    uint32_t elapsedMs_ = 0;
    bool finished_ = true;
};

} // namespace algol::ui
