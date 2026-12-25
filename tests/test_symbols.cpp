// The symbol scan behind the outline and go-to-symbol: one sample per
// language family, checked for what it must find, where, and under what.

#include <igui/Symbols.hpp>
#include <igui/Syntax.hpp>

#include <stdio.h>
#include <string.h>

namespace
{

int gFailures = 0;

void check(bool condition, const char* what)
{
    if (!condition)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

using ig::syntax::Symbol;
using ig::syntax::SymbolKind;
using ig::syntax::SymbolSyntax;

// The symbol named `name` with that kind, or nullptr; prints the outline
// when it is missing so a failure says what was found instead.
const Symbol* find(const ct::Vector<Symbol>& symbols, const char* name, SymbolKind kind)
{
    for (size_t i = 0; i < symbols.size(); ++i)
        if (symbols[i].name == name && symbols[i].kind == kind)
            return &symbols[i];
    printf("  missing %s %s; found:\n", ig::syntax::symbolKindName(kind), name);
    for (size_t i = 0; i < symbols.size(); ++i)
        printf("    %-9s %-28s line %d-%d parent %d\n", ig::syntax::symbolKindName(symbols[i].kind),
               symbols[i].name.c_str(), symbols[i].line, symbols[i].endLine, symbols[i].parent);
    return nullptr;
}

bool has(const ct::Vector<Symbol>& symbols, const char* name)
{
    return ig::syntax::findSymbol(symbols, name) >= 0;
}

int parentOf(const ct::Vector<Symbol>& symbols, const Symbol* s)
{
    return s ? s->parent : -2;
}

int indexOf(const ct::Vector<Symbol>& symbols, const Symbol* s)
{
    return s ? static_cast<int>(s - symbols.data()) : -2;
}

void testPython()
{
    const char* source =
        "import json, os.path as p\n"               // 0
        "from math import sin\n"                    // 1
        "\n"
        "class MainForm(Form):\n"                   // 3
        "    def on_create(self):\n"                // 4
        "        self.acc = 0.0\n"                  // 5
        "        self.acc += 1\n"
        "        if self.acc == 2:\n"
        "            pass\n"
        "\n"
        "    # a comment at column 0 does not close the class\n"
        "    def on_digit(self, sender):\n"         // 11
        "        def helper(x):\n"                  // 12
        "            return x\n"
        "        return helper(1)\n"                // 14
        "\n"
        "    def doc(self):\n"                      // 16
        "        \"\"\"def fake(self):\n"
        "        class Fake: pass\"\"\"\n"
        "        pass\n"                            // 19
        "\n"
        "def top_level(a, b):\n"                    // 21
        "    return a + b\n"                        // 22
        "\n"
        "async def later():\n"                      // 24
        "    pass\n";
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Indent);
    check(has(symbols, "json") && has(symbols, "os.path") && has(symbols, "math"), "python: imports, dotted and from");
    const Symbol* form = find(symbols, "MainForm", SymbolKind::Class);
    check(form && form->line == 3 && form->endLine == 19, "python: the class spans to its last method");
    const Symbol* create = find(symbols, "on_create", SymbolKind::Method);
    check(create && create->parent == indexOf(symbols, form) && create->endLine == 8, "python: a method under its class, ending before the next def");
    const Symbol* acc = find(symbols, "acc", SymbolKind::Variable);
    check(acc && acc->parent == indexOf(symbols, form), "python: self.acc is a field of the class, listed once");
    int accCount = 0;
    for (size_t i = 0; i < symbols.size(); ++i)
        accCount += symbols[i].name == "acc";
    check(accCount == 1, "python: '+=' and '==' add no second field");
    const Symbol* digit = find(symbols, "on_digit", SymbolKind::Method);
    const Symbol* helper = find(symbols, "helper", SymbolKind::Function);
    check(helper && helper->parent == indexOf(symbols, digit), "python: a nested def is a function under the method");
    check(!has(symbols, "fake") && !has(symbols, "Fake"), "python: a docstring declares nothing");
    const Symbol* top = find(symbols, "top_level", SymbolKind::Function);
    check(top && top->parent == -1 && top->line == 21 && top->endLine == 22, "python: a top-level function");
    check(find(symbols, "later", SymbolKind::Function) != nullptr, "python: async def");
    check(digit && digit->signature == "(self, sender)" && top && top->signature == "(a, b)", "python: a def keeps its parameter list");
    check(form && form->signature.empty(), "python: a class has no signature");
    check(ig::syntax::enclosingSymbol(symbols, 13) == indexOf(symbols, helper), "python: the innermost block holds the line");
    check(ig::syntax::enclosingSymbol(symbols, 14) == indexOf(symbols, digit), "python: after the nested def, back in the method");
    check(ig::syntax::enclosingSymbol(symbols, 23) == -1, "python: a blank line between functions is top level");
    (void)parentOf;
}

void testPythonValues()
{
    const char* source =
        "speed: float = 2.0\n"
        "names = [\n"
        "    one,\n"
        "]\n"
        "speed = 3\n"
        "class Player:\n"
        "    lives = 3\n"
        "    name: str\n"
        "    def hit(self):\n"
        "        left = self.lives == 1\n"
        "        self.lives = 2\n"
        "        self.friends: list[Player] = []\n"
        "        if self.other: pass\n"
        "if speed == 3:\n"
        "    inside = 1\n"
        "else:\n"
        "    pass\n";
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Indent);
    const Symbol* player = find(symbols, "Player", SymbolKind::Class);
    const Symbol* lives = find(symbols, "lives", SymbolKind::Variable);
    const Symbol* name = find(symbols, "name", SymbolKind::Variable);
    const Symbol* speed = find(symbols, "speed", SymbolKind::Variable);
    check(speed && speed->parent == -1 && speed->line == 0 && has(symbols, "names"), "python: what the file gives a value, where it is first");
    check(lives && lives->parent == indexOf(symbols, player) && lives->line == 6 && name && name->parent == lives->parent, "python: the fields of a class body");
    check(has(symbols, "friends") && !has(symbols, "other"), "python: a field with its type");
    check(symbols.size() == 7 && !has(symbols, "left") && !has(symbols, "else") && !has(symbols, "inside"), "python: once each, and no locals");
}

