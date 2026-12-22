#include "data_ids.h"
#include "json.h"
#include "../src/quran.h"
#include "../src/render.h"
#include "../src/search.h"
#include "../src/settings.h"
#include "../src/util.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

namespace {

int g_failed = 0;
int g_passed = 0;

void check(bool condition, const char *expression, const char *file, int line) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::printf("FAIL %s:%d: %s\n", file, line, expression);
    }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)

std::wstring tempPath(const wchar_t *name) {
    wchar_t dir[MAX_PATH * 2];
    DWORD size = GetTempPathW(static_cast<DWORD>(std::size(dir)), dir);
    std::wstring base(dir, size);
    if (!base.empty() && base.back() != L'\\' && base.back() != L'/') {
        base += L"\\";
    }
    base += L"quran-offline-tests-";
    base += std::to_wstring(GetCurrentProcessId());
    ensureDirectory(base);
    return base + L"\\" + name;
}

void testUtilAndJson() {
    const std::wstring russian = L"Привет, мир! Ёжик и ещё текст.";
    CHECK(wide(utf8(russian)) == russian);
    CHECK(utf8(wide("Проверка UTF-8")) == "Проверка UTF-8");
    CHECK(trimWide(L"  abc \t ") == L"abc");
    CHECK(lowerWide(L"Привет ABC") == L"привет abc");

    const std::wstring path = tempPath(L"util-roundtrip.json");
    const std::string content = "{\"текст\":\"Привет\"}";
    CHECK(writeFileAtomicUtf8(path, content));
    std::string loaded;
    CHECK(readFileUtf8(path, loaded));
    CHECK(loaded == content);
    std::string missing;
    CHECK(!readFileUtf8(tempPath(L"does-not-exist.bin"), missing));
    DeleteFileW(path.c_str());

    Json root = Json::parse(
        "{\"version\":1,\"name\":\"\\u0424\\u0430\\u0434\\u0436\\u0440\","
        "\"list\":[1,2,3],\"ok\":true,\"num\":12.5}");
    CHECK(root.isObject());
    CHECK(root.get("version").asInt() == 1);
    CHECK(root.get("name").asString() == "Фаджр");
    CHECK(root.get("list").array().size() == 3);
    CHECK(root.get("ok").asBool());
    CHECK(root.get("num").asDouble() == 12.5);
    const std::string dumped = root.dump(0);
    const Json reparsed = Json::parse(dumped);
    CHECK(reparsed.get("name").asString() == "Фаджр");
    std::string error;
    CHECK(Json::parse("{broken", &error).isNull());
    CHECK(!error.empty());
}

