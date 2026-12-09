#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/settings.hpp"
#include "core/classic_mode.hpp"

namespace algol::save {

struct SaveStateHeader {
    uint32_t magic = 0x414C474Cu; // 'ALGL'
    uint16_t version = 1;
    algol::core::GameId gameId = algol::core::GameId::PS1;
    uint64_t frameNumber = 0;
    uint32_t payloadSize = 0;
    uint32_t checksumCrc32 = 0;
};

struct ClassicCampaignSave {
    algol::core::ClassicStage stage = algol::core::ClassicStage::IntroTransition;
    bool ps1Completed = false;
    bool ps2Completed = false;
    bool ps4Completed = false;
    uint64_t totalPlaySeconds = 0;
};

inline uint32_t computeSimpleCrc32(const uint8_t* data, size_t len) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return ~crc;
}

class SaveSlotBuffer {
public:
    SaveStateHeader header{};
    std::vector<uint8_t> payload{};

    void seal(algol::core::GameId game, uint64_t frame, std::vector<uint8_t> data) {
        payload = std::move(data);
        header.gameId = game;
        header.frameNumber = frame;
        header.payloadSize = static_cast<uint32_t>(payload.size());
        header.checksumCrc32 = computeSimpleCrc32(payload.data(), payload.size());
    }

    bool verify() const noexcept {
        if (header.magic != 0x414C474Cu) return false;
        if (header.payloadSize != payload.size()) return false;
        return computeSimpleCrc32(payload.data(), payload.size()) == header.checksumCrc32;
    }
};

} // namespace algol::save
