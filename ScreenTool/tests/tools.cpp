#include "Desktop.h"
#include "StaticServer.h"
#include "Heju.h"
#include "ImageMetadata.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <winhttp.h>
#include <roapi.h>
#include "Inspect.h"
#include "SystemTools.h"
#include "Qr.h"
#include "Recording.h"
#include "Communication.h"
#include "Ssh.h"
#include <dwmapi.h>
#include "Ocr.h"
#include "Core/App.h"
#include "Core/Window.h"
#include "View/Button.h"
#include "View/TextArea.h"
#include "View/ImageView.h"
#include <future>
#include <fstream>
#include <format>
#include <iostream>

using namespace tools;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

extern "C" __declspec(dllexport) int ScreenToolTestExport() { return 1; }

static void storage() {
    Store db;
    CHECK(db.open(L":memory:"));
    auto id = db.add(Page::todo, "事项 ' 一");
    CHECK(id && db.update({id,"事项 ' 二",true}));
    auto tasks = db.list(Page::todo);
    CHECK(tasks.size() == 1 && tasks[0].marked && tasks[0].text == "事项 ' 二");
    CHECK(!db.recording() && db.setRecording(true) && db.recording() && db.setRecording(false));
    std::string blob("a\0b", 3);
    auto saved = db.add(Page::history, "image", CF_DIB, blob);
    CHECK(db.update({saved,"image",true}));
    for (int i = 0; i < 60; ++i) CHECK(db.add(Page::history, std::to_string(i), CF_UNICODETEXT));
    auto repeated = db.add(Page::history, "image", CF_DIB, blob);
    CHECK(db.payload(repeated) == blob && db.list(Page::history).size() == 51);
    CHECK(db.clear(Page::history) && db.list(Page::history).size() == 1);
    CHECK(db.remove(repeated) && db.list(Page::history).empty());
    CHECK(db.add(Page::server,"目录",8080));
    CHECK(db.add(Page::server,"目录",8081));
    CHECK(db.add(Page::server,"目录",8080));
    auto servers=db.list(Page::server);
    CHECK(servers.size()==2 && servers[0].format==8080 && servers[1].format==8081);
    CHECK(hexColor(0xff102abc) == "#102ABC" && rgbColor(0xff102abc) == "rgb(16, 42, 188)");
}

static void balanceTest() {
    HejuPoll poll;
    constexpr ULONGLONG start=5000000000ULL;
    CHECK(!poll.due(start));
    poll.started(start);
    CHECK(!poll.due(start+1799999) && poll.due(start+1800000));
    poll.started(start+1800000);
    poll.started(start+2000000); // Manual refresh resets the interval.
    CHECK(!poll.due(start+3600000) && poll.due(start+3800000));
    auto wake=start+9000000;
    CHECK(poll.due(wake));
    poll.started(wake);
    CHECK(!poll.due(wake) && poll.due(wake+1800000));
    poll.stop();
    CHECK(!poll.due(wake+3600000));
    CHECK(SUCCEEDED(RoInitialize(RO_INIT_SINGLETHREADED)));
    auto account=hejuBalance(R"({"success":true,"message":"","data":{"remaining":120.5,"unit":"USD"}})");
    CHECK(account.message==L"账号余额 $120.5000" && account.badge==L"120");
    CHECK(hejuBalance(R"({"success":true,"data":{"total_available":3750000,"unlimited_quota":true}})").badge.empty());
    CHECK(hejuBalance(R"({"success":true,"data":{"remaining":0,"unit":"CNY"}})").badge.empty());
    CHECK(hejuBalance(R"({"success":false})").message.starts_with(L"查询失败"));
    CHECK(hejuBalance("invalid").message==L"余额响应格式异常" && hejuBalance("invalid").badge.empty());
    CHECK(hejuBalance(R"({"success":true,"data":{"remaining":0,"unit":"USD"}})").badge==L"0");
    CHECK(hejuBalance(R"({"success":true,"data":{"remaining":0.001,"unit":"USD"}})").badge==L"<.01");
    CHECK(hejuBalance(R"({"success":true,"data":{"remaining":0.25,"unit":"USD"}})").badge==L".25");
    CHECK(hejuBalance(R"({"success":true,"data":{"remaining":1200,"unit":"USD"}})").badge==L"1.2k");
    RoUninitialize();
    for (int side:{16,20,24,32,48}) for (auto badge:{L"7.5",L"0",L"1.2k",L"120",L"!",L"<.01"}) {
        auto icon=hejuIcon(badge,side);
        ICONINFO ii{};
        CHECK(icon && GetIconInfo(icon,&ii));
        BITMAP bitmap{};
        CHECK(GetObjectW(ii.hbmColor,sizeof(bitmap),&bitmap));
        CHECK(bitmap.bmWidth==side && bitmap.bmHeight==side && bitmap.bmBitsPixel==32);
        std::vector<DWORD> pixels(side*side);
        CHECK(GetBitmapBits(ii.hbmColor,side*side*4,pixels.data())==side*side*4);
        CHECK(std::all_of(pixels.begin(),pixels.end(),[](DWORD p){return (p>>24)==255;}));
        CHECK(std::count_if(pixels.begin(),pixels.end(),[](DWORD p){return (p>>16&255)>200;})>=side/2);
        DeleteObject(ii.hbmColor); DeleteObject(ii.hbmMask); DestroyIcon(icon);
    }
}

