// The retained Chart: pie, donut and bars, their legend, labels and hit
// testing, driven through WidgetApp the way a window does.

#include <igui/widgets/ChartWidget.hpp>
#include <igui/widgets/WidgetApp.hpp>

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{

using namespace ig::retained;

int gFailures = 0;

void check(bool condition, const char* what)
{
    if (!condition)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

ct::Vector<String> labels(const char* a, const char* b, const char* c, const char* d = nullptr)
{
    ct::Vector<String> v;
    v.push_back(String(a));
    v.push_back(String(b));
    v.push_back(String(c));
    if (d)
        v.push_back(String(d));
    return v;
}

ct::Vector<float> values(float a, float b)
{
    ct::Vector<float> v;
    v.push_back(a);
    v.push_back(b);
    return v;
}

ct::Vector<float> values(float a, float b, float c)
{
    ct::Vector<float> v = values(a, b);
    v.push_back(c);
    return v;
}

ct::Vector<float> values(float a, float b, float c, float d)
{
    ct::Vector<float> v = values(a, b, c);
    v.push_back(d);
    return v;
}

ct::Vector<float> values(float a, float b, float c, float d, float e)
{
    ct::Vector<float> v = values(a, b, c, d);
    v.push_back(e);
    return v;
}

bool near(float a, float b, float eps = 0.5f)
{
    return fabsf(a - b) <= eps;
}

// A stage with one chart, pumped like a window.
struct Bench
{
    WidgetApp& app = WidgetApp::instance();
    IO io;
    DrawData data;
    Widget* stage = nullptr;
    Chart* chart = nullptr;

    Bench(float w = 480.0f, float h = 320.0f)
    {
        io.displayWidth = 800.0f;
        io.displayHeight = 600.0f;
        io.deltaTime = 1.0f / 60.0f;
        stage = app.addStage("chart");
        app.setStage("chart", TransitionType::None);
        // in a holder that keeps the rectangle the test gives it (a direct child of the stage is laid out to
        // the whole window whenever a layout pass runs)
        chart = stage->createChild<Widget>()->createChild<Chart>();
        chart->setRect({ 10.0f, 20.0f, w, h });
    }
    ~Bench()
    {
        app.removeStage("chart");
    }
    void frame()
    {
        app.update(io);
        app.paint(data);
    }
    void move(float localX, float localY)
    {
        io.mouseX = 10.0f + localX;
        io.mouseY = 20.0f + localY;
        frame();
    }
    void click(float localX, float localY)
    {
        move(localX, localY);
        io.mouseDown[0] = true;
        frame();
        io.mouseDown[0] = false;
        frame();
    }
};

void testData()
{
    Bench b;
    Chart& c = *b.chart;
    c.pie(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
    check(c.kind() == ChartKind::Pie && c.categoryCount() == 3 && c.seriesCount() == 1, "pie() sets the kind, the labels and one series");
    check(near(c.total(0), 6.0f, 1e-4f), "the total adds the values");
    check(c.colorOf(0, 0).r == 78 && c.colorOf(0, 1).r == 242, "categories take the palette in order");
    c.setCategoryVisible(1, false);
    check(near(c.total(0), 4.0f, 1e-4f), "a hidden category leaves the total");
    c.bars(labels("x", "y", "z"), values(5.0f, -2.0f, 7.0f), String("sales"));
    check(c.kind() == ChartKind::Bars && c.seriesCount() == 1 && c.series(0).name == "sales", "bars() sets the kind and names the series");
    check(c.categoryVisible(1), "bars() starts with every category shown");
    const int second = c.addSeries(String("costs"), values(1.0f, 2.0f));
    check(second == 1 && near(c.value(1, 2), 0.0f, 1e-6f), "a short series reads 0 past its end");
    ct::Vector<float> longer;
    for (int i = 0; i < 5; ++i)
        longer.push_back(1.0f);
    c.addSeries(String("more"), longer);
    check(c.categoryCount() == 5 && c.categories()[4] == "5", "values past the labels get numbered labels");
    c.removeSeries(0);
    check(c.seriesCount() == 2 && c.series(0).name == "costs", "removeSeries drops the one asked");
    c.clear();
    check(c.seriesCount() == 0 && c.categoryCount() == 0, "clear empties both");

    char buf[32];
    c.formatValue(3.0f, buf, sizeof(buf));
    check(strcmp(buf, "3") == 0, "a whole value prints without decimals");
    c.formatValue(3.14159f, buf, sizeof(buf));
    check(strcmp(buf, "3.14") == 0, "a small value prints two decimals");
    c.formatValue(42.5f, buf, sizeof(buf));
    check(strcmp(buf, "42.5") == 0, "a medium value prints one decimal");
    c.setValueSuffix(String("%"));
    c.setValueDecimals(1);
    c.formatValue(7.0f, buf, sizeof(buf));
    check(strcmp(buf, "7.0%") == 0, "the suffix and fixed decimals apply");
}

void testPieGeometry()
{
    Bench b;
    Chart& c = *b.chart;
    c.pie(labels("a", "b", "c", "d"), values(25.0f, 25.0f, 25.0f, 25.0f));
    c.setLegendPosition(LegendPosition::Right);
    b.frame();
    const Widget::Vec2f center = c.pieCenter();
    const float r = c.pieRadius();
    check(r > 40.0f, "the pie has a radius worth looking at");
    check(c.plotRect().right() <= c.legendEntryRect(0).x, "the legend sits right of the plot");
    check(c.legendEntryCount() == 4, "the pie legend has one entry per category");

    // Quarter slices clockwise from the top: a at the right-top, b right-bottom, c left-bottom, d left-top.
    const float m = r * 0.6f;
    check(c.hitTest(center.x + m * 0.7f, center.y - m * 0.7f).index == 0, "the first slice is top right");
    check(c.hitTest(center.x + m * 0.7f, center.y + m * 0.7f).index == 1, "the second slice is bottom right");
    check(c.hitTest(center.x - m * 0.7f, center.y + m * 0.7f).index == 2, "the third slice is bottom left");
    check(c.hitTest(center.x - m * 0.7f, center.y - m * 0.7f).index == 3, "the fourth slice is top left");
    check(!c.hitTest(center.x + r + 20.0f, center.y).valid(), "outside the rim is nothing");
    check(c.hitTest(center.x, center.y).valid(), "a pie's centre belongs to a slice");

    c.setKind(ChartKind::Donut);
    b.frame();
    check(!c.hitTest(c.pieCenter().x, c.pieCenter().y).valid(), "a donut's hole is nothing");
    check(c.hitTest(c.pieCenter().x + c.pieRadius() * 0.85f, c.pieCenter().y - 1.0f).index == 0, "the ring still hits");

    // Hidden categories drop out of the slices and the hit test.
    c.setCategoryVisible(0, false);
    b.frame();
    const Chart::Item hit = c.hitTest(c.pieCenter().x + c.pieRadius() * 0.85f, c.pieCenter().y - 1.0f);
    check(hit.index == 1, "with the first category hidden the second starts at the top");
    c.setCategoryVisible(0, true);

    // Values of zero take no slice.
    c.pie(labels("a", "b", "c"), values(0.0f, 10.0f, 0.0f));
    b.frame();
    check(c.hitTest(c.pieCenter().x - c.pieRadius() * 0.5f, c.pieCenter().y).index == 1, "a full circle for the only value");

    // No data paints without a slice and hits nothing.
    c.clear();
    b.frame();
    check(!c.hitTest(c.pieCenter().x, c.pieCenter().y).valid(), "an empty pie hits nothing");
}

void testFormatValue()
{
    Bench b;
    Chart& c = *b.chart;
    char buf[96];
    c.formatValue(1234567890.0f, buf, sizeof buf);
    check(strcmp(buf, "1234567936") == 0, "a whole number from 1e9 is printed in full, not as %.3g");
    c.formatValue(2.0e9f, buf, sizeof buf);
    check(strcmp(buf, "2000000000") == 0, "2e9 is 2000000000");
    c.setThousandsSeparator(',');
    c.formatValue(2.0e9f, buf, sizeof buf);
    check(strcmp(buf, "2,000,000,000") == 0, "with a separator the thousands are grouped");
    c.formatValue(-1234567.0f, buf, sizeof buf);
    check(strcmp(buf, "-1,234,567") == 0, "a negative number is grouped after its sign");
    c.formatValue(999.0f, buf, sizeof buf);
    check(strcmp(buf, "999") == 0, "three digits take no separator");
    c.formatValue(12.34f, buf, sizeof buf);
    check(strcmp(buf, "12.3") == 0, "decimals are kept as before");
    c.setThousandsSeparator('\0');
    c.formatValue(1234567.0f, buf, sizeof buf);
    check(strcmp(buf, "1234567") == 0, "the default prints the digits ungrouped");
}

void testBarsGeometry()
{
    Bench b;
    Chart& c = *b.chart;
    c.bars(labels("jan", "feb", "mar"), values(12.0f, 30.0f, 7.0f));
    b.frame();
    check(near(c.axisMin(), 0.0f, 1e-4f) && near(c.axisMax(), 30.0f, 1e-4f) && near(c.axisStep(), 5.0f, 1e-4f), "a 1-2-5 axis: 0..30 by 5");
    check(c.legendEntryCount() == 0, "a single unnamed series has no legend");
    const Rect r0 = c.barRect(0, 0);
    const Rect r1 = c.barRect(0, 1);
    const Rect r2 = c.barRect(0, 2);
    check(r0.w > 10.0f && near(r0.w, r1.w) && near(r1.w, r2.w), "bars share a width");
    check(r0.x < r1.x && r1.x < r2.x, "bars follow the categories left to right");
    check(near(r1.h / r0.h, 30.0f / 12.0f, 0.05f), "bar heights follow the values");
    check(near(r0.bottom(), r1.bottom()) && near(r1.bottom(), r2.bottom()), "bars share the zero line");
    check(c.hitTest(r1.x + r1.w * 0.5f, r1.y + r1.h * 0.5f).index == 1, "the tallest bar is under its rect");
    check(!c.hitTest(r1.x + r1.w * 0.5f, r1.y - 4.0f).valid(), "above a bar is nothing");

    // Negative values: the axis includes them and the bar hangs below zero.
    c.setSeriesValues(0, values(12.0f, -8.0f, 7.0f));
    b.frame();
    check(c.axisMin() < 0.0f, "the axis reaches the negative value");
    const Rect neg = c.barRect(0, 1);
    const Rect pos = c.barRect(0, 0);
    check(near(neg.y, pos.bottom()), "a negative bar starts at the zero line");

    // Two named series: a legend, grouped bars, legend press hides one.
    c.bars(labels("q1", "q2", "q3"), values(10.0f, 20.0f, 30.0f), String("2024"));
    c.addSeries(String("2025"), values(15.0f, 25.0f, 5.0f));
    b.frame();
    check(c.legendEntryCount() == 2, "two series make two legend entries");
    const Rect a = c.barRect(0, 0);
    const Rect bb = c.barRect(1, 0);
    check(a.right() <= bb.x + 0.01f && bb.x - a.right() < 6.0f, "the series sit side by side in the group");
    int toggled = -1;
    c.legendToggled.connect([&](int entry) { toggled = entry; });
    const Rect entry = c.legendEntryRect(1);
    b.click(entry.x + 4.0f, entry.y + entry.h * 0.5f);
    check(toggled == 1 && !c.series(1).visible, "pressing a legend entry hides its series");
    check(c.barRect(1, 0).w == 0.0f, "a hidden series has no bars");
    check(c.barRect(0, 0).w > a.w, "the remaining series takes the group width");
    b.click(entry.x + 4.0f, entry.y + entry.h * 0.5f);
    check(c.series(1).visible, "pressing again shows it");
}

void testHoverAndPress()
{
    Bench b;
    Chart& c = *b.chart;
    c.bars(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
    b.frame();
    int hoverCount = 0;
    Chart::Item last;
    c.hoverChanged.connect([&](Chart::Item item) { ++hoverCount; last = item; });
    int pressedSeries = -1, pressedIndex = -1;
    c.itemPressed.connect([&](int s, int i) { pressedSeries = s; pressedIndex = i; });

    const Rect r2 = c.barRect(0, 2);
    b.move(r2.x + r2.w * 0.5f, r2.y + r2.h * 0.5f);
    check(hoverCount == 1 && last.index == 2 && c.hoveredItem().index == 2, "moving onto a bar hovers it");
    b.move(r2.x + r2.w * 0.5f, r2.y + r2.h * 0.6f);
    check(hoverCount == 1, "moving inside the same bar changes nothing");
    b.click(r2.x + r2.w * 0.5f, r2.y + r2.h * 0.6f);
    check(pressedSeries == 0 && pressedIndex == 2, "pressing a bar reports it");
    b.move(r2.x + r2.w * 0.5f, r2.y - 10.0f);
    check(!c.hoveredItem().valid(), "leaving the bar clears the hover");
    b.move(-30.0f, -30.0f);
    check(!c.hoveredItem().valid(), "leaving the widget clears the hover");

    // The same on a pie: the slice under the mouse.
    c.pie(labels("a", "b", "c"), values(50.0f, 25.0f, 25.0f));
    b.frame();
    const Widget::Vec2f center = c.pieCenter();
    b.move(center.x + c.pieRadius() * 0.5f, center.y);
    check(c.hoveredItem().index == 0, "the half slice on the right hovers");
    b.click(center.x + c.pieRadius() * 0.5f, center.y);
    check(pressedIndex == 0, "pressing a slice reports it");
    const Rect entry = c.legendEntryRect(0);
    b.click(entry.x + 4.0f, entry.y + entry.h * 0.5f);
    check(!c.categoryVisible(0), "pressing a pie legend entry hides the category");
    b.frame();
    check(c.hitTest(center.x + c.pieRadius() * 0.5f, center.y).index != 0, "the hidden category has no slice");
}

void testPressWithoutMove()
{
    // A press with no move first still names its item as the hovered one.
    Bench fresh;
    fresh.chart->bars(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
    fresh.frame();
    const Rect r1 = fresh.chart->barRect(0, 1);
    int seen = -1;
    fresh.chart->itemPressed.connect([&](int, int) { seen = fresh.chart->hoveredItem().index; });
    fresh.io.mouseX = 10.0f + r1.x + r1.w * 0.5f;
    fresh.io.mouseY = 20.0f + r1.y + r1.h * 0.5f;
    fresh.io.mouseDown[0] = true;
    fresh.frame();
    fresh.io.mouseDown[0] = false;
    fresh.frame();
    check(seen == 1, "the handler of a press sees the pressed item as hovered");
}

ct::Vector<float> ramp(int count, float start, float step)
{
    ct::Vector<float> v;
    for (int i = 0; i < count; ++i)
        v.push_back(start + step * static_cast<float>(i));
    return v;
}

void testLinesAndScatter()
{
    Bench b;
    Chart& c = *b.chart;
    c.bars(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
    const int first = c.plot(ramp(5, 0.0f, 1.0f), values(10.0f, 30.0f, 20.0f, 40.0f, 50.0f), String("one"));
    check(c.kind() == ChartKind::Line && first == 0 && c.seriesCount() == 1, "plot() on a bar chart starts a line chart with one series");
    const int second = c.plot(ramp(5, 0.0f, 1.0f), values(5.0f, 15.0f, 25.0f, 35.0f, 45.0f), String("two"));
    check(second == 1 && c.kind() == ChartKind::Line && c.series(1).line, "a second plot() adds a line to the same chart");
    const int dots = c.scatter(ramp(5, 0.0f, 1.0f), values(12.0f, 22.0f, 32.0f, 42.0f, 52.0f), String("dots"));
    check(dots == 2 && c.kind() == ChartKind::Line && !c.series(2).line && c.series(2).markers, "scatter() on a line chart adds a markers-only series");
    b.frame();
    check(c.legendEntryCount() == 3, "named series make the legend");
    check(near(c.axisMin(), 0.0f, 1e-4f) && near(c.axisMax(), 60.0f, 1e-4f) && near(c.axisStep(), 10.0f, 1e-4f), "the y axis holds 5..52: 0..60 by 10");
    check(near(c.xAxisMin(), 0.0f, 1e-4f) && near(c.xAxisMax(), 4.0f, 1e-4f), "the x axis holds 0..4");
    const Widget::Vec2f p0 = c.pointAt(0, 0);
    const Widget::Vec2f p1 = c.pointAt(0, 1);
    const Widget::Vec2f p4 = c.pointAt(0, 4);
    check(p0.x >= 0.0f && p1.x > p0.x && p4.x > p1.x, "points follow x left to right");
    check(p1.y < p0.y && p4.y < p1.y, "a higher value is higher up");
    check(c.hitTest(p1.x + 2.0f, p1.y - 2.0f) == (Chart::Item{ 0, 1 }), "near a point hits it");
    check(!c.hitTest(p1.x + 40.0f, p1.y + 40.0f).valid(), "far from every point is nothing");
    int hovered = -1;
    c.hoverChanged.connect([&](Chart::Item item) { hovered = item.index; });
    b.move(p4.x, p4.y);
    check(hovered == 4 && c.hoveredItem().series == 0, "moving onto a point hovers it");

    // The legend hides a series: its points go, the axis follows.
    const Rect entry = c.legendEntryRect(0);
    b.click(entry.x + 4.0f, entry.y + entry.h * 0.5f);
    check(!c.series(0).visible && c.pointAt(0, 2).x < 0.0f, "a legend press hides the series and its points");
    check(near(c.axisMax(), 60.0f, 1e-4f) || near(c.axisMax(), 55.0f, 1e-4f), "the axis still holds the shown series");
    b.click(entry.x + 4.0f, entry.y + entry.h * 0.5f);
    check(c.series(0).visible, "and shows it again");

    // Numeric x that is not evenly spaced, with a single series: no legend.
    c.clear();
    c.scatter(values(1.0f, 2.0f, 10.0f), values(3.0f, 1.0f, 2.0f));
    b.frame();
    check(c.kind() == ChartKind::Scatter && c.legendEntryCount() == 0, "scatter() after clear() is a scatter chart; one unnamed series has no legend");
    check(c.pointAt(0, 2).x - c.pointAt(0, 1).x > (c.pointAt(0, 1).x - c.pointAt(0, 0).x) * 4.0f, "x positions follow the numbers, not the order");
    check(c.xAxisMax() >= 10.0f, "the x axis reaches the last x");

    // Categories as x: a bar chart turned into lines keeps its data.
    c.bars(labels("jan", "feb", "mar"), values(3.0f, 1.0f, 2.0f), String("s"));
    c.setKind(ChartKind::Line);
    b.frame();
    check(c.pointAt(0, 0).x >= 0.0f && c.pointAt(0, 2).x > c.pointAt(0, 0).x, "a line over categories has a point per category");
    check(near(c.xAxisMax(), 2.0f, 1e-4f), "the x axis counts the categories");
    c.setCategoryVisible(1, false);
    b.frame();
    check(c.pointAt(0, 1).x < 0.0f && c.pointAt(0, 2).x > 0.0f, "a hidden category has no point");

    // Nothing to draw paints without a crash and hits nothing.
    c.clear();
    c.setKind(ChartKind::Scatter);
    b.frame();
    check(!c.hitTest(100.0f, 100.0f).valid(), "an empty scatter hits nothing");

    // Many points: the line keeps no markers, the hit test still finds a point.
    c.plot(ramp(500, 0.0f, 0.1f), ramp(500, 0.0f, 0.02f), String("long"));
    b.frame();
    const Widget::Vec2f mid = c.pointAt(0, 250);
    check(mid.x > 0.0f && c.hitTest(mid.x, mid.y).index == 250, "a point among five hundred is found");
}

// The lowest and the highest y of the vertices of `color`.
void inkRange(const Bench& b, const Color& color, float& top, float& bottom, size_t& count)
{
    top = 1e30f;
    bottom = -1e30f;
    count = 0;
    for (const DrawPass& pass : b.data.passes)
        for (const DrawVertex& v : pass.list->vertices())
        {
            if (v.color.r != color.r || v.color.g != color.g || v.color.b != color.b || v.color.a != color.a) continue;
            top = fminf(top, v.y);
            bottom = fmaxf(bottom, v.y);
            ++count;
        }
}

// A line that goes up and down at every point stays between its values, with few points and with many.
void testJaggedLineKeepsToItsValues()
{
    WidgetApp::instance().addStage("empty"); // (the stage of the test before is drawn until another takes its place)
    WidgetApp::instance().setStage("empty", TransitionType::None);
    WidgetApp::instance().removeStage("chart");
    const int sizes[3] = { 40, 700, 50000 };
    Bench b;
    Chart& c = *b.chart;
    for (int n : sizes)
    {
        ct::Vector<float> y;
        for (int i = 0; i < n; ++i) y.push_back(i & 1 ? 9.0f : 1.0f);
        const Color ink(11, 222, 33, 200);
        c.clear();
        c.setKind(ChartKind::Line);
        c.addSeries(String(), y, ink);
        for (const DrawPass& pass : b.data.passes) pass.list->clear();
        b.data.passes.clear();
        b.frame();
        float top, bottom;
        size_t count;
        inkRange(b, ink, top, bottom, count);
        const float low = c.pointAt(0, 0).y, high = c.pointAt(0, 1).y;
        check(count > 0 && near(bottom - top, low - high, n <= 60 ? 9.0f : 2.0f), "a jagged line does not reach past its values");
        check(count < 4000, "a line of many points is drawn by the pixels it covers");
    }
}

void testHistogram()
{
    Bench b;
    Chart& c = *b.chart;
    ct::Vector<float> samples;
    for (int i = 0; i < 100; ++i)
        samples.push_back(static_cast<float>(i % 10));   // ten of each 0..9
    const int first = c.hist(samples, 5, String("h"));
    check(first == 0 && c.kind() == ChartKind::Histogram && c.bins() == 5 && c.categoryCount() == 5, "hist() makes a histogram with the bins asked");
    check(c.binEdges().size() == 6 && near(c.binEdges()[0], 0.0f, 1e-5f) && near(c.binEdges()[5], 9.0f, 1e-5f), "the edges run from the smallest to the largest sample");
    check(near(c.value(0, 0), 20.0f, 1e-5f) && near(c.value(0, 4), 20.0f, 1e-5f) && near(c.total(0), 100.0f, 1e-5f), "each bin counts its samples, the top edge included");
    check(c.categories()[0] == "0.0-1.8", "a bin is labelled by its edges");
    b.frame();
    const Rect r0 = c.barRect(0, 0);
    const Rect r1 = c.barRect(0, 1);
    check(r0.w > 10.0f && near(r1.x, r0.right(), 1.5f), "histogram bars touch");
    check(near(c.axisMax(), 25.0f, 1e-4f) || near(c.axisMax(), 20.0f, 1e-4f), "the axis holds the biggest count");
    check(c.hitTest(r1.x + r1.w * 0.5f, r1.y + r1.h * 0.5f).index == 1, "a bin is under its bar");

    // Another series shares the bins; the range widens to its samples.
    ct::Vector<float> more;
    for (int i = 0; i < 50; ++i)
        more.push_back(static_cast<float>(i % 20));
    const int second = c.hist(more, 0, String("m"));
    check(second == 1 && c.seriesCount() == 2 && c.bins() == 5 && near(c.binEdges()[5], 19.0f, 1e-5f), "a second hist() keeps the bins and widens the range");
    check(near(c.total(0), 100.0f, 1e-5f) && near(c.total(1), 50.0f, 1e-5f), "both series are recounted over the shared bins");
    b.frame();
    check(c.legendEntryCount() == 2, "two named series make the legend");

    c.setBins(10);
    check(c.categoryCount() == 10 && near(c.total(0) + c.total(1), 150.0f, 1e-5f), "setBins rebuilds the bins");

    // Constant samples still make a bin; no samples make no bins.
    c.hist(values(3.0f, 3.0f, 3.0f), 4);
    check(c.kind() == ChartKind::Histogram && c.seriesCount() == 3 && c.categoryCount() == 4 && near(c.total(2), 3.0f, 1e-5f), "equal samples sit in a padded range");
    c.clear();
    c.hist(ct::Vector<float>(), 4);
    b.frame();
    check(c.categoryCount() == 0 && !c.hitTest(100.0f, 100.0f).valid(), "an empty histogram draws nothing and hits nothing");

    // Bars with hist(): the chart becomes a histogram and the bars go.
    c.bars(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
    c.hist(samples, 2);
    check(c.kind() == ChartKind::Histogram && c.seriesCount() == 1 && c.categoryCount() == 2, "hist() on a bar chart replaces it");
}

void testLegendPlacement()
{
    {
        Bench wide(480.0f, 240.0f);
        wide.chart->pie(labels("a", "b", "c"), values(1.0f, 1.0f, 1.0f));
        wide.frame();
        const Rect e = wide.chart->legendEntryRect(0);
        check(e.x > 240.0f, "a wide chart puts the legend at the right");
    }
    {
        Bench tall(240.0f, 320.0f);
        tall.chart->pie(labels("a", "b", "c"), values(1.0f, 1.0f, 1.0f));
        tall.frame();
        const Rect e = tall.chart->legendEntryRect(0);
        check(e.y > 240.0f, "a tall chart puts the legend below");
        check(tall.chart->plotRect().bottom() <= e.y, "the plot stops above the legend");
        tall.chart->setShowLegend(false);
        tall.frame();
        check(tall.chart->legendEntryCount() == 0, "the legend can be hidden");
        check(tall.chart->plotRect().h > 300.0f - 20.0f, "without a legend the plot takes the height");
    }
    {
        Bench titled;
        titled.chart->setTitle(String("Sales"));
        titled.chart->bars(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
        titled.frame();
        check(titled.chart->plotRect().y > 20.0f, "a title takes a line above the plot");
    }
}

void testLegendNamesUnnamedSeries()
{
    // Two histograms, the second added without a name: its legend entry must not be blank.
    Bench b;
    Chart& c = *b.chart;
    ct::Vector<float> samples;
    for (int i = 0; i < 40; ++i)
        samples.push_back(static_cast<float>(i % 8));
    c.hist(samples, 4, String("measured"));
    c.hist(samples, 0);
    b.frame();
    check(c.legendEntryCount() == 2, "two series, one of them unnamed, make the legend");
    check(strcmp(c.legendLabel(0).c_str(), "measured") == 0, "a named series keeps its name");
    check(strcmp(c.legendLabel(1).c_str(), "Series 2") == 0, "an unnamed one reads Series 2, counted from one");
    check(c.legendLabel(2).size() == 0 && c.legendLabel(-1).size() == 0, "out of range reads nothing");

    // The same for the other kinds, and for a third one.
    c.clear();
    c.bars(labels("a", "b", "c"), values(1.0f, 2.0f, 3.0f));
    b.frame();
    check(c.legendEntryCount() == 0, "a single unnamed series has no legend");
    c.plot(values(0.0f, 1.0f, 2.0f), values(1.0f, 4.0f, 9.0f));
    c.plot(values(0.0f, 1.0f, 2.0f), values(2.0f, 3.0f, 4.0f), String("named"));
    c.plot(values(0.0f, 1.0f, 2.0f), values(3.0f, 2.0f, 1.0f));
    b.frame();
    check(c.legendEntryCount() == 3 && strcmp(c.legendLabel(0).c_str(), "Series 1") == 0 && strcmp(c.legendLabel(1).c_str(), "named") == 0 &&
                    strcmp(c.legendLabel(2).c_str(), "Series 3") == 0,
            "lines: the unnamed ones are counted by their place among the series");

    // A pie's legend is its categories.
    c.pie(labels("x", "y", "z"), values(1.0f, 2.0f, 3.0f));
    b.frame();
    check(strcmp(c.legendLabel(1).c_str(), "y") == 0, "a pie's entries are its categories");
}

void testSmallSliceLabel()
{
    // A slice that is a fraction of a percent is drawn, so its label must not say 0%.
    Bench b;
    Chart& c = *b.chart;
    c.pie(labels("big", "small", "tiny", "rest"), values(1000.0f, 4.0f, 1.0f, 995.0f));
    b.frame();
    check(strcmp(c.sliceText(0).c_str(), "50%") == 0, "a big slice prints its percent");
    check(strcmp(c.sliceText(1).c_str(), "<1%") == 0, "a slice of two tenths of a percent reads <1%");
    check(strcmp(c.sliceText(2).c_str(), "<1%") == 0, "so does one of five hundredths");
    check(strcmp(c.sliceText(3).c_str(), "50%") == 0, "and a big one next to them rounds as before");
    check(c.sliceText(9).size() == 0, "a category with no slice has no text");

    c.pie(labels("a", "b", "c"), values(99.0f, 1.0f, 0.0f));
    b.frame();
    check(strcmp(c.sliceText(1).c_str(), "1%") == 0, "one percent exactly reads 1%");
    check(c.sliceText(2).size() == 0, "a value of zero has no slice");

    c.pie(labels("a", "b", "c", "d"), values(1000.0f, 4.0f, 1.0f, 995.0f));
    c.setShowValues(true);
    b.frame();
    check(strcmp(c.sliceText(1).c_str(), "4 (<1%)") == 0, "with the values it reads 4 (<1%)");
    c.setShowPercent(false);
    b.frame();
    check(strcmp(c.sliceText(1).c_str(), "4") == 0, "and with the values only, 4");

    c.setKind(ChartKind::Donut);
    c.setShowPercent(true);
    b.frame();
    check(strcmp(c.sliceText(2).c_str(), "1 (<1%)") == 0, "a donut says the same");
}

void testManyThinSlices()
{
    // Thirty slices with labels: the outside labels must not crash and the
    // hit test must still find each slice.
    Bench b;
    ct::Vector<String> names;
    ct::Vector<float> vals;
    char buf[16];
    for (int i = 0; i < 30; ++i)
    {
        snprintf(buf, sizeof(buf), "item %d", i);
        names.push_back(String(buf));
        vals.push_back(1.0f + static_cast<float>(i % 3));
    }
    b.chart->pie(names, vals);
    b.chart->setShowValues(true);
    b.frame();
    int found = 0;
    const Widget::Vec2f center = b.chart->pieCenter();
    const float r = b.chart->pieRadius();
    for (int k = 0; k < 360; k += 3)
    {
        const float a = static_cast<float>(k) * 3.14159265f / 180.0f;
        if (b.chart->hitTest(center.x + sinf(a) * r * 0.7f, center.y - cosf(a) * r * 0.7f).valid())
            ++found;
    }
    check(found == 120, "every angle lands on a slice");
    b.chart->setKind(ChartKind::Bars);
    b.frame();
    check(b.chart->barRect(0, 29).w >= 1.0f, "thirty bars still have a width");
}

} // namespace

int main()
{
    testData();
    testPieGeometry();
    testFormatValue();
    testBarsGeometry();
    testHoverAndPress();
    testPressWithoutMove();
    testLinesAndScatter();
    testJaggedLineKeepsToItsValues();
    testHistogram();
    testLegendPlacement();
    testManyThinSlices();
    testSmallSliceLabel();
    testLegendNamesUnnamedSeries();
    if (gFailures == 0)
        printf("chart tests passed\n");
    return gFailures == 0 ? 0 : 1;
}
