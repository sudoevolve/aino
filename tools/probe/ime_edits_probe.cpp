// Release-only coverage of ordered IME transactions, lengths and selection.
#define AINO_IMPLEMENTATION
#include "../../aino.hpp"
#include <cstdio>

static int failed = 0;
static void check(bool value, const char* name) {
    if (!value) { ++failed; std::printf("FAIL %s\n", name); }
}
using Edit = aino::Input::TextEdit;
static Edit commit(const std::string& text) { Edit e; e.text = text; return e; }
static Edit erase(int before, int after, bool code_points = false) {
    Edit e; e.kind = Edit::DeleteSurrounding; e.before = before; e.after = after;
    e.code_points = code_points; return e;
}
int main() {
    std::string text = "ab"; int caret = 2, anchor = -1;
    aino::detail::apply_ime_edits(text, caret, anchor,
        {commit("cd"), erase(2, 0), commit("x")}, false);
    check(text == "abx" && caret == 3 && anchor == -1, "commit/delete/commit keeps order");
    text = u8"a😀b"; caret = 2; anchor = -1;
    aino::detail::apply_ime_edits(text, caret, anchor, {erase(1, 0)}, false);
    check(text == "ab" && caret == 1, "UTF-16 deletion never splits a surrogate pair");
    text = u8"a😀bc"; caret = 1; anchor = -1;
    aino::detail::apply_ime_edits(text, caret, anchor, {erase(0, 2, true)}, false);
    check(text == "ac" && caret == 1, "code-point deletion counts supplementary characters once");
    text = "abcdef"; caret = 2; anchor = 4;
    aino::detail::apply_ime_edits(text, caret, anchor, {erase(1, 1)}, false);
    check(text == "acdf" && caret == 1 && anchor == 3, "surrounding deletion preserves selected text");
    aino::detail::apply_ime_edits(text, caret, anchor, {commit("X")}, false);
    check(text == "aXf" && caret == 2 && anchor == -1, "commit replaces selection after deletion");
    text = "ab"; caret = 1; anchor = -1;
    aino::detail::apply_ime_edits(text, caret, anchor, {erase(-1, 0)}, false);
    check(text == "ab" && caret == 1, "negative deletion ignored");
    aino::detail::apply_ime_edits(text, caret, anchor, {erase(2000000000, 2000000000)}, false);
    check(text.empty() && caret == 0, "large deletion clamps to model boundaries");
    text.clear(); caret = 0; anchor = -1;
    aino::detail::apply_ime_edits(text, caret, anchor, {commit("x\ny\tz")}, false);
    check(text == "xyz", "single-line control filtering");
    text.clear(); caret = 0;
    aino::detail::apply_ime_edits(text, caret, anchor, {commit("x\ny")}, true);
    check(text == "x\ny", "multiline commit retains newline");
    return failed ? 1 : 0;
}