void testSettings() {
    AppSettings defaults;
    defaults.clamp();
    CHECK(defaults.language == "ru");
    CHECK(defaults.translation == "kuliev");
    CHECK(defaults.showArabic);
    CHECK(defaults.showTranslation);
    CHECK(defaults.showTranslit);
    CHECK(defaults.arabicSize == 28);
    CHECK(defaults.translationSize == 11);
    CHECK(defaults.footnotes);
    CHECK(defaults.openLastPosition);
    CHECK(isValidTranslationKey("saadi"));
    CHECK(!isValidTranslationKey("unknown"));

    AppSettings s;
    s.language = "en";
    s.translation = "saadi";
    s.showArabic = true;
    s.showTranslation = false;
    s.showTranslit = true;
    s.arabicSize = 34;
    s.translationSize = 14;
    s.footnotes = false;
    s.openLastPosition = false;
    s.lastSura = 18;
    s.lastAyah = 10;
    s.windowSaved = true;
    s.windowX = 40;
    s.windowY = 50;
    s.windowW = 1200;
    s.windowH = 800;
    s.windowMaximized = true;
    s.activeTab = 1;

    const Json json = settingsToJson(s);
    CHECK(!json.get("view").isString());
    CHECK(json.get("language").asString() == "en");
    AppSettings loaded;
    settingsFromJson(json, loaded);
    CHECK(loaded.language == "en");
    CHECK(loaded.translation == "saadi");
    CHECK(loaded.showArabic);
    CHECK(!loaded.showTranslation);
    CHECK(loaded.showTranslit);
    CHECK(loaded.arabicSize == 34);
    CHECK(loaded.translationSize == 14);
    CHECK(!loaded.footnotes);
    CHECK(!loaded.openLastPosition);
    CHECK(loaded.lastSura == 18 && loaded.lastAyah == 10);
    CHECK(loaded.windowSaved && loaded.windowX == 40 && loaded.windowY == 50);
    CHECK(loaded.windowW == 1200 && loaded.windowH == 800);
    CHECK(loaded.windowMaximized);
    CHECK(loaded.activeTab == 1);

    // Migrate the old single-mode "view" setting into independent layers.
    {
        AppSettings legacy;
        settingsFromJson(Json::parse("{\"view\":\"both\"}"), legacy);
        CHECK(legacy.showArabic && legacy.showTranslation && legacy.showTranslit);
        settingsFromJson(Json::parse("{\"view\":\"arabic\"}"), legacy);
        CHECK(legacy.showArabic && !legacy.showTranslation
              && !legacy.showTranslit);
        settingsFromJson(Json::parse("{\"view\":\"translation\"}"), legacy);
        CHECK(!legacy.showArabic && legacy.showTranslation
              && !legacy.showTranslit);
        settingsFromJson(Json::parse("{\"view\":\"translit\"}"), legacy);
        CHECK(!legacy.showArabic && legacy.showTranslation
              && legacy.showTranslit);
        settingsFromJson(Json::parse("{\"view\":\"bogus\"}"), legacy);
        CHECK(legacy.showArabic && legacy.showTranslation && legacy.showTranslit);
    }

    {
        AppSettings invalidLanguage;
        settingsFromJson(
            Json::parse("{\"language\":\"de\",\"translation\":\"saadi\"}"),
            invalidLanguage);
        CHECK(invalidLanguage.language == "ru");
        CHECK(invalidLanguage.translation == "saadi");
    }

    AppSettings clamped;
    clamped.language = "de";
    clamped.translation = "bogus";
    clamped.showArabic = false;
    clamped.showTranslation = false;
    clamped.showTranslit = false;
    clamped.arabicSize = 500;
    clamped.translationSize = 1;
    clamped.lastSura = 999;
    clamped.lastAyah = 0;
    clamped.activeTab = 9;
    clamped.clamp();
    CHECK(clamped.language == "ru");
    CHECK(clamped.translation == "kuliev");
    CHECK(clamped.showArabic);
    CHECK(clamped.arabicSize == 40);
    CHECK(clamped.translationSize == 9);
    CHECK(clamped.lastSura == 114);
    CHECK(clamped.lastAyah == 1);
    CHECK(clamped.activeTab == 1);

    const std::wstring path = tempPath(L"settings.json");
    CHECK(s.save(path));
    AppSettings fromDisk;
    CHECK(fromDisk.load(path));
    CHECK(fromDisk.language == "en");
    CHECK(fromDisk.translation == "saadi");
    CHECK(fromDisk.lastSura == 18 && fromDisk.lastAyah == 10);
    CHECK(fromDisk.showArabic);
    CHECK(!fromDisk.showTranslation);
    CHECK(fromDisk.showTranslit);
    DeleteFileW(path.c_str());

    // Incompatible or damaged configs are recreated with defaults.
    const std::wstring oldPath = tempPath(L"settings-old.json");
    CHECK(writeFileAtomicUtf8(
        oldPath,
        "{\"layout_version\":1,\"translation\":\"saadi\","
        "\"last_sura\":18,\"last_ayah\":10,\"show_translation\":false,"
        "\"window_x\":1,\"window_y\":2,\"window_w\":1300,\"window_h\":900}"));
    AppSettings oldConfig;
    oldConfig.translation = "abuadel";
    CHECK(!oldConfig.load(oldPath));
    CHECK(oldConfig.language == "ru");
    CHECK(oldConfig.translation == "kuliev");
    CHECK(oldConfig.lastSura == 1 && oldConfig.lastAyah == 1);
    CHECK(oldConfig.showTranslation);
    CHECK(!oldConfig.windowSaved);
    std::string rewritten;
    CHECK(readFileUtf8(oldPath, rewritten));
    const Json rewrittenJson = Json::parse(rewritten);
    CHECK(rewrittenJson.isObject());
    CHECK(rewrittenJson.get("layout_version").asInt() == 2);
    CHECK(rewrittenJson.get("translation").asString() == "kuliev");
    DeleteFileW(oldPath.c_str());

    const std::wstring brokenPath = tempPath(L"settings-broken.json");
    CHECK(writeFileAtomicUtf8(brokenPath, "{broken"));
    AppSettings brokenConfig;
    brokenConfig.translation = "saadi";
    CHECK(!brokenConfig.load(brokenPath));
    CHECK(brokenConfig.translation == "kuliev");
    CHECK(readFileUtf8(brokenPath, rewritten));
    CHECK(Json::parse(rewritten).get("layout_version").asInt() == 2);
    CHECK(brokenConfig.language == "ru");
    DeleteFileW(brokenPath.c_str());
}

void testQuranData(const QuranData &quran) {
    const std::vector<std::string> keys = QuranData::translationKeys();
    CHECK(keys.size() == 4);
    CHECK(keys[0] == "kuliev" && keys[1] == "abuadel"
          && keys[2] == "saadi" && keys[3] == "ibn");
    CHECK(quran.translations().size() == 4);
    for (const TranslationInfo &info : quran.translations()) {
        CHECK(!info.key.empty());
        CHECK(info.language == "ru");
        CHECK(!info.title.empty());
        CHECK(!info.description.empty());
    }
    CHECK(quran.translation("saadi") != nullptr);
    CHECK(quran.translation("missing") == nullptr);
    CHECK(quran.translationKeyList() == keys);
    CHECK(quran.translationIndex("kuliev") == 0);
    CHECK(quran.translationIndex("saadi") == 2);
    CHECK(quran.translationIndex("missing") == -1);

    CHECK(quran.suras().size() == 114);
    const SuraInfo *first = quran.suraInfo(1);
    const SuraInfo *second = quran.suraInfo(2);
    const SuraInfo *last = quran.suraInfo(114);
    CHECK(first && first->ayahCount == 7);
    CHECK(second && second->ayahCount == 286);
    CHECK(last && last->ayahCount == 6);
    CHECK(quran.suraInfo(0) == nullptr && quran.suraInfo(115) == nullptr);
    if (first) {
        CHECK(!first->nameTranslit.empty());
        CHECK(first->revelation == "meccan");
        CHECK(!first->description.empty());
    }
    if (second) CHECK(second->revelation == "medinan");

    int totalAyahs = 0;
    int saadiParts = 0;
    int saadiHints = 0;
    int problems = 0;
    bool sawMultilineIbn = false;
    for (int number = 1; number <= 114; ++number) {
        Sura sura;
        std::string error;
        if (!quran.loadSura(number, sura, &error)) {
            std::printf("FAIL loadSura(%d): %s\n", number, error.c_str());
            ++g_failed;
            continue;
        }
        CHECK(sura.number == number);
        const SuraInfo *info = quran.suraInfo(number);
        CHECK(info && static_cast<int>(sura.ayahs.size()) == info->ayahCount);
        for (size_t i = 0; i < sura.ayahs.size(); ++i) {
            const Ayah &ayah = sura.ayahs[i];
            if (ayah.n != static_cast<int>(i) + 1) ++problems;
            if (ayah.arabic.empty() || ayah.translit.empty()
                || ayah.kuliev.empty() || ayah.abuadel.empty()
                || ayah.ibn.empty() || ayah.saadi.empty()) {
                ++problems;
            }
            const std::string fields[] = {ayah.arabic, ayah.translit,
                                          ayah.kuliev, ayah.abuadel,
                                          ayah.ibn};
            for (const std::string &field : fields) {
                if (field.find("<div") != std::string::npos
                    || field.find("<span") != std::string::npos
                    || field.find("</") != std::string::npos) {
                    ++problems;
                }
            }
            if (ayah.ibn.find('\n') != std::string::npos) sawMultilineIbn = true;
            for (const SaadiPart &part : ayah.saadi) {
                ++saadiParts;
                if (part.hint) {
                    ++saadiHints;
                    if (part.text.empty()) ++problems;
                } else if (part.text.empty()) {
                    ++problems;
                }
                if (part.text.find("</") != std::string::npos) ++problems;
            }
            totalAyahs += 1;
        }
    }
    CHECK(totalAyahs == 6236);
    CHECK(problems == 0);
    CHECK(saadiHints == 4742);
    CHECK(saadiParts > saadiHints);
    CHECK(sawMultilineIbn);
    std::printf("Data: %d ayahs, %d saadi parts (%d footnotes), problems=%d\n",
                totalAyahs, saadiParts, saadiHints, problems);

    Sura sura1;
    CHECK(quran.loadSura(1, sura1));
    CHECK(sura1.ayahs.size() == 7);
    if (!sura1.ayahs.empty()) {
        const Ayah &a = sura1.ayahs[0];
        CHECK(wide(a.kuliev).find(L"Аллах") != std::wstring::npos);
        CHECK(a.saadi.size() >= 2);
        CHECK(!a.arabic.empty());
    }
    Sura sura112;
    CHECK(quran.loadSura(112, sura112));
    CHECK(sura112.ayahs.size() == 4);

    Sura bad;
    std::string error;
    CHECK(!quran.loadSura(0, bad, &error));
    CHECK(!quran.loadSura(115, bad, &error));
    const std::string previous = error;
    CHECK(!quran.loadSura(115, bad, &error));
    CHECK(!error.empty());
    (void)previous;
}