void testCpp()
{
    const char* source =
        "#include <x.h>\n"                                          // 0
        "#define MACRO(a) \\\n"
        "    do { a; } while (0)\n"
        "namespace ig {\n"                                          // 3
        "namespace retained {\n"                                    // 4
        "\n"
        "class CodeEditor : public TextEdit\n"                      // 6
        "{\n"
        "public:\n"
        "    CodeEditor();\n"                                       // 9
        "    ~CodeEditor() override;\n"                             // 10
        "    template <typename T, typename... Args>\n"
        "    T* setHighlighter(Args&&... args)\n"                   // 12
        "    {\n"
        "        auto* hl = new T(args...);\n"
        "        if (hl) call(hl);\n"
        "        return hl;\n"
        "    }\n"                                                   // 17
        "    virtual void paint(PaintContext& ctx) = 0;\n"          // 18
        "    void undo() = delete;\n"                               // 19
        "    bool operator==(const CodeEditor& o) const { return false; }\n"
        "    Signal<bool, bool> undoRedoChanged;\n"
        "    ct::Function<bool(int)> lineFilterCb_;\n"
        "    int values_[3] = { f(1), 2, 3 };\n"
        "    struct FoldRange { int startLine, endLine; };\n"       // 24
        "    enum class Mode { A = 0, B };\n"                       // 25
        "};\n"                                                      // 26
        "\n"
        "Widget::Vec2f CodeEditor::sizeHint() const noexcept\n"     // 28
        "{\n"
        "    if (x) { return {1, 2}; }\n"
        "    return {200.f, 200.f};\n"
        "}\n"                                                       // 32
        "\n"
        "CodeEditor::CodeEditor() : TextEdit(\"\"), count_(f(2))\n" // 34
        "{\n"
        "}\n"                                                       // 36
        "\n"
        "static int helper(int a) { return a; }\n"                  // 38
        "int result = helper(3);\n"                                 // 39
        "auto lambda = [](int a) { return a; };\n"
        "extern \"C\" {\n"                                          // 41
        "void exported(void);\n"                                    // 42
        "}\n"
        "} // namespace retained\n"                                 // 44
        "}\n";                                                      // 45
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Braces);
    const Symbol* ns = find(symbols, "ig", SymbolKind::Namespace);
    const Symbol* inner = find(symbols, "retained", SymbolKind::Namespace);
    check(ns && inner && inner->parent == indexOf(symbols, ns) && ns->endLine == 45, "c++: nested namespaces");
    const Symbol* cls = find(symbols, "CodeEditor", SymbolKind::Class);
    check(cls && cls->parent == indexOf(symbols, inner) && cls->line == 6 && cls->endLine == 26, "c++: the class under its namespace, spanning to its closing brace");
    const Symbol* ctor = find(symbols, "CodeEditor", SymbolKind::Method);
    check(ctor && ctor->line == 9 && ctor->parent == indexOf(symbols, cls), "c++: a constructor declaration");
    check(find(symbols, "~CodeEditor", SymbolKind::Method) != nullptr, "c++: a destructor declaration");
    const Symbol* tmpl = find(symbols, "setHighlighter", SymbolKind::Method);
    check(tmpl && tmpl->line == 12 && tmpl->endLine == 17, "c++: a template method defined in the class");
    check(!has(symbols, "call") && !has(symbols, "T"), "c++: calls inside a body are not declarations");
    check(find(symbols, "paint", SymbolKind::Method) != nullptr, "c++: a pure virtual");
    check(find(symbols, "undo", SymbolKind::Method) != nullptr, "c++: a deleted method");
    check(!has(symbols, "f"), "c++: an initializer's call is not a declaration");
    const Symbol* range = find(symbols, "FoldRange", SymbolKind::Struct);
    check(range && range->parent == indexOf(symbols, cls), "c++: a nested struct");
    check(find(symbols, "Mode", SymbolKind::Enum) != nullptr, "c++: enum class");
    const Symbol* size = find(symbols, "CodeEditor::sizeHint", SymbolKind::Function);
    check(size && size->line == 28 && size->endLine == 32 && size->parent == indexOf(symbols, inner), "c++: an out-of-line definition with a qualified name");
    const Symbol* outCtor = find(symbols, "CodeEditor::CodeEditor", SymbolKind::Function);
    check(outCtor && outCtor->endLine == 36, "c++: a constructor with an initializer list");
    const Symbol* helperFn = find(symbols, "helper", SymbolKind::Function);
    check(helperFn && helperFn->signature == "(int a)", "c++: a function keeps its parameter list");
    check(ctor && ctor->signature == "()" && tmpl && tmpl->signature == "(Args&&... args)", "c++: constructors and templates too");
    check(!has(symbols, "lambda"), "c++: a lambda initializer is not a function");
    const Symbol* exported = find(symbols, "exported", SymbolKind::Function);
    check(exported && exported->parent == indexOf(symbols, inner), "c++: a declaration inside extern \"C\"");
    check(ig::syntax::enclosingSymbol(symbols, 30) == indexOf(symbols, size), "c++: a line inside a body");
    check(ig::syntax::enclosingSymbol(symbols, 15) == indexOf(symbols, tmpl), "c++: a line inside a method in the class");
}

