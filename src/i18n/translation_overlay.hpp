#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include "core/settings.hpp"

namespace algol::i18n {

enum class FontProfile : uint8_t {
    LatinExtended8x8, // Supports Portuguese accents (á, é, í, ó, ú, ã, õ, ç) and English
    CjkKana12x12      // Supports Japanese Hiragana, Katakana, and Kanji
};

class TranslationOverlayEngine {
public:
    void setLanguage(algol::core::Language lang) noexcept {
        language_ = lang;
        fontProfile_ = (lang == algol::core::Language::JaJP)
            ? FontProfile::CjkKana12x12
            : FontProfile::LatinExtended8x8;
    }

    algol::core::Language language() const noexcept { return language_; }
    FontProfile fontProfile() const noexcept { return fontProfile_; }

    void registerEntry(uint32_t stringId, std::string translatedText) {
        table_[stringId] = std::move(translatedText);
    }

    void clear() { table_.clear(); }

    // Non-destructive text hook: returns translated overlay string if present, else original ROM text
    std::string resolve(uint32_t stringId, const std::string& originalRomText) const {
        const auto it = table_.find(stringId);
        if (it != table_.end() && !it->second.empty()) {
            return it->second;
        }
        return originalRomText;
    }

    size_t entryCount() const noexcept { return table_.size(); }

private:
    algol::core::Language language_ = algol::core::Language::PtBR;
    FontProfile fontProfile_ = FontProfile::LatinExtended8x8;
    std::unordered_map<uint32_t, std::string> table_{};
};

} // namespace algol::i18n
