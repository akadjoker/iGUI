#include "Timeline.hpp"
#include "GridSteps.hpp"
#include "Retained.hpp"
#include "TextInputWidgets.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"
#include "SelectionPaint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

// ─────────────────────────────────────────────────────────────────────────────
//  Font helper
// ─────────────────────────────────────────────────────────────────────────────
namespace
{
inline float setupFont(PaintContext& ctx, const Color& color, float size)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  Snapping
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

// The numbers of a time (Math has the float ones).
namespace
{
bool finiteTime(double t)
{
    return fabs(t) <= 1.7e308;
}
double minTime(double a, double b)
{
    return b < a ? b : a;
}
double maxTime(double a, double b)
{
    return a < b ? b : a;
}
// NaN gives `keep`, everything else is kept within the times a timeline holds.
double saneTime(double t, double keep)
{
    if (t != t) return keep;
    return t < -kTimelineMaxTime ? -kTimelineMaxTime : (t > kTimelineMaxTime ? kTimelineMaxTime : t);
}
} // namespace

bool findSnap(const ct::Vector<double>& candidates, double t, double threshold, double& out)
{
    bool found = false;
    double bestDistance = 0.0;
    for (size_t i = 0; i < candidates.size(); ++i)
    {
        const double distance = fabs(candidates[i] - t);
        // A NaN edge or time is nowhere near: it must not win (every comparison with it is false).
        if (!(distance <= threshold)) continue;
        if (found && distance >= bestDistance) continue;
        found = true;
        bestDistance = distance;
        out = candidates[i];
    }
    return found;
}

double snapTime(const ct::Vector<double>& candidates, double t, double threshold)
{
    double out = t;
    return findSnap(candidates, t, threshold, out) ? out : t;
}

double snapFrame(double t, double fps)
{
    if (!(fps > 0.0) || !finiteTime(t)) return t;
    return round(t * fps) / fps;
}

} // namespace retained
} // namespace ig

// ═════════════════════════════════════════════════════════════════════════════
//  Timeline
// ═════════════════════════════════════════════════════════════════════════════

// The small text field that names a keyframe in place. Every key it gets is its own, so typing a
// name never reaches the shortcuts of the timeline behind it.
class Timeline::LabelInput : public TextInput
{
public:
    explicit LabelInput(Timeline* owner)
            : owner_(owner)
    {
        setTabStop(false);
    }

    void onKeyPress(KeyEvent& e) override
    {
        const bool accept = e.key == Key::Return || e.key == Key::KPEnter;
        if (e.key != Key::Escape && !accept && e.key != Key::Tab)
        {
            TextInput::onKeyPress(e); // (what it does not use goes on to the shortcuts)
            if (!e.consumed && textclip::commitsFirst(e) && canUndo()) owner_->finishLabelEdit(true, true); // (only when typed in)
            return;
        }
        e.consumed = true;
        if (e.key == Key::Escape) owner_->finishLabelEdit(false, true);
        else if (accept)
            owner_->finishLabelEdit(true, true);
    }

    void onKeyRelease(KeyEvent& e) override
    {
        e.consumed = true;
    }

    void onFocusLost() override
    {
        TextInput::onFocusLost();
        owner_->finishLabelEdit(true, false);
    }

private:
    Timeline* owner_;
};

Timeline::Timeline()
{
    acceptsFocus_ = true;
    vbar_ = createChild<ScrollBar>(ScrollBarOrientation::Vertical);
    vbar_->setVisible(false);
    vbar_->scrolled.connect(
            [this](float value)
            {
                verticalScroll_ = value;
                markDirty();
            });
}

float Timeline::maxVerticalScroll() const
{
    return std::max(0.0f, visibleTrackCount() * kTrackH - (rect_.h - kRulerH));
}

void Timeline::setVerticalScroll(float pixels)
{
    if (!std::isfinite(pixels)) return;
    verticalScroll_ = std::clamp(pixels, 0.0f, maxVerticalScroll());
    syncScrollBar();
    markDirty();
}

void Timeline::syncScrollBar()
{
    const float view = std::max(0.0f, rect_.h - kRulerH);
    const float content = visibleTrackCount() * kTrackH;
    verticalScroll_ = std::clamp(verticalScroll_, 0.0f, std::max(0.0f, content - view));
    vbar_->setContentSize(content);
    vbar_->setViewSize(view);
    vbar_->setValue(verticalScroll_);
    vbar_->setVisible(ScrollBar::neededFor(content, view));
}

void Timeline::layout()
{
    const float thick = ScrollBar::thickness();
    vbar_->setRect({ rect_.w - thick - 2.0f, kRulerH + 1.0f, thick,
        std::max(0.0f, rect_.h - kRulerH - 2.0f) });
    syncScrollBar();
    Widget::layout();
}

int Timeline::addJoint(const String& name, int parent)
{
    if (parent < -1 || parent >= trackCount()) return -1;
    const int id = addTrack(name);
    tracks_[id].parent = parent;
    return id;
}

void Timeline::setExpanded(int joint, bool expanded)
{
    if (joint < 0 || joint >= trackCount()) return;
    tracks_[joint].expanded = expanded;
    dragMode_ = DragMode::None;
    verticalScroll_ = 0;
    markDirty();
}

