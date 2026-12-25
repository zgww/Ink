#include "Gallery.h"
#include "SamplesSource.h"
#include <stdexcept>

namespace gallery {
namespace {
// Read the bodies from the same file the compiler used, including indentation.
std::string example(std::string name) {
    std::string_view all = sampleSource;
    auto pos = all.find("SAMPLE(" + name + ",");
    if (pos == all.npos) throw std::logic_error("Missing sample: " + name);
    auto begin = all.find("{", pos), end = all.find("\n}", begin);
    if (end == all.npos) throw std::logic_error("Incomplete sample: " + name);
    return "#include \"View/Controls.h\"\n\nRef<View> make" + name + "() " +
           std::string(all.substr(begin, end + 2 - begin));
}
std::vector<Entry> buildCatalog() {
    std::vector<Entry> entries;
#define SAMPLE(Type, Group, Title, Hint)                                                                     \
    ;                                                                                                        \
    entries.push_back({#Type, Group, Title, Hint, example(#Type), nullptr});                                 \
    entries.back().create = []()->Ref<View>
#include "Samples.inc"
#undef SAMPLE
    ;
    return entries;
}
} // namespace
const std::vector<Entry>& catalog() {
    static const auto entries = buildCatalog();
    return entries;
}
} // namespace gallery