// The same Java through the generic brace scan and through Java's own.
void testJava(SymbolSyntax syntax)
{
    const char* source =
        "package demo;\n"
        "import java.util.List;\n"
        "\n"
        "public class Account extends Base implements Runnable {\n"   // 3
        "    private final List<String> items = new ArrayList<>();\n"
        "    @Override\n"
        "    public void run() throws IOException {\n"                 // 6
        "        items.add(\"x\");\n"
        "    }\n"                                                      // 8
        "    public <T> List<T> map(Function<T> f) {\n"                // 9
        "        return null;\n"
        "    }\n"
        "    static { init(); }\n"
        "    interface Listener { void changed(int v); }\n"            // 13
        "    enum Kind { A, B }\n"                                     // 14
        "}\n";                                                         // 15
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), syntax);
    const Symbol* cls = find(symbols, "Account", SymbolKind::Class);
    check(cls && cls->line == 3 && cls->endLine == 15, "java: the class with extends and implements");
    const Symbol* run = find(symbols, "run", SymbolKind::Method);
    check(run && run->line == 6 && run->endLine == 8 && run->parent == indexOf(symbols, cls), "java: a method with an annotation and throws");
    check(!has(symbols, "Override") && !has(symbols, "ArrayList") && !has(symbols, "add") && !has(symbols, "init"), "java: annotations, new and calls are not declarations");
    check(find(symbols, "map", SymbolKind::Method) != nullptr, "java: a generic method");
    const Symbol* listener = find(symbols, "Listener", SymbolKind::Interface);
    const Symbol* changed = find(symbols, "changed", SymbolKind::Method);
    check(listener && changed && changed->parent == indexOf(symbols, listener), "java: an interface and its method");
    check(find(symbols, "Kind", SymbolKind::Enum) != nullptr, "java: an enum");
}

void testJavaScript()
{
    const char* source =
        "import { x } from './x.js';\n"
        "const PI = 3.14;\n"
        "function top(a, b) {\n"                      // 2
        "    return a + b;\n"
        "}\n"                                         // 4
        "const arrow = (a) => {\n"                    // 5
        "    return a * 2;\n"
        "};\n"                                        // 7
        "const short = a => a * 2;\n"
        "obj.handler = function(e) {\n"               // 9
        "    log(e);\n"
        "};\n"
        "class Shape {\n"                             // 12
        "    constructor(w) { this.w = w; }\n"        // 13
        "    get area() { return this.w; }\n"         // 14
        "    static make() { return new Shape(1); }\n"
        "    async load() { await fetch(`${this.w}`); }\n"
        "}\n"                                         // 17
        "if (PI > 3) {\n"
        "    function nested() { }\n"                 // 19
        "}\n"
        "top(1, 2);\n";
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Braces);
    const Symbol* top = find(symbols, "top", SymbolKind::Function);
    check(top && top->line == 2 && top->endLine == 4, "js: function declaration");
    int topCount = 0;
    for (size_t i = 0; i < symbols.size(); ++i)
        topCount += symbols[i].name == "top";
    check(topCount == 1, "js: a call at the top level is not a declaration");
    const Symbol* arrow = find(symbols, "arrow", SymbolKind::Function);
    check(arrow && arrow->line == 5 && arrow->endLine == 7, "js: an arrow function assigned to a const");
    check(!has(symbols, "short"), "js: an arrow without a block has no range to show");
    check(find(symbols, "handler", SymbolKind::Function) != nullptr, "js: obj.handler = function");
    const Symbol* shape = find(symbols, "Shape", SymbolKind::Class);
    const Symbol* ctor = find(symbols, "constructor", SymbolKind::Method);
    check(shape && ctor && ctor->parent == indexOf(symbols, shape) && ctor->line == 13, "js: a class and its constructor");
    check(find(symbols, "area", SymbolKind::Method) && find(symbols, "make", SymbolKind::Method) && find(symbols, "load", SymbolKind::Method), "js: getter, static and async methods");
    check(!has(symbols, "fetch") && !has(symbols, "log"), "js: calls in bodies are not declarations");
    check(find(symbols, "nested", SymbolKind::Function) != nullptr, "js: a function inside a top-level if");
}

