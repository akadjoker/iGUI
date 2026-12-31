// Drag and drop options, the preview filled with widgets, and tooltips owned by items that are
// cut (a child, a table) or in a modal popup.

#include "InteractionHarness.hpp"

#include <stdio.h>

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

using Flags = ig::Context::DragDropFlags;

const ig::Rect kWindow(0.0f, 0.0f, 400.0f, 300.0f);
const ig::Rect kSource(0.0f, 0.0f, 100.0f, 24.0f);
const ig::Rect kTarget(200.0f, 100.0f, 100.0f, 60.0f);
const ig::Color kMark(1u, 2u, 3u, 255u);

struct Scene
{
    ig::TestBackend backend;
    ig::Context context;
    ig::Harness harness;
    unsigned source = Flags::None;
    unsigned target = Flags::None;
    bool submitSource = true;
    bool customPreview = false;
    int over = 0;
    int delivered = 0;
    int insideClicks = 0;
    ig::Rect sourceRect, targetRect, previewRect;
    ig::DragDropPayload last;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
        frame();
    }

    void build(ig::Context& c)
    {
        if (!c.beginWindow("window", kWindow)) return;
        if (submitSource)
        {
            c.button("source", kSource);
            sourceRect = c.itemRect();
            if (c.beginDragSource(5u, 7u, 99u, "text", kSource, source) && customPreview && c.beginDragPreview())
            {
                c.drawRectFilled(ig::Rect(0.0f, 0.0f, 40.0f, 30.0f), kMark);
                if (c.button("inside")) ++insideClicks;
                previewRect = c.itemRect();
                c.endDragPreview();
            }
        }
        c.button("target", kTarget);
        targetRect = c.itemRect();
        ig::DragDropPayload payload;
        if (c.acceptDragDropTarget(7u, kTarget, payload, target))
        {
            last = payload;
            if (payload.delivered) ++delivered;
            else
                ++over;
        }
        c.endWindow();
    }

    void frame()
    {
        harness.frame([this](ig::Context& c) { build(c); });
    }

    void press()
    {
        harness.queue(ig::Event::pointerDown(ig::PointerButton::Left, sourceRect.x + 10.0f, sourceRect.y + 10.0f));
        frame();
    }

    void move(float x, float y)
    {
        harness.queue(ig::Event::pointerMove(x, y));
        frame();
    }

    void toTarget()
    {
        press();
        move(sourceRect.x + 40.0f, sourceRect.y + 30.0f);
        move(targetRect.x + 20.0f, targetRect.y + 20.0f);
    }

    void release()
    {
        harness.queue(ig::Event::pointerUp(ig::PointerButton::Left, targetRect.x + 20.0f, targetRect.y + 20.0f));
        frame();
    }

    void escape()
    {
        harness.queue(ig::Event::keyDown(ig::KeyCode::Escape));
        frame();
    }
};

void testDelivery()
{
    Scene s;
    check(s.context.dragDropPayload() == nullptr, "nothing dragged at the start");
    s.toTarget();
    check(s.over == 0 && s.delivered == 0, "no option: nothing before the release");
    check(s.context.dragDropPayload() && s.context.dragDropPayload()->data == 99u, "the payload can be read");
    s.release();
    check(s.delivered == 1 && s.last.source == 5u && s.last.data == 99u, "delivered once");
    s.frame();
    check(s.delivered == 1 && !s.context.dragDropPayload(), "the drag is over");
}

void testAcceptBeforeDelivery()
{
    Scene s;
    s.target = Flags::AcceptBeforeDelivery;
    s.toTarget();
    s.frame();
    check(s.over == 2 && s.delivered == 0 && !s.last.delivered, "told on each frame over the target");
    s.release();
    check(s.delivered == 1 && s.last.delivered, "and once at the release");
}

void testHighlight()
{
    Scene s;
    s.source = Flags::NoPreview;
    s.toTarget();
    const size_t with = s.harness.vertexCount();
    s.target = Flags::NoHighlight;
    s.frame();
    check(s.harness.vertexCount() < with, "NoHighlight draws no outline");
}

void testNoPreview()
{
    Scene s;
    s.toTarget();
    const size_t with = s.harness.vertexCount();
    s.release();
    s.source = Flags::NoPreview;
    s.toTarget();
    check(s.harness.vertexCount() < with, "NoPreview draws no text box");
    s.customPreview = true;
    s.previewRect = ig::Rect();
    s.frame();
    check(s.previewRect.width == 0.0f, "NoPreview refuses the custom one too");
}

