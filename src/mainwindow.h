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
// The reading tab follows a classic Windows Help layout: a navigation sidebar
// on the left (suras) and the document on the right; the search tab is a
// full-width query/scope/results page with a standard SysLink empty state.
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
    enum class SearchState { Idle, Running, Found, Empty };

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
    void updateSearchVisibility();
    void setSearchState(SearchState state);
    void showTab(int index, bool focusTab);
    void updateMenuChecks();
    void updateMenuState();
    void updateReadingCombos();
    void retranslateUi();
    void updateMenuTexts();
    void updateColumnTitles();
    std::vector<std::string> uiTranslationKeys() const;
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
    HWND m_tabBack = nullptr;
    HWND m_status = nullptr;

    // Reading tab: sidebar.
    HWND m_suraHeading = nullptr;
    HWND m_filterLabel = nullptr;
    HWND m_suraFilterEdit = nullptr;
    HWND m_suraCount = nullptr;
    HWND m_suraList = nullptr;

    // Reading tab: main area.
    HWND m_suraTitle = nullptr;
    HWND m_suraMeta = nullptr;
    HWND m_btnPrevSura = nullptr;
    HWND m_btnNextSura = nullptr;
    HWND m_lblTranslation = nullptr;
    HWND m_comboTranslation = nullptr;
    HWND m_reader = nullptr;

    // Search tab: one full-width column.
    HWND m_lblQuery = nullptr;
    HWND m_searchEdit = nullptr;
    HWND m_searchButton = nullptr;
    HWND m_searchScopeLabel = nullptr;
    HWND m_searchTranslation = nullptr;
    HWND m_searchHint = nullptr;
    HWND m_searchEmpty = nullptr;
    HWND m_searchExamplesLink = nullptr;
    HWND m_searchList = nullptr;

    HFONT m_font = nullptr;
    HFONT m_boldFont = nullptr;
    std::wstring m_systemFace = L"Segoe UI";
    bool m_richEditReady = false;

    int m_dpi = 96;
    int m_tabIndex = 0;
    int m_lastWrapWidth = 0;
    int m_minTrackWidth = 720;
    int m_minTrackHeight = 500;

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

    SearchState m_searchState = SearchState::Idle;
    std::wstring m_lastSearchQuery;
    std::string m_lastSearchQueryUtf8;
    std::vector<SearchResult> m_searchResults;
    std::wstring m_searchDispText[4];
    SearchJob *m_searchJob = nullptr;
    HANDLE m_searchThread = nullptr;
    bool m_hasVirtualSearchList = false;
};
