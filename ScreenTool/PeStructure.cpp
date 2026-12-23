#include "PeStructure.h"
#include <algorithm>
#include <cstring>
#include <format>
#include <type_traits>
#include <wintrust.h>

namespace tools {
namespace {
using Bytes = std::span<const uint8_t>;
constexpr size_t recordLimit = 2048;
bool atLimit(TreeEntry& parent, size_t count) {
    if (count < recordLimit) return false;
    parent.children.push_back({std::format("仅显示前 {} 项", recordLimit)});
    return true;
}
constexpr const char* directories[] = {
    "EXPORT 导出表", "IMPORT 导入表", "RESOURCE 资源表", "EXCEPTION 异常表",
    "SECURITY 证书表", "BASERELOC 基址重定位表", "DEBUG 调试目录", "ARCHITECTURE 架构",
    "GLOBALPTR 全局指针", "TLS 线程局部存储", "LOAD_CONFIG 加载配置", "BOUND_IMPORT 绑定导入",
    "IAT 导入地址表", "DELAY_IMPORT 延迟导入", "COM_DESCRIPTOR CLR 头", "RESERVED 保留"
};

TreeEntry& branch(TreeEntry& parent, std::string name, size_t offset, bool open = false) {
    auto& node = parent.children.emplace_back();
    node.label = std::move(name);
    node.open = open;
    node.detail = std::format("文件偏移 0x{:08X}", offset);
    return node;
}

template<class T>
TreeEntry& number(TreeEntry& node, std::string name, T value, size_t offset) {
    auto& field = node.children.emplace_back();
    field.label = std::move(name);
    field.value = std::format("0x{:0{}X}", value, sizeof(T) * 2);
    field.detail = std::format("{}  ({})    @ 0x{:08X}", field.value, value, offset);
    return field;
}

// Use the on-disk member widths and offsets, including for a PE32 file on a 64-bit host.
#define FIELD(member) number(node, #member, h.member, base + offsetof(std::remove_cvref_t<decltype(h)>, member))

void dosHeader(TreeEntry& root, const peparse::dos_header& h) {
    size_t base = 0;
    auto& node = branch(root, "IMAGE_DOS_HEADER", base);
    FIELD(e_magic).detail += "   MZ";
    FIELD(e_cblp); FIELD(e_cp); FIELD(e_crlc); FIELD(e_cparhdr); FIELD(e_minalloc); FIELD(e_maxalloc);
    FIELD(e_ss); FIELD(e_sp); FIELD(e_csum); FIELD(e_ip); FIELD(e_cs); FIELD(e_lfarlc); FIELD(e_ovno);
    auto reserved = [&](const char* name, auto& values, size_t offset) {
        auto& group = branch(node, std::format("{}[{}]", name, std::size(values)), offset);
        for (size_t i = 0; i < std::size(values); ++i)
            number(group, std::format("{}[{}]", name, i), values[i], offset + i * sizeof(values[i]));
    };
    reserved("e_res", h.e_res, offsetof(peparse::dos_header, e_res));
    FIELD(e_oemid); FIELD(e_oeminfo);
    reserved("e_res2", h.e_res2, offsetof(peparse::dos_header, e_res2));
    FIELD(e_lfanew);
}

void fileHeader(TreeEntry& parent, const peparse::file_header& h, size_t base) {
    auto& node = branch(parent, "FileHeader · IMAGE_FILE_HEADER", base);
    FIELD(Machine); FIELD(NumberOfSections); FIELD(TimeDateStamp); FIELD(PointerToSymbolTable);
    FIELD(NumberOfSymbols); FIELD(SizeOfOptionalHeader); FIELD(Characteristics);
}

void sectionHeader(TreeEntry& parent, const IMAGE_SECTION_HEADER& h, size_t base, size_t index) {
    std::string name;
    for (auto c : h.Name) {
        if (!c) break;
        name += c >= 32 && c < 127 ? char(c) : '?';
    }
    auto& node = branch(parent, std::format("[{}] {}", index, name), base);
    node.children.push_back({"Name", name, true, {}, std::format("{}    @ 0x{:08X}", name, base)});
    FIELD(Misc.VirtualSize); FIELD(VirtualAddress); FIELD(SizeOfRawData); FIELD(PointerToRawData);
    FIELD(PointerToRelocations); FIELD(PointerToLinenumbers); FIELD(NumberOfRelocations);
    FIELD(NumberOfLinenumbers); FIELD(Characteristics);
}

template<class T>
bool read(Bytes bytes, size_t pos, T& result) {
    static_assert(std::is_trivially_copyable_v<T>);
    if (pos > bytes.size() || sizeof(T) > bytes.size() - pos) return false;
    std::memcpy(&result, bytes.data() + pos, sizeof(T));
    return true;
}

template<class T>
void tlsHeader(TreeEntry& parent, Bytes bytes, size_t base, const char* name) {
    T h{};
    if (!read(bytes, 0, h)) return;
    auto& node = branch(parent, name, base);
    FIELD(StartAddressOfRawData); FIELD(EndAddressOfRawData); FIELD(AddressOfIndex);
    FIELD(AddressOfCallBacks); FIELD(SizeOfZeroFill); FIELD(Characteristics);
}

template<class T, class Render>
void records(TreeEntry& parent, Bytes bytes, size_t start, const char* name, Render render) {
    T h{};
    for (size_t i = 0; read(bytes, i * sizeof(T), h); ++i) {
        if (atLimit(parent, i)) break;
        if (!render(h, start + i * sizeof(T), std::format("{} [{}]", name, i))) break;
    }
}

void resources(TreeEntry& parent, Bytes bytes, size_t start, size_t offset, size_t& count, int depth) {
    IMAGE_RESOURCE_DIRECTORY h{};
    if (!read(bytes, offset, h)) return;
    size_t base = start + offset;
    auto& node = branch(parent, "IMAGE_RESOURCE_DIRECTORY", base);
    FIELD(Characteristics); FIELD(TimeDateStamp); FIELD(MajorVersion); FIELD(MinorVersion);
    FIELD(NumberOfNamedEntries); FIELD(NumberOfIdEntries);
    size_t entries = size_t(h.NumberOfNamedEntries) + h.NumberOfIdEntries;
    for (size_t i = 0; i < entries; ++i) {
        if (count > recordLimit || atLimit(node, count++)) return;
        IMAGE_RESOURCE_DIRECTORY_ENTRY item{};
        size_t pos = offset + sizeof(h) + i * sizeof(item);
        if (!read(bytes, pos, item)) return;
        auto& entry = branch(node, std::format("IMAGE_RESOURCE_DIRECTORY_ENTRY [{}]", i), start + pos);
        number(entry, "Name", item.Name, start + pos);
        number(entry, "OffsetToData", item.OffsetToData, start + pos + offsetof(IMAGE_RESOURCE_DIRECTORY_ENTRY, OffsetToData));
        if (item.DataIsDirectory) {
            if (depth < 8) resources(entry, bytes, start, item.OffsetToDirectory, count, depth + 1);
            else entry.children.push_back({"资源目录层级过深"});
        } else {
            IMAGE_RESOURCE_DATA_ENTRY data{};
            if (!read(bytes, item.OffsetToData, data)) continue;
            auto& leaf = branch(entry, "IMAGE_RESOURCE_DATA_ENTRY", start + item.OffsetToData);
            number(leaf, "OffsetToData", data.OffsetToData, start + item.OffsetToData);
            number(leaf, "Size", data.Size, start + item.OffsetToData + offsetof(IMAGE_RESOURCE_DATA_ENTRY, Size));
            number(leaf, "CodePage", data.CodePage, start + item.OffsetToData + offsetof(IMAGE_RESOURCE_DATA_ENTRY, CodePage));
            number(leaf, "Reserved", data.Reserved, start + item.OffsetToData + offsetof(IMAGE_RESOURCE_DATA_ENTRY, Reserved));
        }
    }
}

template<class T>
void loadConfig(TreeEntry& parent, Bytes bytes, size_t base, const char* name) {
    T h{};
    if (!read(bytes, 0, h.Size)) return;
    // Older images contain only a prefix of the SDK's load configuration structure.
    const auto length = std::min<size_t>(bytes.size(), h.Size);
    std::memcpy(&h, bytes.data(), std::min(length, sizeof(T)));
    auto& node = branch(parent, name, base);
    FIELD(Size);
#define CONFIG(member) if (offsetof(T, member) + sizeof(h.member) <= length) FIELD(member)
    CONFIG(TimeDateStamp); CONFIG(MajorVersion); CONFIG(MinorVersion); CONFIG(GlobalFlagsClear);
    CONFIG(GlobalFlagsSet); CONFIG(CriticalSectionDefaultTimeout); CONFIG(DeCommitFreeBlockThreshold);
    CONFIG(DeCommitTotalFreeThreshold); CONFIG(LockPrefixTable); CONFIG(MaximumAllocationSize);
    CONFIG(VirtualMemoryThreshold); CONFIG(ProcessAffinityMask); CONFIG(ProcessHeapFlags);
    CONFIG(CSDVersion); CONFIG(DependentLoadFlags); CONFIG(EditList); CONFIG(SecurityCookie);
    CONFIG(SEHandlerTable); CONFIG(SEHandlerCount); CONFIG(GuardCFCheckFunctionPointer);
    CONFIG(GuardCFDispatchFunctionPointer); CONFIG(GuardCFFunctionTable); CONFIG(GuardCFFunctionCount);
    CONFIG(GuardFlags); CONFIG(CodeIntegrity.Flags); CONFIG(CodeIntegrity.Catalog);
    CONFIG(CodeIntegrity.CatalogOffset); CONFIG(CodeIntegrity.Reserved);
    CONFIG(GuardAddressTakenIatEntryTable); CONFIG(GuardAddressTakenIatEntryCount);
    CONFIG(GuardLongJumpTargetTable); CONFIG(GuardLongJumpTargetCount); CONFIG(DynamicValueRelocTable);
    CONFIG(CHPEMetadataPointer); CONFIG(GuardRFFailureRoutine); CONFIG(GuardRFFailureRoutineFunctionPointer);
    CONFIG(DynamicValueRelocTableOffset); CONFIG(DynamicValueRelocTableSection); CONFIG(Reserved2);
    CONFIG(GuardRFVerifyStackPointerFunctionPointer); CONFIG(HotPatchTableOffset); CONFIG(Reserved3);
    CONFIG(EnclaveConfigurationPointer); CONFIG(VolatileMetadataPointer); CONFIG(GuardEHContinuationTable);
    CONFIG(GuardEHContinuationCount);
    if constexpr (requires { h.GuardXFGCheckFunctionPointer; }) {
        CONFIG(GuardXFGCheckFunctionPointer); CONFIG(GuardXFGDispatchFunctionPointer);
        CONFIG(GuardXFGTableDispatchFunctionPointer); CONFIG(CastGuardOsDeterminedFailureMode);
    }
    if constexpr (requires { h.GuardMemcpyFunctionPointer; }) { CONFIG(GuardMemcpyFunctionPointer); }
    if constexpr (requires { h.UmaFunctionPointers; }) { CONFIG(UmaFunctionPointers); }
#undef CONFIG
}

void directoryContents(TreeEntry& parent, size_t index, Bytes bytes, size_t base, bool pe64, WORD machine) {
    switch (index) {
    case IMAGE_DIRECTORY_ENTRY_EXPORT: {
        IMAGE_EXPORT_DIRECTORY h{};
        if (!read(bytes, 0, h)) break;
        auto& node = branch(parent, "IMAGE_EXPORT_DIRECTORY", base);
        FIELD(Characteristics); FIELD(TimeDateStamp); FIELD(MajorVersion); FIELD(MinorVersion);
        FIELD(Name); FIELD(Base); FIELD(NumberOfFunctions); FIELD(NumberOfNames);
        FIELD(AddressOfFunctions); FIELD(AddressOfNames); FIELD(AddressOfNameOrdinals);
        break;
    }
    case IMAGE_DIRECTORY_ENTRY_IMPORT:
        records<IMAGE_IMPORT_DESCRIPTOR>(parent, bytes, base, "IMAGE_IMPORT_DESCRIPTOR",
            [&](const auto& h, size_t base, const std::string& name) {
                if (!h.Name && !h.FirstThunk && !h.OriginalFirstThunk) return false;
                auto& node = branch(parent, name, base);
                FIELD(OriginalFirstThunk); FIELD(TimeDateStamp); FIELD(ForwarderChain); FIELD(Name); FIELD(FirstThunk);
                return true;
            });
        break;
    case IMAGE_DIRECTORY_ENTRY_RESOURCE: {
        size_t count = 0;
        resources(parent, bytes, base, 0, count, 0);
        break;
    }
    case IMAGE_DIRECTORY_ENTRY_EXCEPTION:
        if (machine == IMAGE_FILE_MACHINE_AMD64)
            records<IMAGE_AMD64_RUNTIME_FUNCTION_ENTRY>(parent, bytes, base, "RUNTIME_FUNCTION",
                [&](const auto& h, size_t base, const std::string& name) {
                    auto& node = branch(parent, name, base);
                    FIELD(BeginAddress); FIELD(EndAddress); FIELD(UnwindInfoAddress);
                    return true;
                });
        break;
    case IMAGE_DIRECTORY_ENTRY_SECURITY: {
        WIN_CERTIFICATE h{};
        constexpr size_t headerSize = offsetof(WIN_CERTIFICATE, bCertificate);
        for (size_t i = 0; bytes.size() >= headerSize && !atLimit(parent, i); ++i) {
            std::memcpy(&h, bytes.data(), headerSize);
            if (h.dwLength < headerSize || h.dwLength > bytes.size()) break;
            auto& node = branch(parent, std::format("WIN_CERTIFICATE [{}]", i), base);
            FIELD(dwLength); FIELD(wRevision); FIELD(wCertificateType);
            const auto step = (size_t(h.dwLength) + 7) & ~size_t(7);
            if (step > bytes.size()) break;
            bytes = bytes.subspan(step);
            base += step;
        }
        break;
    }
    case IMAGE_DIRECTORY_ENTRY_DEBUG:
        records<IMAGE_DEBUG_DIRECTORY>(parent, bytes, base, "IMAGE_DEBUG_DIRECTORY",
            [&](const auto& h, size_t base, const std::string& name) {
                auto& node = branch(parent, name, base);
                FIELD(Characteristics); FIELD(TimeDateStamp); FIELD(MajorVersion); FIELD(MinorVersion);
                FIELD(Type); FIELD(SizeOfData); FIELD(AddressOfRawData); FIELD(PointerToRawData);
                return true;
            });
        break;
    case IMAGE_DIRECTORY_ENTRY_BASERELOC: {
        IMAGE_BASE_RELOCATION h{};
        size_t pos = 0, count = 0;
        while (read(bytes, pos, h) && h.SizeOfBlock >= sizeof(h) && h.SizeOfBlock <= bytes.size() - pos) {
            if (atLimit(parent, count++)) break;
            auto& node = branch(parent, std::format("IMAGE_BASE_RELOCATION  0x{:08X}", h.VirtualAddress), base);
            FIELD(VirtualAddress); FIELD(SizeOfBlock);
            base += h.SizeOfBlock;
            pos += h.SizeOfBlock;
        }
        break;
    }
    case IMAGE_DIRECTORY_ENTRY_TLS:
        if (pe64) tlsHeader<IMAGE_TLS_DIRECTORY64>(parent, bytes, base, "IMAGE_TLS_DIRECTORY64");
        else tlsHeader<IMAGE_TLS_DIRECTORY32>(parent, bytes, base, "IMAGE_TLS_DIRECTORY32");
        break;
    case IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG:
        if (pe64) loadConfig<IMAGE_LOAD_CONFIG_DIRECTORY64>(parent, bytes, base, "IMAGE_LOAD_CONFIG_DIRECTORY64");
        else loadConfig<IMAGE_LOAD_CONFIG_DIRECTORY32>(parent, bytes, base, "IMAGE_LOAD_CONFIG_DIRECTORY32");
        break;
    case IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT: {
        IMAGE_BOUND_IMPORT_DESCRIPTOR h{};
        size_t pos = 0, count = 0;
        while (read(bytes, pos, h) && h.OffsetModuleName && !atLimit(parent, count++)) {
            auto& node = branch(parent, "IMAGE_BOUND_IMPORT_DESCRIPTOR", base);
            FIELD(TimeDateStamp); FIELD(OffsetModuleName); FIELD(NumberOfModuleForwarderRefs);
            pos += sizeof(h);
            base += sizeof(h);
            for (size_t i = 0; i < h.NumberOfModuleForwarderRefs; ++i) {
                IMAGE_BOUND_FORWARDER_REF ref{};
                if (!read(bytes, pos, ref) || atLimit(node, count++)) return;
                auto& child = branch(node, std::format("IMAGE_BOUND_FORWARDER_REF [{}]", i), base);
                number(child, "TimeDateStamp", ref.TimeDateStamp, base);
                number(child, "OffsetModuleName", ref.OffsetModuleName, base + offsetof(IMAGE_BOUND_FORWARDER_REF, OffsetModuleName));
                number(child, "Reserved", ref.Reserved, base + offsetof(IMAGE_BOUND_FORWARDER_REF, Reserved));
                pos += sizeof(ref);
                base += sizeof(ref);
            }
        }
        break;
    }
    case IMAGE_DIRECTORY_ENTRY_IAT: {
        auto thunk = [&](const auto& h, size_t base, const std::string& name) {
            auto& node = branch(parent, name, base);
            FIELD(u1.Function);
            return true;
        };
        if (pe64) records<IMAGE_THUNK_DATA64>(parent, bytes, base, "IMAGE_THUNK_DATA64", thunk);
        else records<IMAGE_THUNK_DATA32>(parent, bytes, base, "IMAGE_THUNK_DATA32", thunk);
        break;
    }
    case IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT:
        records<IMAGE_DELAYLOAD_DESCRIPTOR>(parent, bytes, base, "IMAGE_DELAYLOAD_DESCRIPTOR",
            [&](const auto& h, size_t base, const std::string& name) {
                if (!h.DllNameRVA) return false;
                auto& node = branch(parent, name, base);
                FIELD(Attributes.AllAttributes); FIELD(DllNameRVA); FIELD(ModuleHandleRVA);
                FIELD(ImportAddressTableRVA); FIELD(ImportNameTableRVA); FIELD(BoundImportAddressTableRVA);
                FIELD(UnloadInformationTableRVA); FIELD(TimeDateStamp);
                return true;
            });
        break;
    case IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR: {
        IMAGE_COR20_HEADER h{};
        if (!read(bytes, 0, h)) break;
        auto& node = branch(parent, "IMAGE_COR20_HEADER", base);
        FIELD(cb); FIELD(MajorRuntimeVersion); FIELD(MinorRuntimeVersion);
        FIELD(MetaData.VirtualAddress); FIELD(MetaData.Size); FIELD(Flags);
        if (h.Flags & COMIMAGE_FLAGS_NATIVE_ENTRYPOINT) FIELD(EntryPointRVA);
        else FIELD(EntryPointToken);
        FIELD(Resources.VirtualAddress); FIELD(Resources.Size);
        FIELD(StrongNameSignature.VirtualAddress); FIELD(StrongNameSignature.Size);
        FIELD(CodeManagerTable.VirtualAddress); FIELD(CodeManagerTable.Size);
        FIELD(VTableFixups.VirtualAddress); FIELD(VTableFixups.Size);
        FIELD(ExportAddressTableJumps.VirtualAddress); FIELD(ExportAddressTableJumps.Size);
        FIELD(ManagedNativeHeader.VirtualAddress); FIELD(ManagedNativeHeader.Size);
        break;
    }
    }
}

template<class T>
void optionalHeader(TreeEntry& parent, const T& h, size_t base, Bytes file, WORD machine,
                    const std::vector<IMAGE_SECTION_HEADER>& sections) {
    constexpr bool pe64 = std::is_same_v<T, peparse::optional_header_64>;
    auto& node = branch(parent, pe64 ? "OptionalHeader · IMAGE_OPTIONAL_HEADER64" :
                                       "OptionalHeader · IMAGE_OPTIONAL_HEADER32", base);
    FIELD(Magic); FIELD(MajorLinkerVersion); FIELD(MinorLinkerVersion); FIELD(SizeOfCode);
    FIELD(SizeOfInitializedData); FIELD(SizeOfUninitializedData); FIELD(AddressOfEntryPoint); FIELD(BaseOfCode);
    if constexpr (!pe64) FIELD(BaseOfData);
    FIELD(ImageBase); FIELD(SectionAlignment); FIELD(FileAlignment);
    FIELD(MajorOperatingSystemVersion); FIELD(MinorOperatingSystemVersion); FIELD(MajorImageVersion);
    FIELD(MinorImageVersion); FIELD(MajorSubsystemVersion); FIELD(MinorSubsystemVersion); FIELD(Win32VersionValue);
    FIELD(SizeOfImage); FIELD(SizeOfHeaders); FIELD(CheckSum); FIELD(Subsystem); FIELD(DllCharacteristics);
    FIELD(SizeOfStackReserve); FIELD(SizeOfStackCommit); FIELD(SizeOfHeapReserve); FIELD(SizeOfHeapCommit);
    FIELD(LoaderFlags); FIELD(NumberOfRvaAndSizes);
    const size_t start = base + offsetof(T, DataDirectory);
    auto& table = branch(node, std::format("DataDirectory · IMAGE_DATA_DIRECTORY [{}]", h.NumberOfRvaAndSizes), start);
    for (size_t i = 0; i < h.NumberOfRvaAndSizes && i < std::size(directories); ++i) {
        const auto& dir = h.DataDirectory[i];
        const size_t offset = start + i * sizeof(dir);
        auto& entry = branch(table, std::format("[{}] {}", i, directories[i]), offset);
        number(entry, "VirtualAddress", dir.VirtualAddress, offset).detail += i == IMAGE_DIRECTORY_ENTRY_SECURITY ? "   文件偏移" : "   RVA";
        number(entry, "Size", dir.Size, offset + sizeof(dir.VirtualAddress));
        if (!dir.VirtualAddress && !dir.Size) { entry.detail = "空"; continue; }
        entry.detail = std::format("0x{:08X}   {} B", dir.VirtualAddress, dir.Size);
        if (!dir.VirtualAddress || !dir.Size) continue;
        size_t pos = dir.VirtualAddress;
        size_t available = h.SizeOfHeaders;
        if (i == IMAGE_DIRECTORY_ENTRY_SECURITY) available = file.size();
        else if (pos >= h.SizeOfHeaders) {
            for (auto& section : sections) {
                if (pos < section.VirtualAddress || pos - section.VirtualAddress >= section.SizeOfRawData) continue;
                pos = size_t(section.PointerToRawData) + (pos - section.VirtualAddress);
                available = size_t(section.PointerToRawData) + section.SizeOfRawData;
                break;
            }
        }
        available = std::min(available, file.size());
        if (pos > available || dir.Size > available - pos) { entry.detail += "   超出文件数据范围"; continue; }
        directoryContents(entry, i, file.subspan(pos, dir.Size), pos, pe64, machine);
    }
}
#undef FIELD
}

Inspection peStructure(peparse::parsed_pe& image, Bytes bytes, TreeEntry root) {
    const auto& dos = image.peHeader.dos;
    const auto& nt = image.peHeader.nt;
    const auto& file = nt.FileHeader;
    const bool pe64 = nt.OptionalMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    const size_t coff = size_t(dos.e_lfanew) + sizeof(nt.Signature);
    const size_t optional = coff + sizeof(file);
    const size_t table = optional + file.SizeOfOptionalHeader;
    const size_t required = pe64 ? offsetof(IMAGE_OPTIONAL_HEADER64, DataDirectory) + nt.OptionalHeader64.NumberOfRvaAndSizes * sizeof(IMAGE_DATA_DIRECTORY)
                                 : offsetof(IMAGE_OPTIONAL_HEADER32, DataDirectory) + nt.OptionalHeader.NumberOfRvaAndSizes * sizeof(IMAGE_DATA_DIRECTORY);
    if (file.SizeOfOptionalHeader < required || table > bytes.size() ||
        file.NumberOfSections > (bytes.size() - table) / sizeof(IMAGE_SECTION_HEADER))
        return {{}, "PE 可选头或节表不完整"};
    root.label += pe64 ? "   PE32+" : "   PE32";
    root.label += file.Characteristics & IMAGE_FILE_DLL ? "   DLL" : "   EXE";
    root.detail = std::format("{} B", bytes.size());
    dosHeader(root, dos);
    auto& headers = branch(root, pe64 ? "IMAGE_NT_HEADERS64" : "IMAGE_NT_HEADERS32", dos.e_lfanew, true);
    number(headers, "Signature", nt.Signature, dos.e_lfanew).detail += "   PE";
    fileHeader(headers, file, coff);
    // IterSec sorts by raw data offset, which can differ from section table order.
    std::vector<IMAGE_SECTION_HEADER> sections(file.NumberOfSections);
    if (!sections.empty()) std::memcpy(sections.data(), bytes.data() + table, sections.size() * sizeof(IMAGE_SECTION_HEADER));
    if (pe64) optionalHeader(headers, nt.OptionalHeader64, optional, bytes, file.Machine, sections);
    else optionalHeader(headers, nt.OptionalHeader, optional, bytes, file.Machine, sections);
    auto& group = branch(root, std::format("节表 · IMAGE_SECTION_HEADER [{}]", sections.size()), table, true);
    for (size_t i = 0; i < sections.size(); ++i)
        sectionHeader(group, sections[i], table + i * sizeof(IMAGE_SECTION_HEADER), i);
    return {std::move(root)};
}
}
