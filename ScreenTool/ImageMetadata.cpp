#include "ImageMetadata.h"
#include "third_party/lodepng/lodepng.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <algorithm>
#include <format>
#include <fstream>
#include <map>

namespace tools {
namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;
namespace {
struct Apartment {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~Apartment(){if (SUCCEEDED(hr)) CoUninitialize();}
};
struct Property : PROPVARIANT {
    Property(){PropVariantInit(this);}
    ~Property(){PropVariantClear(this);}
};
struct Tag {
    const char *key,*label;
    const PROPERTYKEY* property;
    bool multiple=false;
};
const Tag tags[]={
    {"Title","标题",&PKEY_Title}, {"Author","作者",&PKEY_Author,true},
    {"Description","描述",&PKEY_Subject}, {"Keywords","关键词",&PKEY_Keywords,true},
    {"Copyright","版权",&PKEY_Copyright}, {"Comment","备注",&PKEY_Comment},
    {"Software","软件",nullptr}, {"Source","来源",nullptr}
};

void add(TreeEntry& parent,std::string label,const std::string& text) {
    if (text.empty()) return;
    auto limit=std::min<size_t>(text.size(),1024);
    while (limit && limit<text.size() && (text[limit]&0xc0)==0x80) --limit;
    auto display=text.substr(0,limit);
    if (display.size()<text.size()) display+="…";
    for (auto& c:display) if (c=='\n' || c=='\r' || c=='\t') c=' ';
    parent.children.push_back({std::move(label),text,true,{},std::move(display)});
}

std::string propertyText(const PROPVARIANT& v) {
    if (v.vt==(VT_VECTOR|VT_LPWSTR)) {
        std::string out;
        for (ULONG i=0;i<v.calpwstr.cElems;++i) {
            if (i) out+="; ";
            out+=utf8(v.calpwstr.pElems[i]);
        }
        return out;
    }
    PWSTR str{};
    if (FAILED(PropVariantToStringAlloc(v,&str)) || !str) return {};
    auto result=utf8(str);
    CoTaskMemFree(str);
    return result;
}

void shellProperties(ImageMetadata& image) {
    ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreFromParsingName(image.path.c_str(),nullptr,GPS_HANDLERPROPERTIESONLY,IID_PPV_ARGS(&store)))) return;
    if (image.format=="JPEG") for (auto& tag:tags) {
        if (!tag.property) continue;
        Property value;
        store->GetValue(*tag.property,&value);
        image.fields.push_back({tag.key,tag.label,propertyText(value)});
    }
    TreeEntry photo{"拍摄信息 · EXIF"},gps{"地理位置 · GPS"},other{"其他属性",{},false};
    DWORD count{};
    store->GetCount(&count);
    for (DWORD i=0;i<std::min(count,1024UL);++i) {
        PROPERTYKEY key{};
        Property v;
        if (FAILED(store->GetAt(i,&key)) || FAILED(store->GetValue(key,&v)) || v.vt==VT_EMPTY || v.vt==VT_BLOB) continue;
        if (image.format=="JPEG" && std::any_of(std::begin(tags),std::end(tags),[&](const Tag& t){return t.property && IsEqualPropertyKey(*t.property,key);})) continue;
        PWSTR canonical{};
        if (FAILED(PSGetNameFromPropertyKey(key,&canonical)) || !canonical) continue;
        std::string name=utf8(canonical);
        CoTaskMemFree(canonical);
        auto& group=name.starts_with("System.GPS.")?gps:name.starts_with("System.Photo.")?photo:other;
        PWSTR formatted{};
        std::string text;
        if (SUCCEEDED(PSFormatForDisplayAlloc(key,v,PDFF_DEFAULT,&formatted)) && formatted) {
            text=utf8(formatted); CoTaskMemFree(formatted);
        }
        if (text.empty()) text=propertyText(v);
        ComPtr<IPropertyDescription> description;
        PWSTR title{};
        if (SUCCEEDED(PSGetPropertyDescription(key,IID_PPV_ARGS(&description))) &&
            SUCCEEDED(description->GetDisplayName(&title)) && title) {
            name=utf8(title)+"  ("+name.substr(name.rfind('.')+1)+")";
            CoTaskMemFree(title);
        }
        add(group,name,text);
    }
    for (auto p:{&photo,&gps,&other}) if (!p->children.empty()) image.properties.root.children.push_back(std::move(*p));
}