void testTranslationMetadata() {
    std::string metaJson;
    CHECK(loadZlibResource(nullptr, IDR_DATA_QURAN_META, metaJson));
    Json meta = Json::parse(metaJson);
    CHECK(meta.isObject());
    CHECK(meta.get("translations").array().size() == 4);

    // Optional "language" defaults to Russian when omitted.
    Json noLanguage = meta;
    for (Json &entry : noLanguage["translations"].array()) {
        if (entry.isObject()) entry.object().erase("language");
    }
    QuranData defaulted;
    std::string error;
    CHECK(defaulted.loadMetaFromJson(noLanguage.dump(), &error));
    for (const TranslationInfo &info : defaulted.translations()) {
        CHECK(info.language == "ru");
    }

    // Arbitrary metadata translation keys become known and usable.
    Json extra = meta;
    Json added = Json::makeObject();
    added.set("key", "extra-test");
    added.set("language", "en");
    added.set("title", "Extra Test");
    added.set("author", "Test Author");
    added.set("description", "Test description");
    extra["translations"].push(added);
    QuranData custom;
    CHECK(custom.loadMetaFromJson(extra.dump(), &error));
    CHECK(custom.translations().size() == 5);
    const TranslationInfo *info = custom.translation("extra-test");
    CHECK(info != nullptr);
    if (info) {
        CHECK(info->language == "en");
        CHECK(info->title == "Extra Test");
    }
    CHECK(custom.translationKeyList().size() == 5);
    CHECK(custom.translationIndex("extra-test") == 4);
    CHECK(isValidTranslationKey("extra-test"));
}

