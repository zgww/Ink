#include "Heju.h"
#include <wincred.h>
#include <winhttp.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <format>
#include <algorithm>
#include <cmath>

namespace tools {
namespace {
constexpr wchar_t target[]=L"ScreenTool/HejuAPI";
struct Credential {
    PCREDENTIALW value{};
    Credential() { CredReadW(target,CRED_TYPE_GENERIC,0,&value); }
    ~Credential() {
        if (value) {
            SecureZeroMemory(value->CredentialBlob,value->CredentialBlobSize);
            CredFree(value);
        }
    }
};
bool validKey(std::wstring_view key) {
    return key.starts_with(L"sk-") && key.size()>3 && std::all_of(key.begin(),key.end(),[](wchar_t c){ return c>32 && c<127; });
}
INT_PTR CALLBACK keyDialog(HWND window,UINT msg,WPARAM wp,LPARAM) {
    if (msg==WM_INITDIALOG) {
        SendDlgItemMessageW(window,201,EM_SETLIMITTEXT,1024,0);
        EnableWindow(GetDlgItem(window,202),hasHejuKey());
        return TRUE;
    }
    if (msg!=WM_COMMAND) return FALSE;
    switch (LOWORD(wp)) {
    case IDCANCEL: EndDialog(window,IDCANCEL); return TRUE;
    case 202:
        if (MessageBoxW(window,L"移除本机保存的 Heju API 密钥？",L"ScreenTool",MB_YESNO|MB_ICONQUESTION)!=IDYES) return TRUE;
        if (CredDeleteW(target,CRED_TYPE_GENERIC,0)) EndDialog(window,202);
        else MessageBoxW(window,L"无法移除密钥",L"ScreenTool",MB_ICONERROR);
        return TRUE;
    case IDOK: {
        wchar_t key[1025]{};
        auto length=GetDlgItemTextW(window,201,key,std::size(key));
        CREDENTIALW entry{};
        entry.Type=CRED_TYPE_GENERIC; entry.TargetName=const_cast<PWSTR>(target);
        entry.Persist=CRED_PERSIST_LOCAL_MACHINE;
        entry.CredentialBlob=reinterpret_cast<PBYTE>(key);
        entry.CredentialBlobSize=length*sizeof(wchar_t);
        bool valid=validKey(key);
        bool saved=valid && CredWriteW(&entry,0);
        SecureZeroMemory(key,sizeof(key));
        if (saved) EndDialog(window,IDOK);
        else MessageBoxW(window,valid?L"无法写入 Windows 凭据管理器":L"请输入完整的 sk- 密钥",L"Heju API",MB_ICONWARNING);
        return TRUE;
    }
    }
    return FALSE;
}
struct Internet {
    HINTERNET handle;
    ~Internet() { if (handle) WinHttpCloseHandle(handle); }
};

std::wstring compactAmount(double dollars) {
    if (dollars==0) return L"0";
    if (dollars<0) return dollars>-.01 ? L"<0" : L"-"+compactAmount(-dollars);
    if (dollars<.01) return L"<.01";
    if (dollars<.995) return std::format(L"{:.2f}",dollars).substr(1);
    for (auto suffix:{L"",L"k",L"M",L"B"}) {
        if (dollars<999.5) {
            auto text=std::format(L"{:.{}f}",dollars,dollars<9.95 ? 1 : 0);
            if (text.ends_with(L".0")) text.resize(text.size()-2);
            return text+suffix;
        }
        dollars/=1000;
    }
    return L"1T+";
}
}

bool hasHejuKey() { return Credential{}.value!=nullptr; }

HICON hejuIcon(const std::wstring& badge,int size) {
    if (badge.empty() || size<8 || size>256) return nullptr;
    // Measure the ink, not the font's line box: every pixel matters at 16x16.
    constexpr int width=384,height=96;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* bits{};
    auto dc=CreateCompatibleDC(nullptr);
    auto image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    auto font=CreateFontW(-64,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    int left=width,top=height,right=0,bottom=0;
    auto pixels=static_cast<DWORD*>(bits);
    if (dc && image && font) {
        auto oldImage=SelectObject(dc,image);
        auto oldFont=SelectObject(dc,font);
        PatBlt(dc,0,0,width,height,BLACKNESS);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(255,255,255));
        TextOutW(dc,2,0,badge.c_str(),int(badge.size()));
        GdiFlush();
        SelectObject(dc,oldFont);
        SelectObject(dc,oldImage);
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            if (!(pixels[y*width+x]&255)) continue;
            left=std::min(left,x); right=std::max(right,x+1);
            top=std::min(top,y); bottom=std::max(bottom,y+1);
        }
    }
    DeleteObject(font);
    DeleteDC(dc);
    if (right<=left || bottom<=top) { DeleteObject(image); return nullptr; }

