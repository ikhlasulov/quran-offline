#include "search.h"

#include "json.h"
#include "search_text.h"

#include <algorithm>
#include <cctype>
#include <string_view>

std::string normalizeSearchUtf8(const std::string &text) {
    std::string out = text;
    for (size_t i = 0; i < out.size();) {
        unsigned char c = static_cast<unsigned char>(out[i]);
        if (c < 0x80) {
            if (c >= 'A' && c <= 'Z') {
                out[i] = static_cast<char>(c + ('a' - 'A'));
            }
            ++i;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < out.size()) {
            unsigned int cp = ((c & 0x1Fu) << 6)
                | (static_cast<unsigned char>(out[i + 1]) & 0x3Fu);
            unsigned int mapped = cp;
            if (cp >= 0x0410 && cp <= 0x042F) {
                mapped = cp + 0x20;
            } else if (cp == 0x0401 || cp == 0x0451) {
                mapped = 0x0435;  // ё / Ё -> е
            }
            if (mapped != cp) {
                out[i] = static_cast<char>(0xC0 | (mapped >> 6));
                out[i + 1] = static_cast<char>(0x80 | (mapped & 0x3F));
            }
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < out.size()) {
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < out.size()) {
            i += 4;
        } else {
            ++i;
        }
    }
    return out;
}

std::wstring normalizeSearchWide(const std::wstring &text) {
    std::wstring out = text;
    for (wchar_t &ch : out) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<wchar_t>(ch - L'A' + L'a');
        } else if (ch >= 0x0410 && ch <= 0x042F) {
            ch = static_cast<wchar_t>(ch + 0x20);
        } else if (ch == 0x0401 || ch == 0x0451) {
            ch = 0x0435;
        } else if (ch >= 0x00C0 && ch <= 0x00DE && ch != 0x00D7) {
            ch = static_cast<wchar_t>(ch + 0x20);
        }
    }
    return out;
}

bool isQueryPunctuation(unsigned char c) {
    switch (c) {
    case ',': case '.': case '!': case '?': case ';': case ':':
    case '"': case '\'': case '(': case ')': case '[': case ']':
    case '{': case '}': case '<': case '>': case '-': case '_':
    case '/': case '\\': case '|': case '*': case '+': case '=':
        return true;
    default:
        return false;
    }
}

std::vector<std::string> queryWordsUtf8(const std::string &query) {
    std::vector<std::string> words;
    std::string current;
    size_t i = 0;
    auto flush = [&]() {
        if (current.empty()) return;
        std::string word = normalizeSearchUtf8(current);
        if (!word.empty()
            && std::find(words.begin(), words.end(), word) == words.end()) {
            words.push_back(std::move(word));
        }
        current.clear();
    };
    while (i < query.size()) {
        unsigned char c = static_cast<unsigned char>(query[i]);
        if (c <= ' ' || isQueryPunctuation(c)) {
            flush();
            ++i;
            continue;
        }
        if (c == 0xC2 && i + 1 < query.size()
            && static_cast<unsigned char>(query[i + 1]) == 0xA0) {
            flush();
            i += 2;
            continue;
        }
        current.push_back(query[i]);
        ++i;
    }
    flush();
    return words;
}

std::vector<std::wstring> queryWordsWide(const std::wstring &query) {
    std::vector<std::wstring> words;
    std::wstring current;
    auto flush = [&]() {
        if (current.empty()) return;
        std::wstring word = normalizeSearchWide(current);
        if (!word.empty()
            && std::find(words.begin(), words.end(), word) == words.end()) {
            words.push_back(std::move(word));
        }
        current.clear();
    };
    for (wchar_t ch : query) {
        if (ch <= L' ' || ch == 0x00A0
            || (ch < 128 && isQueryPunctuation(
                static_cast<unsigned char>(ch)))) {
            flush();
        } else {
            current.push_back(ch);
        }
    }
    flush();
    return words;
}

SearchEngine::SearchEngine(const QuranData *data) : m_data(data) {
    if (m_data) m_packs.resize(m_data->translationKeyList().size());
}

void SearchEngine::setData(const QuranData *data) {
    if (m_data == data) return;
    m_data = data;
    m_packs.assign(m_data ? m_data->translationKeyList().size() : 0, Pack{});
}

void SearchEngine::clearCache() {
    for (Pack &pack : m_packs) pack = Pack{};
}

int SearchEngine::packCount() const {
    return static_cast<int>(m_packs.size());
}

bool SearchEngine::isLoaded(int index) const {
    return index >= 0 && index < static_cast<int>(m_packs.size())
        && m_packs[static_cast<size_t>(index)].loaded;
}

const std::string &SearchEngine::packText(int index) const {
    static const std::string empty;
    if (index < 0 || index >= static_cast<int>(m_packs.size())) return empty;
    return m_packs[static_cast<size_t>(index)].text;
}