void testGlsl()
{
    const char* source =
        "#version 450 core\n"
        "layout(location = 0) in vec3 position;\n"
        "uniform mat4 model;\n"
        "struct Light { vec3 color; float power; };\n"   // 3
        "float attenuate(float d) { return 1.0 / d; }\n" // 4
        "void main()\n"                                   // 5
        "{\n"
        "    gl_Position = model * vec4(position, 1.0);\n"
        "}\n";                                            // 8
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Braces);
    check(find(symbols, "Light", SymbolKind::Struct) != nullptr, "glsl: a struct");
    check(find(symbols, "attenuate", SymbolKind::Function) != nullptr, "glsl: a one-line function");
    const Symbol* mainFn = find(symbols, "main", SymbolKind::Function);
    check(mainFn && mainFn->line == 5 && mainFn->endLine == 8, "glsl: main with its brace on the next line");
    check(!has(symbols, "layout") && !has(symbols, "vec4"), "glsl: layout(...) and constructors are not functions");
}

void testLua()
{
    const char* source =
        "local M = {}\n"
        "-- function commented()\n"
        "--[[ function inBlock()\n"
        "end ]]\n"
        "function M.new(x)\n"                 // 4
        "    local self = { x = x }\n"
        "    if x then print(x) end\n"
        "    return self\n"
        "end\n"                               // 8
        "function M:area()\n"                 // 9
        "    local function square(v) return v * v end\n"  // 10
        "    for i = 1, 3 do square(i) end\n"
        "    return square(self.x)\n"
        "end\n"                               // 13
        "local helper = function(a)\n"        // 14
        "    return a\n"
        "end\n"                               // 16
        "M.cb = function() end\n"             // 17
        "do\n"
        "    local z = 1\n"
        "end\n"
        "return M\n";
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Lua);
    check(!has(symbols, "commented") && !has(symbols, "inBlock"), "lua: comments declare nothing");
    const Symbol* mnew = find(symbols, "M.new", SymbolKind::Method);
    check(mnew && mnew->line == 4 && mnew->endLine == 8, "lua: function M.new ... end, through an if ... end inside");
    const Symbol* area = find(symbols, "M:area", SymbolKind::Method);
    const Symbol* square = find(symbols, "square", SymbolKind::Function);
    check(area && square && square->parent == indexOf(symbols, area) && square->line == 10 && square->endLine == 10, "lua: a local function nested in a method, closed on its own line");
    check(area && area->endLine == 13, "lua: the method ends after the for ... end inside it");
    const Symbol* helper = find(symbols, "helper", SymbolKind::Function);
    check(helper && helper->line == 14 && helper->endLine == 16, "lua: local name = function");
    check(helper && helper->signature == "(a)" && mnew && mnew->signature == "(x)", "lua: the parameter lists");
    check(find(symbols, "M.cb", SymbolKind::Method) != nullptr, "lua: a.b = function");
    check(ig::syntax::enclosingSymbol(symbols, 19) == -1, "lua: a do block is not a symbol");
}

