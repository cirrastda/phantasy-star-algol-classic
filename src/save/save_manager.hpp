#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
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

struct SaveSlotMetadata {
    uint64_t timestampEpoch = 0;
    uint8_t level = 1;
    uint8_t planetId = 0;
    char label[48]{};
};

struct SaveSlotInfo {
    int slotIndex = 0; // 0 = Autosave, 1..20 = Manual Slots
    bool exists = false;
    uint64_t timestampEpoch = 0;
    uint64_t frameNumber = 0;
    uint8_t level = 1;
    uint8_t planetId = 0;
    std::string label{};
    std::string timestampText{};
};

class SaveStateManager {
public:
    static constexpr int kManualSlots = 20;
    static constexpr int kTotalSlots = 21; // 0 = Autosave, 1..20 = Manual

    explicit SaveStateManager(std::filesystem::path rootDir = "saves") : rootDir_(std::move(rootDir)) {}

    static std::string gameDirName(algol::core::GameId game) {
        switch (game) {
            case algol::core::GameId::PS2: return "ps2";
            case algol::core::GameId::PS4: return "ps4";
            case algol::core::GameId::PS1:
            default:                       return "ps1";
        }
    }

    std::filesystem::path slotPath(algol::core::GameId game, int slotIndex) const {
        const auto dir = rootDir_ / gameDirName(game);
        if (slotIndex == 0) return dir / "autosave.algl";
        std::ostringstream oss;
        oss << "slot_" << std::setw(2) << std::setfill('0') << slotIndex << ".algl";
        return dir / oss.str();
    }

    bool saveSlot(
        algol::core::GameId game,
        int slotIndex,
        uint64_t frameNumber,
        const std::string& label,
        uint8_t level,
        uint8_t planetId,
        std::vector<uint8_t> payload
    ) const {
        if (slotIndex < 0 || slotIndex > kManualSlots || payload.empty()) return false;
        namespace fs = std::filesystem;
        const auto path = slotPath(game, slotIndex);
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);

        SaveSlotBuffer buf;
        buf.seal(game, frameNumber, std::move(payload));

        SaveSlotMetadata meta{};
        meta.timestampEpoch = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count()
        );
        meta.level = level;
        meta.planetId = planetId;
        const size_t copyLen = std::min(label.size(), sizeof(meta.label) - 1);
        std::memcpy(meta.label, label.data(), copyLen);
        meta.label[copyLen] = '\0';

        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<const char*>(&buf.header), sizeof(buf.header));
        out.write(reinterpret_cast<const char*>(&meta), sizeof(meta));
        out.write(reinterpret_cast<const char*>(buf.payload.data()), static_cast<std::streamsize>(buf.payload.size()));
        return out.good();
    }

    bool loadSlot(
        algol::core::GameId game,
        int slotIndex,
        SaveSlotInfo& outInfo,
        std::vector<uint8_t>& outPayload
    ) const {
        if (slotIndex < 0 || slotIndex > kManualSlots) return false;
        const auto path = slotPath(game, slotIndex);
        if (!std::filesystem::exists(path)) return false;

        std::ifstream in(path, std::ios::binary);
        if (!in) return false;

        SaveSlotBuffer buf;
        SaveSlotMetadata meta{};
        in.read(reinterpret_cast<char*>(&buf.header), sizeof(buf.header));
        in.read(reinterpret_cast<char*>(&meta), sizeof(meta));
        if (!in || buf.header.magic != 0x414C474Cu || buf.header.payloadSize == 0 || buf.header.payloadSize > (8u * 1024u * 1024u)) {
            return false;
        }

        buf.payload.resize(buf.header.payloadSize);
        in.read(reinterpret_cast<char*>(buf.payload.data()), static_cast<std::streamsize>(buf.payload.size()));
        if (!in || !buf.verify()) return false;

        outInfo = SaveSlotInfo{
            slotIndex,
            true,
            meta.timestampEpoch,
            buf.header.frameNumber,
            meta.level,
            meta.planetId,
            std::string(meta.label),
            formatTimestamp(meta.timestampEpoch)
        };
        outPayload = std::move(buf.payload);
        return true;
    }

    std::vector<SaveSlotInfo> listSlots(algol::core::GameId game) const {
        std::vector<SaveSlotInfo> slots;
        slots.reserve(kTotalSlots);
        for (int i = 0; i <= kManualSlots; ++i) {
            SaveSlotInfo info{};
            info.slotIndex = i;
            const auto path = slotPath(game, i);
            if (std::filesystem::exists(path)) {
                std::ifstream in(path, std::ios::binary);
                SaveStateHeader hdr{};
                SaveSlotMetadata meta{};
                if (in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr)) &&
                    in.read(reinterpret_cast<char*>(&meta), sizeof(meta)) &&
                    hdr.magic == 0x414C474Cu) {
                    info.exists = true;
                    info.timestampEpoch = meta.timestampEpoch;
                    info.frameNumber = hdr.frameNumber;
                    info.level = meta.level;
                    info.planetId = meta.planetId;
                    info.label = std::string(meta.label);
                    info.timestampText = formatTimestamp(meta.timestampEpoch);
                }
            }
            slots.push_back(std::move(info));
        }
        return slots;
    }

    int latestSaveSlotIndex(algol::core::GameId game) const {
        int bestIdx = -1;
        uint64_t bestTs = 0;
        for (const auto& s : listSlots(game)) {
            if (s.exists && s.timestampEpoch >= bestTs) {
                bestTs = s.timestampEpoch;
                bestIdx = s.slotIndex;
            }
        }
        return bestIdx;
    }

private:
    std::filesystem::path rootDir_;

    static std::string formatTimestamp(uint64_t epochSec) {
        if (epochSec == 0) return "";
        const std::time_t t = static_cast<std::time_t>(epochSec);
        std::tm tmBuf{};
#ifdef _WIN32
        localtime_s(&tmBuf, &t);
#else
        localtime_r(&t, &tmBuf);
#endif
        char buf[32]{};
        std::strftime(buf, sizeof(buf), "%d/%m %H:%M", &tmBuf);
        return std::string(buf);
    }
};

} // namespace algol::save