static void communicationTest() {
    std::string error;
    auto bytes=parseHex("01 03 00 00 00 01",error);
    CHECK(error.empty() && bytes.size()==6 && hexBytes(bytes)=="01 03 00 00 00 01");
    CHECK(parseHex("0",error).empty() && !error.empty());
    CHECK(modbusCrc(bytes)==0x0A84);
    auto rtu=modbusRequest(false,1,1,3,0,2);
    CHECK(rtu.size()==8 && rtu[6]==0xC4 && rtu[7]==0x0B);
    auto tcp=modbusRequest(true,7,1,3,0,2);
    CHECK(tcp.size()==12 && tcp[0]==0 && tcp[1]==7 && tcp[4]==0 && tcp[5]==6);
    CHECK(describeModbus(tcp,true).find("功能码 3")!=std::string::npos);
    ModbusSimulator simulator;
    int port=24000+GetCurrentProcessId()%10000;
    std::string start;
    for (int i=0;i<20;++i) {
        start=simulator.start(port+i,1);
        if (start.empty()) { port+=i; break; }
    }
    CHECK(start.empty());
    CommTransport client;
    CHECK(client.openNetwork("127.0.0.1",port,false).empty());
    auto response=client.exchange(modbusRequest(true,1,1,3,0,2),1000);
    CHECK(response.ok && response.data.size()==13 && response.data[7]==3 && response.data[8]==4);
    client.close(); simulator.stop();
}

static void sshTest() {
    SshProfile source{"生产服务器","10.0.0.8","deploy",2222,"bastion.example","jump",2200,"/srv/app"};
    SshProfile parsed;
    CHECK(parseSshProfile(serializeSshProfile(source),parsed));
    CHECK(parsed.name==source.name && parsed.host==source.host && parsed.user==source.user && parsed.port==2222 &&
          parsed.jumpHost==source.jumpHost && parsed.jumpUser==source.jumpUser && parsed.jumpPort==2200 && parsed.remotePath==source.remotePath);
    CHECK(!parseSshProfile("invalid",parsed));
}

static void metadataTest() {
    namespace fs=std::filesystem;
    using Microsoft::WRL::ComPtr;
    CHECK(SUCCEEDED(CoInitialize(nullptr)));
    struct Com {~Com(){CoUninitialize();}} com;
    auto dir=fs::temp_directory_path()/std::format(L"ScreenTool-Meta-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(fs::create_directory(dir));
    struct Cleanup {fs::path dir; ~Cleanup(){std::error_code ec; fs::remove_all(dir,ec);}} cleanup{dir};
    auto png=dir/L"原图.png", jpg=dir/L"照片.jpg";
    snip::Pixels source{2,2,{0x80123456,0xff987654,0xff112233,0xffabcdef}};
    CHECK(source.save(png.c_str()));
    ComPtr<IWICImagingFactory> factory;
    CHECK(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))));
    {
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        CHECK(SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(jpg.c_str(),GENERIC_WRITE)));
        CHECK(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&encoder)));
        CHECK(SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)));
        CHECK(SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr)) && SUCCEEDED(frame->Initialize(nullptr)));
        auto fmt=GUID_WICPixelFormat24bppBGR;
        CHECK(SUCCEEDED(frame->SetSize(2,2)) && SUCCEEDED(frame->SetPixelFormat(&fmt)));
        CHECK(SUCCEEDED(frame->WritePixels(2,6,12,reinterpret_cast<BYTE*>(source.data.data()))));
        CHECK(SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()));
    }
    auto pixels=[&](const fs::path& file){
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        CHECK(SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder)));
        CHECK(SUCCEEDED(decoder->GetFrame(0,&frame)));
        std::vector<BYTE> bytes(16);
        CHECK(SUCCEEDED(frame->CopyPixels(nullptr,8,16,bytes.data())));
        return bytes;
    };
    for (auto path:{png,jpg}) {
        auto image=readMetadata(path);
        CHECK(image.properties.error.empty() && image.width==2 && image.height==2 && image.fields.size()>=6);
        if (path==png) CHECK(image.preview.rgba.size()==16 && image.preview.rgba[3]==128);
        auto copy=dir/(L"另存为"+path.extension().wstring());
        std::vector<std::string> edits(image.fields.size());
        edits[0]="日落 Ink"; edits[1]="作者; Ink"; edits[2]="描述";
        edits[3]="中文; Test"; edits[4]="版权"; edits[5]="备注";
        auto error=writeMetadata(image,edits,copy);
        if (!error.empty()) throw std::runtime_error(image.format+": "+error);
        CHECK(pixels(copy)==pixels(path));
        CHECK(readMetadata(path).fields[0].text.empty());
        auto edited=readMetadata(copy);
        CHECK(edited.fields[0].text==edits[0] && edited.fields[3].text==edits[3]);
        edits[0].clear();
        error=writeMetadata(edited,edits,copy);
        if (!error.empty()) throw std::runtime_error(image.format+" clear: "+error);
        auto cleared=readMetadata(copy);
        CHECK(cleared.fields[0].text.empty() && cleared.fields[5].text==edits[5]);
        CHECK(pixels(copy)==pixels(path));
        fs::last_write_time(copy,cleared.modified+std::chrono::seconds(2));
        CHECK(!writeMetadata(cleared,edits,copy).empty());
    }
}