void testBlitz()
{
    const char* source =
        "; .fake\n"
        ".start\n"                               // 1
        "Global score, name$ = \"x\", pos#\n"    // 2
        "Const MAX = 10\n"                       // 3
        "Type Player\n"                          // 4
        "    Field x#, y#\n"                     // 5
        "    Field hp\n"
        "End Type\n"                             // 7
        "Function Update(dt#)\n"                 // 8
        "    If dt# > 1 Then\n"
        "        Return\n"
        "    EndIf\n"
        "End Function\n"                         // 12
        "Function Greet$(who$)\n"                // 13
        "    Return \"hi \" + who$\n"
        "End Function\n";                        // 15
    const ct::Vector<Symbol> symbols = ig::syntax::scanSymbols(ig::String(source), SymbolSyntax::Blitz);
    check(!has(symbols, "fake"), "blitz: a label in a comment does not count");
    const Symbol* label = find(symbols, "start", SymbolKind::Label);
    check(label && label->line == 1, "blitz: a .label");
    check(has(symbols, "score") && has(symbols, "name$") && has(symbols, "pos#"), "blitz: every Global name, with its sigil");
    check(find(symbols, "MAX", SymbolKind::Constant) != nullptr, "blitz: a Const");
    const Symbol* player = find(symbols, "Player", SymbolKind::Struct);
    const Symbol* hp = find(symbols, "hp", SymbolKind::Variable);
    check(player && hp && hp->parent == indexOf(symbols, player) && player->endLine == 7, "blitz: a Type with its Fields, to End Type");
    const Symbol* update = find(symbols, "Update", SymbolKind::Function);
    check(update && update->line == 8 && update->endLine == 12, "blitz: Function ... End Function, an EndIf inside does not close it");
    check(find(symbols, "Greet$", SymbolKind::Function) != nullptr, "blitz: a function with a return sigil");
    check(update && update->signature == "(dt#)", "blitz: the parameter list");
    check(ig::syntax::enclosingSymbol(symbols, 14) == indexOf(symbols, find(symbols, "Greet$", SymbolKind::Function)), "blitz: a line inside a function");
}

void testHighlightersPickTheScan()
{
    check(ig::syntax::PythonHighlighter().symbolSyntax() == SymbolSyntax::Indent, "python highlighter: indent scan");
    check(ig::syntax::CppHighlighter().symbolSyntax() == SymbolSyntax::Braces, "c++ highlighter: braces scan");
    check(ig::syntax::JavaHighlighter().symbolSyntax() == SymbolSyntax::Java, "java highlighter: java scan");
    check(ig::syntax::CSharpHighlighter().symbolSyntax() == SymbolSyntax::CSharp, "c# highlighter: c# scan");
    check(ig::syntax::JsHighlighter().symbolSyntax() == SymbolSyntax::Braces, "js highlighter: braces scan");
    check(ig::syntax::GlslHighlighter().symbolSyntax() == SymbolSyntax::Braces, "glsl highlighter: braces scan");
    check(ig::syntax::LuaHighlighter().symbolSyntax() == SymbolSyntax::Lua, "lua highlighter: lua scan");
    check(ig::syntax::BlitzHighlighter().symbolSyntax() == SymbolSyntax::Blitz, "blitz highlighter: blitz scan");
    ig::syntax::SyntaxLanguage lang;
    lang.name = "zenx";
    lang.symbols = SymbolSyntax::Indent;
    check(ig::syntax::DefinedHighlighter(lang).symbolSyntax() == SymbolSyntax::Indent, "a declared language names its scan");
    check(ig::syntax::scanSymbols(ig::String("def x():\n    pass\n"), SymbolSyntax::None).empty(), "no scan: no symbols");
}

// ---- SymbolIndex: after any edit, what a scan of the whole text gives ----

unsigned gSeed = 1;
int roll(int n)
{
    gSeed = gSeed * 1664525u + 1013904223u;
    return static_cast<int>((gSeed >> 8) % static_cast<unsigned>(n));
}

const char* const kBraceLines[] = { "namespace app", "{", "}", "class Foo", "class Bar : Foo {", "    void run(int a, int b)", "    {", "    }", "    int count = 0;",
    "    int count() const { return 1; }", "enum Kind { One, Two,", "Three", "}", "struct P { int x; int y; };", "/* a comment", "*/", "// class No {", "#define X \\",
    "    if (a > 0) {", "    } else {", "    call(a, \"}\");", "    var s = \"{\";", "", "", "using System;", "import java.util.List;", "package a.b;", "public record R(int A);",
    "    public string Name { get; set; }", "    public int Twice => 2 * x;", "foo.bar = function (a) {", "const f = (a) => {", "};", ")", "(", ";", "`", "    @Override", "namespace A.B;",
    "    x = new[] { 1, 2 };", "void f(int a,", "       int b);", "    [Flag]", "  ,", "\"\"\"" };
const char* const kIndentLines[] = { "class Foo:", "class Bar(Foo):", "    def run(self, a):", "    def stop(self):", "        self.speed = 1", "        self.count = 2", "        self.speed += 1",
    "def main():", "    x = 1", "LIMIT = 3", "LIMIT = 4", "    size: int = 2", "import os, sys", "from a.b import c", "# a comment", "", "\"\"\"", "    '''", "        def inner():", "            pass",
    "        class Deep:", "if x:", "    else:", "async def go():" };
const char* const kLuaLines[] = { "function a.b:c(x)", "local function f()", "x = function(a)", "end", "if a then", "for i = 1, 2 do", "while true do", "repeat", "until x", "--[[", "]]", "-- function no()",
    "  return 1", "", "local t = { f = function() end }", "[[" };
