#include "quran.h"

#include "data_ids.h"
#include "json.h"
#include "util.h"

#include "miniz.h"

#include <cstdio>
#include <cwchar>

namespace {

const char *const kKeys[] = {"kuliev", "abuadel", "saadi", "ibn"};

bool parseTranslation(const Json &item, TranslationInfo &out) {
    if (!item.isObject()) return false;
    out.key = item.get("key").asString();
    out.title = item.get("title").asString();
    out.author = item.get("author").asString();
    out.description = item.get("description").asString();
    return !out.key.empty();
}

bool parseSuraInfo(const Json &item, SuraInfo &out) {
    if (!item.isObject()) return false;
    out.number = item.get("number").asInt();
    out.nameTranslit = item.get("nameTranslit").asString();
    out.nameRussian = item.get("nameRussian").asString();
    out.ayahCount = item.get("ayahCount").asInt();
    out.revelation = item.get("revelation").asString();
    out.description = item.get("description").asString();
    return out.number >= 1 && out.number <= 114;
}

}  // namespace

bool loadResourceBytes(HMODULE module, int resourceId, std::vector<unsigned char> &out) {
    if (!module) module = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!res) return false;
    DWORD size = SizeofResource(module, res);
    if (size == 0) return false;
    HGLOBAL handle = LoadResource(module, res);
    if (!handle) return false;
    const void *data = LockResource(handle);
    if (!data) return false;
    out.assign(static_cast<const unsigned char *>(data),
               static_cast<const unsigned char *>(data) + size);
    return true;
}

bool inflateZlib(const unsigned char *data, size_t size, std::string &out,
                 std::string *error) {
    out.clear();
    if (!data || size == 0) {
        if (error) *error = "empty zlib stream";
        return false;
    }
    mz_stream stream{};
    if (mz_inflateInit(&stream) != MZ_OK) {
        if (error) *error = "mz_inflateInit failed";
        return false;
    }
    stream.next_in = const_cast<unsigned char *>(data);
    stream.avail_in = static_cast<mz_uint>(size);
    unsigned char buffer[32768];
    int status = MZ_OK;
    size_t total = 0;
    do {
        stream.next_out = buffer;
        stream.avail_out = static_cast<mz_uint>(sizeof(buffer));
        status = mz_inflate(&stream, MZ_NO_FLUSH);
        if (status != MZ_OK && status != MZ_STREAM_END) {
            mz_inflateEnd(&stream);
            if (error) *error = "zlib inflate failed";
            return false;
        }
        size_t produced = sizeof(buffer) - stream.avail_out;
        if (total + produced > 160u * 1024u * 1024u) {
            mz_inflateEnd(&stream);
            if (error) *error = "zlib output too large";
            return false;
        }
        out.append(reinterpret_cast<const char *>(buffer), produced);
        total += produced;
    } while (status != MZ_STREAM_END);
    mz_inflateEnd(&stream);
    return true;
}

bool loadZlibResource(HMODULE module, int resourceId, std::string &out,
                      std::string *error) {
    std::vector<unsigned char> packed;
    if (!loadResourceBytes(module, resourceId, packed)) {
        if (error) {
            char buffer[96];
            std::snprintf(buffer, sizeof(buffer),
                          "resource %d not found (module=%p)", resourceId,
                          static_cast<void *>(module ? module : GetModuleHandleW(nullptr)));
            *error = buffer;
        }
        return false;
    }
    return inflateZlib(packed.data(), packed.size(), out, error);
}

std::vector<std::string> QuranData::translationKeys() {
    return {kKeys[0], kKeys[1], kKeys[2], kKeys[3]};
}

bool QuranData::loadMetaFromJson(const std::string &json, std::string *error) {
    m_translations.clear();
    m_suras.clear();
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "meta JSON is not an object" : parseError;
        return false;
    }
    for (const Json &item : root.get("translations").array()) {
        TranslationInfo info;
        if (parseTranslation(item, info)) m_translations.push_back(info);
    }
    for (const Json &item : root.get("suras").array()) {
        SuraInfo info;
        if (parseSuraInfo(item, info)) m_suras.push_back(info);
    }
    if (m_suras.size() != 114) {
        if (error) *error = "meta must contain 114 suras";
        return false;
    }
    if (m_translations.size() != 4) {
        if (error) *error = "meta must contain 4 translations";
        return false;
    }
    return true;
}