void testLazySuraView(const QuranData &quran) {
    Sura view;
    std::string error;

    CHECK(quran.loadSuraView(2, true, false, true, "kuliev", view, &error));
    CHECK(view.number == 2 && view.ayahs.size() == 286);
    if (!view.ayahs.empty()) {
        CHECK(!view.ayahs[0].arabic.empty());
        CHECK(view.ayahs[0].translit.empty());
        CHECK(!view.ayahs[0].kuliev.empty());
        CHECK(view.ayahs[0].abuadel.empty());
        CHECK(view.ayahs[0].saadi.empty());
        CHECK(view.ayahs[0].ibn.empty());
    }

    CHECK(quran.loadSuraView(2, false, true, true, "saadi", view, &error));
    CHECK(view.number == 2 && view.ayahs.size() == 286);
    if (!view.ayahs.empty()) {
        CHECK(view.ayahs[0].arabic.empty());
        CHECK(!view.ayahs[0].translit.empty());
        CHECK(view.ayahs[0].kuliev.empty());
        CHECK(view.ayahs[0].abuadel.empty());
        CHECK(view.ayahs[0].ibn.empty());
        CHECK(!view.ayahs[0].saadi.empty());
    }

    CHECK(quran.loadSuraView(2, false, false, true, "ibn", view, &error));
    CHECK(view.ayahs.size() == 286);
    if (!view.ayahs.empty()) {
        CHECK(view.ayahs[0].arabic.empty());
        CHECK(view.ayahs[0].translit.empty());
        CHECK(!view.ayahs[0].ibn.empty());
        CHECK(view.ayahs[0].kuliev.empty());
        CHECK(view.ayahs[0].saadi.empty());
        CHECK(view.ayahs[0].n == 1);
    }

    CHECK(quran.loadSuraView(1, false, false, false, "kuliev", view, &error));
    CHECK(view.number == 1 && view.ayahs.size() == 7);
    if (!view.ayahs.empty()) {
        CHECK(view.ayahs[0].n == 1);
        CHECK(view.ayahs[0].arabic.empty());
        CHECK(view.ayahs[0].translit.empty());
        CHECK(view.ayahs[0].kuliev.empty());
    }

    CHECK(!quran.loadSuraView(2, true, true, true, "missing", view, &error));
    CHECK(!error.empty());
    CHECK(!quran.loadSuraView(0, true, true, true, "kuliev", view, &error));
    CHECK(!quran.loadSuraView(115, true, true, true, "kuliev", view, &error));

    CHECK(quran.chunkCount(1) == 1);
    CHECK(quran.chunkCount(2) == 15);
    CHECK(quran.chunkCount(114) == 1);
    CHECK(quran.chunkCount(0) == 0);
    CHECK(quran.chunkForAyah(2, 1) == 0);
    CHECK(quran.chunkForAyah(2, 20) == 0);
    CHECK(quran.chunkForAyah(2, 21) == 1);
    CHECK(quran.chunkForAyah(2, 286) == 14);
    CHECK(quran.chunkForAyah(1, 7) == 0);
    CHECK(quran.chunkForAyah(0, 1) == 0);

    Sura chunk;
    CHECK(quran.loadSuraChunk(2, 0, true, false, true, "kuliev", chunk,
                              &error));
    CHECK(chunk.number == 2 && chunk.ayahs.size() == 20);
    if (!chunk.ayahs.empty()) {
        CHECK(chunk.ayahs.front().n == 1);
        CHECK(chunk.ayahs.back().n == 20);
        CHECK(!chunk.ayahs.front().arabic.empty());
        CHECK(chunk.ayahs.front().translit.empty());
        CHECK(!chunk.ayahs.front().kuliev.empty());
        CHECK(chunk.ayahs.front().saadi.empty());
    }
    CHECK(quran.loadSuraChunk(2, 14, false, true, false, "kuliev", chunk,
                              &error));
    CHECK(chunk.number == 2 && chunk.ayahs.size() == 6);
    if (!chunk.ayahs.empty()) {
        CHECK(chunk.ayahs.front().n == 281);
        CHECK(chunk.ayahs.back().n == 286);
        CHECK(chunk.ayahs.front().arabic.empty());
        CHECK(!chunk.ayahs.front().translit.empty());
        CHECK(chunk.ayahs.front().kuliev.empty());
    }
    CHECK(!quran.loadSuraChunk(2, 15, true, true, true, "kuliev", chunk,
                               &error));
    CHECK(!quran.loadSuraChunk(2, -1, true, true, true, "kuliev", chunk,
                               &error));
    CHECK(!quran.loadSuraChunk(0, 0, true, true, true, "kuliev", chunk,
                               &error));
    CHECK(!quran.loadSuraChunk(2, 0, true, true, true, "missing", chunk,
                               &error));
}

void testSearch(const QuranData &quran) {
    CHECK(normalizeSearchUtf8("Ёлка") == "елка");
    CHECK(normalizeSearchUtf8("ПРИВЕТ") == "привет");
    CHECK(normalizeSearchUtf8("ещё") == "еще");
    CHECK(normalizeSearchUtf8("Hello") == "hello");
    CHECK(normalizeSearchUtf8("Ёлка").size() == std::string("Ёлка").size());
    CHECK(normalizeSearchWide(L"ПРИВЕТ Ёж") == L"привет еж");
    const std::vector<std::string> words =
        queryWordsUtf8("  Привет   МИР привет ");
    CHECK(words.size() == 2);
    CHECK(words[0] == "привет" && words[1] == "мир");
    const std::vector<std::string> punct = queryWordsUtf8("Аллах, милость!");
    CHECK(punct.size() == 2);
    CHECK(punct[0] == "аллах" && punct[1] == "милость");
    const std::vector<std::wstring> wwords =
        queryWordsWide(L"  Аллах\tМилостивый аллах ");
    CHECK(wwords.size() == 2);
    CHECK(wwords[0] == L"аллах" && wwords[1] == L"милостивый");

    SearchEngine engine(&quran);
    CHECK(engine.packCount() == 4);
    CHECK(!engine.isLoaded(0));
    CHECK(engine.packText(0).empty());
    CHECK(!engine.isLoaded(-1) && !engine.isLoaded(4));

    std::vector<SearchResult> kulievAll;
    std::string error;
    CHECK(engine.search("Аллах", 0, kulievAll, &error));
    CHECK(!kulievAll.empty());
    CHECK(kulievAll.size() == 1899);
    CHECK(engine.isLoaded(0));
    CHECK(!engine.isLoaded(1));
    CHECK(!engine.packText(0).empty());
    bool has11 = false;
    for (const SearchResult &r : kulievAll) {
        CHECK(r.translationIndex == 0);
        CHECK(r.translationKey == "kuliev");
        CHECK(r.snippet.find("\xC2\xAB") != std::string::npos);
        CHECK(r.snippet.find("\xC2\xBB") != std::string::npos);
        if (r.sura == 1 && r.ayah == 1) has11 = true;
    }
    CHECK(has11);

    std::vector<SearchResult> lower;
    CHECK(engine.search("аллах", 0, lower, &error));
    CHECK(lower.size() == kulievAll.size());

    std::vector<SearchResult> andQuery;
    CHECK(engine.search("аллах милосердного", 0, andQuery, &error));
    CHECK(!andQuery.empty());
    CHECK(andQuery.size() < kulievAll.size());
    bool andHas11 = false;
    for (const SearchResult &r : andQuery) {
        if (r.sura == 1 && r.ayah == 1) andHas11 = true;
        CHECK(r.translationKey == "kuliev");
    }
    CHECK(andHas11);

    std::vector<SearchResult> none;
    CHECK(engine.search("нетакогословавтекстекотороготочнонет", 0, none,
                        &error));
    CHECK(none.empty());

    std::vector<SearchResult> empty;
    CHECK(engine.search("   ", 0, empty, &error));
    CHECK(empty.empty());
    CHECK(engine.search("Аллах", 4, empty, &error) == false);
    CHECK(!error.empty());

    std::vector<SearchResult> saadi;
    CHECK(engine.search("лексического", 2, saadi, &error));
    CHECK(!saadi.empty());
    CHECK(engine.isLoaded(2));
    bool hint11 = false;
    int hintCount = 0;
    for (const SearchResult &r : saadi) {
        CHECK(r.translationKey == "saadi");
        if (r.hint) ++hintCount;
        if (r.sura == 1 && r.ayah == 1 && r.hint) hint11 = true;
    }
    CHECK(hint11);
    CHECK(hintCount > 0);
    CHECK(kulievAll.size() > 0);

    std::vector<SearchResult> allTranslations;
    CHECK(engine.search("Аллах", -1, allTranslations, &error));
    CHECK(allTranslations.size() > kulievAll.size());
    bool seenPack[4] = {false, false, false, false};
    for (const SearchResult &r : allTranslations) {
        if (r.translationIndex >= 0 && r.translationIndex < 4) {
            seenPack[r.translationIndex] = true;
        }
    }
    CHECK(seenPack[0] && seenPack[1] && seenPack[2] && seenPack[3]);

    // Results must be ordered by sura, ayah, then translation.
    bool ordered = true;
    for (size_t i = 1; i < allTranslations.size(); ++i) {
        const SearchResult &a = allTranslations[i - 1];
        const SearchResult &b = allTranslations[i];
        if (a.sura > b.sura
            || (a.sura == b.sura && a.ayah > b.ayah)
            || (a.sura == b.sura && a.ayah == b.ayah
                && a.translationIndex > b.translationIndex)) {
            ordered = false;
            break;
        }
    }
    CHECK(ordered);

    engine.clearCache();
    CHECK(!engine.isLoaded(0));
    CHECK(engine.packText(0).empty());
}

