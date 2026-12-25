#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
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
#include "SystemTools.h"
#include "StaticServer.h"
#include "Heju.h"
#include "Markdown.h"
#include "ImageMetadata.h"
#include "Communication.h"
#include "Ssh.h"
#include "View/Select.h"
#include <future>
#include <functional>

namespace tools {
enum class Action { page, add, edit, mark, remove, select, clear, refresh, capture, copy, note,
                    rgb, favorite, quit, all, open, completed, hide, togglePin, minimize, maximize,
                    chooseFile, chooseWindow, group, probe, generateQr, saveQr, copyQr, copyText,
                    stopRecord, closePreview, openInspector, openMovie, viewControls,
                    chooseDirectory, startServer, restartServer, stopServer, openServer, copyServer,
                    newMd, openMd, saveMd, saveMdAs,
                      openImage, editMetadata, selectTag, cancelMetadata, saveImage, saveImageAs,
                      communicationMode, communicationTransport, communicationOpen, communicationClose,
                      communicationSend, communicationStart, communicationStop, communicationClear,
                      sshConnect, sshDisconnect, sshSave, sshSelect, sshCommand, sshRefresh,
                      sshUpload, sshDownload, sshOpenDirectory, sshRemove };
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
    std::map<int64_t,std::unique_ptr<StaticServer>> servers;
    std::filesystem::path serverDirectory;
    Ref<EditText> serverPort{this};
    void serverPage(LayoutLinear* body);
    void serverAction(Action a, int index);
    void droppedPath(const std::filesystem::path& path);
    Ref<TextArea> mdEditor{this};
    Ref<MarkdownPreview> mdPreview{this};
    std::filesystem::path mdPath;
    bool mdDirty=false, mdBom=false;
    void markdownPage(LayoutLinear* body);
    bool confirmMarkdown();
    bool markdownFile(Action command,std::filesystem::path path={});
    ImageMetadata photo;
    Ref<TreePanel> photoTree{this,gc::make<TreePanel>()};
    Ref<Image> photoPreview{this};
    Ref<TextArea> tagEditor{this,gc::make<TextArea>()};
    std::vector<std::string> tagValues;
    int selectedTag=-1;
    std::future<ImageMetadata> photoJob;
    bool savingPhoto=false;
    void metadataPage(LayoutLinear* body);
    bool confirmMetadata();
    void imageAction(Action command,int index=0,std::filesystem::path path={});
    void finishImage();
    CommMode communicationModeValue = CommMode::modbusHelper;
    int communicationTransportKind = 0;
    Ref<EditText> commTarget{this}, commPort{this}, commBaud{this}, commUnit{this}, commFunction{this},
        commAddress{this}, commCount{this}, commPayload{this};
    std::vector<CommRecord> commLog;
    CommTransport commTransport;
    ModbusSimulator modbusSimulator;
    bool commNetworkUdp = false;
    uint16_t commTransaction = 1;
    void communicationPage(LayoutLinear* body);
    void communicationAction(Action command, int index=0);
    void appendComm(std::string direction, std::string text, std::string detail={});
    struct SshEntry { Item item; SshProfile profile; };
    struct SshJob {
        std::vector<SshFile> files;
        std::string error;
        std::string output;
        bool ok = false;
    };
    std::vector<SshEntry> sshEntries;
    std::vector<SshFile> sshFiles;
    SshProfile sshDraft;
    int64_t sshSelected = 0;
    std::string sshRemotePath = "/";
    std::string sshTerminalText;
    std::string sshStatus;
    Ref<EditText> sshName{this}, sshHost{this}, sshPort{this}, sshUser{this}, sshPassword{this};
    Ref<EditText> sshJumpHost{this}, sshJumpPort{this}, sshJumpUser{this}, sshJumpPassword{this};
    Ref<EditText> sshPath{this}, sshCommand{this};
    Ref<TextArea> sshTerminal{this};
    SshSession sshSession;
    std::future<SshJob> sshJob;
    void sshPage(LayoutLinear* body);
    void sshAction(Action command, int index=0);
    void loadSshEntries();
    void updateSshDraft();
    bool saveSshEntry();
    void finishSshJob();
    void appendSshOutput(const std::string& text);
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
      resources{this,FileView::resources}, locks{this,FileView::locks}, portable{this,FileView::portable};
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
    std::map<Page,std::future<Inspection>> systemReading;
    TreePanel* systemTree(Page target);
    Ref<TreePanel> processTree{this,gc::make<TreePanel>()};
    std::future<RECT> probeBounds;
    POINT probeCursor{};
    bool samplePending=false;
    void sampleProbe();
    Ref<TreePanel> monitors{this,gc::make<TreePanel>()}, errors{this,gc::make<TreePanel>()};
    Ref<TreePanel> processes{this,gc::make<TreePanel>()}, kernelHandles{this,gc::make<TreePanel>()}, ports{this,gc::make<TreePanel>()};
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
    std::future<HejuBalance> balanceQuery;
    HejuBalance balance;
    HejuPoll balancePoll;
    bool balancePopup=false;
    void refreshBalance(bool popup);
    void updateTray(bool popup=false,bool add=false);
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
    void systemPage(LayoutLinear* body, TreePanel* tree, const char* title, int glyph);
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
