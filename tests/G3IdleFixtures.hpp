#pragma once

#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/Timeline.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>

namespace g3
{

inline void idleTimeline(ig::retained::Widget& root)
{
    auto* timeline = root.createChild<ig::retained::Timeline>();
    timeline->setRect({0, 0, 900, 600});
    const int track = timeline->addTrack("T");
    for (int i = 0; i < 40; ++i)
    {
        const float start = static_cast<float>((i * 7) % 40);
        timeline->addClip(track, start, start + 0.5f, "clip");
    }
}

inline void idleCodeEditor(ig::retained::Widget& root)
{
    auto* editor = root.createChild<ig::retained::CodeEditor>();
    editor->setRect({0, 0, 900, 600});
    editor->setText("int a_very_long_identifier_name_that_is_not_small = 1;\nreturn a_very_long_identifier_name_that_is_not_small;\n");
    editor->setCursorPos(0, 8);
}

inline void idlePropertyGrid(ig::retained::Widget& root)
{
    auto* grid = root.createChild<ig::retained::PropertyGrid>();
    grid->setRect({0, 0, 600, 400});
    grid->addVec3("v3", 3.0e38f, -3.0e38f, 1.0e30f, -3.4e38f, 3.4e38f);
    grid->addVec2("v2", 1.0e20f, 2.0e20f, -3.4e38f, 3.4e38f);
    grid->addRange("r", -3.0e38f, 3.0e38f, -3.4e38f, 3.4e38f);
    grid->addColor("c", ig::retained::Color(1, 2, 3, 255));
}

} // namespace g3