const char* const kBlitzLines[] = { "Function Run(a, b$)", "End Function", "Type Ship", "Field x#, y#", "End Type", "Global a, b$ = \"x,y\"", "Const N = 3", ".again", "; Function No()", "", "EndFunction", "  Print a" };

bool sameSymbols(const ct::Vector<Symbol>& a, const ct::Vector<Symbol>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); ++k)
        if (a[k].kind != b[k].kind || !(a[k].name == b[k].name) || a[k].line != b[k].line || a[k].endLine != b[k].endLine || a[k].indent != b[k].indent ||
                a[k].parent != b[k].parent || !(a[k].signature == b[k].signature))
            return false;
    return true;
}

void testIndex(SymbolSyntax syntax, const char* const* pool, int poolSize, const char* name)
{
    int wrong = 0;
    long read = 0, whole = 0;
    for (int run = 0; run < 24 && !wrong; ++run)
    {
        gSeed = static_cast<unsigned>(run + 1) * 7919u;
        ct::Vector<ig::String> lines;
        const int size = run % 3 == 0 ? roll(40) : 600 + roll(900);
        for (int k = 0; k < size; ++k) lines.push_back(pool[roll(poolSize)]);
        ig::syntax::SymbolIndex index;
        index.update(lines, syntax);
        for (int edit = 0; edit < 60 && !wrong; ++edit)
        {
            // Several changes at once now and then, as a replace of everything makes.
            for (int part = roll(6) == 0 ? 3 : 1; part > 0; --part)
            {
                const int count = static_cast<int>(lines.size());
                const int at = roll(count + 1);
                const int removed = roll(3) == 0 ? 0 : (roll(12) == 0 ? roll(count - at + 1) : (at < count ? 1 : 0));
                const int inserted = roll(4) == 0 ? roll(12) == 0 ? roll(300) : roll(4) : removed == 1 ? 1 : 0;
                lines.erase(lines.begin() + at, lines.begin() + at + removed);
                for (int k = 0; k < inserted; ++k) lines.insert(lines.begin() + at + k, ig::String(pool[roll(poolSize)]));
                index.linesChanged(at, removed, inserted);
            }
            if (!sameSymbols(index.update(lines, syntax), ig::syntax::scanSymbols(lines, syntax))) ++wrong;
            read += index.linesRead();
            whole += static_cast<long>(lines.size());
        }
    }
    printf("  %s: %ld of %ld lines read\n", name, read, whole);
    check(wrong == 0, name);
}

void testIndexFollowsEdits()
{
#define POOL(a) a, static_cast<int>(sizeof(a) / sizeof(a[0]))
    testIndex(SymbolSyntax::Braces, POOL(kBraceLines), "the index follows edits: braces");
    testIndex(SymbolSyntax::CSharp, POOL(kBraceLines), "the index follows edits: C#");
    testIndex(SymbolSyntax::Java, POOL(kBraceLines), "the index follows edits: Java");
    testIndex(SymbolSyntax::Indent, POOL(kIndentLines), "the index follows edits: indentation");
    testIndex(SymbolSyntax::Lua, POOL(kLuaLines), "the index follows edits: Lua");
    testIndex(SymbolSyntax::Blitz, POOL(kBlitzLines), "the index follows edits: Blitz");
#undef POOL
}

const char* const pieces[] = { "a=b*7;", "function f(a,b){return a+b}", "class C{m(){return 1}n(x){}}", "var g=(a)=>{h(a)};", "if(x){y()}", "{", "}", "}",
    "(", ")", "/*", "*/", "/* c */", "`", "`t`", "\"s\"", "\"", "'", "\\", "#", " ", "  ", "namespace N{", "struct S;", "void go(int a);", "int v=0;", "=", "::", "~", "x",
    "enum class E{A,B};", "foo.bar=function(){};", ",", ":", "\xC3\xA7", "void k(", "0x1f" };

const char* const managedPieces[] = { "a=b*7;", "class C{int P{get;set;} void M(int a){var x=a<b;}}", "enum E{A,B}", "void F(List<int> a,string s=\"x\"){return;}", "if(x){y();}",
    "{", "}", "}", "(", ")", "/*", "*/", "/* c */", "\"\"\"", "\"s\"", "\"", "'", "\\", "#", " ", "  ", "namespace N{", "record R(int A);", "int P=>1;", "=", "<", ">", "@", "$\"a{b}c\"",
    "$\"", "@\"", "[Attr]", "[", "]", ",", ":", "from x in y select x;", "interface I{void Go();}", "\xC3\xA7", "set", "value", "=>", "import a.b;", "using A;", "@Override ", "->",
    "                    " };