std::vector<std::wstring> splitList(const std::string& text) {
    auto input=wide(text);
    std::vector<std::wstring> list;
    size_t start=0;
    while (start<input.size()) {
        auto end=input.find_first_of(L";；",start);
        auto part=input.substr(start,end-start);
        auto first=part.find_first_not_of(L" \t\r\n");
        if (first!=part.npos) list.push_back(part.substr(first,part.find_last_not_of(L" \t\r\n")-first+1));
        if (end==input.npos) break;
        start=end+1;
    }
    return list;
}

std::string changeJpeg(const fs::path& temp,const ImageMetadata& image,const std::vector<std::string>& edits) {
    ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreFromParsingName(temp.c_str(),nullptr,GPS_READWRITE,IID_PPV_ARGS(&store)))) return "Windows 无法写入此 JPEG 的属性";
    for (size_t i=0;i<edits.size();++i) {
        if (edits[i]==image.fields[i].text) continue;
        Property v;
        HRESULT hr=S_OK;
        if (!edits[i].empty()) {
            if (tags[i].multiple) {
                auto values=splitList(edits[i]);
                std::vector<PCWSTR> strings;
                for (auto& s:values) strings.push_back(s.c_str());
                hr=InitPropVariantFromStringVector(strings.data(),ULONG(strings.size()),&v);
            } else hr=InitPropVariantFromString(wide(edits[i]).c_str(),&v);
        }
        if (FAILED(hr) || FAILED(store->SetValue(*tags[i].property,v))) return "无法修改："+image.fields[i].label;
    }
    return SUCCEEDED(store->Commit()) ? "" : "JPEG 元数据写入失败";
}

using Bytes=std::vector<unsigned char>;
bool loadPng(const ImageMetadata& image,Bytes& data) {
    if (image.bytes>128ull*1024*1024) return false;
    std::ifstream stream(image.path,std::ios::binary);
    data.resize(size_t(image.bytes));
    return stream.read(reinterpret_cast<char*>(data.data()),data.size()).good();
}

std::string latin1(const char* bytes) {
    std::wstring text;
    while (*bytes) text+=wchar_t(static_cast<unsigned char>(*bytes++));
    return utf8(text);
}

bool pngFields(ImageMetadata& image) {
    Bytes data;
    if (!loadPng(image,data)) return false;
    for (auto& tag:tags) image.fields.push_back({tag.key,tag.label,{}});
    size_t total=0,blocks=0;
    for (size_t pos=8;pos+12<=data.size();) {
        auto chunk=data.data()+pos;
        size_t size=lodepng_chunk_length(chunk);
        if (size>data.size()-pos-12) return false;
        if (lodepng_chunk_type_equals(chunk,"IEND")) return size==0;
        if (lodepng_chunk_type_equals(chunk,"iTXt") || lodepng_chunk_type_equals(chunk,"tEXt") || lodepng_chunk_type_equals(chunk,"zTXt")) {
            lodepng::State state;
            state.decoder.max_text_size=1024*1024;
            if (size>1024*1024 || ++blocks>120 || lodepng_inspect_chunk(&state,pos,data.data(),data.size())) return false;
            auto& info=state.info_png;
            std::string key,text;
            bool localized=false;
            if (info.itext_num) {
                key=info.itext_keys[0]; text=info.itext_strings[0];
                localized=*info.itext_langtags[0] || *info.itext_transkeys[0];
            } else if (info.text_num) {
                key=info.text_keys[0]; text=latin1(info.text_strings[0]);
            } else return false;
            total+=text.size();
            if (total>4*1024*1024 || utf8(wide(text))!=text) return false;
            if (localized || key=="XML:com.adobe.xmp") {
                add(image.properties.root,latin1(key.c_str()),text);
                pos+=size+12; continue;
            }
            auto found=std::find_if(image.fields.begin(),image.fields.end(),[&](const auto& f){return f.key==key && !f.chunk;});
            if (found==image.fields.end()) image.fields.push_back({key,latin1(key.c_str()),text,pos});
            else {found->text=std::move(text); found->chunk=pos;}
        }
        pos+=size+12;
    }
    return false;
}