void testSanitizer() {
    struct Case {
        wchar_t input;
        const wchar_t *expected;
    };
    const Case cases[] = {
        {0x06D6, L"\u0635\u0644\u0649"},
        {0x06D7, L"\u0642\u0644\u0649"},
        {0x06D8, L"\u0644\u0627\u0632\u0645"},
        {0x06D9, L"\u0644\u0627"},
        {0x06DA, L"\u062C"},
        {0x06DB, L"\u2026"},
        {0x06DC, L"\u0633"},
        {0x06E9, L"\u0633\u062C\u062F\u0629"},
        {0xFD3E, L""},
        {0xFD3F, L""},
        {0xFDFA, L"\u043C\u0438\u0440 \u0435\u043C\u0443 \u0438 "
                  L"\u0431\u043B\u0430\u0433\u043E\u0441\u043B\u043E"
                  L"\u0432\u0435\u043D\u0438\u0435 \u0410\u043B\u043B"
                  L"\u0430\u0445\u0430"},
    };
    for (const Case &item : cases) {
        const std::wstring out =
            sanitizeDisplayText(std::wstring(1, item.input));
        CHECK(out == item.expected);
    }
    CHECK(sanitizeDisplayText(L"Посланник Аллаха \uFDFA сказал")
          == L"Посланник Аллаха, мир ему и благословение Аллаха, сказал");
    CHECK(sanitizeDisplayText(L"Пророк \uFDFA.")
          == L"Пророк, мир ему и благословение Аллаха.");
    CHECK(sanitizeDisplayText(L"(Пророк \uFDFA)")
          == L"(Пророк, мир ему и благословение Аллаха)");
    CHECK(sanitizeDisplayText(L"Пророк \uFDFA — сказал")
          == L"Пророк, мир ему и благословение Аллаха — сказал");
    CHECK(sanitizeDisplayText(L"посланнику \uFDFA\uFDFA, хадис")
          == L"посланнику, мир ему и благословение Аллаха, "
             L"мир ему и благословение Аллаха, хадис");
    CHECK(sanitizeDisplayText(L"a \uFDFA b\n\nc")
          == L"a, мир ему и благословение Аллаха, b\n\nc");
    std::wstring mixed = L"a";
    for (const Case &item : cases) mixed.push_back(item.input);
    mixed += L"b";
    const std::wstring clean = sanitizeDisplayText(mixed);
    CHECK(clean.front() == L'a');
    CHECK(clean.back() == L'b');
    for (wchar_t ch : clean) {
        CHECK(ch != 0xFD3E && ch != 0xFD3F && ch != 0xFDFA);
        CHECK(!(ch >= 0x06D6 && ch <= 0x06ED));
    }

    // Transliteration must stay Latin: pause signs are omitted, not replaced
    // with Arabic words.
    const std::wstring translit =
        L"Min Rabbihim \u06D6 Wa \u06DA All\u0101hu \u06DB F\u012Bhi";
    CHECK(sanitizeTranslitText(translit)
          == L"Min Rabbihim Wa All\u0101hu F\u012Bhi");
    for (wchar_t ch : sanitizeTranslitText(translit)) {
        CHECK(!(ch >= 0x0600 && ch <= 0x06FF));
        CHECK(!(ch >= 0xFB50 && ch <= 0xFDFF));
        CHECK(!(ch >= 0xFE70 && ch <= 0xFEFF));
    }

    // Both ornate-bracket orders occur in the source data and must become a
    // normally ordered parenthesis pair; malformed/reversed brackets must
    // not survive as lone characters.
    CHECK(sanitizeDisplayText(L"Сказал: \uFD3Eقُلْ هُوَ\uFD3F")
          == L"Сказал: \u200E(\u200Eقُلْ هُوَ\u200E)\u200E");
    CHECK(sanitizeDisplayText(L"Сказал: \uFD3Fقُلْ هُوَ\uFD3E")
          == L"Сказал: \u200E(\u200Eقُلْ هُوَ\u200E)\u200E");
    CHECK(sanitizeDisplayText(L"Слово (قُلْ\uFD3E")
          == L"Слово \u200E(\u200Eقُلْ\u200E)\u200E");
    CHECK(sanitizeDisplayText(L"Слово )قُلْ( значит")
          == L"Слово قُلْ значит");
    CHECK(sanitizeDisplayText(L"Текст (без конца")
          == L"Текст без конца");
    CHECK(sanitizeDisplayText(L"Ссылка [Аят [сура: 186]")
          == L"Ссылка Аят [сура: 186]");
}

