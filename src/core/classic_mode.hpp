#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include "core/settings.hpp"

namespace algol::core {

enum class ClassicStage {
    IntroTransition,
    PlayingPS1,
    TransitionPS1ToPS2,
    PlayingPS2,
    TransitionPS2ToPS4,
    PlayingPS4,
    EpilogueTransition,
    Completed
};

class ClassicModeController {
public:
    ClassicStage currentStage() const noexcept { return stage_; }
    ClassicStage advance() noexcept;
    std::optional<std::string> currentTransitionFile() const;
    std::optional<GameId> currentGame() const noexcept;

private:
    ClassicStage stage_ = ClassicStage::IntroTransition;
};

} // namespace algol::core