bool changePng(const fs::path& temp,const ImageMetadata& image,const std::vector<std::string>& edits) {
    Bytes data;
    if (!loadPng(image,data)) return false;
    std::ofstream output(temp,std::ios::binary|std::ios::trunc);
    if (!output) return false;
    std::map<size_t,size_t> changed;
    auto writeText=[&](size_t i) {
        if (edits[i].empty()) return true;
        auto content=image.fields[i].key+std::string(5,'\0')+edits[i];
        unsigned char* chunk{};
        size_t size{};
        auto error=lodepng_chunk_create(&chunk,&size,content.size(),"iTXt",reinterpret_cast<const unsigned char*>(content.data()));
        if (!error) output.write(reinterpret_cast<char*>(chunk),size);
        std::free(chunk);
        return !error && output.good();
    };
    for (size_t i=0;i<edits.size();++i) if (image.fields[i].chunk && edits[i]!=image.fields[i].text) changed.emplace(image.fields[i].chunk,i);
    output.write(reinterpret_cast<char*>(data.data()),8);
    for (size_t pos=8;pos+12<=data.size();) {
        auto chunk=data.data()+pos;
        size_t size=lodepng_chunk_length(chunk);
        if (size>data.size()-pos-12) return false;
        if (lodepng_chunk_type_equals(chunk,"IEND")) {
            for (size_t i=0;i<edits.size();++i) if (!image.fields[i].chunk && !writeText(i)) return false;
            output.write(reinterpret_cast<char*>(chunk),data.size()-pos);
            output.close();
            return output.good();
        }
        if (auto it=changed.find(pos);it!=changed.end()) {
            if (!writeText(it->second)) return false;
        } else output.write(reinterpret_cast<char*>(chunk),size+12);
        pos+=size+12;
    }
    return false;
}
}

bool imageExtension(const fs::path& path) {
    auto ext=path.extension().wstring();
    for (auto s:{L".jpg",L".jpeg",L".png",L".tif",L".tiff",L".gif",L".bmp",L".webp",L".heic",L".avif"})
        if (!_wcsicmp(ext.c_str(),s)) return true;
    return false;
}

static ImageMetadata::Preview thumbnail(IWICImagingFactory* factory,IWICBitmapFrameDecode* frame,UINT w,UINT h) {
    if (!w || !h || uint64_t(w)*h>100000000) return {};
    auto scale=std::min(1.,192./std::max(w,h));
    w=std::max(1u,UINT(w*scale)); h=std::max(1u,UINT(h*scale));
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    ImageMetadata::Preview result{w,h,std::vector<BYTE>(w*h*4)};
    if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(frame,w,h,WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) ||
        FAILED(converter->CopyPixels(nullptr,w*4,w*h*4,result.rgba.data()))) return {};
    return result;
}

