#include "CodeEditor.h"
#include "Control.h"
#include "Naga/Utf8Util.h"

CodeEditor::CodeEditor() {
    width = 520;
    height = 240;
    font_face = "Consolas";
    font_size = 16;
    color = inkui::text;
    caret_color = inkui::accent;
    padding.setAll(12);
    padding.left = 65;
    placeholder = "输入代码";
    backgroundColor = inkui::white;
}
const std::set<std::wstring>& CodeEditor::keywords() {
    static const std::set<std::wstring> words = {
        L"auto",      L"bool",     L"break",     L"case",   L"catch",    L"char",    L"class",  L"const",
        L"constexpr", L"continue", L"default",   L"def",    L"double",   L"else",    L"enum",   L"export",
        L"false",     L"float",    L"for",       L"from",   L"function", L"if",      L"import", L"include",
        L"int",       L"let",      L"namespace", L"new",    L"nullptr",  L"private", L"public", L"return",
        L"static",    L"string",   L"struct",    L"switch", L"template", L"this",    L"throw",  L"true",
        L"try",       L"using",    L"var",       L"void",   L"while",    L"SELECT",  L"FROM",   L"WHERE",
        L"ORDER",     L"BY",       L"AS",        L"UPDATE", L"INSERT",   L"DELETE",  L"CREATE", L"TABLE",
        L"VALUES",    L"INTO",     L"LIMIT",     L"null"};
    return words;
}
void CodeEditor::styleText(Canvas* c, IDWriteTextLayout* l, const std::string& text) {
    auto s = Utf8Util::toutf16(text);
    starts = {0};
    for (unsigned i = 0; i < s.size(); ++i)
        if (s[i] == '\n') starts.push_back(i + 1);
    if (s.size() > 150000) return;
    for (unsigned i = 0; i < s.size();) {
        auto at = i;
        wchar_t ch = s[i++];
        int tint = 0;
        if (ch == '/' && s[i] == '/') {
            while (i < s.size() && s[i] != '\n')
                ++i;
            tint = 0xff087963;
        } else if (ch == '/' && s[i] == '*') {
            auto end = s.find(L"*/", i + 1);
            i = unsigned(end == s.npos ? s.size() : end + 2);
            tint = 0xff087963;
        } else if (ch == '\'' || ch == '"' || ch == '`') {
            while (i < s.size() && s[i] != '\n') {
                if (s[i] == '\\' && i + 1 < s.size()) {
                    i += 2;
                    continue;
                }
                if (s[i++] == ch) break;
            }
            tint = 0xffac4933;
        } else if (identifier(ch)) {
            while (i < s.size() && identifier(s[i]))
                ++i;
            if (iswdigit(ch))
                tint = 0xff9351bd;
            else if (keywords().contains(s.substr(at, i - at)))
                tint = inkui::accent;
            else if (s[i] == '(')
                tint = 0xff7645bc;
        }
        if (tint) c->colorRange(l, at, i - at, tint);
    }
}
void CodeEditor::drawMargin(Canvas* c, IDWriteTextLayout* l, float y, float h) {
    inkui::box(c, 0, 0, 51, frame.height, inkui::surface);
    DWRITE_HIT_TEST_METRICS m{};
    BOOL trailing{}, inside{};
    l->HitTestPoint(0, -y, &trailing, &inside, &m);
    auto it = std::lower_bound(starts.begin(), starts.end(), m.textPosition);
    for (; it != starts.end(); ++it) {
        float x{}, v{};
        l->HitTestTextPosition(*it, FALSE, &x, &v, &m);
        if (y + v > h + padding.top) break;
        inkui::label(c, 8, y + v + m.height / 2, 42, std::to_string(1 + it - starts.begin()), inkui::muted,
                     13, false, "Consolas");
    }
}