bool SearchEngine::loadPack(int index, std::string *error,
                            const std::atomic<bool> *cancel) {
    if (cancel && cancel->load()) {
        if (error) *error = "cancelled";
        return false;
    }
    if (index < 0 || index >= static_cast<int>(m_packs.size())) {
        if (error) *error = "search pack index out of range";
        return false;
    }
    Pack &pack = m_packs[static_cast<size_t>(index)];
    if (pack.loaded) return true;
    if (!m_data) {
        if (error) *error = "no Quran data";
        return false;
    }
    std::string json;
    if (!m_data->loadSearchPackJson(index, json, error)) return false;
    if (cancel && cancel->load()) {
        if (error) *error = "cancelled";
        return false;
    }
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "search pack is not an object" : parseError;
        return false;
    }
    Pack fresh;
    fresh.key = root.get("key").asString();
    if (fresh.key.empty()) {
        const std::vector<std::string> keys = m_data->translationKeyList();
        if (index >= 0 && index < static_cast<int>(keys.size())) {
            fresh.key = keys[static_cast<size_t>(index)];
        }
    }
    fresh.text = root.get("text").asString();
    const Json &records = root.get("records");
    if (!records.isArray()) {
        if (error) *error = "search pack records missing";
        return false;
    }
    fresh.records.reserve(records.array().size());
    for (const Json &item : records.array()) {
        if (!item.isObject()) continue;
        Record rec;
        rec.sura = item.get("sura").asInt();
        rec.ayah = item.get("ayah").asInt();
        rec.offset = static_cast<size_t>(std::max(0, item.get("offset").asInt()));
        rec.length = static_cast<size_t>(std::max(0, item.get("length").asInt()));
        if (item.get("hint").isBool()) rec.hint = item.get("hint").asBool();
        if (rec.sura < 1 || rec.sura > 114 || rec.ayah < 1) continue;
        if (rec.offset > fresh.text.size()
            || rec.length > fresh.text.size() - rec.offset) {
            continue;
        }
        fresh.records.push_back(rec);
    }
    if (cancel && cancel->load()) {
        if (error) *error = "cancelled";
        return false;
    }
    fresh.normalized = normalizeSearchUtf8(fresh.text);
    if (fresh.normalized.size() != fresh.text.size()) {
        // Should not happen with our normalization, but keep offsets aligned.
        fresh.normalized.resize(fresh.text.size());
    }

    // Group consecutive segments (Saadi text + footnotes) into one unit per
    // ayah so an AND query may match words in different segments.
    for (size_t i = 0; i < fresh.records.size();) {
        const Record &first = fresh.records[i];
        size_t j = i + 1;
        while (j < fresh.records.size()
               && fresh.records[j].sura == first.sura
               && fresh.records[j].ayah == first.ayah
               && fresh.records[j].offset
                   == fresh.records[j - 1].offset
                       + fresh.records[j - 1].length) {
            ++j;
        }
        Group group;
        group.sura = first.sura;
        group.ayah = first.ayah;
        group.offset = first.offset;
        group.length = (fresh.records[j - 1].offset
                        + fresh.records[j - 1].length) - first.offset;
        group.firstRecord = i;
        group.recordCount = j - i;
        fresh.groups.push_back(group);
        i = j;
    }
    fresh.loaded = true;
    pack = std::move(fresh);
    return true;
}

bool SearchEngine::search(const std::string &query, int translationIndex,
                          std::vector<SearchResult> &out, std::string *error,
                          const std::atomic<bool> *cancel,
                          const std::function<void(int, int)> &progress) {
    out.clear();
    const int packCount = static_cast<int>(m_packs.size());
    if (packCount <= 0 || translationIndex < -1
        || translationIndex >= packCount) {
        if (error) *error = "translation index out of range";
        return false;
    }
    const std::vector<std::string> words = queryWordsUtf8(query);
    if (words.empty()) return true;

    int firstPack = translationIndex < 0 ? 0 : translationIndex;
    int lastPack = translationIndex < 0 ? packCount - 1 : translationIndex;
    for (int index = firstPack; index <= lastPack; ++index) {
        if (cancel && cancel->load()) {
            if (error) *error = "cancelled";
            return false;
        }
        if (!loadPack(index, error, cancel)) return false;
        const Pack &pack = m_packs[static_cast<size_t>(index)];
        const std::string &norm = pack.normalized;
        size_t groupCounter = 0;
        for (const Group &group : pack.groups) {
            if (cancel && ((++groupCounter & 0xFF) == 0) && cancel->load()) {
                if (error) *error = "cancelled";
                return false;
            }
            const size_t groupEnd = group.offset + group.length;
            bool allFound = true;
            size_t earliestPos = std::string::npos;
            size_t earliestLen = 0;
            const std::string_view groupView(norm.data() + group.offset,
                                             groupEnd - group.offset);
            for (const std::string &word : words) {
                const size_t pos = groupView.find(word);
                if (pos == std::string_view::npos) {
                    allFound = false;
                    break;
                }
                const size_t absolute = group.offset + pos;
                if (absolute < earliestPos) {
                    earliestPos = absolute;
                    earliestLen = word.size();
                }
            }
            if (!allFound || earliestPos == std::string::npos) continue;

            // Locate the segment containing the earliest match for the snippet.
            size_t recordIndex = group.firstRecord;
            for (size_t r = group.firstRecord;
                 r < group.firstRecord + group.recordCount; ++r) {
                const Record &rec = pack.records[r];
                if (earliestPos >= rec.offset
                    && earliestPos < rec.offset + rec.length) {
                    recordIndex = r;
                    break;
                }
            }
            const Record &rec = pack.records[recordIndex];
            size_t relStart = earliestPos - rec.offset;
            size_t relEnd = std::min(rec.length, relStart + earliestLen);
            const std::string_view segment(pack.text.data() + rec.offset,
                                           rec.length);

            SearchResult result;
            result.sura = group.sura;
            result.ayah = group.ayah;
            result.translationIndex = index;
            result.translationKey = pack.key;
            result.hint = rec.hint;
            result.snippet = buildSearchSnippet(segment, relStart, relEnd);
            out.push_back(std::move(result));
        }
        if (progress) progress(index - firstPack + 1, lastPack - firstPack + 1);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SearchResult &a, const SearchResult &b) {
                         if (a.sura != b.sura) return a.sura < b.sura;
                         if (a.ayah != b.ayah) return a.ayah < b.ayah;
                         return a.translationIndex < b.translationIndex;
                     });
    return true;
}