ImageMetadata readMetadata(const fs::path& path) {
    Apartment com;
    ImageMetadata image;
    image.path=path;
    auto& root=image.properties.root;
    image.properties.error="无法读取图片，请检查文件及系统解码器";
    std::error_code ec;
    image.modified=fs::last_write_time(path,ec);
    if (ec) return image;
    image.bytes=fs::file_size(path,ec);
    if (ec || !image.bytes || !imageExtension(path)) return image;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    GUID type{};
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder)) ||
        FAILED(decoder->GetContainerFormat(&type)) || FAILED(decoder->GetFrame(0,&frame)) ||
        FAILED(frame->GetSize(&image.width,&image.height))) return image;
    image.format=type==GUID_ContainerFormatPng?"PNG":type==GUID_ContainerFormatJpeg?"JPEG":utf8(path.extension().wstring().substr(1));
    image.preview=thumbnail(factory.Get(),frame.Get(),image.width,image.height);
    root.label="图片信息";
    add(root,"文件",utf8(path.wstring()));
    add(root,"尺寸",std::format("{} × {} px",image.width,image.height));
    add(root,"格式",image.format);
    add(root,"大小",std::format("{} 字节",image.bytes));
    double x{},y{};
    if (SUCCEEDED(frame->GetResolution(&x,&y))) add(root,"分辨率",std::format("{:.1f} × {:.1f} DPI",x,y));
    shellProperties(image);
    if (image.format=="PNG" && !pngFields(image)) {
        image.fields.clear();
        add(root,"只读","PNG 文本块无效或文件超过编辑限制");
    }
    TreeEntry text{"文本元数据"};
    for (auto& f:image.fields) add(text,f.label,f.text);
    if (!text.children.empty()) root.children.insert(root.children.begin(),std::move(text));
    image.properties.error.clear();
    return image;
}

std::string writeMetadata(const ImageMetadata& image,const std::vector<std::string>& edits,const fs::path& dest) {
    Apartment com;
    if (image.fields.empty() || edits.size()!=image.fields.size()) return "此图片只支持查看";
    auto ext=dest.extension().wstring();
    if (image.format=="PNG" ? _wcsicmp(ext.c_str(),L".png")!=0 : _wcsicmp(ext.c_str(),L".jpg") && _wcsicmp(ext.c_str(),L".jpeg")) return "请保留原图片格式";
    for (auto& s:edits) if (s.size()>1024*1024 || s.find('\0')!=s.npos || utf8(wide(s))!=s) return "字段过长或包含无效字符";
    auto unchanged=[&]{
        std::error_code ec;
        return fs::last_write_time(image.path,ec)==image.modified && !ec && fs::file_size(image.path,ec)==image.bytes && !ec;
    };
    if (!unchanged()) return "原图已更改，请重新打开";
    auto temp=dest.parent_path()/std::format(L".ScreenTool-{}-{}{}",GetCurrentProcessId(),GetTickCount64(),ext);
    if (!CopyFileW(image.path.c_str(),temp.c_str(),TRUE)) return "无法创建临时副本，请检查目录权限";
    struct Cleanup {fs::path path; ~Cleanup(){DeleteFileW(path.c_str());}} cleanup{temp};
    if (image.format=="PNG") {
        if (!changePng(temp,image,edits)) return "PNG 文本写入失败";
    } else {
        auto error=changeJpeg(temp,image,edits);
        if (!error.empty()) return error;
    }
    auto check=readMetadata(temp);
    if (!check.properties.error.empty() || check.width!=image.width || check.height!=image.height || check.fields.empty()) return "保存校验失败，未替换原图";
    if (image.format=="PNG") {
        // Repeated PNG text keys are valid and must retain their relative order.
        std::map<std::string,std::vector<std::string>> expected,actual;
        for (size_t i=0;i<edits.size();++i) if (!edits[i].empty()) expected[image.fields[i].key].push_back(edits[i]);
        for (auto& f:check.fields) if (!f.text.empty()) actual[f.key].push_back(f.text);
        if (expected!=actual) return "PNG 文本校验失败，未替换原图";
    } else {
        if (check.fields.size()!=edits.size()) return "JPEG 属性校验失败，未替换原图";
        for (size_t i=0;i<edits.size();++i) {
            auto& text=check.fields[i].text;
            if (text==edits[i] || (tags[i].multiple && splitList(text)==splitList(edits[i]))) continue;
            return "未能保存："+image.fields[i].label;
        }
    }
    if (!unchanged()) return "原图已更改，请重新打开";
    if (!MoveFileExW(temp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        return std::format("替换图片失败，请检查占用和权限（错误 {}）",GetLastError());
    return {};
}
}
