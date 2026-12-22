#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "quran.h"

struct SearchResult {
    int sura = 0;
    int ayah = 0;
    int translationIndex = 0;
    std::string translationKey;
    bool hint = false;
    std::string snippet;
};

// Lowercase Russian/Latin text and equate ё with е. The transformation keeps
// the UTF-8 byte length unchanged so offsets remain valid in the original text.
std::string normalizeSearchUtf8(const std::string &text);
std::vector<std::string> queryWordsUtf8(const std::string &query);
std::wstring normalizeSearchWide(const std::wstring &text);
std::vector<std::wstring> queryWordsWide(const std::wstring &query);

class SearchEngine {
public:
    explicit SearchEngine(const QuranData *data);

    void setData(const QuranData *data);
    void clearCache();
    int packCount() const;
    bool isLoaded(int index) const;
    bool loadPack(int index, std::string *error = nullptr,
                  const std::atomic<bool> *cancel = nullptr);

    // translationIndex: 0..packCount()-1 for one translation, -1 for all.
    bool search(const std::string &query, int translationIndex,
                std::vector<SearchResult> &out, std::string *error = nullptr,
                const std::atomic<bool> *cancel = nullptr,
                const std::function<void(int, int)> &progress = {});

    const std::string &packText(int index) const;

private:
    struct Record {
        int sura = 0;
        int ayah = 0;
        size_t offset = 0;
        size_t length = 0;
        bool hint = false;
    };
    struct Group {
        int sura = 0;
        int ayah = 0;
        size_t offset = 0;
        size_t length = 0;
        size_t firstRecord = 0;
        size_t recordCount = 0;
    };
    struct Pack {
        bool loaded = false;
        std::string key;
        std::string text;
        std::string normalized;
        std::vector<Record> records;
        std::vector<Group> groups;
    };

    const QuranData *m_data = nullptr;
    std::vector<Pack> m_packs;
};