void testRender(const QuranData &quran) {
    Sura sura;
    CHECK(quran.loadSura(1, sura));
    if (sura.ayahs.empty()) return;

    RenderOptions options;
    options.footnotes = true;
    const RenderDocument doc = buildRenderDocument(sura, options);
    CHECK(!doc.text.empty());
    CHECK(doc.ayahs.size() == 7);
    CHECK(doc.text.find(L"1:1") != std::wstring::npos);
    CHECK(doc.text.find(L"1:7") != std::wstring::npos);
    CHECK(doc.text.find(L"\n") == std::wstring::npos);
    CHECK(doc.text.find(L"\r\r") == std::wstring::npos);
    CHECK(doc.text.find(wide(sura.ayahs[0].arabic)) != std::wstring::npos);
    CHECK(doc.text.find(wide(sura.ayahs[0].kuliev)) != std::wstring::npos);
    CHECK(doc.text.find(wide(sura.ayahs[0].translit)) != std::wstring::npos);
    CHECK(!doc.paragraphs.empty());
    bool sawNumberPara = false, sawArabicPara = false,
         sawTranslitPara = false, sawTranslationPara = false;
    for (size_t i = 0; i < doc.paragraphs.size(); ++i) {
        const ParagraphRange &paragraph = doc.paragraphs[i];
        CHECK(paragraph.end > paragraph.start);
        CHECK(doc.text[static_cast<size_t>(paragraph.end - 1)] == L'\r');
        if (i > 0) CHECK(paragraph.start == doc.paragraphs[i - 1].end);
        switch (paragraph.kind) {
        case ParagraphKind::Number: sawNumberPara = true; break;
        case ParagraphKind::Arabic: sawArabicPara = true; break;
        case ParagraphKind::ArabicWrap: break;
        case ParagraphKind::Translit: sawTranslitPara = true; break;
        case ParagraphKind::Translation: sawTranslationPara = true; break;
        case ParagraphKind::Footnote: break;
        }
    }
    CHECK(doc.paragraphs.front().start == 0);
    CHECK(doc.paragraphs.back().end
          == static_cast<int>(doc.text.size()));
    CHECK(sawNumberPara && sawArabicPara && sawTranslitPara
          && sawTranslationPara);
    CHECK(!doc.paragraphs.front().lastInAyah);
    CHECK(doc.paragraphs.back().lastInAyah);

    bool sawNumber = false, sawArabic = false, sawTranslitGray = false,
         sawTranslitNormal = false, sawTranslation = false,
         sawFootnote = false;
    for (const FormatRun &run : doc.runs) {
        CHECK(run.end > run.start);
        switch (run.kind) {
        case RunKind::Number: sawNumber = true; break;
        case RunKind::Arabic: sawArabic = true; break;
        case RunKind::TranslitGray: sawTranslitGray = true; break;
        case RunKind::TranslitNormal: sawTranslitNormal = true; break;
        case RunKind::Translation: sawTranslation = true; break;
        case RunKind::Footnote: sawFootnote = true; break;
        }
    }
    CHECK(sawNumber && sawArabic && sawTranslitGray && !sawTranslitNormal
          && sawTranslation && !sawFootnote);

    const AyahRange *firstRange = doc.rangeForAyah(1);
    CHECK(firstRange != nullptr);
    if (firstRange) {
        CHECK(firstRange->start == 0);
        CHECK(firstRange->end > firstRange->start);
        CHECK(doc.ayahAtPosition(firstRange->start) == 1);
        CHECK(doc.ayahAtPosition(firstRange->end - 1) == 1);
        if (doc.ayahs.size() > 1) {
            CHECK(firstRange->end == doc.ayahs[1].start);
            CHECK(doc.ayahAtPosition(firstRange->end) == 2);
        }
    }
    CHECK(doc.rangeForAyah(99) == nullptr);
    CHECK(doc.ayahAtPosition(1000000) == 7);

    // Arabic-only layer combination.
    RenderOptions arabicOnly = options;
    arabicOnly.showTranslation = false;
    arabicOnly.showTranslit = false;
    const RenderDocument arabicDoc = buildRenderDocument(sura, arabicOnly);
    CHECK(arabicDoc.text.find(wide(sura.ayahs[0].kuliev))
          == std::wstring::npos);
    CHECK(arabicDoc.text.find(wide(sura.ayahs[0].translit))
          == std::wstring::npos);
    CHECK(arabicDoc.text.find(wide(sura.ayahs[0].arabic))
          != std::wstring::npos);
    for (const FormatRun &run : arabicDoc.runs) {
        CHECK(run.kind == RunKind::Number || run.kind == RunKind::Arabic);
    }

    // Translation-only layer combination.
    RenderOptions translationOnly = options;
    translationOnly.showArabic = false;
    translationOnly.showTranslit = false;
    const RenderDocument transDoc = buildRenderDocument(sura, translationOnly);
    CHECK(transDoc.text.find(wide(sura.ayahs[0].arabic))
          == std::wstring::npos);
    CHECK(transDoc.text.find(wide(sura.ayahs[0].translit))
          == std::wstring::npos);
    CHECK(transDoc.text.find(wide(sura.ayahs[0].kuliev))
          != std::wstring::npos);
    bool transHasArabicRun = false;
    for (const FormatRun &run : transDoc.runs) {
        if (run.kind == RunKind::Arabic) transHasArabicRun = true;
    }
    CHECK(!transHasArabicRun);

    // Transliteration + translation (transliteration is primary, not gray).
    RenderOptions translit = options;
    translit.showArabic = false;
    const RenderDocument translitDoc = buildRenderDocument(sura, translit);
    bool normalRun = false, grayRun = false;
    for (const FormatRun &run : translitDoc.runs) {
        if (run.kind == RunKind::TranslitNormal) normalRun = true;
        if (run.kind == RunKind::TranslitGray) grayRun = true;
    }
    CHECK(normalRun && !grayRun);
    CHECK(translitDoc.text.find(wide(sura.ayahs[0].arabic))
          == std::wstring::npos);
    CHECK(translitDoc.text.find(wide(sura.ayahs[0].kuliev))
          != std::wstring::npos);

    // Transliteration-only layer combination.
    RenderOptions translitOnly = options;
    translitOnly.showArabic = false;
    translitOnly.showTranslation = false;
    const RenderDocument translitOnlyDoc =
        buildRenderDocument(sura, translitOnly);
    CHECK(translitOnlyDoc.text.find(wide(sura.ayahs[0].arabic))
          == std::wstring::npos);
    CHECK(translitOnlyDoc.text.find(wide(sura.ayahs[0].kuliev))
          == std::wstring::npos);
    CHECK(translitOnlyDoc.text.find(wide(sura.ayahs[0].translit))
          != std::wstring::npos);
    for (const FormatRun &run : translitOnlyDoc.runs) {
        CHECK(run.kind == RunKind::Number
              || run.kind == RunKind::TranslitNormal);
    }

    // All independent layers can be enabled together.
    RenderOptions allLayers = options;
    allLayers.showArabic = true;
    allLayers.showTranslation = true;
    allLayers.showTranslit = true;
    const RenderDocument allDoc = buildRenderDocument(sura, allLayers);
    CHECK(allDoc.text.find(wide(sura.ayahs[0].arabic)) != std::wstring::npos);
    CHECK(allDoc.text.find(wide(sura.ayahs[0].translit))
          != std::wstring::npos);
    CHECK(allDoc.text.find(wide(sura.ayahs[0].kuliev))
          != std::wstring::npos);

    // Saadi with and without footnotes.
    RenderOptions saadiOn = options;
    saadiOn.translationKey = "saadi";
    saadiOn.footnotes = true;
    const RenderDocument saadiOnDoc = buildRenderDocument(sura, saadiOn);
    CHECK(saadiOnDoc.text.find(L"[1]") != std::wstring::npos);
    bool saadiFootnoteRun = false;
    for (const FormatRun &run : saadiOnDoc.runs) {
        if (run.kind == RunKind::Footnote) saadiFootnoteRun = true;
    }
    CHECK(saadiFootnoteRun);
    CHECK(saadiOnDoc.text.find(L"[1]") != std::wstring::npos);

    std::wstring hintText;
    for (const SaadiPart &part : sura.ayahs[0].saadi) {
        if (part.hint) {
            hintText = wide(part.text);
            break;
        }
    }
    CHECK(!hintText.empty());
    if (hintText.size() > 24) hintText.resize(24);
    CHECK(saadiOnDoc.text.find(hintText) != std::wstring::npos);

    RenderOptions saadiOff = saadiOn;
    saadiOff.footnotes = false;
    const RenderDocument saadiOffDoc = buildRenderDocument(sura, saadiOff);
    bool offFootnoteRun = false;
    for (const FormatRun &run : saadiOffDoc.runs) {
        if (run.kind == RunKind::Footnote) offFootnoteRun = true;
    }
    CHECK(!offFootnoteRun);
    CHECK(saadiOffDoc.text.find(L"[1]") == std::wstring::npos);
    CHECK(saadiOffDoc.text.find(hintText) == std::wstring::npos);

    // Ibn Kasir paragraphs become separate RichEdit paragraphs.
    Sura sura2;
    CHECK(quran.loadSura(2, sura2));
    RenderOptions ibn = options;
    ibn.translationKey = "ibn";
    ibn.showArabic = false;
    ibn.showTranslation = true;
    ibn.showTranslit = false;
    const RenderDocument ibnDoc = buildRenderDocument(sura2, ibn);
    CHECK(ibnDoc.text.find(L'\n') == std::wstring::npos);
    CHECK(ibnDoc.text.find(L'\r') != std::wstring::npos);

    // Sanitizer must remove unsupported Tahoma Quranic signs from rendered text.
    Sura sura2Check;
    CHECK(quran.loadSura(27, sura2Check));
    RenderOptions both = options;
    both.showArabic = true;
    both.showTranslation = true;
    both.showTranslit = true;
    both.translationKey = "ibn";
    const RenderDocument fullDoc = buildRenderDocument(sura2Check, both);
    for (wchar_t ch : fullDoc.text) {
        CHECK(ch != 0xFD3E && ch != 0xFD3F && ch != 0xFDFA);
        CHECK(!(ch >= 0x06D6 && ch <= 0x06ED));
    }
    CHECK(fullDoc.text.find(L"\u043C\u0438\u0440 \u0435\u043C\u0443 \u0438 "
                            L"\u0431\u043B\u0430\u0433\u043E\u0441\u043B"
                            L"\u043E\u0432\u0435\u043D\u0438\u0435 \u0410"
                            L"\u043B\u043B\u0430\u0445\u0430")
              != std::wstring::npos);

    // Transliteration-only document has no Arabic-script characters at all.
    RenderOptions onlyTranslit = options;
    onlyTranslit.showArabic = false;
    onlyTranslit.showTranslation = false;
    onlyTranslit.showTranslit = true;
    const RenderDocument onlyTranslitDoc =
        buildRenderDocument(sura2, onlyTranslit);
    for (wchar_t ch : onlyTranslitDoc.text) {
        CHECK(!(ch >= 0x0600 && ch <= 0x06FF));
        CHECK(!(ch >= 0xFB50 && ch <= 0xFDFF));
        CHECK(!(ch >= 0xFE70 && ch <= 0xFEFF));
    }
    CHECK(onlyTranslitDoc.text.find(L"\u0635\u0644\u0649")
          == std::wstring::npos);
    CHECK(onlyTranslitDoc.text.find(L"\u0642\u0644\u0649")
          == std::wstring::npos);

    // Query matching helper.
    const std::vector<std::wstring> query = {L"аллах"};
    const auto ranges = findQueryRangesWide(
        doc.text, firstRange ? firstRange->start : 0,
        firstRange ? firstRange->end : 0, query);
    CHECK(!ranges.empty());
    for (const auto &range : ranges) {
        if (firstRange) {
            CHECK(range.first >= firstRange->start);
            CHECK(range.second <= firstRange->end);
            CHECK(range.second > range.first);
        }
    }
    const auto noRanges = findQueryRangesWide(doc.text, 0, 0, query);
    CHECK(noRanges.empty());
    const std::vector<std::wstring> longWord = {L"несуществующееслово"};
    CHECK(findQueryRangesWide(doc.text, firstRange ? firstRange->start : 0,
                              firstRange ? firstRange->end : 0, longWord)
              .empty());

    // Arbitrary translation keys from metadata render data-driven layers.
    Sura extraSura = sura;
    if (!extraSura.ayahs.empty()) {
        extraSura.ayahs[0].translations["extra-test"] =
            "Extra translation text";
    }
    RenderOptions extraOptions = options;
    extraOptions.translationKey = "extra-test";
    extraOptions.showArabic = false;
    extraOptions.showTranslit = false;
    extraOptions.showTranslation = true;
    const RenderDocument extraDoc =
        buildRenderDocument(extraSura, extraOptions);
    CHECK(extraDoc.text.find(L"Extra translation text")
          != std::wstring::npos);

    // Incremental chunk documents concatenate to the same document as one
    // built from the whole sura.
    Sura part0, part1;
    CHECK(quran.loadSuraChunk(2, 0, true, true, true, "kuliev", part0));
    CHECK(quran.loadSuraChunk(2, 1, true, true, true, "kuliev", part1));
    RenderOptions chunkOptions = options;
    chunkOptions.wrapWidth = 0;
    RenderDocument combined = buildRenderDocument(part0, chunkOptions);
    const RenderDocument second = buildRenderDocument(part1, chunkOptions);
    appendRenderDocument(combined, second);
    Sura merged = part0;
    merged.ayahs.insert(merged.ayahs.end(), part1.ayahs.begin(),
                        part1.ayahs.end());
    const RenderDocument whole = buildRenderDocument(merged, chunkOptions);
    CHECK(combined.text == whole.text);
    CHECK(combined.ayahs.size() == whole.ayahs.size());
    CHECK(combined.paragraphs.size() == whole.paragraphs.size());
    for (size_t i = 0;
         i < combined.ayahs.size() && i < whole.ayahs.size(); ++i) {
        CHECK(combined.ayahs[i].number == whole.ayahs[i].number);
        CHECK(combined.ayahs[i].start == whole.ayahs[i].start);
        CHECK(combined.ayahs[i].end == whole.ayahs[i].end);
    }
    CHECK(combined.rangeForAyah(21) != nullptr);
    CHECK(combined.rangeForAyah(20) != nullptr);
    CHECK(combined.rangeForAyah(41) == nullptr);
    CHECK(combined.ayahAtPosition(0) == 1);
    CHECK(combined.ayahAtPosition(combined.text.size() - 1) == 40);
}

}  // namespace