const char* const luaPieces[] = { "a=b*7 ", "function f(a,b) return a+b end ", "local g=function(x) h(x) end ", "if x then y() end ", "t={a=1,b=2} ", "function a.b:c() end ", "end ", "function ",
    "(", ")", "--[[", "]]", "[[", "--", "\"s\"", "\"", "'", "\\", "for i=1,2 do ", "while x do ", "repeat ", "until x ", "=", ".", ":", " ", "x", "local ", "f", "                    ", "do ", "-", "[" };
const char* const pythonPieces[] = { "a = b * 7, ", "f(a, b) ", "[1, 2, 3], ", "'s' ", "self.x = 1 ", "\"\"\"", "'''", "\"", "'", "#", "@", "(", ")", "\\", " ", "def f(a): ", "class C: ", ":", "=",
    "import a ", "x", "1e5 ", ".", "                    ", "self.y=2 " };
const char* const blitzPieces[] = { "a = b * 7 ", "f(a, b) ", "Local x% = 1 ", "Function f(a) ", "\"s\" ", "\"", ";", "'", "rem", "Rem ", "1", "$FF ", "%101 ", "$", "%", "#", "(", ")", " ", "x", ".", "=",
    "                    " };

struct Pool
{
    const char* const* text;
    int count;
    int tame; // the first ones leave the scanner as they found it
};
#define POOL(a, tame) { a, static_cast<int>(sizeof(a) / sizeof(a[0])), tame }
const Pool kBrace = POOL(pieces, 5), kManaged = POOL(managedPieces, 5), kLua = POOL(luaPieces, 6), kPython = POOL(pythonPieces, 5), kBlitz = POOL(blitzPieces, 4);
#undef POOL

// An edit somewhere in a line, near the last one most times.
ig::String edited(const ig::String& line, const Pool& pool, size_t& place, int most)
{
    if (roll(4) == 0) place = static_cast<size_t>(roll(static_cast<int>(line.size()) + 1));
    if (place > line.size()) place = line.size();
    ig::String next = line.substr(0, place);
    size_t rest = place;
    if (roll(3) == 0) rest += static_cast<size_t>(roll(roll(20) == 0 ? most : 12));
    else next += pool.text[roll(pool.count)];
    const size_t typed = next.size();
    if (rest < line.size()) next += line.substr(rest);
    place = typed;
    return next;
}

// Minified code: edits inside one very long line, between lines that open and close blocks around it.
void testIndexInLongLine(SymbolSyntax syntax, const Pool& pool, const char* name)
{
    int wrong = 0;
    for (int run = 0; run < 24 && !wrong; ++run)
    {
        gSeed = static_cast<unsigned>(run + 1) * 104729u;
        ct::Vector<ig::String> lines;
        const bool lua = syntax == SymbolSyntax::Lua;
        if (run % 2) lines.push_back(lua ? "function outer()" : "namespace App {");
        if (run % 4 == 3) lines.push_back(lua ? "local x =" : "class Outer {");
        const int at = static_cast<int>(lines.size());
        ig::String text;
        if (run % 5 == 0) text = ig::String(5000, ' ');
        while (text.size() < static_cast<size_t>(9000 + 700 * run)) text += pool.text[roll(run % 3 == 0 ? pool.count : pool.tame)];
        lines.push_back(text);
        lines.push_back(lua ? "end" : "}");
        lines.push_back(lua ? "function after() end" : "void after() { }");
        lines.push_back(lua ? "end" : "}");
        ig::syntax::SymbolIndex index;
        index.update(lines, syntax);
        size_t place = 0;
        for (int edit = 0; edit < 80 && !wrong; ++edit)
        {
            lines[static_cast<size_t>(at)] = edited(lines[static_cast<size_t>(at)], pool, place, 9000);
            index.linesChanged(at, 1, 1);
            if (!sameSymbols(index.update(lines, syntax), ig::syntax::scanSymbols(lines, syntax))) ++wrong;
        }
    }
    check(wrong == 0, name);
}

