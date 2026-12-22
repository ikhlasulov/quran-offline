#pragma once

#include <string>
#include <vector>

#include "json.h"

struct AppSettings {
    std::string language = "ru";
    std::string translation = "kuliev";
    bool showArabic = true;
    bool showTranslation = true;
    bool showTranslit = true;
    int arabicSize = 28;
    int translationSize = 11;
    bool footnotes = true;
    bool openLastPosition = true;

    int lastSura = 1;
    int lastAyah = 1;

    // Window placement and UI state persisted between runs.
    bool windowSaved = false;
    int windowX = 0;
    int windowY = 0;
    int windowW = 1040;
    int windowH = 700;
    bool windowMaximized = false;
    int activeTab = 0;

    bool load(const std::wstring &path);
    bool save(const std::wstring &path, std::wstring *error = nullptr) const;
    void clamp();
};

Json settingsToJson(const AppSettings &settings);
void settingsFromJson(const Json &root, AppSettings &settings);

void registerTranslationKeys(const std::vector<std::string> &keys);
bool isValidTranslationKey(const std::string &key);