static void staticFiles() {
    namespace fs=std::filesystem;
    CHECK(parsePort("1")==1 && parsePort("65535")==65535);
    for (auto s:{"","0","-1","65536","123x","999999999999"}) CHECK(!parsePort(s));
    auto dir=fs::temp_directory_path()/std::format(L"ScreenTool-静态-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(fs::create_directory(dir));
    struct Cleanup { fs::path dir; ~Cleanup(){std::error_code ec; fs::remove_all(dir,ec);} } cleanup{dir};
    std::ofstream(dir/L"文件 &.txt")<<"test-content";
    std::ofstream(dir/L".hidden")<<"private";
    StaticServer server,other;
    CHECK(!server.start(dir/L"missing",8080).empty());
    int port=20000+GetCurrentProcessId()%20000;
    for (int i=0;i<32 && !server.running();++i) {
        if (server.start(dir,port).empty()) break;
        ++port;
    }
    CHECK(server.running() && !other.start(dir,port).empty());
    auto snapshot=inspectPorts();
    bool wildcard=false;
    wchar_t image[32768]{};
    CHECK(GetModuleFileNameW(nullptr,image,std::size(image)));
    auto exe=utf8(fs::path(image).filename().wstring());
    for (const auto& group:snapshot.root.children) {
        for (const auto& row:group.children) {
            auto name=std::find_if(row.children.begin(),row.children.end(),[](auto& node){return node.label=="进程";});
            CHECK(name!=row.children.end() && !name->value.empty() && name->detail==name->value);
            CHECK(row.label.starts_with(name->value+"   PID "+row.value+"   "));
            if (group.label.starts_with("TCP IPv4") && row.value==std::to_string(GetCurrentProcessId()) &&
                row.label.find(std::format(" 0.0.0.0:{} ",port))!=row.label.npos) {
                CHECK(name->value==exe);
                wildcard=true;
            }
        }
    }
    CHECK(wildcard);
    struct Handle { HINTERNET h; ~Handle(){if(h) WinHttpCloseHandle(h);} };
    Handle session{WinHttpOpen(L"ScreenToolTest",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0)};
    CHECK(session.h && WinHttpSetTimeouts(session.h,2000,2000,2000,2000));
    auto request=[&](const wchar_t* url,DWORD expected,const wchar_t* method=L"GET",const wchar_t* address=L"127.0.0.1") {
        Handle connection{WinHttpConnect(session.h,address,INTERNET_PORT(port),0)};
        CHECK(connection.h);
        Handle req{WinHttpOpenRequest(connection.h,method,url,nullptr,nullptr,nullptr,0)};
        CHECK(req.h && WinHttpSendRequest(req.h,nullptr,0,nullptr,0,0,0) && WinHttpReceiveResponse(req.h,nullptr));
        DWORD status{},size=sizeof(status);
        CHECK(WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr));
        if (status!=expected) throw std::runtime_error(std::format("{}: HTTP {}, expected {}",utf8(url),status,expected));
        std::string result;
        for (;;) {
            char block[1024]; DWORD n{};
            CHECK(WinHttpReadData(req.h,block,sizeof(block),&n));
            if (!n) return result;
            result.append(block,n);
        }
    };
    auto html=request(L"/",200);
    CHECK(html.find("文件 &amp;.txt")!=html.npos && html.find(".hidden")==html.npos);
    CHECK(request(L"/%E6%96%87%E4%BB%B6%20%26.txt",200)=="test-content");
    request(L"/.hidden",403);
    request(L"/missing",404);
    request(L"/",405,L"POST");
    std::ofstream(dir/L"index.html")<<"index";
    CHECK(request(L"/",200)=="index" && request(L"/",200,L"HEAD").empty());
    auto address=serverAddress();
    std::cout<<"HTTP test address: "<<address<<':'<<port<<std::endl;
    CHECK(request(L"/",200,L"GET",wide(address).c_str())=="index");
}

