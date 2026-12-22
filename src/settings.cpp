#include "settings.h"

#include "util.h"

#include <algorithm>
#include <vector>

namespace {

constexpr int kLayoutVersion = 2;

std::vector<std::string> g_knownTranslationKeys = {
    "kuliev", "abuadel", "saadi", "ibn"};

void applyLegacyViewMode(const std::string &mode, AppSettings &settings) {
    if (mode == "arabic") {
        settings.showArabic = true;
        settings.showTranslation = false;
        settings.showTranslit = false;
    } else if (mode == "translation") {
        settings.showArabic = false;
        settings.showTranslation = true;
        settings.showTranslit = false;
    } else if (mode == "translit") {
        settings.showArabic = false;
        settings.showTranslation = true;
        settings.showTranslit = true;
    } else {
        // "both" (and any unknown legacy value) showed all layers.
        settings.showArabic = true;
        settings.showTranslation = true;
        settings.showTranslit = true;
    }
}

}  // namespace

void registerTranslationKeys(const std::vector<std::string> &keys) {
    for (const std::string &key : keys) {
        if (key.empty()) continue;
        if (std::find(g_knownTranslationKeys.begin(),
                      g_knownTranslationKeys.end(), key)
            == g_knownTranslationKeys.end()) {
            g_knownTranslationKeys.push_back(key);
        }
    }
}

bool isValidTranslationKey(const std::string &key) {
    return std::find(g_knownTranslationKeys.begin(),
                     g_knownTranslationKeys.end(), key)
        != g_knownTranslationKeys.end();
}

void AppSettings::clamp() {
    if (language != "en" && language != "ru") language = "ru";
    if (!isValidTranslationKey(translation)) translation = "kuliev";
    if (!showArabic && !showTranslation && !showTranslit) {
        showArabic = true;
    }
    arabicSize = std::clamp(arabicSize, 18, 40);
    translationSize = std::clamp(translationSize, 9, 16);
    lastSura = std::clamp(lastSura, 1, 114);
    lastAyah = std::clamp(lastAyah, 1, 286);
    activeTab = std::clamp(activeTab, 0, 1);
    windowW = std::max(720, windowW);
    windowH = std::max(560, windowH);
}

Json settingsToJson(const AppSettings &s) {
    Json root = Json::makeObject();
    root.set("language", s.language);
    root.set("translation", s.translation);
    root.set("show_arabic", s.showArabic);
    root.set("show_translation", s.showTranslation);
    root.set("show_translit", s.showTranslit);
    root.set("arabic_size", s.arabicSize);
    root.set("translation_size", s.translationSize);
    root.set("footnotes", s.footnotes);
    root.set("open_last_position", s.openLastPosition);
    root.set("last_sura", s.lastSura);
    root.set("last_ayah", s.lastAyah);
    root.set("active_tab", s.activeTab);
    if (s.windowSaved) {
        root.set("window_x", s.windowX);
        root.set("window_y", s.windowY);
        root.set("window_w", s.windowW);
        root.set("window_h", s.windowH);
        root.set("window_maximized", s.windowMaximized);
    }
    root.set("layout_version", kLayoutVersion);
    return root;
}

void settingsFromJson(const Json &root, AppSettings &s) {
    if (!root.isObject()) return;
    if (root.get("language").isString())
        s.language = root.get("language").asString();
    if (root.get("translation").isString())
        s.translation = root.get("translation").asString();
    bool hasLayerFlags = false;
    if (root.get("show_arabic").isBool()) {
        s.showArabic = root.get("show_arabic").asBool();
        hasLayerFlags = true;
    }
    if (root.get("show_translation").isBool()) {
        s.showTranslation = root.get("show_translation").asBool();
        hasLayerFlags = true;
    }
    if (root.get("show_translit").isBool()) {
        s.showTranslit = root.get("show_translit").asBool();
        hasLayerFlags = true;
    }
    if (!hasLayerFlags && root.get("view").isString()) {
        applyLegacyViewMode(root.get("view").asString(), s);
    }
    if (root.get("arabic_size").isNumber())
        s.arabicSize = root.get("arabic_size").asInt();
    if (root.get("translation_size").isNumber())
        s.translationSize = root.get("translation_size").asInt();
    if (root.get("footnotes").isBool())
        s.footnotes = root.get("footnotes").asBool();
    if (root.get("open_last_position").isBool())
        s.openLastPosition = root.get("open_last_position").asBool();
    if (root.get("last_sura").isNumber())
        s.lastSura = root.get("last_sura").asInt();
    if (root.get("last_ayah").isNumber())
        s.lastAyah = root.get("last_ayah").asInt();
    if (root.get("active_tab").isNumber())
        s.activeTab = root.get("active_tab").asInt();
    if (root.get("window_x").isNumber() && root.get("window_y").isNumber()
        && root.get("window_w").isNumber()
        && root.get("window_h").isNumber()) {
        s.windowSaved = true;
        s.windowX = root.get("window_x").asInt();
        s.windowY = root.get("window_y").asInt();
        s.windowW = root.get("window_w").asInt();
        s.windowH = root.get("window_h").asInt();
        if (root.get("window_maximized").isBool())
            s.windowMaximized = root.get("window_maximized").asBool();
    }
    s.clamp();
}

bool AppSettings::load(const std::wstring &path) {
    std::string text;
    if (!readFileUtf8(path, text)) return false;
    std::string error;
    Json root = Json::parse(text, &error);
    bool compatible = root.isObject();
    if (compatible) {
        const Json &layout = root.get("layout_version");
        compatible = layout.isNumber() && layout.asInt() == kLayoutVersion;
    }
    if (!compatible) {
        // Recreate an incompatible or damaged config with safe defaults.
        *this = AppSettings{};
        clamp();
        save(path);
        return false;
    }
    settingsFromJson(root, *this);
    clamp();
    return true;
}

bool AppSettings::save(const std::wstring &path, std::wstring *error) const {
    return writeFileAtomicUtf8(path, settingsToJson(*this).dump(2), error);
}