    info.bmiHeader.biWidth=size;
    info.bmiHeader.biHeight=-size;
    auto color=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    auto mask=CreateBitmap(size,size,1,1,nullptr);
    HICON icon{};
    if (color && mask) {
        int w=right-left,h=bottom-top;
        int drawWidth=std::clamp(MulDiv(w,size*3/4,h),1,size-2);
        int drawHeight=std::clamp(MulDiv(h,drawWidth,w),size*9/16,size*3/4);
        int dx=(size-drawWidth)/2,dy=(size-drawHeight)/2;
        DWORD bg=badge==L"!" || badge==L"0" || badge.front()==L'-' || badge.front()==L'<' ? 0xffac381f : 0xff076656;
        auto out=static_cast<DWORD*>(bits);
        std::fill_n(out,size*size,bg);
        for (int y=0;y<drawHeight;++y) for (int x=0;x<drawWidth;++x) {
            int x0=x*w/drawWidth, x1=std::max(x0+1,(x+1)*w/drawWidth);
            int y0=y*h/drawHeight, y1=std::max(y0+1,(y+1)*h/drawHeight);
            int sum=0,count=0;
            for (int j=y0;j<y1;++j)
                for (int i=x0;i<x1;++i) {
                    sum+=pixels[(top+j)*width+left+i]&255;
                    ++count;
                }
            int a=std::min(255,sum*5/(count*4));
            auto blend=[&](int shift){return ((bg>>shift)&255)*(255-a)/255+a;};
            out[(y+dy)*size+x+dx]=0xff000000|(blend(16)<<16)|(blend(8)<<8)|blend(0);
        }
        ICONINFO ii{TRUE,0,0,mask,color};
        icon=CreateIconIndirect(&ii);
    }
    DeleteObject(mask);
    DeleteObject(color);
    DeleteObject(image);
    return icon;
}

KeyChange configureHeju(HWND owner) {
    auto result=DialogBoxW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(200),owner,keyDialog);
    if (result==-1) MessageBoxW(owner,L"无法打开密钥设置",L"Heju API",MB_ICONERROR);
    return result==IDOK?KeyChange::saved:result==202?KeyChange::removed:KeyChange::cancelled;
}

HejuBalance hejuBalance(const std::string& body) {
    try {
        using winrt::Windows::Data::Json::JsonObject;
        auto result=JsonObject::Parse(winrt::to_hstring(body));
        if (!result.GetNamedBoolean(L"success")) return {L"查询失败，请检查密钥和账号权限"};
        auto data=result.GetNamedObject(L"data");
        // https://hejuapi.com/docs/quickstart/token-balance-api
        const double dollars=data.GetNamedNumber(L"remaining");
        if (!std::isfinite(dollars) || data.GetNamedString(L"unit")!=L"USD") return {L"余额响应格式异常"};
        return {std::format(L"账号余额 ${:.4f}",dollars),compactAmount(dollars)};
    } catch (const winrt::hresult_error&) { return {L"余额响应格式异常"}; }
}

HejuBalance queryHeju() {
    Credential credential;
    if (!credential.value) return {L"请先设置 Heju API 密钥"};
    auto blob=credential.value;
    std::wstring_view key(reinterpret_cast<const wchar_t*>(blob->CredentialBlob),blob->CredentialBlobSize/sizeof(wchar_t));
    if (!validKey(key)) return {L"密钥格式异常，请重新设置"};
    const HejuBalance failed{L"无法连接 Heju API，请检查网络"};
    Internet session{WinHttpOpen(L"ScreenTool",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if (!session.handle || !WinHttpSetTimeouts(session.handle,4000,4000,5000,5000)) return failed;
    Internet connection{WinHttpConnect(session.handle,L"www.hejuapi.com",INTERNET_DEFAULT_HTTPS_PORT,0)};
    if (!connection.handle) return failed;
    Internet req{WinHttpOpenRequest(connection.handle,L"GET",L"/api/usage/account",nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH)};
    DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES;
    if (!req.handle || !WinHttpSetOption(req.handle,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled))) return failed;
    std::wstring header=L"Authorization: Bearer ";
    header.append(key);
    auto sent=WinHttpSendRequest(req.handle,header.c_str(),DWORD(header.size()),nullptr,0,0,0);
    SecureZeroMemory(header.data(),header.size()*sizeof(wchar_t));
    if (!sent || !WinHttpReceiveResponse(req.handle,nullptr)) return failed;
    DWORD status{},size=sizeof(status);
    if (!WinHttpQueryHeaders(req.handle,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr)) return failed;
    if (status==401 || status==403) return {L"密钥无效或没有查询权限"};
    if (status==429) return {L"查询过于频繁，请稍后再试"};
    if (status!=200) return {std::format(L"查询失败，HTTP {}",status)};
    std::string body;
    for (;;) {
        char buf[4096]; DWORD n{};
        if (!WinHttpReadData(req.handle,buf,sizeof(buf),&n)) return failed;
        if (!n) break;
        if (body.size()+n>65536) return {L"余额响应过大"};
        body.append(buf,n);
    }
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment(){winrt::uninit_apartment();} } apartment;
        return hejuBalance(body);
    } catch (const winrt::hresult_error&) { return {L"无法解析余额"}; }
}
}