namespace
{
constexpr float kBtn = 14.0f;
constexpr float kBtnGap = 4.0f;

// Header buttons sit at the right edge: [M][L].
Rect lockButton(float headerX, float headerW, float trackY, float trackH)
{
    return { headerX + headerW - kBtn - 6.0f, trackY + (trackH - kBtn) * 0.5f, kBtn, kBtn };
}

Rect muteButton(float headerX, float headerW, float trackY, float trackH)
{
    Rect r = lockButton(headerX, headerW, trackY, trackH);
    r.x -= kBtn + kBtnGap;
    return r;
}

bool hitsButton(const Rect& r, float x, float y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

const ig::retained::EditorColors& ec()
{
    return ig::retained::Theme::instance().editor;
}

float relativeLuminance(float r, float g, float b)
{
    auto lin = [](float v)
    {
        v /= 255.0f;
        return v <= 0.03928f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * lin(r) + 0.7152f * lin(g) + 0.0722f * lin(b);
}

// The colour of the label on a clip: white, as it always was; in a light theme, where the fill of a clip (a colour with some
// transparency over a pale row) is often pale, dark when that reads better against what the fill leaves.
ig::retained::Color clipLabelColor(const ig::retained::Color& fill, const ig::retained::Color& row)
{
    using ig::retained::Color;
    const Color white(240, 242, 250, 230);
    if (!ig::retained::Theme::instance().isLight()) return white;
    const float a = fill.a / 255.0f;
    const float lum = relativeLuminance(fill.r * a + row.r * (1 - a), fill.g * a + row.g * (1 - a), fill.b * a + row.b * (1 - a));
    const float lumWhite = relativeLuminance(240.0f, 242.0f, 250.0f), lumDark = relativeLuminance(20.0f, 22.0f, 28.0f);
    const float vsWhite = (lumWhite + 0.05f) / (lum + 0.05f), vsDark = (lum + 0.05f) / (lumDark + 0.05f);
    return vsWhite >= vsDark ? white : Color(20, 22, 28, 230);
}
} // namespace

int Timeline::addTrack(const String& name, TrackKind kind)
{
    const int id = addTrack(name,
            kind == TrackKind::Audio ? Color(220, 145, 75, 255) : Color(90, 150, 220, 255));
    tracks_[id].kind = kind;
    return id;
}

void Timeline::setTrackMuted(int trackId, bool muted)
{
    if (trackId < 0 || trackId >= static_cast<int>(tracks_.size()) ||
            tracks_[trackId].muted == muted)
        return;
    tracks_[trackId].muted = muted;
    markDirty();
    onTrackMuteChanged.emit(trackId, muted); // (last: a handler may take the timeline out of the tree, see WidgetApp::hasGone)
}

void Timeline::setHeaderWidth(float width)
{
    if (std::isfinite(width)) kHeaderW = std::max(40.0f, width);
    markDirty();
}
void Timeline::setTrackHeight(float height)
{
    if (!std::isfinite(height)) return;
    kTrackH = std::clamp(height, 20.0f, 200.0f);
    setVerticalScroll(verticalScroll_); // clamps to the new content height
    markDirty();
}
void Timeline::setEdgePadding(float pixels)
{
    if (std::isfinite(pixels)) edgePadding_ = std::max(8.0f, pixels);
    markDirty();
}

ct::Vector<int> Timeline::visibleTracks() const
{
    ct::Vector<int> rows;
    collectVisibleTracks(rows);
    return rows;
}

// The children of each track as lists, in the order of the tracks: a walk of the tree then looks at each track once. (Made for every
// walk: track() gives the tracks out to be changed.)
void Timeline::linkChildren() const
{
    const int count = trackCount();
    firstChild_.clear();
    firstChild_.resize(static_cast<size_t>(count) + 1, -1);
    nextSibling_.resize(static_cast<size_t>(count));
    for (int i = count - 1; i >= 0; --i)
    {
        const int parent = tracks_[i].parent;
        if (parent < -1 || parent >= count) continue;
        nextSibling_[i] = firstChild_[parent + 1];
        firstChild_[parent + 1] = i;
    }
}

// The rows into a vector that is kept from call to call (an idle frame must not allocate).
void Timeline::collectVisibleTracks(ct::Vector<int>& rows) const
{
    rows.clear();
    linkChildren();
    auto visit = [&](auto&& self, int parent) -> void
    {
        for (int i = firstChild_[parent + 1]; i >= 0; i = nextSibling_[i])
        {
            rows.push_back(i);
            if (tracks_[i].expanded) self(self, i);
        }
    };
    visit(visit, -1);
}

// How many rows are shown, without making the list.
int Timeline::visibleTrackCount() const
{
    int count = 0;
    linkChildren();
    auto visit = [&](auto&& self, int parent) -> void
    {
        for (int i = firstChild_[parent + 1]; i >= 0; i = nextSibling_[i])
        {
            ++count;
            if (tracks_[i].expanded) self(self, i);
        }
    };
    visit(visit, -1);
    return count;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Track / Keyframe / Clip management
// ─────────────────────────────────────────────────────────────────────────────

int Timeline::addTrack(const String& name, const Color& color)
{
    tracks_.push_back({ name, color, {}, {}, false, false });
    markDirty();
    return static_cast<int>(tracks_.size()) - 1;
}

int Timeline::insertTrack(int index, const String& name, TrackKind kind)
{
    index = std::max(0, std::min(index, trackCount()));
    addTrack(name, kind);
    TimelineTrack added = tracks_[tracks_.size() - 1];
    tracks_.erase(tracks_.begin() + (tracks_.size() - 1));
    tracks_.insert(tracks_.begin() + index, added);
    for (int i = 0; i < trackCount(); ++i)
    {
        if (i != index && tracks_[i].parent >= index) ++tracks_[i].parent;
    }
    if (selectedTrack_ >= index) ++selectedTrack_;
    dragMode_ = DragMode::None;
    markDirty();
    return index;
}

void Timeline::setSelectedTrack(int trackId)
{
    if (trackId < -1 || trackId >= trackCount()) trackId = -1;
    if (trackId == selectedTrack_) return;
    selectedTrack_ = trackId;
    markDirty();
    onTrackSelected.emit(trackId); // (last: a handler may take the timeline out of the tree)
}

void Timeline::removeTrack(int trackId)
{
    if (trackId >= 0 && trackId < static_cast<int>(tracks_.size()))
    {
        tracks_.erase(tracks_.begin() + trackId);
        for (auto& tr: tracks_)
        {
            if (tr.parent == trackId) tr.parent = -1;
            else if (tr.parent > trackId)
                --tr.parent;
        }
        if (selectedTrack_ == trackId) selectedTrack_ = -1;
        else if (selectedTrack_ > trackId)
            --selectedTrack_;
        dragMode_ = DragMode::None;
        verticalScroll_ = 0;
        markDirty();
    }
}

void Timeline::setAllTracks(const ct::Vector<TimelineTrack>& tracks)
{
    tracks_ = tracks;
    selectedTrack_ = -1;
    dragMode_ = DragMode::None;
    verticalScroll_ = 0;
    markDirty();
}

void Timeline::clearTracks()
{
    tracks_.clear();
    selectedTrack_ = -1;
    dragMode_ = DragMode::None;
    verticalScroll_ = 0;
    markDirty();
}

int Timeline::addKeyframe(int trackId, double time)
{
    if (trackId < 0 || trackId >= static_cast<int>(tracks_.size())) return -1;
    if (time != time) return -1; // a keyframe nowhere would be a line that is not a number
    time = saneTime(time, 0.0);
    dragMode_ = DragMode::None;
    auto& kfs = tracks_[trackId].keyframes;
    TimelineKeyframe kf;
    kf.time = time;
    // Dragging preserves key indices, so the array need not remain sorted.
    // Keys usually arrive in time order: look for the place from the end.
    auto it = kfs.end();
    while (it != kfs.begin() && (it - 1)->time >= time) --it;
    int idx = static_cast<int>(it - kfs.begin());
    kfs.insert(it, kf);
    markDirty();
    return idx;
}

void Timeline::removeKeyframe(int trackId, int keyIdx)
{
    dragMode_ = DragMode::None;
    if (trackId < 0 || trackId >= static_cast<int>(tracks_.size())) return;
    auto& kfs = tracks_[trackId].keyframes;
    if (keyIdx >= 0 && keyIdx < static_cast<int>(kfs.size()))
    {
        kfs.erase(kfs.begin() + keyIdx);
        markDirty();
    }
}

int Timeline::addClip(int trackId, double start, double end, const String& label, const Color& color)
{
    if (trackId < 0 || trackId >= static_cast<int>(tracks_.size())) return -1;
    if (start != start || end != end) return -1; // a clip nowhere would be a rectangle that is not a number
    TimelineClip clip;
    clip.start = saneTime(start, 0.0);
    clip.end = saneTime(end, 1.0);
    clip.label = label;
    clip.color = color;
    clip.id = nextClipId_++;
    tracks_[trackId].clips.push_back(std::move(clip));
    markDirty();
    return static_cast<int>(tracks_[trackId].clips.size()) - 1;
}

void Timeline::removeClip(int trackId, int clipIdx)
{
    if (trackId < 0 || trackId >= static_cast<int>(tracks_.size())) return;
    auto& clips = tracks_[trackId].clips;
    if (clipIdx >= 0 && clipIdx < static_cast<int>(clips.size()))
    {
        clips.erase(clips.begin() + clipIdx);
        clipRemoved(trackId, clipIdx);
        markDirty();
    }
}

// A drag, a grab and a marquee remember clips by their index in the track. A clip taken out under
// a drag ends it when it was the clip dragged (the next move would otherwise work on whatever
// slid into its place, or past the end of the track), and the clips after it move up one index.
void Timeline::clipRemoved(int track, int clip)
{
    // (A grab holds no index it uses again: the application keeps getting its moves and release.)
    const bool onClip = dragMode_ == DragMode::MoveClip || dragMode_ == DragMode::ResizeClipL ||
                        dragMode_ == DragMode::ResizeClipR || dragMode_ == DragMode::StretchClipR ||
                        dragMode_ == DragMode::MoveEnvelopeKey || dragMode_ == DragMode::MoveFadeIn ||
                        dragMode_ == DragMode::MoveFadeOut;
    if (onClip && dragTrack_ == track)
    {
        if (dragIndex_ == clip)
        {
            dragMode_ = DragMode::None;
            dragTrack_ = -1;
            dragIndex_ = -1;
            dragKey_ = -1;
            dragMoved_ = false;
            dragGroup_.clear();
            collapseOnRelease_ = false;
        }
        else if (dragIndex_ > clip)
            --dragIndex_;
    }
    for (size_t i = 0; i < dragGroup_.size();)
    {
        if (dragGroup_[i].track == track && dragGroup_[i].clip == clip)
        {
            dragGroup_.erase(dragGroup_.begin() + i);
            continue;
        }
        if (dragGroup_[i].track == track && dragGroup_[i].clip > clip) --dragGroup_[i].clip;
        ++i;
    }
    for (size_t i = 0; i < marqueeBase_.size();)
    {
        if (marqueeBase_[i].track == track && marqueeBase_[i].clip == clip)
        {
            marqueeBase_.erase(marqueeBase_.begin() + i);
            continue;
        }
        if (marqueeBase_[i].track == track && marqueeBase_[i].clip > clip) --marqueeBase_[i].clip;
        ++i;
    }
}

// True when what a drag in progress holds still exists: the application may have taken clips or
// keys out through track() since the press. A drag that lost its target ends.
bool Timeline::dragTargetExists() const
{
    switch (dragMode_)
    {
        case DragMode::MoveClip:
        case DragMode::ResizeClipL:
        case DragMode::ResizeClipR:
        case DragMode::StretchClipR:
        case DragMode::MoveEnvelopeKey:
        case DragMode::MoveFadeIn:
        case DragMode::MoveFadeOut:
        {
            if (dragTrack_ < 0 || dragTrack_ >= trackCount() || dragIndex_ < 0 ||
                    dragIndex_ >= static_cast<int>(tracks_[dragTrack_].clips.size()))
                return false;
            if (dragMode_ == DragMode::MoveEnvelopeKey &&
                    (dragKey_ < 0 ||
                            dragKey_ >= static_cast<int>(
                                    tracks_[dragTrack_].clips[dragIndex_].envelope.size())))
                return false;
            for (size_t i = 0; i < dragGroup_.size(); ++i)
                if (dragGroup_[i].track < 0 || dragGroup_[i].track >= trackCount() ||
                        dragGroup_[i].clip < 0 ||
                        dragGroup_[i].clip >=
                                static_cast<int>(tracks_[dragGroup_[i].track].clips.size()))
                    return false;
            return true;
        }
        case DragMode::MoveKey:
        {
            if (dragTrack_ < 0 || dragTrack_ >= trackCount() || dragIndex_ < 0 ||
                    dragIndex_ >= static_cast<int>(tracks_[dragTrack_].keyframes.size()))
                return false;
            for (size_t i = 0; i < keyGroup_.size(); ++i)
                if (keyGroup_[i].track < 0 || keyGroup_[i].track >= trackCount() ||
                        keyGroup_[i].key < 0 ||
                        keyGroup_[i].key >=
                                static_cast<int>(tracks_[keyGroup_[i].track].keyframes.size()))
                    return false;
            return true;
        }
        default:
            return true;
    }
}

int Timeline::splitClip(int trackId, int clipIdx, double t)
{
    if (trackId < 0 || trackId >= static_cast<int>(tracks_.size())) return -1;
    auto& clips = tracks_[trackId].clips;
    if (clipIdx < 0 || clipIdx >= static_cast<int>(clips.size())) return -1;
    TimelineClip second = clips[clipIdx];
    // (written so that a NaN t is refused too: every comparison with it is false)
    if (!(t > second.start + 0.02 && t < second.end - 0.02)) return -1;
    second.id = nextClipId_++;
    second.offset = second.offset + (t - second.start) * second.speed;
    second.start = t;
    second.selected = false;
    second.link = -1;
    second.transition = 0; // the two halves meet end to end: nothing to blend
    second.user = -1;
    clips[clipIdx].end = t;
    clips.push_back(second);
    markDirty();
    return static_cast<int>(clips.size()) - 1;
}

bool Timeline::selectedClip(int& trackId, int& clipIdx) const
{
    for (int ti = 0; ti < trackCount(); ++ti)
        for (int ci = 0; ci < static_cast<int>(tracks_[ti].clips.size()); ++ci)
            if (tracks_[ti].clips[ci].selected)
            {
                trackId = ti;
                clipIdx = ci;
                return true;
            }
    return false;
}

void Timeline::selectedClips(ct::Vector<TimelineClipRef>& out) const
{
    out.clear();
    for (int ti = 0; ti < trackCount(); ++ti)
        for (int ci = 0; ci < static_cast<int>(tracks_[ti].clips.size()); ++ci)
            if (tracks_[ti].clips[ci].selected)
            {
                TimelineClipRef ref;
                ref.track = ti;
                ref.clip = ci;
                out.push_back(ref);
            }
}

void Timeline::selectedKeys(ct::Vector<TimelineKeyRef>& out) const
{
    out.clear();
    for (int ti = 0; ti < trackCount(); ++ti)
        for (int ki = 0; ki < static_cast<int>(tracks_[ti].keyframes.size()); ++ki)
            if (tracks_[ti].keyframes[ki].selected)
            {
                TimelineKeyRef ref;
                ref.track = ti;
                ref.key = ki;
                out.push_back(ref);
            }
}

int Timeline::selectedKeyCount() const
{
    int count = 0;
    for (const auto& trk: tracks_)
        for (const auto& kf: trk.keyframes)
            if (kf.selected) ++count;
    return count;
}

int Timeline::selectedClipCount() const
{
    int count = 0;
    for (const auto& trk: tracks_)
        for (const auto& clip: trk.clips)
            if (clip.selected) ++count;
    return count;
}

void Timeline::clearSelection()
{
    for (auto& trk: tracks_)
    {
        for (auto& clip: trk.clips) clip.selected = false;
        for (auto& kf: trk.keyframes) kf.selected = false;
    }
    markDirty();
}

void Timeline::clearKeySelection()
{
    for (auto& trk: tracks_)
        for (auto& kf: trk.keyframes) kf.selected = false;
    markDirty();
}

int Timeline::clipAt(int trackId, double t) const
{
    if (trackId < 0 || trackId >= trackCount()) return -1;
    const auto& clips = tracks_[trackId].clips;
    for (int ci = static_cast<int>(clips.size()) - 1; ci >= 0; --ci)
        if (t >= clips[ci].start && t < clips[ci].end) return ci;
    return -1;
}

void Timeline::setPlayhead(double t)
{
    playhead_ = saneTime(t, playhead_);
    markDirty();
}

void Timeline::setMarkedRange(double in, double out)
{
    if (in != in || out != out)
    {
        clearMarkedRange();
        return;
    }
    rangeIn_ = saneTime(in, 0.0);
    rangeOut_ = saneTime(out, -1.0);
    markDirty();
}

void Timeline::setTimeRange(double start, double end)
{
    if (!finiteTime(start) || !finiteTime(end)) return;
    start = saneTime(start, viewStart_);
    end = saneTime(end, viewEnd_);
    if (end - start < 0.0001) return;
    viewStart_ = start;
    viewEnd_ = end;
    markDirty();
}

void Timeline::setClipGrab(bool on)
{
    if (!on) cancelGrab();
    grabClips_ = on;
}

void Timeline::cancelGrab()
{
    if (dragMode_ != DragMode::Grab) return;
    dragMode_ = DragMode::None;
    dragTrack_ = -1;
    dragIndex_ = -1;
    markDirty();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Coordinate helpers
// ─────────────────────────────────────────────────────────────────────────────

float Timeline::timeToX(double t) const
{
    return timeMap(absoluteRect()).x(t);
}

double Timeline::xToTime(float x) const
{
    return timeMap(absoluteRect()).t(x);
}

// timeToX / xToTime for a widget rectangle already in hand: the loops over every clip and every
// key of a track run them thousands of times, and each timeToX() would walk up the parents to
// find the same rectangle again.
Timeline::TimeMap Timeline::timeMap(const Rect& b) const
{
    TimeMap m;
    m.left = b.x + kHeaderW + edgePadding_;
    m.width = Math::max2(1.0f, b.w - kHeaderW - edgePadding_ * 2);
    m.start = viewStart_;
    m.range = viewEnd_ - viewStart_;
    return m;
}

int Timeline::trackAtY(float y) const
{
    Rect b = absoluteRect();
    float trackArea = y - b.y - kRulerH;
    if (trackArea < 0) return -1;
    const auto rows = visibleTracks();
    int idx = static_cast<int>((trackArea + verticalScroll_) / kTrackH);
    if (idx >= static_cast<int>(rows.size()) || y >= b.bottom()) return -1;
    return rows[idx];
}

bool Timeline::pointAt(int trackId, double time, float& x, float& y)
{
    if (time < viewStart_ || time > viewEnd_) return false;
    const Rect b = absoluteRect();
    x = timeToX(time);
    if (trackId < 0)
    {
        y = b.y + kRulerH * 0.5f;
        return true;
    }
    const auto rows = visibleTracks();
    int row = 0;
    while (row < static_cast<int>(rows.size()) && rows[row] != trackId) ++row;
    if (row >= static_cast<int>(rows.size())) return false;
    const float top = row * kTrackH;
    const float view = rect_.h - kRulerH;
    if (top < verticalScroll_) setVerticalScroll(top);
    else if (top + kTrackH > verticalScroll_ + view)
        setVerticalScroll(top + kTrackH - view);
    y = b.y + kRulerH + top - verticalScroll_ + kTrackH * 0.5f;
    return true;
}

float Timeline::envelopeX(const TimelineClip& clip, const CurveKey& key) const
{
    return timeToX(clip.start + (key.time - clip.offset) / clip.speed);
}

float Timeline::envelopeY(const TimelineClip& clip, float value, float clipY, float clipH) const
{
    const float f = std::max(0.0f,
            std::min(1.0f, (value - clip.envelopeMin) / (clip.envelopeMax - clip.envelopeMin)));
    return clipY + clipH - 2.0f - f * (clipH - 4.0f);
}

int Timeline::envelopeKeyAt(const TimelineClip& clip, float mx, float my, float clipY,
        float clipH) const
{
    for (int k = 0; k < static_cast<int>(clip.envelope.size()); ++k)
    {
        const float kx = envelopeX(clip, clip.envelope[k]);
        const float ky = envelopeY(clip, clip.envelope[k].value, clipY, clipH);
        if (std::fabs(mx - kx) + std::fabs(my - ky) < 7.0f) return k;
    }
    return -1;
}

// A fade handle is never nearer to the edge of its bar than this many pixels: a fade of nothing
// has its handle there, and the edge itself still trims.
static constexpr float kFadeHandleInset = 9.0f;

// The length of a fade as it is drawn and grabbed: a length that is not a number, or is negative,
// is no fade, and an enormous one is as long as a time of the timeline can be.
static double fadeLength(double fade)
{
    return maxTime(0.0, saneTime(fade, 0.0));
}

float Timeline::fadeHandleX(const TimelineClip& clip, bool out) const
{
    const float x0 = timeToX(clip.start), x1 = timeToX(clip.end);
    if (out) return x1 - fmaxf(x1 - timeToX(clip.end - fadeLength(clip.fadeOut)), kFadeHandleInset);
    return x0 + fmaxf(timeToX(clip.start + fadeLength(clip.fadeIn)) - x0, kFadeHandleInset);
}

int Timeline::fadeHandleAt(const TimelineClip& clip, float mx, float my, float clipY) const
{
    if (!(fabsf(my - (clipY + 5.0f)) <= 7.0f)) return 0;
    const float dIn = fabsf(mx - fadeHandleX(clip, false));
    const float dOut = fabsf(mx - fadeHandleX(clip, true));
    // (a clip whose times are not numbers has no handle to grab: every comparison with NaN is false)
    if (!(dIn <= 7.0f) && !(dOut <= 7.0f)) return 0;
    return dIn <= dOut ? 1 : 2;
}

// How far inside a bar its edge is grabbed to trim it: the pixels the application asked for, and
// never more than a third of a narrow bar (so that its middle still moves it), nor less than the
// six pixels it always was.
float Timeline::clipEdgeZone(float barWidth) const
{
    if (!(barWidth > 0.0f)) return 6.0f;
    return fmaxf(6.0f, fminf(clipEdgeGrab_, barWidth / 3.0f));
}

void Timeline::setClipEdgeGrab(float pixels)
{
    if (std::isfinite(pixels)) clipEdgeGrab_ = fmaxf(6.0f, fminf(pixels, 64.0f));
}

// True when the pointer is where a press would trim a clip: on the edge of a bar, and not on a
// fade handle, a point of its curve or a span over it.
bool Timeline::overClipEdge(float mx, float my) const
{
    if (grabClips_) return false;
    int span = -1;
    if (spanPartAt(mx, my, span) != 0) return false;
    const Rect b = absoluteRect();
    if (mx < b.x + kHeaderW || my < b.y + kRulerH) return false;
    const int ti = trackAtY(my);
    if (ti < 0) return false;
    const TimelineTrack& trk = tracks_[ti];
    if (trk.locked) return false;
    const auto visible = visibleTracks();
    int row = 0;
    while (row < static_cast<int>(visible.size()) && visible[row] != ti) ++row;
    const float cy = b.y + kRulerH + row * kTrackH - verticalScroll_ + 3;
    const float ch = kTrackH - 6;
    if (my < cy || my > cy + ch) return false;
    for (int ci = 0; ci < static_cast<int>(trk.clips.size()); ++ci)
    {
        const TimelineClip& clip = trk.clips[ci];
        const float cx0 = timeToX(clip.start), cx1 = timeToX(clip.end);
        if (!(mx >= cx0 && mx <= cx1)) continue;
        const float grip = clipEdgeZone(cx1 - cx0);
        if (!(mx < cx0 + grip || mx > cx1 - grip)) return false;
        if (clip.editableFades && fadeHandleAt(clip, mx, my, cy) != 0) return false;
        if (clip.editableEnvelope && envelopeKeyAt(clip, mx, my, cy, ch) >= 0) return false;
        return true;
    }
    return false;
}

double Timeline::snapLimit() const
{
    const TimeMap m = timeMap(absoluteRect());
    return 8.0 * m.range / m.width;
}

// Every time worth snapping to: zero, the playhead, the application's targets, the keyframes of
// every track and the edges of the clips. The clip being dragged and its linked partners are left
// out, and so is the keyframe being dragged.
void Timeline::snapCandidates(int track, int clip, int keyTrack, int key,
        ct::Vector<double>& out) const
{
    out.clear();
    const int link = track >= 0 && clip >= 0 ? tracks_[track].clips[clip].link : -1;
    out.push_back(0.0);
    out.push_back(playhead_);
    for (size_t i = 0; i < snapTargets_.size(); ++i) out.push_back(snapTargets_[i]);
    for (int ti = 0; ti < trackCount(); ++ti)
    {
        const auto& keys = tracks_[ti].keyframes;
        for (int ki = 0; ki < static_cast<int>(keys.size()); ++ki)
        {
            if (ti == keyTrack && ki == key) continue;
            if (keyGroup_.size() > 1 && keys[ki].selected) continue; // they move with the key
            out.push_back(keys[ki].time);
        }
        const auto& clips = tracks_[ti].clips;
        for (int ci = 0; ci < static_cast<int>(clips.size()); ++ci)
        {
            if (ti == track && ci == clip) continue;
            if (link >= 0 && clips[ci].link == link) continue;
            if (dragGroup_.size() > 1 && clips[ci].selected) continue; // they move with the clip
            out.push_back(clips[ci].start);
            out.push_back(clips[ci].end);
        }
    }
}

bool Timeline::snapToEdges(double t, int track, int clip, int keyTrack, int key, double& out) const
{
    if (!snapping_) return false;
    ct::Vector<double> candidates;
    snapCandidates(track, clip, keyTrack, key, candidates);
    return findSnap(candidates, t, snapLimit(), out);
}

// Pulls t to the nearest edge, keyframe or the playhead when it is within a few pixels, and to a
// whole frame when nothing is that close.
double Timeline::snap(double t, int track, int clip, int keyTrack, int key) const
{
    if (!snapping_) return t;
    double edge = t;
    if (snapToEdges(t, track, clip, keyTrack, key, edge)) return edge;
    return snapFrame(t, fps_);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Mouse interaction
// ─────────────────────────────────────────────────────────────────────────────

void Timeline::onMousePress(MouseEvent& e)
{
    Rect b = absoluteRect();
    if (!tooltip().empty()) setTooltip("");

    // A span over the clips: its grips and its tab take the press before the clips do.
    if (e.button == 0 || e.button == 1)
    {
        int index = -1;
        const int part = spanPartAt(e.x, e.y, index);
        if (part == 1)
        {
            e.consumed = true;
            // (last: a handler may set the spans again, or take the timeline out of the tree)
            onSpanPressed.emit(spans_[index].id, e.x, e.y, e.button);
            return;
        }
        if (part >= 2 && e.button == 0)
        {
            dragMode_ = DragMode::SpanEdge;
            dragSpan_ = spans_[index].id;
            dragSpanEnd_ = part == 3;
            dragMoved_ = false;
            e.consumed = true;
            return;
        }
    }

    // Middle button → pan
    if (e.button == 2)
    {
        dragMode_ = DragMode::Pan;
        dragStartX_ = e.x;
        panStartView_ = viewStart_;
        panStartEnd_ = viewEnd_;
        e.consumed = true;
        return;
    }
    // Right-click on a clip: select it and let the application show the menu of what can be done with it.
    if (e.button == 1) {
        const int rt = trackAtY(e.y);
        if (rt < 0 || e.x < b.x + kHeaderW || tracks_[rt].locked) return;
        const auto rtRows = visibleTracks();
        int rtRow = 0;
        while (rtRow < static_cast<int>(rtRows.size()) && rtRows[rtRow] != rt) ++rtRow;
        const float rcy = b.y + kRulerH + rtRow * kTrackH - verticalScroll_ + 3;
        for (int ci = 0; ci < static_cast<int>(tracks_[rt].clips.size()); ++ci) {
            const auto& clip = tracks_[rt].clips[ci];
            if (e.x < timeToX(clip.start) || e.x > timeToX(clip.end) || e.y < rcy || e.y > rcy + kTrackH - 6) continue;
            if (!clip.selected) {
                clearSelection();
                tracks_[rt].clips[ci].selected = true;
                markDirty();
                e.consumed = true;
                if (WidgetApp::instance().emitGone(this, onClipSelected, rt, ci)) return; // (a handler took the timeline out of the tree)
            }
            markDirty();
            e.consumed = true;
            onClipContextMenu.emit(rt, ci, e.x, e.y);
            return;
        }
        return;
    }
    if (e.button != 0) return;

    // Left-click on ruler → scrub playhead
    if (e.y < b.y + kRulerH && e.x > b.x + kHeaderW)
    {
        dragMode_ = DragMode::Scrub;
        playhead_ = xToTime(e.x);
        markDirty();
        e.consumed = true;
        onPlayheadChanged.emit(playhead_); // (last: a handler may take the timeline out of the tree)
        return;
    }

    int ti = trackAtY(e.y);
    if (ti < 0) return;

    auto& trk = tracks_[ti];
    if (e.x < b.x + kHeaderW)
    {
        const auto visible = visibleTracks();
        int hrow = 0;
        while (hrow < static_cast<int>(visible.size()) && visible[hrow] != ti) ++hrow;
        const float hy = b.y + kRulerH + hrow * kTrackH - verticalScroll_;
        if (hitsButton(muteButton(b.x, kHeaderW, hy, kTrackH), e.x, e.y))
        {
            setTrackMuted(ti, !trk.muted);
        }
        else if (hitsButton(lockButton(b.x, kHeaderW, hy, kTrackH), e.x, e.y))
        {
            trk.locked = !trk.locked;
            markDirty();
            e.consumed = true;
            onTrackLockChanged.emit(ti, trk.locked); // (last: a handler may take the timeline out of the tree)
            return;
        }
        else
        {
            bool children = false;
            for (const auto& child: tracks_)
                if (child.parent == ti) children = true;
            if (children) setExpanded(ti, !trk.expanded);
            setSelectedTrack(ti);
        }
        e.consumed = true;
        return;
    }
    if (trk.locked)
    {
        clearSelection();
        return;
    }
    const auto rows = visibleTracks();
    int row = 0;
    while (row < static_cast<int>(rows.size()) && rows[row] != ti) ++row;

    // Keyframe hit (diamond proximity)
    for (int ki = 0; ki < static_cast<int>(trk.keyframes.size()) && !trk.keysInert; ++ki)
    {
        float kx = timeToX(trk.keyframes[ki].time);
        float ky = b.y + kRulerH + row * kTrackH - verticalScroll_ + kTrackH * 0.5f;
        if (std::fabs(e.x - kx) + std::fabs(e.y - ky) < 8)
        {
            // Ctrl+click toggles the key, Shift+click adds it, a plain click selects only it; a
            // plain click on a key that is already selected keeps the other keys, so they can be
            // dragged together (a click without a drag keeps only that key).
            bool collapse = false;
            if (e.ctrl)
            {
                trk.keyframes[ki].selected = !trk.keyframes[ki].selected;
                if (trk.keyframes[ki].selected) onKeyframeSelected.emit(ti, ki);
                markDirty();
                e.consumed = true;
                return;
            }
            if (e.shift)
            {
                trk.keyframes[ki].selected = true;
            }
            else if (trk.keyframes[ki].selected)
            {
                for (auto& other: tracks_)
                    for (auto& clip: other.clips) clip.selected = false;
                collapse = selectedKeyCount() > 1;
            }
            else
            {
                clearSelection();
                trk.keyframes[ki].selected = true;
            }
            dragMode_ = DragMode::MoveKey;
            dragTrack_ = ti;
            dragIndex_ = ki;
            dragOrigTime_ = trk.keyframes[ki].time;
            dragStartX_ = e.x;
            dragMoved_ = false;
            keyGroup_.clear();
            ct::Vector<TimelineKeyRef> picked;
            selectedKeys(picked);
            if (picked.size() > 1)
                for (size_t i = 0; i < picked.size(); ++i)
                {
                    KeyMember member;
                    member.track = picked[i].track;
                    member.key = picked[i].key;
                    member.time = tracks_[member.track].keyframes[member.key].time;
                    keyGroup_.push_back(member);
                }
            collapseKeyOnRelease_ = collapse;
            onKeyframeSelected.emit(ti, ki);
            if (e.clickCount >= 2) onKeyframeDoubleClicked.emit(ti, ki);
            e.consumed = true;
            return;
        }
    }

    // Clip hit
    for (int ci = 0; ci < static_cast<int>(trk.clips.size()); ++ci)
    {
        float cx0 = timeToX(trk.clips[ci].start);
        float cx1 = timeToX(trk.clips[ci].end);
        float cy = b.y + kRulerH + row * kTrackH - verticalScroll_ + 3;
        float ch = kTrackH - 6;

        if (e.x >= cx0 && e.x <= cx1 && e.y >= cy && e.y <= cy + ch)
        {
            // Grab mode: the application takes the press. The clip is selected (alone), and
            // nothing moves, trims or edits.
            if (grabClips_)
            {
                clearSelection();
                trk.clips[ci].selected = true;
                onClipSelected.emit(ti, ci);
                dragMode_ = DragMode::Grab;
                dragTrack_ = ti;
                dragIndex_ = ci;
                dragMoved_ = false;
                dragStartX_ = e.x;
                dragGroup_.clear();
                collapseOnRelease_ = false;
                onClipGrabbed.emit(ti, ci, e.x, xToTime(e.x));
                markDirty();
                e.consumed = true;
                return;
            }
            // Ctrl+click toggles the clip, Shift+click adds it, a plain click selects only it; a
            // plain click on a clip that is already selected keeps the others, so they can be
            // dragged together (a click without a drag keeps only that clip). The edges of the bar
            // resize and stretch, they do not change the selection.
            const float grip = clipEdgeZone(cx1 - cx0);
            const bool edge = e.x < cx0 + grip || e.x > cx1 - grip;
            bool collapse = false;
            if (!edge && e.ctrl)
            {
                trk.clips[ci].selected = !trk.clips[ci].selected;
                if (trk.clips[ci].selected) onClipSelected.emit(ti, ci);
                markDirty();
                e.consumed = true;
                return;
            }
            if (!edge && e.shift)
            {
                trk.clips[ci].selected = true;
            }
            else if (!edge && trk.clips[ci].selected)
            {
                clearKeySelection();
                collapse = selectedClipCount() > 1;
            }
            else
            {
                clearSelection();
                trk.clips[ci].selected = true;
            }
            if (WidgetApp::instance().emitGone(this, onClipSelected, ti, ci))
            {
                e.consumed = true; // (a handler took the timeline out of the tree: nothing of it is touched, see WidgetApp::hasGone)
                return;
            }

            // The volume curve inside the bar: a point is grabbed, a double-click adds or removes
            // one. The first and last points sit on the edges of the bar, where a drag would resize
            // it: a point is grabbed there too when the pointer is on it.
            TimelineClip& clip = trk.clips[ci];
            // The handle of a fade, on the top edge of the bar: a drag changes the fade.
            if (clip.editableFades)
            {
                const int handle = fadeHandleAt(clip, e.x, e.y, cy);
                if (handle != 0)
                {
                    dragMode_ = handle == 1 ? DragMode::MoveFadeIn : DragMode::MoveFadeOut;
                    dragTrack_ = ti;
                    dragIndex_ = ci;
                    dragStartX_ = e.x;
                    dragOrigFade_ = handle == 1 ? clip.fadeIn : clip.fadeOut;
                    dragMoved_ = false;
                    e.consumed = true;
                    return;
                }
            }
            if (clip.editableEnvelope)
            {
                const bool inside = e.x > cx0 + 6 && e.x < cx1 - 6;
                const int hit = envelopeKeyAt(clip, e.x, e.y, cy, ch);
                if (inside && e.clickCount >= 2)
                {
                    if (hit >= 0)
                    {
                        clip.envelope.erase(clip.envelope.begin() + hit);
                    }
                    else
                    {
                        const double time = maxTime(clip.offset,
                                minTime(clip.offset + (clip.end - clip.start) * clip.speed,
                                        clip.offset + (xToTime(e.x) - clip.start) * clip.speed));
                        const float f = 1.0f - (e.y - cy - 2.0f) / (ch - 4.0f);
                        const float value = std::max(clip.envelopeMin,
                                std::min(clip.envelopeMax,
                                        clip.envelopeMin +
                                                f * (clip.envelopeMax - clip.envelopeMin)));
                        CurveKey added;
                        added.time = time;
                        added.value = value;
                        if (clip.envelope.empty())
                        {
                            // A new curve starts flat from one end of the clip to the other.
                            CurveKey first, last;
                            first.time = clip.offset;
                            last.time = clip.offset + (clip.end - clip.start) * clip.speed;
                            first.value = last.value = clip.envelopeRest;
                            clip.envelope.push_back(first);
                            clip.envelope.push_back(last);
                        }
                        int at = 0;
                        while (at < static_cast<int>(clip.envelope.size()) &&
                                clip.envelope[at].time < time)
                            ++at;
                        clip.envelope.insert(clip.envelope.begin() + at, added);
                    }
                    for (int k = 0; k < static_cast<int>(clip.envelope.size()); ++k)
                        CurveEditor::autoTangentsAt(clip.envelope, k, true);
                    onEnvelopeChanged.emit(ti, ci);
                    markDirty();
                    e.consumed = true;
                    return;
                }
                if (hit >= 0)
                {
                    dragMode_ = DragMode::MoveEnvelopeKey;
                    dragTrack_ = ti;
                    dragIndex_ = ci;
                    dragKey_ = hit;
                    e.consumed = true;
                    return;
                }
            }

            if (e.x < cx0 + grip) dragMode_ = DragMode::ResizeClipL;
            else if (e.x > cx1 - grip)
                dragMode_ = e.ctrl ? DragMode::StretchClipR
                                   : DragMode::ResizeClipR; // Ctrl: change the speed
            else
                dragMode_ = DragMode::MoveClip;

            dragTrack_ = ti;
            dragIndex_ = ci;
            dragOrigTime_ = trk.clips[ci].start;
            dragOrigEnd_ = trk.clips[ci].end;
            dragOrigOffset_ = trk.clips[ci].offset;
            dragOrigSpeed_ = trk.clips[ci].speed;
            dragMoved_ = false;
            dragStartX_ = e.x;
            dragGroup_.clear();
            if (dragMode_ == DragMode::MoveClip)
            {
                ct::Vector<TimelineClipRef> picked;
                selectedClips(picked);
                if (picked.size() > 1)
                    for (size_t i = 0; i < picked.size(); ++i)
                    {
                        DragMember member;
                        member.track = picked[i].track;
                        member.clip = picked[i].clip;
                        member.start = tracks_[member.track].clips[member.clip].start;
                        member.end = tracks_[member.track].clips[member.clip].end;
                        dragGroup_.push_back(member);
                    }
            }
            collapseOnRelease_ = collapse && dragMode_ == DragMode::MoveClip;
            e.consumed = true;
            return;
        }
    }
    if (e.clickCount >= 2)
    {
        clearSelection();
        const int key = addKeyframe(ti, maxTime(viewStart_, minTime(viewEnd_, xToTime(e.x))));
        onKeyframeAdded.emit(ti, key);
        e.consumed = true;
        return;
    }
    // Empty part of a track: a drag draws a rectangle that selects the clips inside it.
    if (!(e.shift || e.ctrl)) clearSelection();
    marqueeBase_.clear();
    selectedClips(marqueeBase_);
    selectedKeys(marqueeKeyBase_);
    marqueeX0_ = marqueeX1_ = e.x;
    marqueeY0_ = marqueeY1_ = e.y;
    dragMode_ = DragMode::Marquee;
    e.consumed = true;
}

void Timeline::updateMarquee()
{
    const Rect b = absoluteRect();
    const float x0 = std::min(marqueeX0_, marqueeX1_), x1 = std::max(marqueeX0_, marqueeX1_);
    const float y0 = std::min(marqueeY0_, marqueeY1_), y1 = std::max(marqueeY0_, marqueeY1_);
    const auto rows = visibleTracks();
    const TimeMap tm = timeMap(b);
    for (int ti = 0; ti < trackCount(); ++ti)
    {
        int row = 0;
        while (row < static_cast<int>(rows.size()) && rows[row] != ti) ++row;
        const bool shown = row < static_cast<int>(rows.size()) && !tracks_[ti].locked;
        const float cy = b.y + kRulerH + row * kTrackH - verticalScroll_ + 3;
        const float ch = kTrackH - 6;
        for (int ci = 0; ci < static_cast<int>(tracks_[ti].clips.size()); ++ci)
        {
            auto& clip = tracks_[ti].clips[ci];
            bool selected = false;
            for (size_t i = 0; i < marqueeBase_.size() && !selected; ++i)
                selected = marqueeBase_[i].track == ti && marqueeBase_[i].clip == ci;
            if (shown)
            {
                const float cx0 = tm.x(clip.start), cx1 = tm.x(clip.end);
                if (cx1 > b.x + kHeaderW && cx1 >= x0 && cx0 <= x1 && cy + ch >= y0 && cy <= y1)
                    selected = true;
            }
            clip.selected = selected;
        }
        const float ky = b.y + kRulerH + row * kTrackH - verticalScroll_ + kTrackH * 0.5f;
        for (int ki = 0; ki < static_cast<int>(tracks_[ti].keyframes.size()); ++ki)
        {
            auto& kf = tracks_[ti].keyframes[ki];
            bool selected = false;
            for (size_t i = 0; i < marqueeKeyBase_.size() && !selected; ++i)
                selected = marqueeKeyBase_[i].track == ti && marqueeKeyBase_[i].key == ki;
            if (shown && !tracks_[ti].keysInert)
            {
                const float kx = tm.x(kf.time);
                if (kx > b.x + kHeaderW && kx + 6 >= x0 && kx - 6 <= x1 && ky + 6 >= y0 &&
                        ky - 6 <= y1)
                    selected = true;
            }
            kf.selected = selected;
        }
    }
}

void Timeline::onMouseRelease(MouseEvent& e)
{
    if (dragMode_ == DragMode::SpanEdge)
    {
        dragMode_ = DragMode::None;
        const int id = dragSpan_;
        dragSpan_ = -1;
        dragMoved_ = false;
        markDirty();
        e.consumed = true;
        onSpanEdgeReleased.emit(id); // (last: a handler may take the timeline out of the tree)
        return;
    }
    if (!dragTargetExists())
    {
        dragMode_ = DragMode::None;
        dragTrack_ = dragIndex_ = dragKey_ = -1;
        dragMoved_ = false;
        dragGroup_.clear();
        keyGroup_.clear();
    }
    const bool grabbed = dragMode_ == DragMode::Grab;
    const bool marquee = dragMode_ == DragMode::Marquee;
    const bool collapse = collapseOnRelease_ && !dragMoved_ && dragMode_ == DragMode::MoveClip &&
                          dragTrack_ >= 0 && dragTrack_ < static_cast<int>(tracks_.size()) &&
                          dragIndex_ >= 0 &&
                          dragIndex_ < static_cast<int>(tracks_[dragTrack_].clips.size());
    if (collapse)
    {
        clearSelection();
        tracks_[dragTrack_].clips[dragIndex_].selected = true;
    }
    const bool collapseKey = collapseKeyOnRelease_ && !dragMoved_ &&
                             dragMode_ == DragMode::MoveKey && dragTrack_ >= 0 &&
                             dragTrack_ < static_cast<int>(tracks_.size()) && dragIndex_ >= 0 &&
                             dragIndex_ < static_cast<int>(tracks_[dragTrack_].keyframes.size());
    if (collapseKey)
    {
        clearSelection();
        tracks_[dragTrack_].keyframes[dragIndex_].selected = true;
    }
    collapseKeyOnRelease_ = false;
    ct::Vector<KeyMember> keyGroup = keyGroup_;
    keyGroup_.clear();
    collapseOnRelease_ = false;
    ct::Vector<DragMember> group = dragGroup_;
    dragGroup_.clear();
    const bool edited =
            dragMoved_ && dragTrack_ >= 0 && dragIndex_ >= 0 &&
            (dragMode_ == DragMode::MoveClip || dragMode_ == DragMode::ResizeClipL ||
                    dragMode_ == DragMode::ResizeClipR || dragMode_ == DragMode::StretchClipR ||
                    dragMode_ == DragMode::MoveFadeIn || dragMode_ == DragMode::MoveFadeOut);
    const int editedTrack = dragTrack_;
    const int editedClip = dragIndex_;
    const bool keyDragged = dragMode_ == DragMode::MoveKey && dragTrack_ >= 0 &&
                            dragTrack_ < static_cast<int>(tracks_.size()) && dragIndex_ >= 0 &&
                            dragIndex_ < static_cast<int>(tracks_[dragTrack_].keyframes.size());
    const double droppedTime = keyDragged ? tracks_[dragTrack_].keyframes[dragIndex_].time : 0.0;
    const double startTime = dragOrigTime_;
    dragMoved_ = false;
    dragMode_ = DragMode::None;
    dragTrack_ = -1;
    dragIndex_ = -1;
    e.consumed = true;
    // Each signal below may come from a handler that takes the timeline out of the tree (a group of clips reports each of them, one
    // signal after the other): after one that did, nothing of the timeline is touched and nothing more is emitted
    // (WidgetApp::hasGone). A group's later members are lost with it, as everything else the widget was going to say.
    WidgetApp& app = WidgetApp::instance();
    if (grabbed && app.emitGone(this, onClipGrabReleased, e.x, xToTime(e.x))) return;
    if (marquee)
    {
        markDirty();
        ct::Vector<TimelineClipRef> picked;
        selectedClips(picked);
        ct::Vector<TimelineKeyRef> keys;
        selectedKeys(keys);
        if (!picked.empty())
        {
            if (app.emitGone(this, onClipSelected, picked[0].track, picked[0].clip)) return;
        }
        else if (!keys.empty())
        {
            if (app.emitGone(this, onKeyframeSelected, keys[0].track, keys[0].key)) return;
        }
    }
    if (edited && group.size() > 1)
    {
        for (size_t i = 0; i < group.size(); ++i)
            if (app.emitGone(this, onClipEdited, group[i].track, group[i].clip)) return;
    }
    else if (edited)
    {
        if (app.emitGone(this, onClipEdited, editedTrack, editedClip)) return;
    }
    if (keyDragged && keyGroup.size() > 1)
    {
        for (size_t i = 0; i < keyGroup.size(); ++i)
        {
            const double now = tracks_[keyGroup[i].track].keyframes[keyGroup[i].key].time;
            if (now != keyGroup[i].time && app.emitGone(this, onKeyframeDropped, keyGroup[i].track, keyGroup[i].key, keyGroup[i].time, now)) return;
        }
    }
    else if (keyDragged && droppedTime != startTime)
    {
        app.emitGone(this, onKeyframeDropped, editedTrack, editedClip, startTime, droppedTime);
    }
}

bool Timeline::clipAtPoint(float x, float y, int& track, int& clip) const
{
    const Rect b = absoluteRect();
    if (x < b.x + kHeaderW || y < b.y + kRulerH) return false;
    const int ti = trackAtY(y);
    if (ti < 0) return false;
    const auto rows = visibleTracks();
    int row = 0;
    while (row < static_cast<int>(rows.size()) && rows[row] != ti) ++row;
    const float cy = b.y + kRulerH + row * kTrackH - verticalScroll_ + 3;
    const float ch = kTrackH - 6;
    if (y < cy || y > cy + ch) return false;
    const auto& clips = tracks_[ti].clips;
    const TimeMap tm = timeMap(b);
    for (int ci = 0; ci < static_cast<int>(clips.size()); ++ci)
    {
        if (x < tm.x(clips[ci].start) || x > tm.x(clips[ci].end)) continue;
        track = ti;
        clip = ci;
        return true;
    }
    return false;
}

void Timeline::updateClipTooltip(float x, float y)
{
    int ti = 0, ci = 0;
    if (!clipTooltip_ || !clipAtPoint(x, y, ti, ci))
    {
        if (!tooltip().empty()) setTooltip("");
        return;
    }
    const String text = clipTooltip_(ti, ci);
    if (text != tooltip()) setTooltip(text);
}

void Timeline::onMouseMove(MouseEvent& e)
{
    if (!dragTargetExists())
    {
        dragMode_ = DragMode::None;
        dragTrack_ = dragIndex_ = dragKey_ = -1;
        dragMoved_ = false;
        dragGroup_.clear();
        keyGroup_.clear();
    }
    if (dragMode_ == DragMode::None)
    {
        // The tab of a span says what the span is; elsewhere the clip under the pointer does.
        int index = -1;
        if (spanPartAt(e.x, e.y, index) == 1)
        {
            if (spans_[index].tooltip != tooltip()) setTooltip(spans_[index].tooltip);
        }
        else
            updateClipTooltip(e.x, e.y);
        // The edge of a bar says that a drag there trims it.
        setCursor(overClipEdge(e.x, e.y) ? CursorType::SizeH : CursorType::Arrow);
    }
    switch (dragMode_)
    {
        case DragMode::SpanEdge:
            // The time under the pointer, snapped as the edge of a clip is (to the edges of the
            // other clips, the bars, the playhead).
            dragMoved_ = true;
            markDirty();
            e.consumed = true;
            // (last: a handler may set the spans again, or take the timeline out of the tree)
            onSpanEdgeDragged.emit(dragSpan_, dragSpanEnd_, snap(xToTime(e.x), -1, -1));
            break;

        case DragMode::Scrub:
            playhead_ = xToTime(e.x);
            markDirty();
            e.consumed = true;
            onPlayheadChanged.emit(playhead_); // (last: a handler may take the timeline out of the tree)
            break;

        case DragMode::Pan:
        {
            const double dt = xToTime(dragStartX_) - xToTime(e.x);
            viewStart_ = panStartView_ + dt;
            viewEnd_ = panStartEnd_ + dt;
            markDirty();
            e.consumed = true;
            break;
        }
        case DragMode::MoveKey:
        {
            const double dt = xToTime(e.x) - xToTime(dragStartX_);
            const double snapped = snap(dragOrigTime_ + dt, -1, -1, dragTrack_, dragIndex_);
            const double time = maxTime(viewStart_, minTime(viewEnd_, snapped));
            dragMoved_ = true;
            // Several selected keys move together by the same amount, each on its own track.
            if (keyGroup_.size() > 1)
            {
                double delta = time - dragOrigTime_;
                double earliest = keyGroup_[0].time;
                for (size_t i = 1; i < keyGroup_.size(); ++i)
                    earliest = minTime(earliest, keyGroup_[i].time);
                delta = maxTime(delta, -earliest);
                for (size_t i = 0; i < keyGroup_.size(); ++i)
                {
                    const double moved = keyGroup_[i].time + delta;
                    tracks_[keyGroup_[i].track].keyframes[keyGroup_[i].key].time = moved;
                    onKeyframeMoved.emit(keyGroup_[i].track, keyGroup_[i].key, moved);
                }
                markDirty();
                e.consumed = true;
                break;
            }
            tracks_[dragTrack_].keyframes[dragIndex_].time = time;
            onKeyframeMoved.emit(dragTrack_, dragIndex_, time);
            markDirty();
            e.consumed = true;
            break;
        }
        case DragMode::Marquee:
            marqueeX1_ = e.x;
            marqueeY1_ = e.y;
            updateMarquee();
            markDirty();
            e.consumed = true;
            break;

        case DragMode::MoveClip:
        {
            const double dt = xToTime(e.x) - xToTime(dragStartX_);
            const double len = dragOrigEnd_ - dragOrigTime_;
            double start = dragOrigTime_ + dt;
            double edge = 0.0;
            if (snapToEdges(start, dragTrack_, dragIndex_, -1, -1, edge)) start = edge;
            else if (snapToEdges(start + len, dragTrack_, dragIndex_, -1, -1, edge))
                start = edge - len;
            else if (snapping_)
                start = snapFrame(start, fps_);
            start = maxTime(0.0, start);
            // Several selected clips move together by the same amount, each on its own track.
            if (dragGroup_.size() > 1)
            {
                double delta = start - dragOrigTime_;
                double earliest = dragGroup_[0].start;
                for (size_t i = 1; i < dragGroup_.size(); ++i)
                    earliest = minTime(earliest, dragGroup_[i].start);
                delta = maxTime(delta, -earliest);
                for (size_t i = 0; i < dragGroup_.size(); ++i)
                {
                    auto& moved = tracks_[dragGroup_[i].track].clips[dragGroup_[i].clip];
                    moved.start = dragGroup_[i].start + delta;
                    moved.end = dragGroup_[i].end + delta;
                }
                dragMoved_ = true;
                for (size_t i = 0; i < dragGroup_.size(); ++i)
                    onClipChanged.emit(dragGroup_[i].track, dragGroup_[i].clip);
                markDirty();
                e.consumed = true;
                break;
            }
            // Dragging onto another track of the same kind moves the clip there.
            const int under = trackAtY(e.y);
            if (under >= 0 && under != dragTrack_ &&
                    tracks_[under].kind == tracks_[dragTrack_].kind && !tracks_[under].locked)
            {
                TimelineClip moved = tracks_[dragTrack_].clips[dragIndex_];
                tracks_[dragTrack_].clips.erase(tracks_[dragTrack_].clips.begin() + dragIndex_);
                tracks_[under].clips.push_back(moved);
                dragTrack_ = under;
                dragIndex_ = static_cast<int>(tracks_[under].clips.size()) - 1;
            }
            auto& clip = tracks_[dragTrack_].clips[dragIndex_];
            clip.start = start;
            clip.end = start + len;
            dragMoved_ = true;
            markDirty();
            e.consumed = true;
            onClipChanged.emit(dragTrack_, dragIndex_);
            break;
        }
        case DragMode::ResizeClipL:
        {
            const double dt = xToTime(e.x) - xToTime(dragStartX_);
            auto& clip = tracks_[dragTrack_].clips[dragIndex_];
            double start = snap(dragOrigTime_ + dt, dragTrack_, dragIndex_);
            // Trimming the head cannot reveal media before its first frame.
            if (clip.sourceLength > 0)
                start = maxTime(start, dragOrigTime_ - dragOrigOffset_ / clip.speed);
            start = maxTime(0.0, minTime(start, clip.end - 0.04));
            if (clip.sourceLength > 0)
                clip.offset = dragOrigOffset_ + (start - dragOrigTime_) * clip.speed;
            clip.start = start;
            dragMoved_ = true;
            onClipChanged.emit(dragTrack_, dragIndex_);
            markDirty();
            e.consumed = true;
            break;
        }
        case DragMode::ResizeClipR:
        {
            const double dt = xToTime(e.x) - xToTime(dragStartX_);
            auto& clip = tracks_[dragTrack_].clips[dragIndex_];
            double end = snap(dragOrigEnd_ + dt, dragTrack_, dragIndex_);
            end = maxTime(end, clip.start + 0.04);
            if (clip.sourceLength > 0)
                end = minTime(end, clip.start + (clip.sourceLength - clip.offset) / clip.speed);
            clip.end = end;
            dragMoved_ = true;
            onClipChanged.emit(dragTrack_, dragIndex_);
            markDirty();
            e.consumed = true;
            break;
        }
        case DragMode::MoveFadeIn:
        case DragMode::MoveFadeOut:
        {
            auto& clip = tracks_[dragTrack_].clips[dragIndex_];
            const bool out = dragMode_ == DragMode::MoveFadeOut;
            // The handle follows the pointer by how far it has moved since it was grabbed: the
            // fade in gets longer to the right, the fade out to the left.
            // (fmax and fmin drop a NaN: a clip or a fade that is not a number asks for 0)
            const double moved = xToTime(e.x) - xToTime(dragStartX_);
            const double fade = fmax(0.0,
                    fmin(clip.end - clip.start, dragOrigFade_ + (out ? -moved : moved)));
            (out ? clip.fadeOut : clip.fadeIn) = fade; // the application may change it back
            dragMoved_ = true;
            markDirty();
            e.consumed = true;
            // (last: a handler may take the clip away or the timeline out of the tree)
            onFadeChanged.emit(dragTrack_, dragIndex_, out, fade);
            break;
        }
        case DragMode::MoveEnvelopeKey:
        {
            auto& clip = tracks_[dragTrack_].clips[dragIndex_];
            if (dragKey_ < 0 || dragKey_ >= static_cast<int>(clip.envelope.size())) break;
            Rect b = absoluteRect();
            const auto rows = visibleTracks();
            int row = 0;
            while (row < static_cast<int>(rows.size()) && rows[row] != dragTrack_) ++row;
            const float cy = b.y + kRulerH + row * kTrackH - verticalScroll_ + 3;
            const float ch = kTrackH - 6;
            double time = clip.offset + (xToTime(e.x) - clip.start) * clip.speed;
            const double lo = clip.offset, hi = clip.offset + (clip.end - clip.start) * clip.speed;
            time = maxTime(lo, minTime(hi, time));
            // Points keep their order along the clip.
            if (dragKey_ > 0) time = maxTime(time, clip.envelope[dragKey_ - 1].time + 0.001);
            if (dragKey_ + 1 < static_cast<int>(clip.envelope.size()))
                time = minTime(time, clip.envelope[dragKey_ + 1].time - 0.001);
            const float f = 1.0f - (e.y - cy - 2.0f) / (ch - 4.0f);
            const float value = std::max(clip.envelopeMin,
                    std::min(clip.envelopeMax,
                            clip.envelopeMin + f * (clip.envelopeMax - clip.envelopeMin)));
            clip.envelope[dragKey_].time = time;
            clip.envelope[dragKey_].value = value;
            for (int k = std::max(0, dragKey_ - 1);
                    k <= std::min(static_cast<int>(clip.envelope.size()) - 1, dragKey_ + 1); ++k)
                CurveEditor::autoTangentsAt(clip.envelope, k, true);
            onEnvelopeChanged.emit(dragTrack_, dragIndex_);
            markDirty();
            e.consumed = true;
            break;
        }
        case DragMode::StretchClipR:
        {
            // The clip keeps the same piece of media but takes more or less time: that is the
            // speed.
            const double dt = xToTime(e.x) - xToTime(dragStartX_);
            auto& clip = tracks_[dragTrack_].clips[dragIndex_];
            const double used = (dragOrigEnd_ - dragOrigTime_) * dragOrigSpeed_; // seconds of media
            double end = snap(dragOrigEnd_ + dt, dragTrack_, dragIndex_);
            end = maxTime(end, clip.start + 0.04);
            const double speed = maxTime(0.1, minTime(32.0, used / (end - clip.start)));
            clip.speed = speed;
            clip.end = clip.start + used / speed;
            dragMoved_ = true;
            onClipChanged.emit(dragTrack_, dragIndex_);
            markDirty();
            e.consumed = true;
            break;
        }
        case DragMode::Grab:
            onClipGrabMoved.emit(e.x, xToTime(e.x));
            e.consumed = true;
            break;

        case DragMode::None:
            break;
    }
}

void Timeline::onKeyPress(KeyEvent& e)
{
    // Only the editing keys the application answers through onKeyPressed stay here; the rest go on
    // to the shortcuts.
    namespace Key = ig::retained::Key;
    if (labelTrack_ >= 0) return; // (the label being typed has the keys)
    const bool plain = !e.ctrl && !e.alt && !e.super;
    const bool command = e.ctrl && !e.shift && !e.alt && !e.super;
    const bool editing = (plain && (e.key == Key::Delete || e.key == Key::Backspace)) ||
                         (command && (e.key == Key::C || e.key == Key::X || e.key == Key::V ||
                                             e.key == Key::D || e.key == Key::A));
    if (editing && !onKeyPressed.empty()) e.consumed = true;
    onKeyPressed.emit(e.key, (e.shift ? 1 : 0) | (e.ctrl ? 2 : 0));
}

bool Timeline::acceptsDrop(const DragPayload& p)
{
    (void) p;
    return true;
}

void Timeline::onDropReceive(const DragPayload& p)
{
    onDrop.emit(p, trackAtY(p.dropY), xToTime(p.dropX));
}

void Timeline::onMouseScroll(MouseEvent& e)
{
    // With Shift held some systems turn the vertical wheel into a sideways one.
    const float wheel = (e.shift && e.scrollY == 0) ? e.scrollX : e.scrollY;
    if (wheel == 0) return;
    const bool overHeader = e.x < absoluteRect().x + kHeaderW;
    const bool overBar = vbar_->isVisible() && vbar_->absoluteRect().contains(e.x, e.y);
    if (labelTrack_ >= 0) finishLabelEdit(true, true);
    if (e.ctrl)
    {
        // Ctrl + wheel: taller or shorter tracks
        setTrackHeight(kTrackH + wheel * 6.0f);
        onTrackHeightChanged.emit(kTrackH);
        e.consumed = true;
        return;
    }
    if ((!e.shift && (overHeader || overBar)) || (wheelScrollsTracks_ && !e.shift))
    {
        setVerticalScroll(verticalScroll_ - wheel * kTrackH);
        e.consumed = true;
        return;
    }
    // Wheel, or Shift + wheel: zoom the time (the width), centred on mouse X
    const double tAtMouse = maxTime(viewStart_, xToTime(e.x));
    const double factor = (wheel > 0) ? 0.9 : 1.1;
    const double nextRange = (viewEnd_ - viewStart_) * factor;
    if (!finiteTime(nextRange) || nextRange < 0.001 || nextRange > 1000000.0) return;
    viewStart_ = tAtMouse + (viewStart_ - tAtMouse) * factor;
    viewEnd_ = tAtMouse + (viewEnd_ - tAtMouse) * factor;
    markDirty();
    e.consumed = true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Naming a keyframe in place
// ─────────────────────────────────────────────────────────────────────────────

void Timeline::editKeyframeLabel(int trackId, int keyIdx)
{
    if (trackId < 0 || trackId >= trackCount() || tracks_[trackId].locked) return;
    auto& keys = tracks_[trackId].keyframes;
    if (keyIdx < 0 || keyIdx >= static_cast<int>(keys.size())) return;
    if (labelTrack_ >= 0) finishLabelEdit(true, false);
    const auto rows = visibleTracks();
    int row = 0;
    while (row < static_cast<int>(rows.size()) && rows[row] != trackId) ++row;
    if (row >= static_cast<int>(rows.size())) return;
    if (!labelInput_)
    {
        labelInput_ = createChild<LabelInput>(this);
        labelInput_->setVisible(false);
    }
    const Rect b = absoluteRect();
    constexpr float width = 150.0f;
    float x = timeToX(keys[keyIdx].time) - b.x + 8.0f;
    x = std::min(x, std::max(kHeaderW, b.w - width - 2.0f));
    const float y = kRulerH + row * kTrackH - verticalScroll_ + 2.0f;
    labelInput_->setRect({ x, y, width, kTrackH - 4.0f });
    labelInput_->setText(keys[keyIdx].label);
    labelInput_->setVisible(true);
    labelTrack_ = trackId;
    labelKey_ = keyIdx;
    WidgetApp::instance().setFocused(labelInput_);
    labelInput_->selectAll();
    markDirty();
}

void Timeline::finishLabelEdit(bool keep, bool refocus)
{
    if (labelTrack_ < 0) return;
    const int ti = labelTrack_;
    const int ki = labelKey_;
    labelTrack_ = -1;
    labelKey_ = -1;
    const String text = labelInput_ ? labelInput_->text() : String();
    if (labelInput_) labelInput_->setVisible(false);
    markDirty();
    if (refocus) WidgetApp::instance().setFocused(this);
    if (keep && ti < trackCount() && ki < static_cast<int>(tracks_[ti].keyframes.size()) &&
            !(text == tracks_[ti].keyframes[ki].label))
    {
        tracks_[ti].keyframes[ki].label = text;
        onKeyframeLabelEdited.emit(ti, ki, text);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Painting — main entry
// ─────────────────────────────────────────────────────────────────────────────

void Timeline::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect b = absoluteRect();
    syncScrollBar();

    ctx.pushClip(b);

    // Background
    const Color& canvas = bgColor_.a > 0 ? bgColor_ : ec().tlBg;
    ctx.fill.SetColor(canvas.r, canvas.g, canvas.b, canvas.a);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    paintRuler(ctx, b);
    ctx.pushClip({ b.x, b.y + kRulerH, b.w, std::max(0.0f, b.h - kRulerH) });
    paintTracks(ctx, b);
    if (!spans_.empty())
    {
        ctx.pushClip({ b.x + kHeaderW, b.y + kRulerH, fmaxf(0.0f, b.w - kHeaderW), fmaxf(0.0f, b.h - kRulerH) });
        paintSpans(ctx, b);
        ctx.popClip();
    }
    ctx.popClip();
    paintMarkedRange(ctx, b);
    paintMarquee(ctx, b);
    paintPlayhead(ctx, b);

    // Border (4 edges)
    ctx.fill.SetColor(ec().tlBorder);
    ctx.fillRect(b.x, b.y, b.w, 1);
    ctx.fillRect(b.x, b.y + b.h - 1, b.w, 1);
    ctx.fillRect(b.x, b.y, 1, b.h);
    ctx.fillRect(b.x + b.w - 1, b.y, 1, b.h);

    ctx.popClip();

    Widget::paint(ctx);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Spans: the boxes the application lays over the clips
// ─────────────────────────────────────────────────────────────────────────────

static constexpr float kSpanTabH = 15.0f;
static constexpr float kSpanGripW = 7.0f;

bool Timeline::spanRect(const TimelineSpan& span, Rect& out) const
{
    // (a span whose times are not numbers, or that ends before it starts, is not there; the infinities and
    // the enormous are as far as a time of the timeline goes)
    const double start = saneTime(span.start, 0.0);
    const double end = saneTime(span.end, 0.0);
    if (span.start != span.start || span.end != span.end || !(end > start)) return false;
    const Rect b = absoluteRect();
    const auto rows = visibleTracks();
    int rowA = -1, rowB = -1;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        if (rows[r] == span.trackA) rowA = r;
        if (rows[r] == span.trackB) rowB = r;
    }
    if (rowA < 0 || rowB < 0) return false;
    const int top = rowA < rowB ? rowA : rowB, bottom = rowA < rowB ? rowB : rowA;
    const float x0 = timeToX(start), x1 = timeToX(end);
    out = { x0, b.y + kRulerH + top * kTrackH - verticalScroll_ + 1.0f, x1 - x0,
        (bottom - top + 1) * kTrackH - 2.0f };
    return Math::isFinite(out.x) && Math::isFinite(out.w) && Math::isFinite(out.y) && Math::isFinite(out.h);
}

int Timeline::spanPartAt(float x, float y, int& index) const
{
    if (spans_.empty()) return 0;
    const Rect b = absoluteRect();
    if (x < b.x + kHeaderW || y < b.y + kRulerH) return 0;
    for (int i = static_cast<int>(spans_.size()) - 1; i >= 0; --i)
    {
        Rect box;
        if (!spanRect(spans_[i], box)) continue;
        index = i;
        if (i < static_cast<int>(spanTabs_.size()) && spanTabs_[i].w > 0.0f &&
                x >= spanTabs_[i].x && x <= spanTabs_[i].x + spanTabs_[i].w && y >= spanTabs_[i].y &&
                y <= spanTabs_[i].y + spanTabs_[i].h)
            return 1;
        if (y < box.y || y > box.y + kSpanTabH + 3.0f) continue;
        if (fabsf(x - box.x) <= kSpanGripW) return 2;
        if (fabsf(x - (box.x + box.w)) <= kSpanGripW) return 3;
    }
    return 0;
}

void Timeline::paintSpans(PaintContext& ctx, const Rect& b)
{
    spanTabs_.resize(spans_.size());
    for (size_t i = 0; i < spans_.size(); ++i)
    {
        const TimelineSpan& span = spans_[i];
        spanTabs_[i] = { 0.0f, 0.0f, 0.0f, 0.0f };
        Rect box;
        if (!spanRect(span, box) || box.x > b.x + b.w || box.x + box.w < b.x + kHeaderW) continue;
        const Color c = span.color;
        const bool dragged = dragMode_ == DragMode::SpanEdge && dragSpan_ == span.id;
        // The box: a tint over the clips and a frame.
        ctx.fill.SetColor(c.r, c.g, c.b, 30);
        ctx.fillRect(box.x, box.y, box.w, box.h);
        ctx.fill.SetColor(c.r, c.g, c.b, dragged ? 255 : 190);
        ctx.fillRect(box.x, box.y, box.w, 1.0f);
        ctx.fillRect(box.x, box.y + box.h - 1.0f, box.w, 1.0f);
        ctx.fillRect(box.x, box.y, 1.0f, box.h);
        ctx.fillRect(box.x + box.w - 1.0f, box.y, 1.0f, box.h);
        // The lines, inside the frame and under the tab.
        const float top = box.y + kSpanTabH + 3.0f, height = box.h - kSpanTabH - 6.0f;
        if (height > 6.0f && box.w > 4.0f)
        {
            ctx.pushClip({ fmaxf(box.x, b.x + kHeaderW), box.y, box.w, box.h });
            for (size_t l = 0; l < span.lines.size(); ++l)
            {
                const TimelineSpan::Line& line = span.lines[l];
                if (line.points.size() < 2) continue;
                curvePath_.clear();
                // (a point that is not a number is left out, and one outside the box is on its edge)
                for (size_t k = 0; k < line.points.size(); ++k)
                    if (!Math::isNaN(line.points[k].x) && !Math::isNaN(line.points[k].y))
                        curvePath_.push_back({ box.x + Math::sane(line.points[k].x, 0.0f, 0.0f, 1.0f) * box.w,
                            top + (1.0f - Math::sane(line.points[k].y, 0.0f, 0.0f, 1.0f)) * height });
                if (curvePath_.size() < 2) continue;
                ctx.line.SetColor(line.color);
                ctx.drawPolyline(curvePath_, Math::sane(line.thickness, 1.5f, 0.25f, 16.0f), false);
            }
            ctx.popClip();
        }
        // The grips: the top corners, dragged to move the edges.
        ctx.fill.SetColor(c.r, c.g, c.b, 255);
        ctx.fillRect(box.x, box.y, 4.0f, kSpanTabH);
        ctx.fillRect(box.x + box.w - 4.0f, box.y, 4.0f, kSpanTabH);
        // The tab: a dot and the label, in the middle of the top (cut to the box when it is narrow).
        const float asc = setupFont(ctx, Color(245, 246, 250, 255), 9.5f);
        const float dot = span.mark >= 0 ? 11.0f : 0.0f;
        const float textW = ctx.font.GetTextWidth(span.label.c_str());
        const float room = box.w - 12.0f;
        if (room < 14.0f) continue;
        const float tabW = fminf(room, textW + dot + 12.0f);
        const Rect tab = { box.x + (box.w - tabW) * 0.5f, box.y, tabW, kSpanTabH };
        spanTabs_[i] = tab;
        ctx.fill.SetColor(24, 26, 32, 235);
        ctx.fillRect(tab.x, tab.y, tab.w, tab.h);
        ctx.fill.SetColor(c.r, c.g, c.b, 255);
        ctx.fillRect(tab.x, tab.y + tab.h - 1.0f, tab.w, 1.0f);
        ctx.pushClip(tab);
        if (span.mark >= 0)
        {
            static const Color marks[3] = { Color(225, 80, 80, 255), Color(235, 180, 60, 255),
                Color(90, 200, 110, 255) };
            const Color m = marks[span.mark > 2 ? 2 : span.mark];
            ctx.fill.SetColor(m.r, m.g, m.b, 255);
            ctx.fillRect(tab.x + 5.0f, tab.y + 4.0f, 7.0f, 7.0f);
        }
        ctx.font.Print(span.label.c_str(), tab.x + 6.0f + dot, tab.y + (kSpanTabH - 9.5f) * 0.5f + asc);
        ctx.popClip();
    }
}

// A curve across the bar of a clip, from x0 to x1: one stroke through its value at every other
// pixel where it bends, and through the ends alone of a stretch where it is flat (before the first
// key, after the last, between two keys of the same value). The keys are in the media's own time.
// Nothing is drawn when a number it needs is not one (the range of the curve, the speed of the
// clip); a key whose time is not a number ends the walk over the keys, and the pen never goes back
// (keys out of order), so the points of the stroke are never more than one for each key and one
// for every other pixel.
void Timeline::paintClipCurve(PaintContext& ctx, const TimeMap& tm, const TimelineClip& clip,
        const ct::Vector<CurveKey>& keys, float min, float max, const Color& color, float thickness,
        float x0, float x1, float clipY, float clipH) const
{
    if (keys.empty() || !(max > min) || !(x1 > x0) || !Math::isFinite(max - min)) return;
    // Time is a straight line of x, so the media time of a pixel needs no xToTime each step.
    const double t0 = clip.offset + (tm.t(x0) - clip.start) * clip.speed;
    const double perPixel = tm.range / tm.width * clip.speed;
    if (!(perPixel > 0.0) || !finiteTime(perPixel) || !finiteTime(t0)) return;
    const float scale = (clipH - 4.0f) / (max - min), bottom = clipY + clipH - 2.0f;
    // (fmaxf and fminf drop a NaN: a value that is not a number is drawn at the top)
    const auto yOf = [&](float v)
    { return bottom - fmaxf(0.0f, fminf(max - min, v - min)) * scale; };
    const auto xOf = [&](double t) { return static_cast<float>(x0 + (t - t0) / perPixel); };
    curvePath_.clear();
    const int count = static_cast<int>(keys.size());
    float x = x0;
    curvePath_.push_back({ x, yOf(CurveEditor::evaluateKeys(keys, t0)) });
    // The key the pen is before: the stretch up to it is flat or bends.
    int next = 0;
    while (next < count && xOf(keys[next].time) <= x) ++next;
    while (x < x1)
    {
        const float keyX = next < count ? xOf(keys[next].time) : x1;
        const float end = next < count ? fmaxf(x, fminf(x1, keyX)) : x1;
        const bool flat = next == 0 || next >= count || keys[next - 1].value == keys[next].value;
        if (!flat)
        {
            const int turns = pixelCap(end - x);
            float s = x + 2.0f;
            for (int turn = 0; turn < turns && s < end - 0.5f; ++turn, s += 2.0f)
                curvePath_.push_back(
                        { s, yOf(CurveEditor::evaluateKeys(keys, t0 + (s - x0) * perPixel)) });
        }
        // at a key the curve has the key's value: no walk over the keys to find it (a walk for each key is the
        // square of their number)
        curvePath_.push_back({ end, yOf(next < count && end == keyX ? keys[next].value
                                                : CurveEditor::evaluateKeys(keys, t0 + (end - x0) * perPixel)) });
        x = end;
        if (next < count) ++next;
        else
            break;
    }
    ctx.line.SetColor(color);
    ctx.drawPolyline(curvePath_, thickness, false);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Ruler — time ticks with auto-scaled step
// ─────────────────────────────────────────────────────────────────────────────

void Timeline::paintRuler(PaintContext& ctx, const Rect& b)
{
    // Ruler background
    ctx.fill.SetColor(ec().tlRulerBg);
    ctx.fillRect(b.x, b.y, b.w, kRulerH);

    if (barBeats_ > 0) paintBarTicks(ctx, b);
    else
        paintTimeTicks(ctx, b);

    // The markers: a flag with the name, wherever the tracks are scrolled to
    for (const auto& trk: tracks_)
    {
        if (!trk.rulerMarks) continue;
        const float ascLabel = setupFont(ctx, trk.color, 9.0f);
        for (const auto& kf: trk.keyframes)
        {
            const float x = timeToX(kf.time);
            if (x < b.x + kHeaderW || x > b.x + b.w) continue;
            ctx.fill.SetColor(trk.color.r, trk.color.g, trk.color.b, 230);
            ctx.fillRect(x, b.y + 1, 1, kRulerH - 2);
            ctx.fillTriangle(x, b.y + 1, x + 6, b.y + 4, x, b.y + 7);
            if (!kf.label.empty()) ctx.font.Print(kf.label.c_str(), x + 8, b.y + 1 + ascLabel);
        }
    }

    // Separator line at ruler bottom
    ctx.fill.SetColor(ec().tlRulerLine);
    ctx.fillRect(b.x, b.y + kRulerH, b.w, 1);
}

// The ticks and labels of the ruler in seconds or frames.
void Timeline::paintTimeTicks(PaintContext& ctx, const Rect& b)
{
    // Compute nice tick step
    const double range = viewEnd_ - viewStart_;
    const double rough = range / 10.0;
    const double mag = pow(10.0, floor(log10(rough)));
    const double norm = rough / mag;
    double step;
    if (norm < 1.5) step = mag;
    else if (norm < 3.5)
        step = 2 * mag;
    else if (norm < 7.5)
        step = 5 * mag;
    else
        step = 10 * mag;

    float asc = setupFont(ctx, ec().tlRulerText, 10.0f);

    const double tStart = floor(viewStart_ / step) * step;
    // The ticks are counted before they are drawn: a range that is empty or not a number has none, and one so
    // far from zero that adding the step to a time changes nothing has the one at its start, so the loop always ends.
    int ticks = range > 0.0 && finiteTime(range) ? stepLimit(tStart, viewEnd_, step, pixelCap(b.w)) : 0;
    const double far = maxTime(fabs(tStart), fabs(viewEnd_));
    if (ticks > 1 && !(far + step > far)) ticks = 1;
    // (a tick on the end of the view can come out a rounding past it)
    const double last = viewEnd_ + step * 1e-6;
    for (int tick = 0; tick < ticks; ++tick)
    {
        const double t = tStart + tick * step;
        if (t > last) break;
        float x = timeToX(t);
        if (x < b.x + kHeaderW || x > b.x + b.w) continue;

        // Major tick line
        ctx.fill.SetColor(ec().tlTickMajor);
        ctx.fillRect(x, b.y + kRulerH - 10, 1, 10);

        // Label
        char buf[24];
        if (fps_ > 0 && step < 1.0 && fabs(t * fps_) < 1.0e15)
            snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(round(t * fps_)));
        else if (t >= 60.0 && t < 2.0e9)
            snprintf(buf, sizeof(buf), "%d:%02d", static_cast<int>(t) / 60,
                    static_cast<int>(t) % 60);
        else
            numtext::cformat(buf, sizeof(buf), "%gs", round(t * 100.0) / 100.0);

        ctx.font.SetColor(ec().tlRulerText);
        ctx.font.Print(buf, x + 2, b.y + (kRulerH - 10.0f) * 0.5f + asc);

        // Minor ticks (4 subdivisions)
        const double minor = step / 4;
        ctx.fill.SetColor(ec().tlTickMinor);
        for (int m = 1; m < 4; ++m)
        {
            float mx = timeToX(t + m * minor);
            if (mx < b.x + kHeaderW || mx > b.x + b.w) continue;
            ctx.fillRect(mx, b.y + kRulerH - 5, 1, 5);
        }
    }
}

void Timeline::setBarRuler(double bpm, int beatsPerBar)
{
    if (!(bpm > 0.0) || !finiteTime(bpm))
    {
        clearBarRuler();
        return;
    }
    barTempo_ = bpm < 1.0 ? 1.0 : (bpm > 999.0 ? 999.0 : bpm);
    barBeats_ = beatsPerBar < 1 ? 1 : (beatsPerBar > 64 ? 64 : beatsPerBar);
    markDirty();
}

void Timeline::clearBarRuler()
{
    barTempo_ = 0.0;
    barBeats_ = 0;
    markDirty();
}

// The ticks and labels of the ruler in bars and beats: a bar number at each bar line that has room for it (every
// 2nd, 4th, 8th... bar when they are close together), the bars between them as small ticks, the beats of a bar as
// small ticks when there are 8 pixels for each, numbered "bar.beat" when there are 40. The count of ticks is bound
// by the pixels there are (GridSteps.hpp), whatever the range of the view and the tempo.
void Timeline::paintBarTicks(PaintContext& ctx, const Rect& b)
{
    const double range = viewEnd_ - viewStart_;
    if (!(range > 0.0) || !finiteTime(range)) return;
    const double beatSec = 60.0 / barTempo_;
    const double barSec = beatSec * barBeats_;
    const float pxBar = static_cast<float>(barSec / range * timeMap(b).width);
    const float pxBeat = pxBar / static_cast<float>(barBeats_);
    int every = 1;
    while (pxBar * static_cast<float>(every) < 36.0f && every < (1 << 24)) every *= 2;
    const double step = barSec * every;
    const bool barLines = every > 1 && pxBar >= 4.0f;
    const bool beatTicks = every == 1 && pxBeat >= 8.0f;
    const bool beatLabels = every == 1 && pxBeat >= 40.0f;

    const float asc = setupFont(ctx, ec().tlRulerText, 10.0f);
    const double tStart = floor(viewStart_ / step) * step;
    int ticks = stepLimit(tStart, viewEnd_, step, pixelCap(b.w));
    const double far = maxTime(fabs(tStart), fabs(viewEnd_));
    if (ticks > 1 && !(far + step > far)) ticks = 1;
    const float left = b.x + kHeaderW, right = b.x + b.w;
    for (int tick = 0; tick < ticks; ++tick)
    {
        const double t = tStart + tick * step;
        if (t > viewEnd_) break;
        const double bar = floor(t / barSec + 0.5) + 1.0;
        const float x = timeToX(t);
        if (x >= left && x <= right)
        {
            ctx.fill.SetColor(ec().tlTickMajor);
            ctx.fillRect(x, b.y + kRulerH - 10, 1, 10);
            if (bar > -1.0e9 && bar < 1.0e9)
            {
                char buf[16];
                snprintf(buf, sizeof(buf), "%d", static_cast<int>(bar));
                ctx.font.SetColor(ec().tlRulerText);
                ctx.font.Print(buf, x + 2, b.y + (kRulerH - 10.0f) * 0.5f + asc);
            }
        }
        if (barLines)
        {
            ctx.fill.SetColor(ec().tlTickMinor);
            for (int m = 1; m < every; ++m)
            {
                const float mx = timeToX(t + m * barSec);
                if (mx < left || mx > right) continue;
                ctx.fillRect(mx, b.y + kRulerH - 5, 1, 5);
            }
        }
        if (beatTicks)
        {
            for (int k = 1; k < barBeats_; ++k)
            {
                const float bx = timeToX(t + k * beatSec);
                if (bx < left || bx > right) continue;
                ctx.fill.SetColor(ec().tlTickMinor);
                ctx.fillRect(bx, b.y + kRulerH - 5, 1, 5);
                if (beatLabels && bar > -1.0e9 && bar < 1.0e9)
                {
                    char buf[24];
                    snprintf(buf, sizeof(buf), "%d.%d", static_cast<int>(bar), k + 1);
                    ctx.font.SetColor(ec().tlRulerTextMinor);
                    ctx.font.Print(buf, bx + 2, b.y + (kRulerH - 10.0f) * 0.5f + asc);
                }
            }
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Tracks — header, clips, keyframes
// ─────────────────────────────────────────────────────────────────────────────

// Puts the clip indices in order of the clip's start. Clips are mostly added in time order, so
// the list is usually sorted already (one pass to see it); otherwise a merge sort.
void Timeline::sortByStart(ct::Vector<int>& order, ct::Vector<int>& scratch, const ct::Vector<TimelineClip>& clips)
{
    const size_t n = order.size();
    bool sorted = true;
    for (size_t i = 1; i < n && sorted; ++i)
        sorted = !(clips[order[i]].start < clips[order[i - 1]].start);
    if (sorted) return;
    scratch.resize(n);
    for (size_t width = 1; width < n; width *= 2)
    {
        for (size_t lo = 0; lo < n; lo += 2 * width)
        {
            const size_t mid = lo + width < n ? lo + width : n;
            const size_t hi = lo + 2 * width < n ? lo + 2 * width : n;
            size_t i = lo, j = mid, k = lo;
            while (i < mid && j < hi)
                scratch[k++] = clips[order[j]].start < clips[order[i]].start ? order[j++] : order[i++];
            while (i < mid) scratch[k++] = order[i++];
            while (j < hi) scratch[k++] = order[j++];
        }
        for (size_t i = 0; i < n; ++i) order[i] = scratch[i];
    }
}

void Timeline::paintTracks(PaintContext& ctx, const Rect& b)
{
    float ascName = setupFont(ctx, ec().tlTrackName, 10.0f);
    const TimeMap tm = timeMap(b);

    collectVisibleTracks(paintRows_);
    const ct::Vector<int>& rows = paintRows_;
    for (int row = 0; row < static_cast<int>(rows.size()); ++row)
    {
        const int ti = rows[row];
        const auto& trk = tracks_[ti];
        float ty = b.y + kRulerH + row * kTrackH - verticalScroll_;
        if (ty + kTrackH <= b.y + kRulerH || ty >= b.bottom()) continue;

        // Track background (alternating)
        Color bg = (ti % 2 == 0) ? ec().tlRowEven : ec().tlRowOdd;
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fillRect(b.x, ty, b.w, kTrackH);

        // Header area
        if (ti == selectedTrack_) ctx.fill.SetColor(ec().tlHeaderSelected);
        else
            ctx.fill.SetColor(ec().tlHeader);
        ctx.fillRect(b.x, ty, kHeaderW, kTrackH);

        // Track name — vertically centred in track header
        Color tc = trk.muted ? Color(80, 80, 80, 180) : trk.color;
        ctx.font.SetColor(tc);
        float nameY = ty + (kTrackH - 10.0f) * 0.5f + ascName;
        int depth = 0;
        for (int p = trk.parent; p >= 0; p = tracks_[p].parent) ++depth;
        const bool children = firstChild_[ti + 1] >= 0; // (linked by collectVisibleTracks above)
        ctx.pushClip({ b.x, b.y + kRulerH, kHeaderW - 2 * kBtn - kBtnGap - 10.0f,
            std::max(0.0f, b.h - kRulerH) });
        if (children) ctx.font.Print(trk.expanded ? "v" : ">", b.x + 6 + depth * 14, nameY);
        ctx.font.Print(trk.name.c_str(), b.x + 20 + depth * 14, nameY);
        ctx.popClip();

        // Mute and lock buttons
        ctx.pushClip({ b.x, std::max(ty, b.y + kRulerH), kHeaderW, kTrackH });
        const Rect mb = muteButton(b.x, kHeaderW, ty, kTrackH);
        const Rect lb = lockButton(b.x, kHeaderW, ty, kTrackH);
        ctx.fill.SetColor(trk.muted ? Color(200, 70, 70, 255) : ec().tlButtonOff);
        ctx.fillRect(mb.x, mb.y, mb.w, mb.h);
        ctx.fill.SetColor(trk.locked ? Color(210, 170, 60, 255) : ec().tlButtonOff);
        ctx.fillRect(lb.x, lb.y, lb.w, lb.h);
        // white on the lit buttons, the theme's text on the dark or light face of an unlit one
        const float asc9 = setupFont(ctx, trk.muted ? Color(235, 235, 240, 255) : ec().tlButtonText, 9.0f);
        ctx.font.Print("M", mb.x + 3.5f, mb.y + (kBtn - 9.0f) * 0.5f + asc9);
        ctx.font.SetColor(trk.locked ? Color(235, 235, 240, 255) : ec().tlButtonText);
        ctx.font.Print("L", lb.x + 4.5f, lb.y + (kBtn - 9.0f) * 0.5f + asc9);
        ctx.popClip();
        ctx.pushClip({ b.x + kHeaderW, b.y + kRulerH, std::max(0.0f, b.w - kHeaderW),
            std::max(0.0f, b.h - kRulerH) });

        // Header separator
        ctx.fill.SetColor(ec().tlHeaderLine);
        ctx.fillRect(b.x + kHeaderW, ty, 1, kTrackH);

        // ── Clips ────────────────────────────────────────────────────────
        paintVisible_.clear();
        for (int ci = 0; ci < static_cast<int>(trk.clips.size()); ++ci)
        {
            const auto& clip = trk.clips[ci];
            float cx0 = tm.x(clip.start);
            float cx1 = tm.x(clip.end);
            float clipY = ty + 3;
            float clipH = kTrackH - 6;

            if (cx1 < b.x + kHeaderW || cx0 > b.x + b.w) continue;
            paintVisible_.push_back(ci);

            // Clip body: grey while its media loads, dark red when it could not be loaded
            Color cc = clip.selected ? selectedAccent(200) : clip.color;
            if (clip.status == TimelineClip::Status::Loading) cc = Color(96, 98, 106, clip.color.a);
            else if (clip.status == TimelineClip::Status::Failed)
                cc = Color(140, 40, 44, clip.color.a);
            ctx.fill.SetColor(cc.r, cc.g, cc.b, cc.a);
            ctx.fillRect(cx0, clipY, cx1 - cx0, clipH);

            // Clip border (4 edges)
            uint8_t ba = clip.selected ? 255 : 120;
            ctx.fill.SetColor(200, 202, 210, ba);
            ctx.fillRect(cx0, clipY, cx1 - cx0, 1);
            ctx.fillRect(cx0, clipY + clipH - 1, cx1 - cx0, 1);
            ctx.fillRect(cx0, clipY, 1, clipH);
            ctx.fillRect(cx1 - 1, clipY, 1, clipH);

            // The waveform of the sound: a bar for every couple of pixels, as loud as the sound is
            // there
            if (peakProvider_ && trk.kind == TrackKind::Audio && clip.media >= 0)
            {
                const float x0 = std::max(cx0, b.x + kHeaderW);
                const float x1 = std::min(cx1, b.x + b.w);
                const float mid = clipY + clipH * 0.5f;
                double previous = clip.offset + (tm.t(x0) - clip.start) * clip.speed;
                ctx.fill.SetColor(255, 255, 255, 105);
                for (float x = x0; x < x1; x += 2.0f)
                {
                    const double source =
                            clip.offset + (tm.t(x + 2.0f) - clip.start) * clip.speed;
                    const float peak = peakProvider_(clip.media, minTime(previous, source),
                            maxTime(previous, source));
                    previous = source;
                    if (peak <= 0.0f) continue;
                    // the quiet parts show too: the loudness is drawn by its square root
                    const float h = std::min(1.0f, std::sqrt(peak)) * (clipH * 0.5f - 1.0f);
                    ctx.fillRect(x, mid - h, 2.0f, std::max(1.0f, h * 2.0f));
                }
            }

            // The fades: the line the loudness follows over them (equal power, like the mixer's),
            // the bar above the line darkened, and a handle at the top end of each when they can
            // be dragged.
            const double fadeIn = fadeLength(clip.fadeIn), fadeOut = fadeLength(clip.fadeOut);
            if (fadeIn > 0.0 || fadeOut > 0.0 || clip.editableFades)
            {
                const float left = fmaxf(cx0, b.x + kHeaderW);
                const float right = fminf(cx1, b.x + b.w);
                const float top = clipY + 2.0f, bottom = clipY + clipH - 2.0f;
                for (int side = 0; side < 2; ++side)
                {
                    const double length = side ? fadeOut : fadeIn;
                    if (!(length > 0.0)) continue;
                    const float fx0 = side ? tm.x(clip.end - length) : cx0;
                    const float fx1 = side ? cx1 : tm.x(clip.start + length);
                    const float from = fmaxf(left, fx0), to = fminf(right, fx1);
                    if (!(fx1 > fx0) || !(to > from)) continue;
                    // a point every two pixels and one at the end: never more turns than the pixels there are
                    const int turns = stepLimit(from, to + 2.0f, 2.0f, pixelCap(to - from));
                    float px = 0, py = 0, x = from;
                    for (int turn = 0; turn < turns && x <= to + 2.0f; ++turn, x += 2.0f)
                    {
                        const float xs = fminf(x, to);
                        const float u = (xs - fx0) / (fx1 - fx0);
                        const float g = sinf(1.5707963f * (side ? 1.0f - u : u));
                        const float y = bottom - g * (bottom - top);
                        if (turn > 0)
                        {
                            const float above = fminf(py, y) - (clipY + 1.0f);
                            if (above > 0.0f)
                            {
                                ctx.fill.SetColor(0, 0, 0, 70);
                                ctx.fillRect(px, clipY + 1.0f, xs - px, above);
                            }
                            const float dx = xs - px, dy = y - py;
                            const float len = sqrtf(dx * dx + dy * dy);
                            if (len > 0.1f)
                            {
                                const float nx = -dy / len * 0.8f, ny = dx / len * 0.8f;
                                ctx.fill.SetColor(120, 225, 255, 240);
                                ctx.fillTriangle(
                                        px + nx, py + ny, px - nx, py - ny, xs - nx, y - ny);
                                ctx.fillTriangle(
                                        px + nx, py + ny, xs - nx, y - ny, xs + nx, y + ny);
                            }
                        }
                        px = xs;
                        py = y;
                    }
                }
                if (clip.editableFades)
                    for (int side = 0; side < 2; ++side)
                    {
                        const float hx = fadeHandleX(clip, side != 0);
                        if (!(hx >= left && hx <= right)) continue;
                        ctx.fill.SetColor(255, 255, 255, 255);
                        ctx.fillRect(hx - 4.0f, top - 1.0f, 8.0f, 8.0f);
                        ctx.fill.SetColor(70, 190, 235, 255);
                        ctx.fillRect(hx - 3.0f, top, 6.0f, 6.0f);
                    }
            }

            // The curves of the clip, over the media's time: the lines that are only looked at,
            // thin, and over them the envelope, the one that is edited
            {
                const float x0 = fmaxf(cx0, b.x + kHeaderW);
                const float x1 = fminf(cx1, b.x + b.w);
                for (size_t l = 0; l < clip.lines.size(); ++l)
                    paintClipCurve(ctx, tm, clip, clip.lines[l].keys, clip.lines[l].min,
                            clip.lines[l].max, clip.lines[l].color, 1.0f, x0, x1, clipY, clipH);
                paintClipCurve(ctx, tm, clip, clip.envelope, clip.envelopeMin, clip.envelopeMax,
                        clip.envelopeColor, 1.5f, x0, x1, clipY, clipH);
            }

            // The points of the curve
            if (clip.editableEnvelope && !clip.envelope.empty())
            {
                for (int k = 0; k < static_cast<int>(clip.envelope.size()); ++k)
                {
                    const float kx = envelopeX(clip, clip.envelope[k]);
                    if (kx < cx0 || kx > cx1) continue;
                    const float ky = envelopeY(clip, clip.envelope[k].value, clipY, clipH);
                    ctx.fill.SetColor(255, 255, 255, 255);
                    ctx.fillRect(kx - 3, ky - 3, 6, 6);
                    ctx.fill.SetColor(20, 20, 20, 255);
                    ctx.fillRect(kx - 2, ky - 2, 4, 4);
                }
            }

            // The trace the application laid over the clip: its stretch tinted, a thin baseline
            // across it, and the line, all kept inside the bar
            if (clip.trace.size() >= 2)
            {
                const float left = fmaxf(cx0, b.x + kHeaderW), right = fminf(cx1, b.x + b.w);
                const float t0 = tm.x(clip.start +
                                         (clip.trace[0].time - clip.offset) / clip.speed);
                const float t1 = tm.x(clip.start +
                                         (clip.trace[clip.trace.size() - 1].time - clip.offset) /
                                                 clip.speed);
                const float bandL = fmaxf(left, t0), bandR = fminf(right, t1);
                const Color tc = clip.traceColor;
                const auto heightY = [&](float v)
                { return clipY + clipH - 2.0f - fminf(1.0f, fmaxf(0.0f, v)) * (clipH - 4.0f); };
                if (bandR > bandL)
                {
                    ctx.fill.SetColor(tc.r, tc.g, tc.b, 56);
                    ctx.fillRect(bandL, clipY + 1.0f, bandR - bandL, clipH - 2.0f);
                    if (clip.traceBaseline >= 0.0f)
                    {
                        ctx.fill.SetColor(tc.r, tc.g, tc.b, 130);
                        ctx.fillRect(bandL, heightY(clip.traceBaseline), bandR - bandL, 1.0f);
                    }
                }
                ctx.pushClip({ left, clipY, fmaxf(0.0f, right - left), clipH });
                ctx.fill.SetColor(tc.r, tc.g, tc.b, tc.a);
                float px = tm.x(clip.start + (clip.trace[0].time - clip.offset) / clip.speed);
                float py = heightY(clip.trace[0].value);
                for (size_t k = 1; k < clip.trace.size(); ++k)
                {
                    const float x = tm.x(clip.start +
                                            (clip.trace[k].time - clip.offset) / clip.speed);
                    const float y = heightY(clip.trace[k].value);
                    if ((x < left && px < left) || (x > right && px > right))
                    {
                        px = x;
                        py = y;
                        continue;
                    }
                    // a point closer than a pixel to the last one drawn adds nothing
                    if (x - px < 0.5f && fabsf(y - py) < 0.5f && k + 1 < clip.trace.size())
                        continue;
                    const float dx = x - px, dy = y - py;
                    const float len = sqrtf(dx * dx + dy * dy);
                    if (len > 0.01f)
                    {
                        const float nx = -dy / len * 0.8f, ny = dx / len * 0.8f;
                        ctx.fillTriangle(px + nx, py + ny, px - nx, py - ny, x - nx, y - ny);
                        ctx.fillTriangle(px + nx, py + ny, x - nx, y - ny, x + nx, y + ny);
                    }
                    px = x;
                    py = y;
                }
                ctx.popClip();
            }

            // What the curves are: a legend along the top of the bar, the envelope first. Left
            // out of a bar too low or too narrow for it, and of a clip that shows one curve only.
            if (!clip.lines.empty() && clipH >= 34.0f && cx1 - cx0 > 70.0f)
            {
                const float left = fmaxf(cx0, b.x + kHeaderW), right = fminf(cx1, b.x + b.w);
                ctx.pushClip({ left, clipY, fmaxf(0.0f, right - left - 14.0f), clipH });
                float lx = left + 16.0f;
                const float ly = clipY + 3.0f;
                auto entry = [&](const String& label, const Color& color, bool strong)
                {
                    if (label.empty()) return;
                    ctx.fill.SetColor(color.r, color.g, color.b, 255);
                    ctx.fillRect(lx, ly + 2.0f, 7.0f, strong ? 5.0f : 2.0f);
                    const float asc = setupFont(ctx,
                            strong ? Color(250, 250, 255, 255) : Color(225, 228, 238, 200), 8.5f);
                    ctx.font.Print(label.c_str(), lx + 10.0f, ly + asc);
                    lx += 10.0f + ctx.font.GetTextWidth(label.c_str()) + 9.0f;
                };
                if (clip.editableEnvelope) entry(clip.envelopeLabel, clip.envelopeColor, true);
                for (size_t l = 0; l < clip.lines.size(); ++l)
                    if (!clip.lines[l].keys.empty())
                        entry(clip.lines[l].label, clip.lines[l].color, false);
                ctx.popClip();
            }

            // Loading: a bar along the bottom of the clip, as full as the media is loaded
            if (clip.status == TimelineClip::Status::Loading && cx1 - cx0 > 4.0f)
            {
                const float barH = 3.0f;
                const float width = (cx1 - cx0) - 2.0f;
                const float done = fmaxf(0.0f, fminf(1.0f, clip.progress));
                ctx.fill.SetColor(20, 20, 24, 180);
                ctx.fillRect(cx0 + 1.0f, clipY + clipH - 1.0f - barH, width, barH);
                ctx.fill.SetColor(240, 242, 250, 230);
                ctx.fillRect(cx0 + 1.0f, clipY + clipH - 1.0f - barH, width * done, barH);
            }

            // Clip label (after a cross, when the media failed)
            float labelX = cx0 + 4;
            if (clip.status == TimelineClip::Status::Failed && cx1 - cx0 > 16.0f)
            {
                // two thin diagonals, the same way the envelope is stroked
                const float s = fminf(8.0f, clipH * 0.5f - 2.0f), x = cx0 + 5.0f,
                            y = clipY + (clipH - s) * 0.5f, w = 0.9f;
                ctx.fill.SetColor(255, 235, 235, 255);
                ctx.fillTriangle(x - w, y, x + w, y, x + s + w, y + s);
                ctx.fillTriangle(x - w, y, x + s + w, y + s, x + s - w, y + s);
                ctx.fillTriangle(x + s - w, y, x + s + w, y, x + w, y + s);
                ctx.fillTriangle(x + s - w, y, x + w, y + s, x - w, y + s);
                labelX += s + 6.0f;
            }
            if (!clip.label.empty() && cx1 - cx0 > 30)
            {
                float ascClip = setupFont(ctx, clipLabelColor(cc, bg), 9.0f);
                ctx.font.Print(clip.label.c_str(), labelX,
                        clipY + (clipH - 9.0f) * 0.5f + ascClip);
            }
        }

        // ── Overlaps: where two clips of a track are on top of each other ──
        // Only the clips drawn above can have an overlap on screen (an overlap is inside both of
        // its clips), and walked in order of start, a clip's overlaps are the clips that follow
        // it until one starts after it ends: the work is the number of clips plus the number of
        // overlaps, not the square of the clips of the track (what it took every frame).
        sortByStart(paintVisible_, sortScratch_, trk.clips);
        for (size_t ai = 0; ai < paintVisible_.size(); ++ai)
        {
            const int a = paintVisible_[ai];
            for (size_t oi = ai + 1; oi < paintVisible_.size(); ++oi)
            {
                const int o = paintVisible_[oi];
                // sorted by start: from here on nothing starts before this clip ends
                if (trk.clips[o].start - trk.clips[a].end >= -0.01) break;
                const double s = maxTime(trk.clips[a].start, trk.clips[o].start);
                const double e = minTime(trk.clips[a].end, trk.clips[o].end);
                if (e - s < 0.01 || trk.clips[a].generator >= 0 || trk.clips[o].generator >= 0)
                    continue;
                const float x0 = tm.x(s), x1 = tm.x(e);
                if (x1 < b.x + kHeaderW || x0 > b.x + b.w) continue;
                ctx.fill.SetColor(255, 255, 255, 70);
                ctx.fillRect(x0, ty + 3, x1 - x0, kTrackH - 6);
                // a diagonal across the band: two clips crossing
                ctx.fill.SetColor(255, 255, 255, 200);
                ctx.fillTriangle(x0, ty + kTrackH - 4, x0 + 1.5f, ty + kTrackH - 4, x1, ty + 3);
                ctx.fillTriangle(x0, ty + kTrackH - 4, x1, ty + 3, x1 - 1.5f, ty + 3);
            }
        }

        // ── Keyframes (diamonds) ─────────────────────────────────────────
        // Inert ones (a beat grid) run along the bottom of the row, out of the way of the waveform and the label.
        const float ky = trk.keysInert ? ty + kTrackH - 9.0f : ty + kTrackH * 0.5f;
        auto drawKey = [&](float kx, KeyShape shape, float ds)
        {
            if (shape == KeyShape::Square)
            {
                const float hs = ds * 0.8f;
                ctx.fillRect(kx - hs, ky - hs, hs * 2.0f, hs * 2.0f);
            }
            else if (shape == KeyShape::Circle)
            {
                const int segments = 12;
                for (int s = 0; s < segments; ++s)
                {
                    const float a0 = 6.2831853f * static_cast<float>(s) / segments;
                    const float a1 = 6.2831853f * static_cast<float>(s + 1) / segments;
                    ctx.fillTriangle(kx, ky, kx + std::cos(a0) * ds, ky + std::sin(a0) * ds,
                            kx + std::cos(a1) * ds, ky + std::sin(a1) * ds);
                }
            }
            else
            {
                // Two triangles make a diamond
                ctx.fillTriangle(kx, ky - ds, kx + ds, ky, kx, ky + ds);
                ctx.fillTriangle(kx, ky - ds, kx, ky + ds, kx - ds, ky);
            }
        };

        // Plain keys less than 2 px apart overlap into a band: drawn as the first and last shapes
        // joined by a bar.
        bool inRun = false;
        float runStart = 0.0f, runEnd = 0.0f;
        KeyShape runShape = KeyShape::Diamond;
        auto flushRun = [&]()
        {
            if (!inRun) return;
            inRun = false;
            const float ds = 5.0f;
            const float half = runShape == KeyShape::Square ? ds * 0.8f : ds;
            ctx.fill.SetColor(trk.color.r, trk.color.g, trk.color.b, trk.color.a);
            if (runEnd > runStart)
                ctx.fillRect(runStart, ky - half, runEnd - runStart, half * 2.0f);
            drawKey(runStart, runShape, ds);
            if (runEnd > runStart) drawKey(runEnd, runShape, ds);
        };

        for (int ki = 0; ki < static_cast<int>(trk.keyframes.size()); ++ki)
        {
            const auto& kf = trk.keyframes[ki];
            float kx = tm.x(kf.time);

            if (kx < b.x + kHeaderW || kx > b.x + b.w) continue;
            const bool plain = !kf.selected && kf.label.empty();
            if (plain && inRun && kf.shape == runShape && kx >= runEnd && kx - runEnd < 2.0f)
            {
                runEnd = kx;
                continue;
            }
            flushRun();
            if (plain)
            {
                inRun = true;
                runStart = runEnd = kx;
                runShape = kf.shape;
                continue;
            }

            float ds = kf.selected ? 6.0f : 5.0f;
            Color kc = kf.selected ? selectedAccent() : trk.color;
            ctx.fill.SetColor(kc.r, kc.g, kc.b, kc.a);
            drawKey(kx, kf.shape, ds);

            if (!kf.label.empty() && !(labelTrack_ == ti && labelKey_ == ki))
            {
                const float ascLabel = setupFont(ctx, Color(225, 228, 238, 235), 9.0f);
                ctx.font.Print(kf.label.c_str(), kx + ds + 4.0f,
                        ty + (kTrackH - 9.0f) * 0.5f + ascLabel);
            }
        }
        flushRun();

        ctx.popClip();
        // Track separator
        ctx.fill.SetColor(ec().tlTrackLine);
        ctx.fillRect(b.x, ty + kTrackH, b.w, 1);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Playhead — red vertical line + triangle marker
// ─────────────────────────────────────────────────────────────────────────────

void Timeline::paintMarquee(PaintContext& ctx, const Rect& b)
{
    if (dragMode_ != DragMode::Marquee) return;
    const float x0 = std::max(std::min(marqueeX0_, marqueeX1_), b.x + kHeaderW);
    const float x1 = std::min(std::max(marqueeX0_, marqueeX1_), b.x + b.w);
    const float y0 = std::max(std::min(marqueeY0_, marqueeY1_), b.y + kRulerH);
    const float y1 = std::min(std::max(marqueeY0_, marqueeY1_), b.y + b.h);
    if (x1 <= x0 || y1 <= y0) return;
    paintSelectionRect(ctx, x0, y0, x1, y1);
}

void Timeline::paintMarkedRange(PaintContext& ctx, const Rect& b)
{
    if (rangeOut_ <= rangeIn_) return;
    const float left = std::max(timeToX(rangeIn_), b.x + kHeaderW);
    const float right = std::min(timeToX(rangeOut_), b.x + b.w);
    if (right <= left) return;
    const float bottom =
            std::min(b.y + b.h, b.y + kRulerH + static_cast<float>(tracks_.size()) * kTrackH);
    ctx.fill.SetColor(90, 170, 255, 110);
    ctx.fillRect(left, b.y + kRulerH - 6, right - left, 6);
    ctx.fill.SetColor(90, 170, 255, 28);
    ctx.fillRect(left, b.y + kRulerH, right - left, std::max(0.0f, bottom - b.y - kRulerH));
    ctx.fill.SetColor(90, 170, 255, 200);
    ctx.fillRect(left, b.y, 1, bottom - b.y);
    ctx.fillRect(right - 1, b.y, 1, bottom - b.y);
}

void Timeline::paintPlayhead(PaintContext& ctx, const Rect& b)
{
    float x = timeToX(playhead_);
    if (x < b.x + kHeaderW || x > b.x + b.w) return;

    float top = b.y;
    float bot = b.y + kRulerH + static_cast<float>(tracks_.size()) * kTrackH;

    // Playhead line (2px for visibility)
    ctx.fill.SetColor(255, 80, 80, 220);
    ctx.fillRect(x, top, 1, bot - top);

    // Triangle marker at ruler bottom
    ctx.fill.SetColor(255, 80, 80, 240);
    ctx.fillTriangle(x - 6, b.y + kRulerH, x + 6, b.y + kRulerH, x, b.y + kRulerH - 8);
}
