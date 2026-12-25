// What is kept to make long lines and long lists cheap gives the same result as working it out again: widths, the letters drawn, the
// colours of a long line, the UTF-8 and grapheme steps, the hit test, the widths of the nodes, the rows taken away all at once.
#include "RetainedHarness.hpp"

#include <igui/widgets/AudioWidgets.hpp>
#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/ChartWidget.hpp>
#include <igui/widgets/ChartWidgets.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/NodeEditor.hpp>
#include <igui/widgets/ScrollWidgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/Utf8.hpp>

using namespace rh;

namespace
{

const char* const kPieces[] = { "a", "W", " ", "fi", "AV", "To", ".", "\xC3\xA7", "e\xCC\x81", "\xE2\x82\xAC", "\xE4\xB8\xAD",
    "\xF0\x9F\x98\x80", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", "\xF0\x9F\x87\xB5\xF0\x9F\x87\xB9", "the quick brown fox ", "0123456789" };

String randomText(Rng& rng, size_t size, bool plain, bool lines)
{
    String s;
    while (s.size() < size)
    {
        if (lines && rng.chance(1)) s += "\n";
        s += kPieces[plain ? rng.below(7) : rng.below(16)];
    }
    return s;
}

// ── UTF-8 ────────────────────────────────────────────────────────────

int slowLength(const String& s, size_t to)
{
    int n = 0;
    for (size_t at = 0; at < to; at += static_cast<size_t>(utf8CharLen(s.c_str() + at))) ++n;
    return n;
}

size_t slowPrevious(const String& s, size_t byte)
{
    size_t start = 0, at = 0;
    while (at < byte)
    {
        start = at;
        at = ig::detail::graphemeNext(s, at);
    }
    return start;
}

void testUtf8()
{
    Rng rng(11);
    bool length = true, offset = true, previous = true, step = true;
    for (int round = 0; round < 300; ++round)
    {
        String s = randomText(rng, static_cast<size_t>(rng.below(220)), rng.chance(30), true);
        // Bytes that are not UTF-8, for the steps back (they must agree on them too)
        String broken = s;
        for (int i = rng.below(3); i > 0 && broken.size() > 0; --i)
            broken[static_cast<size_t>(rng.below(static_cast<int>(broken.size())))] = static_cast<char>(rng.below(255) + 1);
        for (size_t b = 0; b <= broken.size(); ++b)
            previous = previous && ig::detail::graphemePrevious(broken, b) == slowPrevious(broken, b);

        const int n = slowLength(s, s.size());
        length = length && utf8Length(s) == n;
        size_t at = 0;
        for (int i = 0; i <= n; ++i)
        {
            offset = offset && utf8ByteOffset(s, i) == at;
            step = step && utf8GraphemeStep(s, i, true) == slowLength(s, ig::detail::graphemeNext(s, at));
            step = step && utf8GraphemeStep(s, i, false) == slowLength(s, slowPrevious(s, at));
            if (at < s.size()) at += static_cast<size_t>(utf8CharLen(s.c_str() + at));
        }
        offset = offset && utf8ByteOffset(s, n + 5) == s.size() && utf8ByteOffset(s, -1) == 0;
    }
    check(length, "utf8Length counts as letter by letter");
    check(offset, "utf8ByteOffset as letter by letter");
    check(previous, "graphemePrevious as from the start of the text");
    check(step, "utf8GraphemeStep as from the start of the text");
}

// ── Measuring ────────────────────────────────────────────────────────

Vec2 slowSize(DrawList& list, const Font& font, const String& s, float scale)
{
    const bool kern = list.kerning() == DrawList::Kerning::All || (list.kerning() == DrawList::Kerning::Dynamic && font.isDynamic());
    float width = 0, widest = 0;
    int lines = 1;
    uint32_t previous = 0;
    for (size_t at = 0; at < s.size();)
    {
        int len = 1;
        const uint32_t cp = utf8Decode(s.c_str() + at, len);
        at += static_cast<size_t>(len);
        if (cp == '\n')
        {
            widest = maxf(widest, width);
            width = 0;
            previous = 0;
            ++lines;
            continue;
        }
        const FontGlyph* g = font.findGlyph(cp);
        if (!g) continue;
        if (kern && previous) width += font.pairKerning(previous, cp) * scale;
        width += g->advanceX * scale;
        previous = cp;
    }
    return { maxf(widest, width), font.lineHeight() * scale * static_cast<float>(lines) };
}

bool sameSize(DrawList& list, const Font& font, const String& s, float scale)
{
    const Vec2 a = list.calcTextSize(font, s.c_str(), scale), b = slowSize(list, font, s, scale);
    return fabsf(a.x - b.x) < 0.01f && fabsf(a.y - b.y) < 0.01f;
}

void testMeasure()
{
    Harness h;
    DrawList list;
    const Font& font = *h.font();
    Rng rng(7);
    for (int mode = 0; mode < 2; ++mode)
    {
        list.setKerning(mode ? DrawList::Kerning::All : DrawList::Kerning::Dynamic);
        bool edits = true, prefixes = true, turns = true;
        for (int round = 0; round < 12; ++round)
        {
            String s = randomText(rng, 900u + static_cast<size_t>(rng.below(6000)), round % 3 == 0, round % 2 == 0);
            String other = randomText(rng, 3000, false, false);
            for (int i = 0; i < 25; ++i)
            {
                // an edit somewhere: a letter in, some out, one changed for another
                const int n = utf8Length(s);
                const size_t b0 = utf8ByteOffset(s, rng.below(n + 1));
                const size_t b1 = rng.chance(50) ? b0 : utf8ByteOffset(s, utf8Length(s.c_str(), b0) + rng.below(4));
                String next = s.substr(0, b0);
                if (rng.chance(70)) next += kPieces[rng.below(16)];
                next += s.substr(b1);
                s = next;
                edits = edits && sameSize(list, font, s, 1.0f);
                prefixes = prefixes && sameSize(list, font, s.substr(0, utf8ByteOffset(s, rng.below(utf8Length(s) + 1))), 1.0f);
                turns = turns && sameSize(list, font, other, 1.0f) && sameSize(list, font, s, i % 2 ? 1.0f : 1.7f);
                if (rng.chance(20)) NewFrame();
            }
        }
        check(edits, "the width of a long text after each edit");
        check(prefixes, "the width up to a place in a long text");
        check(turns, "several long texts and scales in turn");
    }

    // The sizes around where a text starts to be long and where its blocks end
    bool edges = true;
    for (size_t size = 1015; size < 1035; ++size) edges = edges && sameSize(list, font, String(size, 'x') + "\xE2\x82\xAC", 1.0f);
    for (size_t size = 1525; size < 1545; ++size) edges = edges && sameSize(list, font, String(size, 'x') + "\xF0\x9F\x98\x80\n.", 1.0f);
    check(edges, "a long letter across the end of a block");

    // Another font at the same address
    const String s = randomText(rng, 5000, true, false);
    FontAtlas atlas;
    atlas.addFontDefault(14.0f);
    atlas.build();
    check(sameSize(list, atlas.defaultFont(), s, 1.0f), "the width with another atlas");
    atlas.addFontDefault(31.0f);
    atlas.build();
    check(sameSize(list, atlas.defaultFont(), s, 1.0f), "the width after the atlas was built again");
}

// ── Drawing ──────────────────────────────────────────────────────────

struct Quad
{
    float x0, y0, x1, y1, u, v;
};

// The letters of a list that reach the clip
void lettersIn(const DrawList& list, const Rect& clip, ct::Vector<Quad>& out)
{
    out.clear();
    const ct::Vector<DrawVertex>& v = list.vertices();
    for (size_t i = 0; i + 3 < v.size(); i += 4)
    {
        Quad q = { v[i].x, v[i].y, v[i].x, v[i].y, 1e9f, 1e9f };
        for (size_t k = i; k < i + 4; ++k)
        {
            q.x0 = minf(q.x0, v[k].x);
            q.y0 = minf(q.y0, v[k].y);
            q.x1 = maxf(q.x1, v[k].x);
            q.y1 = maxf(q.y1, v[k].y);
            q.u = minf(q.u, v[k].u);
            q.v = minf(q.v, v[k].v);
        }
        if (q.x1 > clip.x && q.x0 < clip.x + clip.w) out.push_back(q);
    }
}

// Each letter of `a` that is not cut by the clip is in `b`. (Adding up thousands of widths from another start rounds a little differently.)
bool allIn(const ct::Vector<Quad>& a, const ct::Vector<Quad>& b, const Rect& clip)
{
    for (const Quad& q: a)
    {
        if (q.x0 < clip.x + 1.0f || q.x1 > clip.x + clip.w - 1.0f) continue;
        bool found = false;
        for (const Quad& o: b)
            found = found || (fabsf(q.x0 - o.x0) < 0.25f && fabsf(q.x1 - o.x1) < 0.25f && fabsf(q.y0 - o.y0) < 0.01f &&
                                     q.u == o.u && q.v == o.v);
        if (!found) return false;
    }
    return true;
}

void testDraw()
{
    Harness h;
    const Font& font = *h.font();
    const float same[6] = { 1, 0, 0, 1, 0, 0 };
    const Rect clip(20, 10, 300, 40);
    Rng rng(5);
    DrawList fast, whole; // (under a transform a text is always drawn whole)
    fast.setTextSnapping(false);
    whole.setTextSnapping(false);
    ct::Vector<Quad> a, b;
    bool equal = true, few = true, some = true;
    for (int round = 0; round < 60; ++round)
    {
        const String s = randomText(rng, 1100u + static_cast<size_t>(rng.below(5000)), round % 2 == 0, false);
        fast.clear();
        const float width = fast.calcTextSize(font, s.c_str()).x;
        const float x = round % 5 == 0 ? clip.x : clip.x + 200.0f - floorf(rng.unit() * width);
        // twice: the first may put letters on the atlas's page
        for (int pass = 0; pass < 2; ++pass)
        {
            fast.clear();
            whole.clear();
            fast.pushClip(clip);
            whole.pushClip(clip);
            whole.pushTransform(same);
            whole.addText(font, { x, 15.0f }, Color(255, 255, 255, 255), s.c_str());
            fast.addText(font, { x, 15.0f }, Color(255, 255, 255, 255), s.c_str());
            whole.popTransform();
        }
        lettersIn(fast, clip, a);
        lettersIn(whole, clip, b);
        some = some && a.size() > 5;
        few = few && fast.vertices().size() < 4 * 900;
        equal = equal && allIn(a, b, clip) && allIn(b, a, clip);
    }
    check(some, "the clip shows letters");
    check(equal, "a long line shows the same letters at the same places");
    check(few, "a long line makes no letters far from the clip");
}

// ── Colours of a long line ───────────────────────────────────────────

// Each span carries its number in its colour and starts with an 'm': where that letter is tells where the span was drawn.
void testColours(bool tabs)
{
    Harness h(800, 300);
    Rng rng(tabs ? 3 : 4);
    String text;
    ct::Vector<TextEdit::ColorSpan> spans;
    ct::Vector<int> starts;
    int col = 0;
    while (col < 6000)
    {
        TextEdit::ColorSpan sp;
        sp.startCol = col;
        const int n = static_cast<int>(spans.size());
        sp.color = Color(static_cast<u8>(n & 255), static_cast<u8>(n >> 8), 7, 255);
        String word = "m";
        for (int i = rng.below(5); i >= 0; --i) word += rng.chance(20) ? "\xC3\xA7" : "a";
        text += word;
        col += utf8Length(word);
        sp.endCol = col;
        spans.push_back(sp);
        starts.push_back(sp.startCol);
        if (rng.chance(60))
        {
            text += tabs && rng.chance(30) ? "\t" : " b";
            col = utf8Length(text);
        }
    }
    TextEdit* edit = h.root()->createChild<TextEdit>(text);
    edit->setRect({ 0, 0, 800, 300 });
    edit->setSyntaxSpanCallback([&](int, const String&) { return &spans; });
    h.app.setFocused(edit);
    DrawList measure;

    bool placed = true, complete = true;
    const int places[] = { 0, 40, col / 3, col / 2, col - 30, col, 900, 10 };
    for (int place: places)
    {
        edit->setCursorPos(0, place);
        h.frames(2);
        ct::Vector<float> seen;
        seen.resize(spans.size());
        for (float& x: seen) x = 1e9f;
        for (const DrawPass& pass: GetDrawData()->passes)
        for (const DrawVertex& p: pass.list->vertices())
        {
            if (p.color.b != 7 || p.color.a != 255) continue;
            const size_t n = p.color.r + p.color.g * 256u;
            if (n < seen.size()) seen[n] = minf(seen[n], p.x);
        }
        float origin = 1e9f;
        int first = -1, last = -1;
        for (size_t n = 0; n < seen.size(); ++n)
        {
            if (seen[n] > 1e8f || seen[n] < 60.0f || seen[n] > 740.0f) continue;
            String before;
            int vis = 0;
            for (size_t at = 0, end = utf8ByteOffset(text, starts[n]); at < end;)
            {
                const int len = utf8CharLen(text.c_str() + at);
                if (text[at] == '\t')
                    do before += " ";
                    while (++vis % edit->tabSize());
                else
                {
                    before += text.substr(at, static_cast<size_t>(len));
                    ++vis;
                }
                at += static_cast<size_t>(len);
            }
            const float o = seen[n] - measure.calcTextSize(*h.font(), before.c_str()).x;
            if (first < 0)
            {
                origin = o;
                first = static_cast<int>(n);
            }
            placed = placed && fabsf(o - origin) < 1.0f;
            complete = complete && (last < 0 || last + 1 == static_cast<int>(n));
            last = static_cast<int>(n);
        }
        complete = complete && first >= 0 && (place == 10 || last - first > 5);
    }
    check(placed, tabs ? "colours of a long line with tabs: in their place" : "colours of a long line: in their place");
    check(complete, tabs ? "colours of a long line with tabs: all there" : "colours of a long line: all there");
}

// Typing in a long line of code draws what the same text draws when nothing of it was known before.
void testCodeTyping()
{
    Harness h(900, 300);
    Rng rng(9);
    const char* const words[] = { "x = 7;", "/*", "*/", "\"", "f(a)", "return ", "{", "}", "\xC3\xA7", " ", "//", "int" };
    const char* const files[] = { "a.cpp", "a.js", "a.cpp", "a.cs", "a.java", "a.lua", "a.py" };
    for (int round = 0; round < 7; ++round)
    {
        CodeEditor* e = h.root()->createChild<CodeEditor>();
        e->setRect({ 0, 0, 900, 300 });
        e->setHighlighterForFile(files[round]);
        e->setAutocompleteEnabled(false);
        e->setBracketPairColors(round == 2);
        String line;
        while (line.size() < 9000) line += "if (a) { b(\"t\", 12); } // c */ int d = e; /* f */ ";
        while (line.find("//") != String::npos) line.erase(line.find("//"), 2);
        e->setText("int before;\n" + line + "\nint after; /* */ \"t\"");
        h.relayout();
        h.app.setFocused(e);
        bool same = true;
        for (int edit = 0; edit < 60; ++edit)
        {
            if (edit % 6 == 0) e->setCursorPos(1, rng.below(9000));
            if (rng.chance(25)) h.key(Key::Backspace);
            else h.type(words[rng.below(12)]);
            h.frame();
            ct::Vector<DrawVertex> typed;
            for (const DrawPass& pass: GetDrawData()->passes)
                for (const DrawVertex& v: pass.list->vertices()) typed.push_back(v);
            e->setHighlighterForFile(files[round]); // (forgets the colours)
            h.frame();
            size_t n = 0;
            for (const DrawPass& pass: GetDrawData()->passes)
                for (const DrawVertex& v: pass.list->vertices())
                {
                    same = same && n < typed.size() && typed[n].x == v.x && typed[n].y == v.y && typed[n].u == v.u && typed[n].v == v.v &&
                            typed[n].color.r == v.color.r && typed[n].color.g == v.color.g && typed[n].color.b == v.color.b;
                    ++n;
                }
            same = same && n == typed.size() && n > 400;
        }
        check(same, "typing in a long line of code draws the same as reading it again");
        h.root()->removeChild(e);
        h.frame();
    }
}

// ── Piano roll ───────────────────────────────────────────────────────

struct Drawn
{
    ct::Vector<DrawVertex> vertices;
    explicit Drawn(Harness& h)
    {
        h.frame();
        for (const DrawPass& pass: GetDrawData()->passes)
            for (const DrawVertex& v: pass.list->vertices()) vertices.push_back(v);
    }
    bool operator==(const Drawn& o) const
    {
        bool same = vertices.size() == o.vertices.size();
        for (size_t i = 0; same && i < vertices.size(); ++i)
        {
            const DrawVertex &a = vertices[i], &b = o.vertices[i];
            same = a.x == b.x && a.y == b.y && a.color.r == b.color.r && a.color.g == b.color.g && a.color.b == b.color.b && a.color.a == b.color.a;
        }
        return same;
    }
};

// The topmost note at a place, looked for in all of them.
int noteAt(const PianoRoll& roll, const Rect& ga, float start, float end, int high, float rowH, float x, float y)
{
    for (int i = static_cast<int>(roll.notes().size()) - 1; i >= 0; --i)
    {
        const PianoNote& n = roll.notes()[static_cast<size_t>(i)];
        const float left = ga.x + (n.start - start) / (end - start) * ga.w;
        const float right = ga.x + (n.start + n.length - start) / (end - start) * ga.w;
        const float top = ga.y + static_cast<float>(high - 1 - n.pitch) * rowH + 1.0f;
        if (x >= left && x <= left + (right - left - 1.0f > 4.0f ? right - left - 1.0f : 4.0f) && y >= top && y <= top + rowH - 2.0f) return i;
    }
    return -1;
}

void testManyNotes()
{
    // A roll that is edited, scrolled and played draws what one made anew with its notes does, and a press finds the same note
    Harness h(400, 240);
    Rng rng(21);
    bool same = true, sameNote = true;
    int pressed = 0;
    for (int round = 0; round < 6; ++round)
    {
        PianoRoll* roll = h.root()->createChild<PianoRoll>();
        roll->setRect({ 0, 0, 400, 240 });
        roll->setKeyWidth(40.0f);
        roll->setRowHeight(12.0f);
        const int count = round < 2 ? 3000 : 9000;
        const bool inOrder = round % 2 == 0;
        for (int i = 0; i < count; ++i)
            roll->addNote(40 + rng.below(40), inOrder ? static_cast<float>(i) * 0.03f : static_cast<float>(rng.below(3000)) * 0.1f,
                    0.1f + 0.1f * static_cast<float>(rng.below(20)), 0.1f * static_cast<float>(rng.below(11)));
        float from = 0.0f, to = 300.0f, head = 0.0f;
        int low = 48;
        bool lane = false, shown = false;
        roll->setTimeRange(from, to);
        roll->setPitchRange(low, low + 20);
        int clicked = -1;
        roll->onNoteClicked.connect([&clicked](int i) { clicked = i; });
        for (int step = 0; step < 60; ++step)
        {
            const int n = static_cast<int>(roll->notes().size());
            switch (rng.below(9))
            {
            case 0: roll->addNote(40 + rng.below(40), static_cast<float>(rng.below(300)), 2.0f, 1.0f); break;
            case 1: roll->removeNote(rng.below(n)); break;
            case 2: roll->setNoteVelocity(rng.below(n), 0.1f * static_cast<float>(rng.below(11))); break;
            case 3:
                from = static_cast<float>(rng.below(250));
                to = from + (rng.chance(40) ? 4.0f : 250.0f);
                break;
            case 4: low = 40 + rng.below(20); break;
            case 5: lane = !lane; break;
            case 6: shown = !shown; break;
            case 7:
            {
                const float x = 41.0f + static_cast<float>(rng.below(350)), y = 1.0f + static_cast<float>(rng.below(100));
                const int want = noteAt(*roll, Rect(40, 0, 360, 240), from, to, low + 20, 12.0f, x, y);
                if (want < 0) break;
                clicked = -1;
                h.moveTo(x, y);
                h.down();
                sameNote = sameNote && clicked == want;
                ++pressed;
                h.moveTo(x + 30.0f, y + 20.0f);
                h.frame();
                h.moveTo(x + 60.0f, y);
                h.up();
                break;
            }
            default: head = static_cast<float>(rng.below(300)); break;
            }
            roll->setTimeRange(from, to);
            roll->setPitchRange(low, low + 20);
            roll->setShowVelocityLane(lane);
            roll->setShowVelocity(shown);
            roll->setPlayhead(head);
            h.moveTo(5.0f, 5.0f);
            h.frame();
            const Drawn kept(h);
            PianoRoll* anew = h.root()->createChild<PianoRoll>();
            anew->setRect({ 0, 0, 400, 240 });
            anew->setKeyWidth(40.0f);
            anew->setRowHeight(12.0f);
            for (const PianoNote& note: roll->notes()) anew->addNote(note.pitch, note.start, note.length, note.velocity);
            anew->setTimeRange(from, to);
            anew->setPitchRange(low, low + 20);
            anew->setShowVelocityLane(lane);
            anew->setShowVelocity(shown);
            anew->setPlayhead(head);
            roll->setVisible(false);
            const Drawn fresh(h);
            same = same && kept == fresh && kept.vertices.size() > 100;
            h.root()->removeChild(anew);
            roll->setVisible(true);
        }
        h.root()->removeChild(roll);
        h.frame();
    }
    check(same, "a piano roll of many notes draws after edits what a new one with its notes does");
    check(sameNote && pressed > 10, "a press on a piano roll of many notes finds the topmost note");
}

// ── Chart ────────────────────────────────────────────────────────────

void fillChart(Chart& chart, const ct::Vector<ct::Vector<float>>& xs, const ct::Vector<ct::Vector<float>>& ys, bool scatter)
{
    chart.clear();
    for (size_t s = 0; s < xs.size(); ++s)
        if (scatter && s == 0) chart.scatter(xs[s], ys[s], "dots");
        else chart.plot(xs[s], ys[s], "line");
}

void testChartKeepsItsPoints()
{
    // A chart that has been changed draws what one made anew does
    Harness h(700, 400);
    Rng rng(5);
    bool same = true;
    const auto numbers = [&](size_t n, bool ordered)
    {
        ct::Vector<float> v;
        for (size_t i = 0; i < n; ++i) v.push_back(ordered ? static_cast<float>(i) : static_cast<float>(rng.below(1000)));
        return v;
    };
    for (int round = 0; round < 3; ++round)
    {
        const bool scatter = round != 1;
        Chart* chart = h.root()->createChild<Chart>();
        chart->setRect({ 10, 10, 600, 300 });
        ct::Vector<ct::Vector<float>> xs, ys;
        for (int s = 0; s < 2; ++s)
        {
            xs.push_back(numbers(3000, true));
            ys.push_back(numbers(3000, false));
        }
        fillChart(*chart, xs, ys, scatter);
        bool shown = true;
        Color color(200, 90, 60);
        float width = 2.0f;
        Rect rect(10, 10, 600, 300);
        for (int step = 0; step < 25; ++step)
        {
            const size_t s = static_cast<size_t>(rng.below(2));
            switch (rng.below(8))
            {
            case 0:
                ys[s] = numbers(3000, false);
                chart->setSeriesValues(static_cast<int>(s), ys[s]);
                break;
            case 1:
                xs[s] = numbers(3000, true);
                for (float& x: xs[s]) x *= 0.5f;
                chart->setSeriesX(static_cast<int>(s), xs[s]);
                break;
            case 2: shown = !shown; break;
            case 3: color.a = color.a == 255 ? 120 : 255; break;
            case 4: width = static_cast<float>(1 + rng.below(4)); break;
            case 5: rect = Rect(static_cast<float>(rng.below(40)), 10, static_cast<float>(300 + rng.below(300)), 300); break;
            case 6:
                ys[s] = numbers(static_cast<size_t>(1 + rng.below(3000)), false);
                xs[s] = numbers(ys[s].size(), true);
                fillChart(*chart, xs, ys, scatter);
                break;
            default: break;
            }
            const auto look = [&](Chart& c)
            {
                c.setRect(rect);
                c.setSeriesVisible(1, shown);
                c.setSeriesColor(0, color);
                c.setLineWidth(width);
            };
            look(*chart);
            h.frames(2);
            const Drawn kept(h);
            chart->setVisible(false);
            Chart* anew = h.root()->createChild<Chart>();
            fillChart(*anew, xs, ys, scatter);
            look(*anew);
            h.frames(2);
            const Drawn fresh(h);
            same = same && kept == fresh && kept.vertices.size() > 100;
            h.root()->removeChild(anew);
            chart->setVisible(true);
        }
        h.root()->removeChild(chart);
        h.frame();
    }
    check(same, "a chart that keeps where its points are draws what a new one does");
}

// ── Folds ────────────────────────────────────────────────────────────

struct RowsEditor : CodeEditor
{
    using CodeEditor::logicalToVisualRow;
};

struct OpenWave : WaveformView
{
    // The lowest and highest of each column, against every sample of it
    bool agrees(const ct::Vector<float>& data, int channels, float from, float to, int columns)
    {
        ct::Vector<EnvPair> env;
        const int count = static_cast<int>(data.size()) / channels;
        for (int ch = 0; ch < channels; ++ch)
        {
            buildEnvelope(env, ch, from, to, columns);
            if (static_cast<int>(env.size()) != columns) return false;
            for (int px = 0; px < columns; ++px)
            {
                const float t0 = from + (to - from) * (float(px) / columns), t1 = from + (to - from) * (float(px + 1) / columns);
                int s0 = int(t0 * count), s1 = int(t1 * count);
                s0 = s0 < 0 ? 0 : s0 > count - 1 ? count - 1 : s0;
                s1 = s1 < s0 ? s0 : s1 > count - 1 ? count - 1 : s1;
                bool any = false;
                float low = 0.0f, high = 0.0f;
                for (int k = s0; k <= s1; ++k)
                {
                    const float v = data[static_cast<size_t>(k * channels + ch)];
                    if (v != v) continue;
                    if (!any || v < low) low = v;
                    if (!any || v > high) high = v;
                    any = true;
                }
                if (env[static_cast<size_t>(px)].mn != low || env[static_cast<size_t>(px)].mx != high) return false;
            }
        }
        return true;
    }
};

void testWavePeaks()
{
    Rng rng(11);
    OpenWave wave;
    bool same = true;
    const int counts[] = { 1, 2, 63, 64, 65, 128, 4095, 4096, 4097, 9000, 300000 }; // (the last one has a block of the third level)
    for (const int count: counts)
        for (int channels = 1; channels <= 3; ++channels)
        {
            ct::Vector<float> data;
            for (int i = 0; i < count * channels; ++i) data.push_back(rng.below(500) == 0 ? nanf("") : static_cast<float>(rng.below(2001)) / 1000.0f - 1.0f);
            wave.setSamples(data.data(), static_cast<int>(data.size()), channels);
            same = same && wave.agrees(data, channels, 0.0f, 1.0f, 1) && wave.agrees(data, channels, 0.0f, 1.0f, 700);
            for (int k = 0; k < 6; ++k)
            {
                const float from = static_cast<float>(rng.below(900)) / 1000.0f;
                same = same && wave.agrees(data, channels, from, from + (1.0f - from) * static_cast<float>(1 + rng.below(1000)) / 1000.0f, 1 + static_cast<int>(rng.below(900)));
            }
        }
    check(same, "the peaks kept of a waveform are the ones of its samples");
    wave.clearSamples();
    const float one = 0.5f;
    wave.setSamples(&one, 1);
    check(wave.agrees({ 0.5f }, 1, 0.0f, 1.0f, 4), "a shorter sound leaves no peaks of the one before");
}

void testCurveKeys()
{
    Rng rng(12);
    bool same = true;
    for (int round = 0; round < 60; ++round)
    {
        ct::Vector<CurveKey> keys;
        double time = 0.0;
        for (size_t i = 0, n = 2 + rng.below(40); i < n; ++i)
        {
            CurveKey k;
            time += rng.chance(20) ? 0.0 : static_cast<double>(1 + rng.below(100)) / 50.0; // (some at the same time)
            k.time = time;
            k.value = static_cast<float>(rng.below(100));
            k.tangentMode = static_cast<TangentMode>(rng.below(3));
            keys.push_back(k);
        }
        for (int q = 0; q < 60; ++q)
        {
            const double t = q % 3 == 0 ? keys[rng.below(keys.size())].time : time * static_cast<double>(rng.below(1000)) / 1000.0;
            float want = t <= keys[0].time ? keys[0].value : keys.back().value;
            if (t > keys[0].time && t < keys.back().time)
                for (size_t i = 0; i + 1 < keys.size(); ++i)
                    if (t >= keys[i].time && t <= keys[i + 1].time)
                    {
                        // the segment on its own, inside a key before and one after so that its ends are not the ends of the curve
                        ct::Vector<CurveKey> pair;
                        pair.push_back(keys[i]);
                        pair.push_back(keys[i + 1]);
                        want = t == keys[i + 1].time ? keys[i + 1].value : CurveEditor::evaluateKeys(pair, t);
                        break;
                    }
            const float got = CurveEditor::evaluateKeys(keys, t);
            same = same && fabsf(got - want) < 0.01f;
        }
    }
    check(same, "a curve finds the segment of a time");
}

void testFolds()
{
    Harness h(900, 600);
    RowsEditor* e = h.root()->createChild<RowsEditor>();
    e->setRect({ 0, 0, 900, 600 });
    // The lines shown between two after a fold at the first of them
    const auto hidden = [&](const char* file, const char* text, int line)
    {
        e->setHighlighterForFile(file);
        e->setText(text);
        h.frames(2);
        const int rows = e->logicalToVisualRow(e->lineCount() - 1);
        e->foldAt(line);
        h.frames(2);
        const int now = e->logicalToVisualRow(e->lineCount() - 1);
        e->unfoldAt(line);
        h.frames(2);
        return rows - now;
    };
    const char* python = "def a(x): # one\n    if x:\n        return 1\n\n# note\n    return 2\n\n\ndef b():\n    pass\nend = 1";
    check(hidden("a.py", python, 0) == 5, "a Python function folds to its last line, not to the end of the file");
    check(hidden("a.py", python, 1) == 1, "a Python block folds to where its indentation ends");
    check(hidden("a.py", python, 8) == 1, "the next Python function folds alone");
    const char* lua = "function a(x)\n  if x then\n    return 1\n  elseif y then\n    return 2\n  end\nend\nlocal z = 1";
    check(hidden("a.lua", lua, 0) == 6 && hidden("a.lua", lua, 1) == 4, "Lua folds a block to its own end");
    const char* blitz = "Function A()\nIf x Then Print 1\nIf y\nPrint 2\nElse If z\nPrint 3\nEnd If\nEnd Function\nPrint 4";
    check(hidden("a.bb", blitz, 0) == 7 && hidden("a.bb", blitz, 2) == 4, "Blitz folds a block to its own End");

    // What is in a comment or a string that goes on over lines folds nothing
    const char* cpp = "void a()\n{\n    /* {\n    { and {{\n    } */ if (x) {\n        y = 1'000;\n    } /* } */\n}\nint z;\nint w;";
    check(hidden("a.cpp", cpp, 1) == 6 && hidden("a.cpp", cpp, 4) == 2, "a brace in a comment of several lines is not counted");
    const char* cs = "class A\n{\n    string s = @\"{\n{{ }\n\"; void F() {\n        x();\n    }\n}\nend";
    check(hidden("a.cs", cs, 1) == 6 && hidden("a.cs", cs, 4) == 2, "nor one in a string of several lines");
    const char* doc = "def a():\n    \"\"\"One:\nTwo:\n  three\n    \"\"\"\n    return 1\nend = 1";
    check(hidden("a.py", doc, 0) == 5 && hidden("a.py", doc, 2) == 0, "a Python docstring does not end its block, nor opens one");

    // The folds after edits that open and close comments are those of the file read anew
    Rng rng(21);
    bool same = true;
    const char* const files[] = { "a.cpp", "a.cs", "a.py", "a.js", "a.lua" };
    const char* const bits[] = { "/*", "*/", "{\n", "}\n", "\"\"\"", "\n", "if x:\n    ", "x = 1;", "--[[", "]]", "do\n", "end\n" };
    RowsEditor* anew = h.root()->createChild<RowsEditor>();
    anew->setRect({ 0, 0, 900, 600 });
    for (const char* file: files)
    {
        e->setHighlighterForFile(file);
        anew->setHighlighterForFile(file);
        e->setText("a {\n b\n}\nc:\n  d\ne");
        for (int step = 0; step < 60; ++step)
        {
            const int line = rng.below(e->lineCount());
            const int col = rng.below(static_cast<int>(e->lineAt(line).size()) + 1);
            if (rng.chance(70)) e->insertTextAt({ line, col }, bits[rng.below(12)]);
            else
            {
                e->setSelection({ line, col }, { Math::min2(line + rng.below(3), e->lineCount() - 1), 0 });
                e->clipReplaceSelection("");
            }
            h.frame();
            anew->setText(e->text());
            h.frame();
            for (int i = 0; i < e->lineCount(); ++i)
            {
                e->foldAt(i);
                anew->foldAt(i);
                h.frame();
                same = same && e->isFolded(i) == anew->isFolded(i) && e->logicalToVisualRow(e->lineCount() - 1) == anew->logicalToVisualRow(e->lineCount() - 1);
                e->unfoldAt(i);
                anew->unfoldAt(i);
            }
        }
    }
    check(same, "the folds after an edit are those of the text read anew");
    h.root()->removeChild(anew);

    // Typing in the middle keeps the folds of a file read anew
    e->setHighlighterForFile("a.py");
    e->setText(python);
    h.frames(2);
    e->insertTextAt({ 2, 16 }, "\n        y = 3");
    h.frames(2);
    e->foldAt(1);
    h.frames(2);
    check(e->isFolded(1) && e->logicalToVisualRow(4) - e->logicalToVisualRow(1) == 1, "a line added to a Python block is in its fold");
    h.root()->removeChild(e);
    h.frame();
}

// ── Hit test ─────────────────────────────────────────────────────────

struct Scroller : Widget
{
    Vec2f by;
    Vec2f scrollOffset() const override { return by; }
};

Widget* slowHit(Widget* w, float x, float y)
{
    if (!w->isVisible()) return nullptr;
    const Rect abs = w->absoluteRect();
    if (!abs.contains(x, y)) return nullptr;
    const Widget::Vec2f so = w->scrollOffset();
    for (int i = static_cast<int>(w->children().size()) - 1; i >= 0; --i)
    {
        Widget* c = w->children()[i];
        const Rect r = c->absoluteRect();
        if ((so.x != 0 || so.y != 0) && c->isScrollable() &&
                (r.right() <= abs.x || r.x >= abs.right() || r.bottom() <= abs.y || r.y >= abs.bottom()))
            continue;
        if (Widget* hit = slowHit(c, x, y)) return hit;
    }
    return w;
}

void testHit()
{
    Harness h(400, 400);
    Rng rng(21);
    bool equal = true;
    for (int round = 0; round < 20; ++round)
    {
        ct::Vector<Widget*> all;
        Scroller* top = h.root()->createChild<Scroller>();
        top->setRect({ 0, 0, 400, 400 });
        all.push_back(top);
        for (int i = 0; i < 150; ++i)
        {
            Scroller* w = all[static_cast<size_t>(rng.below(static_cast<int>(all.size())))]->createChild<Scroller>();
            w->setRect({ rng.range(-60, 260), rng.range(-60, 260), rng.range(0, 200), rng.range(0, 200) });
            if (rng.chance(30)) w->by = { rng.range(-90, 90), rng.range(-90, 90) };
            w->setScrollable(rng.chance(50));
            w->setVisible(!rng.chance(5));
            all.push_back(w);
        }
        for (int i = 0; i < 2000; ++i)
        {
            const float x = rng.range(0, 399), y = rng.range(0, 399);
            equal = equal && h.app.widgetAt(x, y) == slowHit(h.root(), x, y);
        }
        h.root()->removeChild(top);
        h.frame();
    }
    check(equal, "the widget under a point");
}

// ── Kept widths of nodes and labels, rows ────────────────────────────

void testNodes()
{
    Harness h;
    auto fill = [](NodeEditor* e) {
        for (int i = 0; i < 6; ++i) e->addNode("Node", 20.0f + 150.0f * static_cast<float>(i), 20.0f);
    };
    NodeEditor* e = h.root()->createChild<NodeEditor>();
    e->setRect({ 0, 0, 1200, 600 });
    fill(e);
    h.frames(2);
    const float before = e->node(2).w;
    e->node(2).title = "A title that is much longer than the node was wide before";
    h.relayout();
    h.frame();
    const float grown = e->node(2).w;
    check(grown > before + 50.0f, "a node grows with a title changed through node()");
    e->removeNode(0);
    h.relayout();
    h.frame();
    check(e->node(1).w == grown && e->node(2).w == before, "the widths follow their nodes after one goes");
    e->node(1).title = "Node";
    h.relayout();
    h.frame();
    check(e->node(1).w == before, "and shrink back");
}

void testLabel()
{
    Harness h;
    Label* kept = h.root()->createChild<Label>("A label with some text");
    const float small = kept->sizeHint().x;
    const float size = Theme::instance().fontSize;
    Theme::instance().fontSize = size * 2.0f;
    Label* fresh = h.root()->createChild<Label>("A label with some text");
    check(kept->sizeHint().x == fresh->sizeHint().x, "the width of a label after the size of the theme changed");
    Theme::instance().fontSize = size;
    check(kept->sizeHint().x == small, "and back");
    kept->setText("i");
    fresh->setText("i");
    check(kept->sizeHint().x == fresh->sizeHint().x && kept->sizeHint().x < small, "the width of a label after its text changed");
}

void testClearRows()
{
    Harness h;
    ListWidget* list = h.root()->createChild<ListWidget>();
    list->setRect({ 0, 0, 300, 400 });
    for (int round = 0; round < 3; ++round)
    {
        for (int i = 0; i < 200; ++i) list->addRow<Button>("row");
        h.relayout();
        Widget* row = h.app.widgetAt(20, 20);
        check(row && row != list, "a row is under the pointer");
        h.moveTo(20, 20);
        h.app.setFocused(row);
        h.down();
        list->clearRows(); // (hovered, focused and pressed)
        check(list->rowCount() == 0 && list->children().size() <= 1, "clearRows takes the rows and leaves the scroll bar");
        check(h.app.focused() != row, "nothing keeps a row that went");
        h.up();
        h.frames(2);
    }
    // from the handler of a row
    Button* b = list->addRow<Button>("clear");
    b->clicked.connect([list]() { list->clearRows(); });
    h.relayout();
    h.clickWidget(b);
    h.frames(2);
    check(list->rowCount() == 0, "a row that clears the list");
}

} // namespace

int main()
{
    testUtf8();
    testMeasure();
    testDraw();
    testColours(false);
    testColours(true);
    testCodeTyping();
    testManyNotes();
    testChartKeepsItsPoints();
    testWavePeaks();
    testCurveKeys();
    testFolds();
    testHit();
    testNodes();
    testLabel();
    testClearRows();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else printf("long text: all checks passed\n");
    return failures() ? 1 : 0;
}