static const TreeEntry& childNamed(const TreeEntry& parent, std::string_view prefix) {
    for (const auto& item : parent.children) if (item.label.starts_with(prefix)) return item;
    throw std::runtime_error("Missing PE node: " + std::string(prefix));
}

static void checkStructure(const std::filesystem::path& path, bool pe64) {
    auto result = inspectFile(path, FileView::structure);
    CHECK(result.error.empty());
    const auto& root = result.root;
    const auto& dos = childNamed(root, "IMAGE_DOS_HEADER");
    CHECK(childNamed(dos, "e_magic").value == "0x5A4D");
    CHECK(childNamed(dos, "e_lfanew").detail.find("@ 0x0000003C") != std::string::npos);
    CHECK(childNamed(dos, "e_res2[").children.size() == 10);
    const auto& nt = childNamed(root, pe64 ? "IMAGE_NT_HEADERS64" : "IMAGE_NT_HEADERS32");
    CHECK(childNamed(nt, "Signature").value == "0x00004550");
    const auto& coff = childNamed(nt, "FileHeader");
    const auto& optional = childNamed(nt, "OptionalHeader");
    CHECK(childNamed(optional, "Magic").value == (pe64 ? "0x020B" : "0x010B"));
    CHECK(childNamed(optional, "ImageBase").value.size() == (pe64 ? 18 : 10));
    CHECK(std::any_of(optional.children.begin(), optional.children.end(), [](auto& field) {
        return field.label == "BaseOfData";
    }) == !pe64);
    const auto& table = childNamed(optional, "DataDirectory");
    CHECK(table.children.size() == 16);
    CHECK(!childNamed(table.children[0], "IMAGE_EXPORT_DIRECTORY").children.empty());
    CHECK(!childNamed(table.children[1], "IMAGE_IMPORT_DESCRIPTOR").children.empty());
    const auto& iat = table.children[IMAGE_DIRECTORY_ENTRY_IAT];
    const auto& thunk = childNamed(iat, pe64 ? "IMAGE_THUNK_DATA64" : "IMAGE_THUNK_DATA32");
    CHECK(childNamed(thunk, "u1.Function").value.size() == (pe64 ? 18 : 10));
    if (table.children[IMAGE_DIRECTORY_ENTRY_RESOURCE].children.size() > 2) {
        auto* directory = &table.children[IMAGE_DIRECTORY_ENTRY_RESOURCE];
        for (int i = 0; i < 3; ++i) {
            const auto& header = childNamed(*directory, "IMAGE_RESOURCE_DIRECTORY");
            directory = &childNamed(header, "IMAGE_RESOURCE_DIRECTORY_ENTRY");
        }
        CHECK(childNamed(*directory, "IMAGE_RESOURCE_DATA_ENTRY").children.size() == 4);
    }
    if (childNamed(coff, "Machine").value == "0x8664")
        CHECK(childNamed(table.children[IMAGE_DIRECTORY_ENTRY_EXCEPTION], "RUNTIME_FUNCTION").children.size() == 3);
    const auto& config = table.children[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG];
    if (childNamed(config, "Size").value != "0x00000000")
        CHECK(!childNamed(config, pe64 ? "IMAGE_LOAD_CONFIG_DIRECTORY64" : "IMAGE_LOAD_CONFIG_DIRECTORY32").children.empty());
    const auto& sections = childNamed(root, "节表");
    CHECK(!sections.children.empty());
    std::ifstream src(path, std::ios::binary);
    IMAGE_DOS_HEADER d{};
    IMAGE_FILE_HEADER f{};
    CHECK(src.read(reinterpret_cast<char*>(&d), sizeof(d)));
    CHECK(src.seekg(d.e_lfanew + 4).read(reinterpret_cast<char*>(&f), sizeof(f)));
    CHECK(childNamed(coff, "NumberOfSections").value == std::format("0x{:04X}", f.NumberOfSections));
    CHECK(sections.children.size() == f.NumberOfSections);
    src.seekg(f.SizeOfOptionalHeader, std::ios::cur);
    for (auto& section : sections.children) {
        IMAGE_SECTION_HEADER s{};
        CHECK(src.read(reinterpret_cast<char*>(&s), sizeof(s)));
        CHECK(childNamed(section, "VirtualAddress").value == std::format("0x{:08X}", s.VirtualAddress));
        CHECK(childNamed(section, "PointerToRawData").value == std::format("0x{:08X}", s.PointerToRawData));
    }
}

