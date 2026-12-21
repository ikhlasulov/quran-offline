#pragma once

#include <random>
#include <string>

struct SearchJob;
#include <utility>
#include <vector>

#include "dialogs.h"
#include "quran.h"
#include "render.h"
#include "search.h"
#include "settings.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>

// Main window built exclusively from standard Windows controls. See
// IMPORTANT.md: no owner-drawn controls, custom colours or custom icons.
// The reading and search pages follow a sidebar + content layout: a narrow
// left column with grouped navigation/options and a wide main area.
class MainWindow {
public:
    MainWindow(HINSTANCE instance, AppSettings *settings, QuranData *quran,
               std::wstring settingsPath);
    ~MainWindow();

    static const wchar_t *className();
    static UINT showWindowMessage();
    bool create(int showCommand);
    HWND hwnd() const { return m_hwnd; }

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam,
                                       LPARAM lParam);

    bool onCreate();
    void onDestroy();
    void onSize(int width, int height);
    LRESULT handleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleNotify(LPARAM lParam);

    void createControls();
    HWND createReaderWindow(const RECT &rect, bool visible);
    void applyRenderDocument(const RenderDocument &doc,
                             const RenderOptions &options);
    void applyFonts();
    void applyTabOrder();
    void layout();
    void layoutReading(const RECT &inner);
    void layoutSearch(const RECT &inner);
    void updateReadingColumns();
    void updateSearchColumns();
    void updateTabVisibility();
    void showTab(int index, bool focusTab);
    void updateMenuChecks();
    void updateReadingCombos();
    void updateStatusBar();
    void refreshWindowTitle();
    void refreshSuraListSelection();
    void populateSuraList();
    void applySuraFilter(const std::wstring &text, bool updateEdit);
    bool isSuraVisible(int number) const;
    int suraNumberForRow(int row) const;
    void updateSuraHeader();
    void updateSuraNavButtons();
    void populateSearchCombo();

    void executeCommand(int id);
    void openSura(int number, int targetAyah,
                  const std::wstring &highlightQuery,
                  bool highlightBlock = false);
    void rerender(bool preservePosition);
    bool appendNextSuraChunk();
    void maybeLoadMoreAyahs();
    void showGotoDialog();
    void showSettingsDialog();
    void quickGoto();
    void openRandomAyah();
    void runSearchExample(const wchar_t *query);
    void doSearch();
    void cancelSearch();
    void finishSearch(SearchJob *job);
    static DWORD WINAPI searchThreadProc(LPVOID param);
    void activateSearchResult(int row);
    void updateAyahFromCaret();

    int currentAyahFromCaret() const;
    RenderOptions renderOptions() const;
    std::wstring translationTitle(const std::string &key) const;
    void saveSettings();
    void saveWindowState();

    int sx(int px) const;

    HINSTANCE m_instance = nullptr;
    AppSettings *m_settings = nullptr;
    QuranData *m_quran = nullptr;
    SearchEngine m_search;
    std::wstring m_settingsPath;

    HMENU m_menu = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_tab = nullptr;
    HWND m_pagePanel = nullptr;
    HWND m_status = nullptr;

    // Reading tab: sidebar.
    HWND m_grpSuras = nullptr;
    HWND m_ruleSuras = nullptr;
    HWND m_suraFilterEdit = nullptr;
    HWND m_suraCount = nullptr;
    HWND m_suraList = nullptr;
    HWND m_grpQuick = nullptr;
    HWND m_ruleQuick = nullptr;
    HWND m_quickSura = nullptr;
    HWND m_quickColon = nullptr;
    HWND m_quickAyah = nullptr;
    HWND m_quickGo = nullptr;

    // Reading tab: main area.
    HWND m_suraTitle = nullptr;
    HWND m_suraMeta = nullptr;
    HWND m_btnPrevSura = nullptr;
    HWND m_btnNextSura = nullptr;
    HWND m_lblTranslation = nullptr;
    HWND m_comboTranslation = nullptr;
    HWND m_lblLayers = nullptr;
    HWND m_chkArabic = nullptr;
    HWND m_chkTranslation = nullptr;
    HWND m_chkTranslit = nullptr;
    HWND m_readSeparator = nullptr;
    HWND m_reader = nullptr;

    // Search tab: sidebar.
    HWND m_grpSearchSource = nullptr;
    HWND m_ruleSearchSource = nullptr;
    HWND m_lblSearchTranslation = nullptr;
    HWND m_searchTranslation = nullptr;
    HWND m_grpSearchHow = nullptr;
    HWND m_ruleSearchHow = nullptr;
    HWND m_searchHelp = nullptr;
    HWND m_grpSearchExamples = nullptr;
    HWND m_ruleSearchExamples = nullptr;
    HWND m_exampleButtons[3] = {nullptr, nullptr, nullptr};

    // Search tab: main area.
    HWND m_lblQuery = nullptr;
    HWND m_searchEdit = nullptr;
    HWND m_searchButton = nullptr;
    HWND m_searchCount = nullptr;
    HWND m_searchList = nullptr;

    HFONT m_font = nullptr;
    HFONT m_boldFont = nullptr;
    HFONT m_titleFont = nullptr;
    std::wstring m_systemFace = L"Segoe UI";
    bool m_richEditReady = false;

    int m_dpi = 96;
    int m_tabIndex = 0;
    int m_lastWrapWidth = 0;
    int m_minTrackWidth = 720;
    int m_minTrackHeight = 560;

    Sura m_currentSura;
    bool m_viewArabic = false;
    bool m_viewTranslit = false;
    bool m_viewTranslation = false;
    std::string m_viewTranslationKey;
    int m_loadedChunks = 0;
    RenderDocument m_document;
    bool m_hasSura = false;
    int m_currentSuraNumber = 0;
    int m_currentAyah = 1;
    bool m_suppressSelection = false;
    bool m_suppressListEvents = false;
    bool m_suppressFilterEvents = false;
    int m_highlightAyah = 0;
    std::wstring m_highlightQuery;

    std::wstring m_suraFilter;
    std::vector<int> m_visibleSuras;
    std::mt19937 m_rng;

    std::wstring m_lastSearchQuery;
    std::string m_lastSearchQueryUtf8;
    std::vector<SearchResult> m_searchResults;
    std::wstring m_searchDispText[4];
    SearchJob *m_searchJob = nullptr;
    HANDLE m_searchThread = nullptr;
    bool m_hasVirtualSearchList = false;
};