// The colours of a line after an edit in it are those of the line read whole, and so is what it folds.
void testColoursFollowEdits(ig::syntax::SyntaxHighlighter* h, const Pool& pool, const char* opener, const char* name)
{
    using Highlighter = ig::syntax::SyntaxHighlighter;
    int wrong = 0, followed = 0, edits = 0;
    for (int run = 0; run < 36; ++run)
    {
        gSeed = static_cast<unsigned>(run + 1) * 15485863u;
        ig::String line;
        const size_t size = static_cast<size_t>(200 + 170 * run);
        while (line.size() < size) line += pool.text[roll(run % 3 == 0 ? pool.count : pool.tame)];
        const int above = run % 7 == 6 ? h->highlightLine(0, opener, 0).state : 0; // (a comment that goes on from the line above)
        Highlighter::HighlightResult now = h->highlightLine(0, line, above);
        Highlighter::LineMarks marks;
        size_t place = 0;
        for (int edit = 0; edit < 60; ++edit, ++edits)
        {
            const ig::String next = edited(line, pool, place, 900);
            const Highlighter::HighlightResult whole = h->highlightLine(0, next, above);
            if (h->highlightEdited(line, next, above, now.spans, now.state, marks))
            {
                ++followed;
                bool same = now.state == whole.state && now.spans.size() == whole.spans.size();
                for (size_t k = 0; same && k < whole.spans.size(); ++k)
                    same = now.spans[k].startCol == whole.spans[k].startCol && now.spans[k].endCol == whole.spans[k].endCol && now.spans[k].type == whole.spans[k].type;
                same = same && (!marks.folds || marks.braces == h->foldDelta(0, next));
                if (!same) ++wrong;
            }
            else
                marks.clear();
            now = whole;
            line = next;
        }
    }
    check(wrong == 0, name);
    check(followed > edits / 3, "most edits are followed");
    delete h;
}

void testLongLines()
{
    testIndexInLongLine(SymbolSyntax::Braces, kBrace, "symbols in a very long line: braces");
    testIndexInLongLine(SymbolSyntax::CSharp, kManaged, "symbols in a very long line: C#");
    testIndexInLongLine(SymbolSyntax::Java, kManaged, "symbols in a very long line: Java");
    testIndexInLongLine(SymbolSyntax::Lua, kLua, "symbols in a very long line: Lua");
    using ig::syntax::makeHighlighterForFile;
    testColoursFollowEdits(makeHighlighterForFile("a.cpp"), kBrace, "/*", "colours after an edit: C++");
    testColoursFollowEdits(makeHighlighterForFile("a.js"), kBrace, "/*", "colours after an edit: JavaScript");
    testColoursFollowEdits(makeHighlighterForFile("a.frag"), kBrace, "/*", "colours after an edit: GLSL");
    testColoursFollowEdits(makeHighlighterForFile("a.cs"), kManaged, "/*", "colours after an edit: C#");
    testColoursFollowEdits(makeHighlighterForFile("a.java"), kManaged, "/*", "colours after an edit: Java");
    testColoursFollowEdits(makeHighlighterForFile("a.lua"), kLua, "--[[", "colours after an edit: Lua");
    testColoursFollowEdits(makeHighlighterForFile("a.py"), kPython, "\"\"\"", "colours after an edit: Python");
    testColoursFollowEdits(makeHighlighterForFile("a.bb"), kBlitz, "", "colours after an edit: Blitz");
    ig::syntax::SyntaxLanguage own;
    own.name = "Own";
    own.rawQuote = '`';
    own.verbatimPrefix = "@\"";
    own.keywords.push_back("return");
    testColoursFollowEdits(new ig::syntax::DefinedHighlighter(own), kManaged, "/*", "colours after an edit: a declared language");
}

// A letter typed in a long file reads what is near it, not the file.
void testIndexReadsLittle()
{
    ct::Vector<ig::String> lines;
    lines.push_back("namespace App {");
    for (int c = 0; c < 2000; ++c)
    {
        char text[64];
        snprintf(text, sizeof text, "class C%d {", c);
        lines.push_back(text);
        lines.push_back("    int size;");
        lines.push_back("    void Run(int a) {");
        lines.push_back("        call(a);");
        lines.push_back("    }");
        lines.push_back("}");
    }
    lines.push_back("}");
    for (SymbolSyntax syntax: { SymbolSyntax::Braces, SymbolSyntax::CSharp, SymbolSyntax::Java })
    {
        ig::syntax::SymbolIndex index;
        index.update(lines, syntax);
        check(index.linesRead() == static_cast<int>(lines.size()), "the first scan reads it all");
        lines[4] = "        call(ab);";
        index.linesChanged(4, 1, 1);
        index.update(lines, syntax);
        check(index.linesRead() <= 400, "a letter at the top reads a few lines");
        lines[6001] = "class Renamed {";
        index.linesChanged(6001, 1, 1);
        check(sameSymbols(index.update(lines, syntax), ig::syntax::scanSymbols(lines, syntax)), "and the symbols are right");
        check(index.linesRead() <= 400, "a name in the middle too");
        index.update(lines, syntax);
        check(index.linesRead() == 0, "nothing changed, nothing read");
    }
}

} // namespace

int main()
{
    testPython();
    testPythonValues();
    testCpp();
    testJava(SymbolSyntax::Braces);
    testJava(SymbolSyntax::Java);
    testJavaScript();
    testGlsl();
    testLua();
    testBlitz();
    testHighlightersPickTheScan();
    testIndexFollowsEdits();
    testLongLines();
    testIndexReadsLittle();
    if (gFailures)
        printf("%d failure(s)\n", gFailures);
    else
        printf("symbols: all checks passed\n");
    return gFailures == 0 ? 0 : 1;
}