static void extraTools() {
    std::string content="墨水 Ink 123 https://example.org/";
    auto qr=makeQr(content);
    CHECK(qr.width>200 && readQr(qr)==content);
    CHECK(makeQr("").data.empty() && makeQr(std::string(10000,'X')).data.empty());
    CHECK(readQr({}).empty());
    CHECK(inspectError("-2147024891").root.value=="0x80070005");
    CHECK(childNamed(inspectError("0x80070005").root,"Win32").value=="ERROR_ACCESS_DENIED");
    CHECK(childNamed(inspectError("5").root,"符号名").value=="ERROR_ACCESS_DENIED");
    CHECK(!inspectError("4294967296").error.empty() && !inspectError("0xbet").error.empty());
    CHECK(!inspectDisplays().root.children.empty());
    auto processes=inspectProcesses();
    CHECK(processes.error.empty() && !processes.root.children.empty());
    CHECK(std::any_of(processes.root.children.begin(),processes.root.children.end(),[](const auto& entry) {
        return entry.value == std::to_string(GetCurrentProcessId());
    }));
    auto tree=inspectProcessTree();
    CHECK(tree.error.empty() && tree.root.label.starts_with("进程树"));
    std::function<const TreeEntry*(const TreeEntry&)> findPid=[&](const TreeEntry& node)->const TreeEntry* {
        if (node.value==std::to_string(GetCurrentProcessId())) return &node;
        for (auto& child:node.children) if (auto found=findPid(child)) return found;
        return nullptr;
    };
    auto current=findPid(tree.root);
    CHECK(current && std::any_of(current->children.begin(),current->children.end(),[](const auto& item){
        return item.label=="进程详情";
    }));
    auto ports=inspectPorts();
    CHECK(ports.error.empty() && !ports.root.children.empty());
    auto handles=inspectKernelHandles();
    CHECK(handles.error.empty() || !handles.root.label.empty());
    wchar_t path[32768]{};
    CHECK(GetModuleFileNameW(nullptr,path,std::size(path)));
    auto portable=inspectPortable(path);
    CHECK(portable.error.empty() && portable.root.label.starts_with("便携化检查") &&
        portable.root.detail.find("个导入 DLL")!=portable.root.detail.npos);
    auto resources=inspectFile(path,FileView::resources);
    CHECK(resources.error.empty());
    const auto& icons=childNamed(resources.root,"ICON");
    CHECK(!icons.children.empty() && icons.children.front().thumbnail);
    CHECK(!childNamed(resources.root,"RCDATA").children.empty());
    auto locked=inspectLocks(path);
    CHECK(locked.error.empty());
    CHECK(std::any_of(locked.root.children.begin(),locked.root.children.end(),[](auto& row){return row.value==std::to_string(GetCurrentProcessId());}));
    auto w=CreateWindowExW(WS_EX_TOPMOST,L"STATIC",L"Ink UIA Fixture",WS_VISIBLE|WS_POPUP|SS_WHITERECT,50,50,340,240,nullptr,nullptr,nullptr,nullptr);
    CHECK(w);
    auto child=CreateWindowW(L"BUTTON",L"Ink Record",WS_CHILD|WS_VISIBLE,0,0,320,90,w,nullptr,nullptr,nullptr);
    auto second=CreateWindowW(L"BUTTON",L"Ink Second",WS_CHILD|WS_VISIBLE,0,110,320,90,w,nullptr,nullptr,nullptr);
    CHECK(child && second);
    UpdateWindow(w); UpdateWindow(child); DwmFlush();
    UpdateWindow(second);
    CHECK(childNamed(inspectProbe(child,GetCurrentProcessId()).root,"窗口类").value=="Button");
    auto ui=std::async(std::launch::async,[=]{
        auto pid=GetCurrentProcessId();
        POINT point{90,80};
        auto bounds=automationBounds(point);
        CHECK(PtInRect(&bounds,point) && bounds.bottom<=150);
        POINT secondPoint{90,180};
        auto secondBounds=automationBounds(secondPoint);
        CHECK(PtInRect(&secondBounds,secondPoint) && secondBounds.top>=150 && secondBounds.top!=bounds.top);
        auto picked=inspectAutomation(child,pid,point);
        CHECK(picked.error.empty() && picked.root.children.size()>=2);
        const auto& node=picked.root.children.at(1);
        CHECK(node.located && node.open && node.value=="Ink Record");
        CHECK(childNamed(node,"窗口探针").value==std::format("0x{:08X}",uintptr_t(child)));
        CHECK(childNamed(node,"属性").open);
        return inspectAutomation(w,pid);
    });
    while (ui.wait_for(std::chrono::milliseconds(2))!=std::future_status::ready) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
    }
    auto controls=ui.get();
    CHECK(controls.error.empty() && controls.root.children.size()>=2);
    CHECK(controls.root.children[1].value=="Ink Record");
    DestroyWindow(w);
}