void testEscape()
{
    Scene s;
    s.target = Flags::AcceptBeforeDelivery;
    s.toTarget();
    s.over = 0;
    s.escape();
    check(!s.context.dragDropPayload() && s.over == 0, "Escape ends the drag");
    s.move(s.targetRect.x + 30.0f, s.targetRect.y + 30.0f);
    check(!s.context.dragDropPayload(), "the held button does not start it again");
    s.release();
    check(s.delivered == 0, "nothing delivered after Escape");
    s.toTarget();
    s.release();
    check(s.delivered == 1, "the next drag works");
}

void testCancel()
{
    Scene s;
    s.toTarget();
    s.context.cancelDragDrop();
    s.release();
    check(s.delivered == 0, "cancelDragDrop: nothing delivered");
    s.context.cancelDragDrop();
    s.frame();
}

void testExpire()
{
    for (int expire = 0; expire < 2; ++expire)
    {
        Scene s;
        s.source = expire ? Flags::ExpireWithSource : Flags::None;
        s.toTarget();
        check(s.context.dragDropPayload() != nullptr, "dragging");
        s.submitSource = false;
        s.frame();
        check((s.context.dragDropPayload() == nullptr) == (expire != 0), "the drag ends with its source only when asked");
        s.release();
        check(s.delivered == (expire ? 0 : 1), "delivery without the source");
    }
}

void testCustomPreview()
{
    Scene s;
    s.customPreview = true;
    s.toTarget();
    s.frame();
    const float px = s.targetRect.x + 20.0f, py = s.targetRect.y + 20.0f;
    check(s.previewRect.x > px && s.previewRect.y > py && s.previewRect.width > 0.0f, "beside the pointer");
    bool drawn = false;
    const ig::DrawData& data = s.harness.frame([&s](ig::Context& c) { s.build(c); });
    for (size_t i = 0; i < data.vertices.size(); ++i)
    {
        const ig::Color c = data.vertices[i].color;
        if (c.r == kMark.r && c.g == kMark.g && c.b == kMark.b) drawn = true;
    }
    check(drawn, "what the application draws in the preview is there");

    // near the corner of the screen it stays on the screen
    s.move(1275.0f, 795.0f);
    s.frame();
    check(s.previewRect.x + s.previewRect.width <= 1280.0f && s.previewRect.y + s.previewRect.height <= 800.0f,
            "on the screen at the corner");
    s.move(px, py);
    s.release();
    check(s.delivered == 1 && s.insideClicks == 0, "the preview takes no input");

    // a preview with nothing dragged, and an end without a begin
    s.harness.frame([](ig::Context& c)
            {
                if (!c.beginWindow("window", kWindow)) return;
                check(!c.beginDragPreview(), "no preview without a drag");
                c.endDragPreview();
                c.endWindow();
            });
}

// Rows that change places while one is dragged over them
void testReorder()
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    int order[5] = { 0, 1, 2, 3, 4 };
    float top = 0.0f, left = 0.0f;
    auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("window", kWindow)) return;
        int from = -1, to = -1;
        for (int row = 0; row < 5; ++row)
        {
            const ig::Rect rect(0.0f, static_cast<float>(row) * 30.0f, 200.0f, 30.0f);
            const char name[2] = { static_cast<char>('a' + order[row]), 0 };
            c.selectable(name, false, rect);
            if (row == 0)
            {
                left = c.itemRect().x;
                top = c.itemRect().y;
            }
            c.beginDragSource(static_cast<ig::WidgetId>(order[row] + 1), 3u, static_cast<uint64_t>(order[row]), name,
                    rect, Flags::NoPreview);
            ig::DragDropPayload payload;
            if (c.acceptDragDropTarget(3u, rect, payload, Flags::AcceptBeforeDelivery | Flags::NoHighlight) &&
                    static_cast<int>(payload.data) != order[row])
            {
                for (int i = 0; i < 5; ++i)
                    if (order[i] == static_cast<int>(payload.data)) from = i;
                to = row;
            }
        }
        if (from >= 0)
        {
            const int item = order[from];
            for (int i = from; i < to; ++i) order[i] = order[i + 1];
            for (int i = from; i > to; --i) order[i] = order[i - 1];
            order[to] = item;
        }
        c.endWindow();
    };
    harness.frame(build);
    harness.drag(left + 20.0f, top + 15.0f, left + 20.0f, top + 105.0f, build, 8);
    check(order[0] == 1 && order[1] == 2 && order[2] == 3 && order[3] == 0 && order[4] == 4, "row a goes to the fourth place");
    harness.drag(left + 20.0f, top + 135.0f, left + 20.0f, top + 15.0f, build, 10);
    check(order[0] == 4 && order[1] == 1 && order[4] == 0, "row e goes to the top");
}

enum class Place
{
    Window,
    Child,
    Table,
    Modal
};

