#pragma once
#include "View/Button.h"
#include "View/ScrollArea.h"
#include "Core/Window.h"
#include "Core/Timer.h"
#include "View/EditText.h"
#include "View/TextArea.h"
#include "SnipView.h"
#include "Desktop.h"
#include "Ocr.h"
#include "TreePanel.h"
#include "Recording.h"
#include "Qr.h"
#include <future>
#include <functional>

namespace tools {
enum class Action { page, add, edit, mark, remove, select, clear, refresh, capture, copy, note,
                    rgb, favorite, quit, all, open, completed, hide, togglePin, minimize, maximize,
                    chooseFile, chooseWindow, group, probe, generateQr, saveQr, copyQr, copyText,
                    stopRecord, closePreview, openInspector, openMovie, viewControls };
class IconAtlas : public GuiObject {
    gc::GcMap<int, Image> images{this};
public:
    Ref<Canvas> canvas{this};
    Ref<Image> get(int glyph, int tone);
};
class NoteView final : public LayoutLinear {
    Ref<IconAtlas> icons{this};
    void togglePin();
public:
    HWND hwnd{};
    Notes* owner{};
    Item item;
    Ref<TextArea> editor{this};
    void saveNote(bool open);
    void react() override;
    static LRESULT CALLBACK hook(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
};
class Hub final : public LayoutLinear {
    HWND hwnd{};
    Store db;
    Notes notes;
    std::map<HWND,std::pair<DWORD,bool>> pins;
    Ref<EditText> field{this};
    Ref<IconAtlas> icons{this};
    Ref<ScrollArea> list{this};
    Ref<LayoutLinear> content{this};
    Ref<Timer> timer{this};
    Page page = Page::todo;
    Action filter = Action::all;
    std::vector<Item> items, apps, shown;
    std::future<Recognition> ocr;
    std::future<std::vector<Item>> indexing;
    struct FilePage {
        Ref<TreePanel> tree;
        std::filesystem::path path;
        std::future<Inspection> parsing;
        FileView view;
        FilePage(GuiObject* owner, FileView view) : tree(owner,gc::make<TreePanel>()),view(view) {}
    } dependencies{this,FileView::dependencies}, structure{this,FileView::structure},
      resources{this,FileView::resources}, locks{this,FileView::locks};
    struct WindowPage {
        Ref<TreePanel> tree;
        Item target;
        std::optional<POINT> point;
        std::string query;
        explicit WindowPage(GuiObject* owner) : tree(owner,gc::make<TreePanel>()) {}
    } handles{this}, probe{this}, automation{this};
    FilePage* currentFile();
    WindowPage* currentWindow();
    std::future<Inspection> readingControls;
    std::future<RECT> probeBounds;
    POINT probeCursor{};
    bool samplePending=false;
    void sampleProbe();
    Ref<TreePanel> monitors{this,gc::make<TreePanel>()}, errors{this,gc::make<TreePanel>()};
    bool developer = false, probing = false;
    HWND outline{}, previewWindow{}, recordWindow{}, inspectorWindow{};
    std::string errorQuery, qrText, qrMessage, movieMessage;
    snip::Pixels qrImage;
    Ref<Image> qrBitmap{this};
    std::future<std::string> scanning;
    Recording movie;
    void startRegion(RECT area);
    void endRegion();
    Ref<Button> probeButton{this};
    void updateProbe(POINT client, bool finish);
    void cancelProbe();
    void openInspector();
    Ref<View> inspected{this};
    Ref<Closure<void(View*)>> pickView{this};
    bool pickingView = false, pickedDown = false;
    void draw_children(Canvas* canvas) override;
    Recognition recognition;
    int64_t editing = 0;
    int cursorRow = 0, clipRetries = 0;
    bool capturing = false, listening = false, tray = false;
    std::string hoverTip;
    int64_t tipAt = 0;
    void notify(const std::string& text, int durationMs = 2500);
    void switchPage(Page next);
    void load();
    void search();
    void setField(const std::string& text);
    void action(Action a, int i = 0);
    void capture();
    void tick();
    void pin(HWND window, DWORD pid);
    void trayMenu();
    void addTray();
    void record(bool enable);
    void finish();
    void sidebar(LayoutLinear* nav);
    void windowBar(LayoutLinear* body);
    void inputBar(LayoutLinear* body, int glyph, const std::string& caption, Action action,
                  int width, bool visible, const std::string& tip = {});
    void todoPage(LayoutLinear* body);
    void notesPage(LayoutLinear* body);
    void ocrPage(LayoutLinear* body);
    void colorPage(LayoutLinear* body);
    void historyPage(LayoutLinear* body);
    void pinPage(LayoutLinear* body);
    void launchPage(LayoutLinear* body);
    void filePage(LayoutLinear* body, FilePage& state, const char* title, int glyph);
    void handlesPage(LayoutLinear* body);
    void diagnosticsPage(LayoutLinear* body);
    void qrPage(LayoutLinear* body);
    void mediaPage(LayoutLinear* body);
    void treeResults(LayoutLinear* body, TreePanel* tree);
    TreePanel* activeTree();
    void readFile(const std::filesystem::path& path);
    void listResults(LayoutLinear* body, const std::string& emptyMessage, int emptyGlyph,
                     bool hasResults, bool cursorNavigation,
                     const std::function<void(LayoutLinear*)>& renderRows);
    void todoRow(LayoutLinear* row, int index);
    void notesRow(LayoutLinear* row, int index);
    void colorRow(LayoutLinear* row, int index);
    void historyRow(LayoutLinear* row, int index);
    void pinRow(LayoutLinear* row, int index);
    void launchRow(LayoutLinear* row, int index);
    void moveCursor(int index, bool reveal);
    Button* button(Node* parent, int icon, const std::string& caption, Action a, int index = 0,
                   bool primary = false, const std::string& tip = {});
    static LRESULT CALLBACK hook(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
public:
    bool setup(const wchar_t* database);
    void attachDesktop();
    void key(Event* e);
    void react() override;
};
}