static void recordTest(const std::filesystem::path& file) {
    auto w=CreateWindowExW(WS_EX_TOPMOST,L"STATIC",L"Test",WS_VISIBLE|WS_POPUP|SS_WHITERECT,50,50,340,240,nullptr,nullptr,nullptr,nullptr);
    CHECK(w);
    auto child=CreateWindowW(L"STATIC",L"",WS_VISIBLE|WS_CHILD|SS_BLACKRECT,0,0,340,105,w,nullptr,nullptr,nullptr);
    CHECK(child);
    UpdateWindow(w);UpdateWindow(child);DwmFlush();
    Recording rec;
    rec.start({50,50,369,259},file);
    auto start=GetTickCount64();
    while (GetTickCount64()-start<900 && !rec.ready()) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        MsgWaitForMultipleObjects(0,nullptr,FALSE,20,QS_ALLINPUT);
    }
    auto err=rec.finish();
    DestroyWindow(w);
    if (!err.empty()) throw std::runtime_error(err);
    CHECK(std::filesystem::file_size(file)>512);
}

static void inspectTools() {
    wchar_t path[32768]{};
    CHECK(GetModuleFileNameW(nullptr, path, std::size(path)) > 0);
    checkStructure(path, sizeof(void*) == 8);
    CHECK(!inspectFile(std::filesystem::path(__FILE__), FileView::structure).error.empty());
    auto file = inspectFile(path);
    CHECK(file.error.empty() && file.root.label.find("screentool_tests") != std::string::npos);
    CHECK(file.root.children.size() == 2);
    CHECK(!file.root.children.front().children.empty());
    const auto& exports = file.root.children.back().children;
    CHECK(std::any_of(exports.begin(), exports.end(), [](const auto& entry) {
        return entry.value.find("ScreenToolTestExport") != std::string::npos && entry.label.find("#1") != std::string::npos;
    }));
    CHECK(!inspectFile(std::filesystem::path(path).parent_path() / "LICENSE-pe-parse.txt").error.empty());
    CHECK(GetModuleFileNameW(GetModuleHandleW(L"user32.dll"), path, std::size(path)) > 0);
    checkStructure(path, sizeof(void*) == 8);
    wchar_t wow[MAX_PATH]{};
    if (GetSystemWow64DirectoryW(wow, MAX_PATH)) checkStructure(std::filesystem::path(wow) / L"user32.dll", false);
    auto dll = inspectFile(path);
    CHECK(dll.error.empty() && dll.root.children.size() == 2);
    const auto& names = dll.root.children.back().children;
    CHECK(std::any_of(names.begin(), names.end(), [](auto& entry) { return entry.value == "GetWindowTextW"; }));

    Store db;
    CHECK(db.open(L":memory:"));
    Notes notes;
    notes.db = &db;
    auto hwnd = notes.show({db.add(Page::notes, "inspect")});
    CHECK(hwnd);
    DWORD pid{};
    GetWindowThreadProcessId(hwnd, &pid);
    auto child = CreateWindowW(L"STATIC", L"子窗口", WS_CHILD, 0,0,20,20,hwnd,nullptr,nullptr,nullptr);
    CHECK(child && CreateWindowW(L"BUTTON", L"孙窗口", WS_CHILD, 0,0,10,10,child,nullptr,nullptr,nullptr));
    auto choices = windowChoices();
    CHECK(std::any_of(choices.begin(),choices.end(),[&](auto& item) { return item.id == int64_t(hwnd); }));
    auto window = inspectWindow(hwnd, pid);
    CHECK(window.error.empty() && window.root.label.find("PID") != std::string::npos);
    CHECK(window.root.children.size() == 1 && window.root.children[0].children.size() == 1);
    CHECK(window.root.children[0].children[0].label.find("孙窗口") != std::string::npos);
    CHECK(!inspectWindow(hwnd, pid + 1).error.empty());
    notes.closeAll();
    CHECK(!inspectWindow(hwnd, pid).error.empty());
}

