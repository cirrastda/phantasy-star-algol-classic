#include "core/classic_mode.hpp"

namespace algol::core {

ClassicStage ClassicModeController::advance() noexcept {
    switch (stage_) {
        case ClassicStage::IntroTransition:    stage_ = ClassicStage::PlayingPS1; break;
        case ClassicStage::PlayingPS1:         stage_ = ClassicStage::TransitionPS1ToPS2; break;
        case ClassicStage::TransitionPS1ToPS2: stage_ = ClassicStage::PlayingPS2; break;
        case ClassicStage::PlayingPS2:         stage_ = ClassicStage::TransitionPS2ToPS4; break;
        case ClassicStage::TransitionPS2ToPS4: stage_ = ClassicStage::PlayingPS4; break;
        case ClassicStage::PlayingPS4:         stage_ = ClassicStage::EpilogueTransition; break;
        case ClassicStage::EpilogueTransition: stage_ = ClassicStage::Completed; break;
        case ClassicStage::Completed:          break;
    }
    return stage_;
}

std::optional<std::string> ClassicModeController::currentTransitionFile() const {
    switch (stage_) {
        case ClassicStage::IntroTransition:    return "transitions/00_intro_algol.json";
        case ClassicStage::TransitionPS1ToPS2: return "transitions/01_ps1_to_ps2.json";
        case ClassicStage::TransitionPS2ToPS4: return "transitions/02_ps2_to_ps4.json";
        case ClassicStage::EpilogueTransition: return "transitions/03_epilogue_algol.json";
        default:                               return std::nullopt;
    }
}

std::optional<GameId> ClassicModeController::currentGame() const noexcept {
    switch (stage_) {
        case ClassicStage::PlayingPS1: return GameId::PS1;
        case ClassicStage::PlayingPS2: return GameId::PS2;
        case ClassicStage::PlayingPS4: return GameId::PS4;
        default:                       return std::nullopt;
    }
}

} // namespace algol::core