bool QuranData::loadFromResources(HMODULE module) {
    m_filesMode = false;
    m_module = module ? module : GetModuleHandleW(nullptr);
    std::string json;
    std::string error;
    if (!loadZlibResource(m_module, IDR_DATA_QURAN_META, json, &error)) {
        return false;
    }
    return loadMetaFromJson(json, &error);
}

bool QuranData::loadFromFiles(const std::wstring &dataDir) {
    m_filesMode = true;
    m_dataDir = dataDir;
    std::string json;
    if (!readFileUtf8(m_dataDir + L"\\suras.json", json)) return false;
    return loadMetaFromJson(json, nullptr);
}

const SuraInfo *QuranData::suraInfo(int number) const {
    if (number < 1 || number > static_cast<int>(m_suras.size())) return nullptr;
    return &m_suras[static_cast<size_t>(number - 1)];
}

const TranslationInfo *QuranData::translation(const std::string &key) const {
    for (const auto &t : m_translations) {
        if (t.key == key) return &t;
    }
    return nullptr;
}

bool QuranData::parseSuraJson(const std::string &json, Sura &out, std::string *error) {
    out = Sura{};
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "sura JSON is not an object" : parseError;
        return false;
    }
    out.number = root.get("number").asInt();
    const Json &ayahs = root.get("ayahs");
    if (!ayahs.isArray()) {
        if (error) *error = "sura ayahs missing";
        return false;
    }
    out.ayahs.reserve(ayahs.array().size());
    for (const Json &item : ayahs.array()) {
        if (!item.isObject()) continue;
        Ayah ayah;
        ayah.n = item.get("n").asInt();
        ayah.arabic = item.get("arabic").asString();
        ayah.translit = item.get("translit").asString();
        ayah.kuliev = item.get("kuliev").asString();
        ayah.abuadel = item.get("abuadel").asString();
        ayah.ibn = item.get("ibn").asString();
        const Json &parts = item.get("saadi").get("parts");
        if (parts.isArray()) {
            ayah.saadi.reserve(parts.array().size());
            for (const Json &partJson : parts.array()) {
                if (!partJson.isObject()) continue;
                SaadiPart part;
                if (partJson.has("hint")) {
                    part.hint = true;
                    part.text = partJson.get("hint").asString();
                } else {
                    part.hint = false;
                    part.text = partJson.get("text").asString();
                }
                if (!part.text.empty()) ayah.saadi.push_back(std::move(part));
            }
        }
        out.ayahs.push_back(std::move(ayah));
    }
    return out.number >= 1 && out.number <= 114 && !out.ayahs.empty();
}

bool QuranData::loadSura(int number, Sura &out, std::string *error) const {
    if (number < 1 || number > 114) {
        if (error) *error = "sura number out of range";
        return false;
    }
    std::string json;
    if (m_filesMode) {
        wchar_t name[32];
        std::swprintf(name, sizeof(name) / sizeof(name[0]), L"\\suras\\%03d.json", number);
        if (!readFileUtf8(m_dataDir + name, json)) {
            if (error) *error = "sura file not found";
            return false;
        }
    } else {
        if (!loadZlibResource(m_module, IDR_DATA_SURA_BASE + number, json, error)) {
            return false;
        }
    }
    return parseSuraJson(json, out, error);
}

bool QuranData::loadSearchPackJson(int index, std::string &out,
                                   std::string *error) const {
    if (index < 0 || index > 3) {
        if (error) *error = "search pack index out of range";
        return false;
    }
    if (m_filesMode) {
        if (error) *error = "search packs are only available from resources";
        return false;
    }
    return loadZlibResource(m_module, IDR_DATA_SEARCH_BASE + index, out, error);
}
