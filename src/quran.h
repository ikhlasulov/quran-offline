#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

struct TranslationInfo {
    std::string key;
    std::string language = "ru";
    std::string title;
    std::string author;
    std::string description;
};

struct SuraInfo {
    int number = 0;
    std::string nameTranslit;
    std::string nameRussian;
    int ayahCount = 0;
    std::string revelation;
    std::string description;
};

struct SaadiPart {
    bool hint = false;
    std::string text;
};

struct Ayah {
    int n = 0;
    std::string arabic;
    std::string translit;
    std::string kuliev;
    std::string abuadel;
    std::string ibn;
    // Arbitrary translation layers keyed by metadata key (data-driven).
    std::map<std::string, std::string> translations;
    std::vector<SaadiPart> saadi;
};

struct Sura {
    int number = 0;
    std::vector<Ayah> ayahs;
};

// Resource helpers (also used by SearchEngine).
bool loadResourceBytes(HMODULE module, int resourceId, std::vector<unsigned char> &out);
bool inflateZlib(const unsigned char *data, size_t size, std::string &out,
                 std::string *error = nullptr);
bool loadZlibResource(HMODULE module, int resourceId, std::string &out,
                      std::string *error = nullptr);

class QuranData {
public:
    bool loadFromResources(HMODULE module = nullptr);
    bool loadFromFiles(const std::wstring &dataDir);
    bool loadMetaFromJson(const std::string &json, std::string *error = nullptr);

    bool loadSura(int number, Sura &out, std::string *error = nullptr) const;
    // Load only the layers needed by the current view (core + one translation).
    bool loadSuraView(int number, bool arabic, bool translit, bool translation,
                      const std::string &translationKey, Sura &out,
                      std::string *error = nullptr) const;
    // Lazy chunk API: one sura is split into AYAHS_PER_CHUNK-ayah pieces.
    int chunkCount(int number) const;
    int chunkForAyah(int number, int ayah) const;
    bool loadSuraChunk(int number, int chunkIndex, bool arabic, bool translit,
                       bool translation, const std::string &translationKey,
                       Sura &out, std::string *error = nullptr) const;
    bool loadSearchPackJson(int index, std::string &out,
                            std::string *error = nullptr) const;

    const std::vector<TranslationInfo> &translations() const { return m_translations; }
    const std::vector<SuraInfo> &suras() const { return m_suras; }
    const SuraInfo *suraInfo(int number) const;
    const TranslationInfo *translation(const std::string &key) const;
    std::vector<std::string> translationKeyList() const;
    int translationIndex(const std::string &key) const;

    static bool parseSuraJson(const std::string &json, Sura &out,
                              std::string *error = nullptr);
    static std::vector<std::string> translationKeys();

private:
    bool m_filesMode = false;
    std::wstring m_dataDir;
    HMODULE m_module = nullptr;
    std::vector<TranslationInfo> m_translations;
    std::vector<SuraInfo> m_suras;
    std::vector<int> m_chunkStart;
};