static void notes() {
    Store db;
    CHECK(db.open(L":memory:"));
    Notes notes;
    notes.db = &db;
    auto id = db.add(Page::notes, "");
    auto hwnd = notes.show({id});
    CHECK(hwnd);
    CHECK((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) == 0);
    SendMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    CHECK(!IsIconic(hwnd));
    ShowWindow(hwnd, SW_MINIMIZE);
    MSG pending{};
    while (PeekMessageW(&pending, hwnd, WM_APP, 0xbfff, PM_REMOVE)) DispatchMessageW(&pending);
    CHECK(IsWindowVisible(hwnd) && !IsIconic(hwnd) && !topmost(hwnd));
    CHECK(!FindWindowExW(hwnd, nullptr, L"EDIT", nullptr));
    auto win = App_use()->findWindowById(int64_t(hwnd));
    CHECK(win && win->borderless);
    win->layoutAndDraw();
    auto edit = win->rootView->findNodeByClass<TextArea>();
    CHECK(edit && edit->frame.height > 100 && edit->frame.width > 200);
    RECT bounds{};
    GetWindowRect(hwnd, &bounds);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(bounds.left + 26, bounds.top + 18)) == HTCAPTION);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(bounds.right - 2, bounds.bottom - 2)) == HTBOTTOMRIGHT);
    auto click = [&](int x, int y) {
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x,y));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(x,y));
    };
    auto press = [&](const char* name) {
        win->layoutAndDraw();
        auto bar = win->rootView->getChild(0);
        for (int i = 0; i < bar->getChildrenCount(); ++i) {
            auto b = dynamic_cast<Button*>(bar->getChild(i));
            if (!b || b->name != name) continue;
            auto icon = b->findNodeByClass<ImageView>();
            CHECK(icon && icon->_img);
            auto rect = b->get_abs_rect();
            POINT p{LONG(rect.centerX()), LONG(rect.centerY())};
            ClientToScreen(hwnd, &p);
            CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(p.x,p.y)) == HTCLIENT);
            click(int(rect.centerX()), int(rect.centerY()));
            return;
        }
        throw std::runtime_error(name);
    };
    click(18, 58);
    CHECK(insFocus()->isFocus(edit));
    dispatchImeComposition("di", 2, 0, win->id);
    SendMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 1);
    win->layoutAndDraw();
    CHECK(edit->value.empty() && edit->text_editing);
    SendMessageW(hwnd, WM_IME_ENDCOMPOSITION, 0, 0);
    for (auto c : std::wstring(L"第 1 行")) SendMessageW(hwnd, WM_IME_CHAR, c, 1);
    SendMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 1);
    SendMessageW(hwnd, WM_KEYDOWN, VK_BACK, 1);
    CHECK(edit->value == "第 1 行");
    SendMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 1);
    for (auto c : std::wstring(L"Second")) SendMessageW(hwnd, WM_CHAR, c, 1);
    press("置顶");
    CHECK(topmost(hwnd) && insFocus()->isFocus(edit));
    for (auto c : std::wstring(L" line")) SendMessageW(hwnd, WM_CHAR, c, 1);
    CHECK(edit->value == "第 1 行\r\nSecond line");
    notes.closeAll();
    auto saved = db.list(Page::notes);
    CHECK(saved.size() == 1 && saved.front().marked && saved.front().text == "第 1 行\r\nSecond line");
    hwnd = notes.show(saved.front());
    CHECK(topmost(hwnd));
    win = App_use()->findWindowById(int64_t(hwnd));
    CHECK(win);
    edit = win->rootView->findNodeByClass<TextArea>();
    CHECK(edit && edit->value == saved.front().text);
    press("取消置顶");
    CHECK(!topmost(hwnd));
    click(14, 81);
    CHECK(edit->selection.end == 7);
    SendMessageW(hwnd, WM_KEYDOWN, VK_LEFT, 1);
    CHECK(edit->selection.end == 5);
    SendMessageW(hwnd, WM_KEYDOWN, VK_DOWN, 1);
    CHECK(edit->selection.end > 7);
    edit->setValue(std::string(600, 'W'));
    edit->selection.set_collapse_pos(0);
    win->layoutAndDraw();
    POINT point{18,58};
    ClientToScreen(hwnd, &point);
    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0,-120), MAKELPARAM(point.x,point.y));
    win->layoutAndDraw();
    click(14, 58);
    CHECK(edit->selection.end > 0 && edit->selection.end < 100);
    edit->setValue(saved.front().text);
    edit->selection.set_collapse_pos(0);
    auto other = db.add(Page::notes, "");
    auto second = notes.show({other});
    CHECK(second && second != hwnd);
    SetFocus(second);
    SendMessageW(second, WM_IME_CHAR, L'二', 1);
    CHECK(edit->value == saved.front().text);
    SendMessageW(second, WM_CLOSE, 0, 0);
    auto all = db.list(Page::notes);
    CHECK(all.size() == 2 && std::any_of(all.begin(), all.end(), [other](const Item& i) { return i.id == other && i.text == "二"; }));
    notes.remove(other);
    press("关闭");
    CHECK(!IsWindowVisible(hwnd) && !db.list(Page::notes).front().marked);
    CHECK(notes.show(saved.front()) == hwnd && db.list(Page::notes).front().marked);
    notes.remove(id);
    CHECK(db.list(Page::notes).empty());
}

