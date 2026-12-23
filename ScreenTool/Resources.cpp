#include "PeStructure.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <format>

namespace tools {
namespace {
using Microsoft::WRL::ComPtr;
using Bytes=std::span<const uint8_t>;
std::string typeName(const peparse::resource& r) {
    if (!r.type_str.empty()) return r.type_str;
    static constexpr const char* names[]={"","CURSOR 光标","BITMAP 位图","ICON 图标","MENU 菜单","DIALOG 对话框",
        "STRING 字符串","FONTDIR","FONT 字体","ACCELERATOR 快捷键","RCDATA 数据","MESSAGETABLE 消息表",
        "GROUP_CURSOR 光标组","","GROUP_ICON 图标组","","VERSION 版本信息","DLGINCLUDE","","PLUGPLAY",
        "VXD","ANICURSOR","ANIICON","HTML","MANIFEST 清单"};
    return r.type<std::size(names) && *names[r.type]?names[r.type]:std::format("类型 #{}",r.type);
}
std::string text16(Bytes data) {
    std::wstring text(data.size()/2,L'\0');
    if (!text.empty()) std::memcpy(text.data(),data.data(),text.size()*2);
    while (!text.empty() && !text.back()) text.pop_back();
    return utf8(text);
}
WORD word(Bytes data,size_t pos) {
    return pos+2<=data.size()?WORD(data[pos]+256*data[pos+1]):0;
}
void version(TreeEntry& parent,Bytes data,int depth) {
    if (depth>4 || data.size()<8) return;
    auto length=word(data,0);
    if (length<8 || length>data.size()) return;
    data=data.first(length);
    size_t pos=6;
    while (pos+2<=data.size() && word(data,pos)) pos+=2;
    auto key=text16(data.subspan(6,pos-6));
    pos=(pos+5)&~size_t(3);
    size_t size=word(data,2)*(word(data,4)?2u:1u);
    if (pos+size>data.size()) return;
    if (size && word(data,4)) {
        auto value=text16(data.subspan(pos,size));
        parent.children.push_back({key,value,true,{},value});
    } else if (!depth && size>=sizeof(VS_FIXEDFILEINFO)) {
        VS_FIXEDFILEINFO fixed{};
        std::memcpy(&fixed,data.data()+pos,sizeof(fixed));
        auto value=std::format("{}.{}.{}.{}",HIWORD(fixed.dwFileVersionMS),LOWORD(fixed.dwFileVersionMS),
                                HIWORD(fixed.dwFileVersionLS),LOWORD(fixed.dwFileVersionLS));
        parent.children.push_back({"文件版本",value,true,{},value});
    }
    pos=(pos+size+3)&~size_t(3);
    while (pos+8<=data.size()) {
        size_t n=word(data,pos);
        if (n<8 || n>data.size()-pos) break;
        version(parent,data.subspan(pos,n),depth+1);
        pos+=(n+3)&~size_t(3);
    }
}

std::shared_ptr<snip::Pixels> thumbnail(IWICImagingFactory* factory,Bytes bytes,bool icon) {
    if (!factory || bytes.empty() || bytes.size()>16*1024*1024) return {};
    std::vector<BYTE> file;
    if (icon) {
        // A single RT_ICON is the payload of an ICO directory entry.
        file.resize(22);
        file[2]=1;file[4]=1;file[10]=1;file[12]=32;file[18]=22;
        DWORD size=DWORD(bytes.size());
        std::memcpy(file.data()+14,&size,4);
        if (bytes.size()>=24 && bytes[0]==137) {file[6]=bytes[19];file[7]=bytes[23];}
        else if (bytes.size()>=40) {file[6]=bytes[4];file[7]=BYTE(word(bytes,8)/2);}
    } else {
        BITMAPINFOHEADER h{};
        if (bytes.size()<sizeof(h)) return {};
        std::memcpy(&h,bytes.data(),sizeof(h));
        if (h.biSize<sizeof(h) || h.biSize>bytes.size() || h.biBitCount>32) return {};
        size_t palette=h.biClrUsed?h.biClrUsed:h.biBitCount<=8?1u<<h.biBitCount:0;
        size_t offset=h.biSize+palette*4+(h.biCompression==BI_BITFIELDS && h.biSize==40?12:0);
        if (offset>=bytes.size()) return {};
        BITMAPFILEHEADER header{0x4d42,DWORD(sizeof(BITMAPFILEHEADER)+bytes.size()),0,0,DWORD(sizeof(BITMAPFILEHEADER)+offset)};
        file.resize(sizeof(header));
        std::memcpy(file.data(),&header,sizeof(header));
    }
    file.insert(file.end(),bytes.begin(),bytes.end());
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> format;
    UINT w{},h{};
    if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(file.data(),DWORD(file.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)) ||
        FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) || !w || !h || uint64_t(w)*h>16777216) return {};
    float scale=std::min(1.f,160.f/std::max(w,h));
    w=std::max(1u,UINT(w*scale));h=std::max(1u,UINT(h*scale));
    auto result=std::make_shared<snip::Pixels>();
    result->width=w;result->height=h;result->data.resize(w*h);
    if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(frame.Get(),w,h,WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&format)) || FAILED(format->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) ||
        FAILED(format->CopyPixels(nullptr,w*4,w*h*4,reinterpret_cast<BYTE*>(result->data.data())))) return {};
    for (auto& p:result->data) p=(p|0xff000000)+0x010101*(255-(p>>24));
    return result;
}