void testStrictJson() {
    std::string error;
    CHECK(Json::parse("01", &error).isNull());
    CHECK(Json::parse("1.", &error).isNull());
    CHECK(Json::parse("0x10", &error).isNull());
    CHECK(Json::parse("1e999", &error).isNull());
    CHECK(Json::parse("\"\\uD800\"", &error).isNull());
    CHECK(Json::parse("\"\\uDC00\"", &error).isNull());
    Json big = Json::parse("1e20", &error);
    CHECK(big.asInt(7) == 7);
    CHECK(big.asInt64(9) == 9);
    const std::wstring path = [] {
        wchar_t dir[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, dir);
        return std::wstring(dir, n) + L"holy-quran-strict.tmp";
    }();
    std::wstring writeError;
    CHECK(writeFileAtomicUtf8(path, "data", &writeError));
    std::string round;
    CHECK(readFileUtf8(path, round));
    CHECK(round == "data");
    DeleteFileW(path.c_str());
}

int main() {
    std::printf("The Noble Quran core tests\n");
    testStrictJson();
    testUtilAndJson();
    testSettings();

    QuranData quran;
    const bool loaded = quran.loadFromResources(GetModuleHandleW(nullptr));
    CHECK(loaded);
    if (loaded) {
        testQuranData(quran);
        testTranslationMetadata();
        testLazySuraView(quran);
        testSearch(quran);
        testSanitizer();
        testRender(quran);
    }

    std::printf("Passed: %d, failed: %d\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