// Opt-in only: exercises Explorer's Show Desktop command on the interactive desktop.
static void showDesktop() {
    App_use();
    auto toggle = [] {
        INPUT keys[4]{};
        for (int i = 0; i < 4; ++i) {
            keys[i].type = INPUT_KEYBOARD;
            keys[i].ki.wVk = i == 0 || i == 3 ? VK_LWIN : 'D';
            keys[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
        }
        CHECK(SendInput(4, keys, sizeof(INPUT)) == 4);
    };
    Store db;
    CHECK(db.open(L":memory:"));
    Notes notes;
    notes.db = &db;
    auto normal = notes.show({db.add(Page::notes, "A"), "A"});
    auto pinned = notes.show({db.add(Page::notes, "B"), "B"});
    auto hidden = notes.show({db.add(Page::notes, "C"), "C"});
    CHECK(normal && pinned && hidden && setPinned(pinned, true));
    SendMessageW(hidden, WM_CLOSE, 0, 0);
    SetWindowPos(normal, HWND_TOP, 40, 80, 240, 180, SWP_NOACTIVATE);
    SetWindowPos(pinned, HWND_TOPMOST, 320, 80, 240, 180, SWP_NOACTIVATE);
    auto pump = [&] {
        auto end = GetTickCount64() + 750;
        do {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            notes.syncDesktop();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
        } while (GetTickCount64() < end);
    };
    auto exposed = [](HWND hwnd) {
        RECT r{};
        GetWindowRect(hwnd, &r);
        auto front = GetAncestor(WindowFromPoint({r.left + 100,r.top + 90}), GA_ROOT);
        wchar_t cls[64]{};
        GetClassNameW(front, cls, 64);
        std::cout << "pinned=" << topmost(hwnd) << " iconic=" << IsIconic(hwnd) << " foreground="
                  << (GetForegroundWindow() == hwnd) << " covering class=" << utf8(cls) << std::endl;
        return front == hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
    };
    pump();
    toggle();
    pump();
    bool a = exposed(normal), b = exposed(pinned);
    bool focus = FindWindowExW(GetForegroundWindow(), nullptr, L"SHELLDLL_DefView", nullptr) != nullptr;
    bool closed = !IsWindowVisible(hidden);
    toggle();
    pump();
    bool modes = !topmost(normal) && topmost(pinned);
    notes.closeAll();
    CHECK(a && b && focus && modes && closed);
}

static void ocr() {
    auto dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), 560, -110, 1, 32, BI_RGB};
    void* bits{};
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    CHECK(bitmap && dc);
    auto old = SelectObject(dc, bitmap);
    auto font = CreateFontW(-66,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Arial");
    auto oldFont = SelectObject(dc, font);
    PatBlt(dc,0,0,560,110,WHITENESS);
    TextOutW(dc,20,12,L"1234567890",10);
    GdiFlush();
    snip::Pixels pixels{560,110};
    auto first = static_cast<uint32_t*>(bits);
    pixels.data.assign(first, first + 560*110);
    for (auto& p : pixels.data) p |= 0xff000000;
    SelectObject(dc, oldFont); SelectObject(dc, old);
    DeleteObject(font); DeleteObject(bitmap); DeleteDC(dc);
    auto result = std::async(std::launch::async, recognize, std::cref(pixels)).get();
    if (result.error.starts_with("未找到 Windows OCR")) return;
    std::cout << result.error << result.text << '\n';
    std::erase(result.text, ' ');
    CHECK(result.text.find("345678") != std::string::npos);
}
int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--show-desktop") showDesktop();
        else if (argc==2 && std::string_view(argv[1])=="--static-files") staticFiles();
        else if (argc==3 && std::string_view(argv[1])=="--record-test") recordTest(argv[2]);
        else { storage(); balanceTest(); communicationTest(); sshTest(); metadataTest(); inspectTools(); extraTools(); notes(); ocr(); }
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