struct Resources {
    std::map<std::string,TreeEntry> types;
    ComPtr<IWICImagingFactory> factory;
    size_t count=0, images=0, textBytes=0;
    int add(const peparse::resource& r) {
        if (++count>8192) return 1;
        auto type=typeName(r);
        auto& group=types[type];group.label=type;group.open=false;
        auto id=r.name_str.empty()?std::format("#{}",r.name):r.name_str;
        auto lang=r.lang_str.empty()?std::format("0x{:04X}",r.lang):r.lang_str;
        TreeEntry item{id+"   "+lang,id,false,{},std::format("{} B    RVA 0x{:08X}",r.size,r.RVA)};
        if (r.buf && r.buf->buf && r.buf->bufLen) {
            Bytes data(r.buf->buf,r.buf->bufLen);
            if ((r.type==2 || r.type==3) && images++<512) item.thumbnail=thumbnail(factory.Get(),data,r.type==3);
            if ((r.type==6 || r.type==16 || r.type==23 || r.type==24) && (textBytes+=data.size())<=4*1024*1024) {
                if (r.type==6) {
                    for (int i=0;i<16 && data.size()>=2;++i) {
                        size_t n=word(data,0)*2;data=data.subspan(2);
                        if (n>data.size()) break;
                        if (n) {
                            auto value=text16(data.first(n));
                            item.children.push_back({std::format("#{}",(r.name-1)*16+i),value,true,{},value});
                        }
                        data=data.subspan(n);
                    }
                } else if (r.type==16) version(item,data,0);
                else {
                    auto value=word(data,0)==0xfeff ? text16(data.subspan(2)) : std::string((const char*)data.data(),data.size());
                    while (!value.empty() && !value.back()) value.pop_back();
                    item.value=value;
                    for (size_t pos=0;pos<value.size() && item.children.size()<512;) {
                        auto end=value.find_first_of("\r\n",pos);
                        if (end!=pos) item.children.push_back({value.substr(pos,std::min<size_t>(end-pos,4096))});
                        if (end==value.npos) break;
                        pos=end+1;
                    }
                }
            }
            if (item.children.empty() && !item.thumbnail) {
                std::string hex;
                for (auto b:data.first(std::min<size_t>(64,data.size()))) hex+=std::format("{:02X} ",b);
                item.children.push_back({hex,hex});
            }
        }
        group.children.push_back(std::move(item));
        return 0;
    }
};
}

Inspection peResources(peparse::parsed_pe& image, TreeEntry root) {
    struct Com { HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED); ~Com(){if(SUCCEEDED(hr)) CoUninitialize();} } com;
    Resources data;
    CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&data.factory));
    peparse::IterRsrc(&image,[](void* state,const peparse::resource& r){return static_cast<Resources*>(state)->add(r);},&data);
    for (auto& [type,group]:data.types) {
        group.label+=std::format(" ({})",group.children.size());
        root.children.push_back(std::move(group));
    }
    root.detail=data.count>8192?"前 8192 项":std::format("{} 项资源",data.count);
    if (!data.count) root.children.push_back({"无资源"});
    return {std::move(root)};
}
}