// The tooltip of an item near the bottom of what cuts it is whole and on top
void testTooltipPlace(Place place, const char* name, bool rich)
{
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::Harness harness(context);
    context.setTooltipDelay(0.0f);
    ig::Rect owner, inside;
    bool open = true;
    float sliderWidth = 0.0f;
    auto tip = [&](ig::Context& c)
    {
        owner = c.itemRect();
        if (!rich)
        {
            c.tooltip("help");
            return;
        }
        if (!c.beginTooltip()) return;
        c.dummy(150.0f, 90.0f);
        inside = c.itemRect();
        c.drawRectFilled(ig::Rect(0.0f, 0.0f, 150.0f, 90.0f), kMark);
        float value = 0.5f;
        c.sliderFloat("s", value, 0.0f, 1.0f);
        sliderWidth = c.itemRect().width;
        c.endTooltip();
    };
    auto build = [&](ig::Context& c)
    {
        if (!c.beginWindow("window", kWindow)) return;
        if (place == Place::Child)
        {
            if (c.beginChild("child", 40.0f, true, 160.0f))
            {
                c.button("owner");
                tip(c);
                c.endChild();
            }
        }
        else if (place == Place::Table)
        {
            const float weights[2] = { 1.0f, 1.0f };
            ig::TableStyle style;
            style.scrollY = true;
            style.height = 60.0f;
            if (c.beginTable("table", ig::Span<const float>(weights, 2u), style))
            {
                c.tableNextColumn();
                c.button("owner");
                tip(c);
                c.tableNextColumn();
                c.label("other");
                c.endTable();
            }
        }
        else if (place == Place::Modal)
        {
            if (open)
            {
                c.openPopup("modal");
                open = false;
            }
            if (c.beginPopupModal("modal"))
            {
                c.button("owner");
                tip(c);
                c.endPopup();
            }
        }
        else
        {
            c.button("owner");
            tip(c);
        }
        c.endWindow();
    };
    for (int i = 0; i < 3; ++i) harness.frame(build);
    harness.queue(ig::Event::pointerMove(owner.x + 5.0f, owner.y + 5.0f));
    const ig::DrawData* data = nullptr;
    for (int i = 0; i < 4; ++i) data = &harness.frame(build);

    // The last command holds the text of the tooltip: nothing is drawn after it, nothing cuts it
    char what[96];
    snprintf(what, sizeof(what), "%s, %s tooltip: ", name, rich ? "rich" : "text");
    const ig::DrawCommand& last = data->commands[data->commands.size() - 1u];
    const ig::Rect lastClip = last.type == ig::DrawCommandType::Text ? last.payload.text.clip : last.payload.geometry.clip;
    if (!rich) check(last.type == ig::DrawCommandType::Text && last.payload.text.textSize == 4u, "the text is the last thing drawn");
    if (rich)
    {
        printf("%sbox %.0f %.0f %.0f %.0f, slider %.0f\n", what, inside.x, inside.y, inside.width, inside.height,
                sliderWidth);
        check(inside.width == 150.0f && inside.height == 90.0f, "the content is submitted");
        check(sliderWidth > 60.0f && sliderWidth <= 220.0f, "an item that fills the line has a sane width");
        bool marked = false, cut = false;
        for (size_t k = 0; k < data->commands.size(); ++k)
        {
            if (data->commands[k].type != ig::DrawCommandType::Geometry) continue;
            const ig::GeometryCommand& command = data->commands[k].payload.geometry;
            for (uint32_t i = 0; i < command.indexCount; ++i)
            {
                const ig::Color color = data->vertices[data->indices[command.firstIndex + i] + command.vertexOffset].color;
                if (color.r != kMark.r || color.g != kMark.g || color.b != kMark.b) continue;
                marked = true;
                const ig::Rect clip = command.clip;
                if (clip.x > inside.x || clip.y > inside.y || clip.x + clip.width < inside.x + 150.0f ||
                        clip.y + clip.height < inside.y + 90.0f)
                    cut = true;
            }
        }
        check(marked, "the content is drawn");
        check(!cut, "the content is whole");
    }
    if (rich) check(lastClip.x >= inside.x && lastClip.y >= inside.y, "the slider of the tooltip is the last thing drawn");
    else
        check(lastClip.width >= 1280.0f && lastClip.height >= 800.0f, "the text is not cut");
}

} // namespace

int main()
{
    testDelivery();
    testAcceptBeforeDelivery();
    testHighlight();
    testNoPreview();
    testEscape();
    testCancel();
    testExpire();
    testCustomPreview();
    testReorder();
    for (int rich = 0; rich < 2; ++rich)
    {
        testTooltipPlace(Place::Window, "window", rich != 0);
        testTooltipPlace(Place::Child, "child", rich != 0);
        testTooltipPlace(Place::Table, "table", rich != 0);
        testTooltipPlace(Place::Modal, "modal", rich != 0);
    }
    printf("drag and drop: %d failures\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
