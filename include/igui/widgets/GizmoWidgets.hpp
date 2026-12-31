#pragma once

#include "RetainedBase.hpp" // Vec3f, Mat4f
#include "Signal.hpp"
#include "Theme.hpp"
#include "Widget.hpp"


namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  Gizmo2D - interactive 2D transform handles (Translate / Rotate / Scale)
//
//  Drawn as a transparent overlay inside any parent widget.
//  All coordinates are in the parent's local space (pixels).
//
//  Usage:
//    auto* gizmo = canvas->createChild<Gizmo2D>();
//    gizmo->setPosition(200, 150);
//    gizmo->setMode(GizmoMode::Translate);
//    gizmo->onTranslate.connect([](float dx, float dy) { ... });
// ═════════════════════════════════════════════════════════════════════════════

enum class GizmoMode
{
    Translate,
    Rotate,
    Scale
};
enum class GizmoAxis
{
    None,
    X,
    Y,
    XY
}; // XY = center/free move

class Gizmo2D : public Widget
{
public:
    IG_WIDGET_CLASS(Gizmo2D, Widget);

    Gizmo2D();

    /// @brief Set the gizmo position in parent space.
    void setPosition(float x, float y)
    {
        posX_ = x;
        posY_ = y;
        markDirty();
    }
    /// @brief Get the X position.
    float positionX() const
    {
        return posX_;
    }
    /// @brief Get the Y position.
    float positionY() const
    {
        return posY_;
    }

    /// @brief Set the rotation angle in degrees.
    void setRotation(float deg)
    {
        rotation_ = deg;
        markDirty();
    }
    /// @brief Get the rotation angle in degrees.
    float rotation() const
    {
        return rotation_;
    }

    /// @brief Set the scale factors.
    void setScale(float sx, float sy)
    {
        scaleX_ = sx;
        scaleY_ = sy;
        markDirty();
    }
    /// @brief Get the horizontal scale factor.
    float scaleX() const
    {
        return scaleX_;
    }
    /// @brief Get the vertical scale factor.
    float scaleY() const
    {
        return scaleY_;
    }

    /// @brief Set the transform mode.
    void setMode(GizmoMode m)
    {
        mode_ = m;
        markDirty();
    }
    /// @brief Get the current transform mode.
    GizmoMode mode() const
    {
        return mode_;
    }

    /// @brief Set the translation snap grid size.
    void setSnapTranslate(float grid)
    {
        snapTranslate_ = grid;
    }
    /// @brief Set the rotation snap in degrees.
    void setSnapRotate(float deg)
    {
        snapRotate_ = deg;
    }
    /// @brief Set the scale snap step size.
    void setSnapScale(float step)
    {
        snapScale_ = step;
    }

    /// @brief Set the axis line length in pixels.
    void setAxisLength(float len)
    {
        axisLen_ = len;
        markDirty();
    }
    /// @brief Set the handle square size in pixels.
    void setHandleSize(float s)
    {
        handleSize_ = s;
        markDirty();
    }

    // ── Signals ──────────────────────────────────────────────────────────
    Signal<float, float> onTranslate; ///< delta dx, dy (parent pixels)
    Signal<float> onRotate;           ///< cumulative angle (degrees)
    Signal<float, float> onScale;     ///< absolute scale x, y
    /// @brief Emitted when a drag operation begins.
    Signal<> onDragStart;
    /// @brief Emitted when a drag operation ends.
    Signal<> onDragEnd;

    /// @brief Get which axis is currently active.
    GizmoAxis activeAxis() const
    {
        return activeAxis_;
    }
    /// @brief Check if a drag operation is in progress.
    bool isDragging() const
    {
        return dragging_;
    }

    // ── Overrides ────────────────────────────────────────────────────────
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;

private:
    float posX_ = 0, posY_ = 0;
    float rotation_ = 0.0f;
    float scaleX_ = 1.0f, scaleY_ = 1.0f;
    GizmoMode mode_ = GizmoMode::Translate;
    GizmoAxis activeAxis_ = GizmoAxis::None;
    GizmoAxis hoverAxis_ = GizmoAxis::None;
    bool dragging_ = false;
    float dragStartX_ = 0, dragStartY_ = 0;
    float dragStartAngle_ = 0;
    float dragMovedX_ = 0, dragMovedY_ = 0; // what this drag has moved the gizmo so far
    float dragTurn_ = 0;                    // and turned it (degrees, before the snap)
    float dragStartScaleX_ = 0, dragStartScaleY_ = 0;

    float snapTranslate_ = 0, snapRotate_ = 0, snapScale_ = 0;
    float axisLen_ = 60.0f;
    float handleSize_ = 8.0f;

    static inline const Color kAxisX{ 200, 60, 60, 255 };
    static inline const Color kAxisY{ 60, 200, 60, 255 };
    static inline const Color kCenter{ 220, 180, 60, 255 };
    static inline const Color kHover{ 255, 128, 16, 220 };

    void toGizmoSpace(float mx, float my, float& gx, float& gy) const;
    GizmoAxis hitTest(float mx, float my) const;
    float snap(float val, float grid) const;

    void paintTranslate(PaintContext& ctx, float cx, float cy);
    void paintRotate(PaintContext& ctx, float cx, float cy);
    void paintScale(PaintContext& ctx, float cx, float cy);
};

// ═════════════════════════════════════════════════════════════════════════════
//  Gizmo3D - interactive 3D transform handles (Translate / Rotate / Scale)
//
//  Renders a 2D overlay by projecting 3D axis handles to screen space.
//  Internally uses Vec3f/Mat4f .
//  The API accepts raw float[16]/float[3] arrays so callers can pass
//  any math library (GLM, Eigen, custom) via their pointer:
//
//    glm::mat4 view = ..., proj = ...;
//    gizmo->setViewProjection(
//        glm::value_ptr(view), glm::value_ptr(proj), vpW, vpH);
//
//    glm::vec3 pos = ..., rot = ..., scale = ...;
//    gizmo->setTarget(&pos.x, &rot.x, &scale.x);
//
//  Signals emit Vec3f (our lightweight type).
// ═════════════════════════════════════════════════════════════════════════════

enum class GizmoMode3D
{
    Translate,
    Rotate,
    Scale
};
enum class GizmoAxis3D
{
    None,
    X,
    Y,
    Z,
    XY,
    XZ,
    YZ,
    XYZ
};

class Gizmo3D : public Widget
{
public:
    IG_WIDGET_CLASS(Gizmo3D, Widget);

    Gizmo3D();

    /// @brief Set the view and projection matrices (column-major).
    void setViewProjection(const float* view4x4, const float* proj4x4, int vpWidth, int vpHeight);

    /// @brief Set the transform target from float[3] arrays. The rotation is
    /// euler degrees in X, then Y, then Z order.
    void setTarget(const float* pos3, const float* rotDeg3, const float* scale3);

    /// @brief Get the target position.
    const Vec3f& targetPosition() const
    {
        return targetPos_;
    }
    /// @brief Get the target rotation in degrees.
    const Vec3f& targetRotation() const
    {
        return targetRot_;
    }
    /// @brief Get the target scale.
    const Vec3f& targetScale() const
    {
        return targetScale_;
    }

    /// @brief Set the 3D transform mode.
    void setMode(GizmoMode3D m)
    {
        mode_ = m;
        markDirty();
    }
    /// @brief Get the current 3D transform mode.
    GizmoMode3D mode() const
    {
        return mode_;
    }

    /// @brief Set the 3D translation snap grid.
    void setSnapTranslate(float grid)
    {
        snapT_ = grid;
    }
    /// @brief Set the 3D rotation snap in degrees.
    void setSnapRotate(float deg)
    {
        snapR_ = deg;
    }
    /// @brief Set the 3D scale snap step.
    void setSnapScale(float step)
    {
        snapS_ = step;
    }

    /// @brief Set the screen-space scale factor for the gizmo.
    void setScreenScale(float s)
    {
        screenScale_ = s;
    }
    /// @brief Get the screen-space scale factor.
    float screenScale() const
    {
        return screenScale_;
    }

    /// @brief Show or hide the box the handles move.
    void setModelVisible(bool visible)
    {
        modelVisible_ = visible;
        markDirty();
    }
    /// @brief Whether the box the handles move is drawn.
    bool modelVisible() const
    {
        return modelVisible_;
    }

    // ── Signals ──
    Signal<Vec3f> onTranslate3D; ///< delta in world space
    Signal<Vec3f> onRotate3D;    ///< cumulative euler (degrees)
    Signal<Vec3f> onScale3D;     ///< absolute scale
    /// @brief Emitted when a 3D drag operation begins.
    Signal<> onDragStart;
    /// @brief Emitted when a 3D drag operation ends.
    Signal<> onDragEnd;

    /// @brief Get which 3D axis is currently active.
    GizmoAxis3D activeAxis() const
    {
        return activeAxis_;
    }
    /// @brief Check if a 3D drag operation is in progress.
    bool isDragging() const
    {
        return dragging_;
    }

    // ── Overrides ────────────────────────────────────────────────────────
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;

private:
    // Camera (column-major Mat4f)
    Mat4f view_;
    Mat4f proj_;
    int vpW_ = 800;
    int vpH_ = 600;

    // Target transform
    Vec3f targetPos_ = {};
    Vec3f targetRot_ = {}; // euler degrees
    Vec3f targetScale_ = { 1, 1, 1 };

    // Mode & interaction
    GizmoMode3D mode_ = GizmoMode3D::Translate;
    GizmoAxis3D activeAxis_ = GizmoAxis3D::None;
    GizmoAxis3D hoverAxis_ = GizmoAxis3D::None;
    bool dragging_ = false;
    float dragStartX_ = 0, dragStartY_ = 0;
    float dragTurn_ = 0; // what this drag has turned the target so far (degrees, before the snap)
    Vec3f dragStartPos_;
    Vec3f dragStartRot_;
    Vec3f dragStartScale_;
    // Where the pointer's ray crossed the grabbed ring's plane when the press
    // landed, measured from the target: the turn is the angle from here to
    // wherever the ray crosses now, on that plane (see ComputeAngleOnPlan).
    Vec3f dragRingStart_;

    // Snapping
    float snapT_ = 0, snapR_ = 0, snapS_ = 0;

    // Visual
    float screenScale_ = 80.0f;
    // The box the transform is applied to: a turn of the rings is invisible
    // without something to turn.
    bool modelVisible_ = true;

    static inline const Color kRed{ 170, 50, 50, 255 };
    static inline const Color kGreen{ 50, 170, 50, 255 };
    static inline const Color kBlue{ 50, 80, 180, 255 };
    static inline const Color kYellow{ 255, 255, 100, 255 };
    static inline const Color kHover{ 255, 128, 16, 220 };

    ig::retained::Vec2f project(const Vec3f& world) const;
    void unproject(float sx, float sy, Vec3f& rayOrig, Vec3f& rayDir) const;
    // The area the camera's viewport is laid over: this widget's own rect.
    Rect viewportRect() const;
    // Where the ray under a screen point crosses the plane through the target
    // with the given normal, measured from the target.
    bool ringPointOn(float sx, float sy, const Vec3f& normal, Vec3f& local) const;
    // The signed turn from one vector to the other around an axis, in radians.
    static float sweptAngle(const Vec3f& normal, const Vec3f& from, const Vec3f& to);
    float computeScale() const;
    float snap(float val, float grid) const;

    GizmoAxis3D hitTest(float mx, float my) const;

    // A corner of the box the handles move, in world space: euler degrees in X,
    // then Y, then Z order, the order the handles write.
    Vec3f rotateEuler(const Vec3f& v) const;
    Vec3f modelPoint(const Vec3f& corner, float halfSize) const;
    void paintModel(PaintContext& ctx);

    void paintTranslate3D(PaintContext& ctx);
    void paintRotate3D(PaintContext& ctx);
    void paintScale3D(PaintContext& ctx);
};

// ═════════════════════════════════════════════════════════════════════════════
//  ViewCube — the orientation of a 3D view, and a way to turn it
//
//  A cube with the axis balls round it (X red, Y green, Z blue; the negative
//  ones hollow), drawn as the camera sees the world. Z is up. The view is
//  yaw (degrees about Z, 0 = the eye on +X) and pitch (degrees above the
//  XY plane, -90..90), the direction from the target to the eye.
//
//  Clicking a face, an edge or a corner of the cube, or an axis ball, turns
//  the view to look from there; clicking the view it already shows turns it
//  to the opposite side. Dragging orbits. viewChanged carries every new view,
//  also each step of the turn; the application moves its camera with it.
// ═════════════════════════════════════════════════════════════════════════════

class ViewCube : public Widget
{
public:
    IG_WIDGET_CLASS(ViewCube, Widget);

    enum class Face
    {
        PosX,
        NegX,
        PosY,
        NegY,
        PosZ,
        NegZ
    };

    ViewCube();

    /// @brief Show a view at once (the camera moved by the application); stops a turn, emits nothing.
    void setView(float yawDeg, float pitchDeg);
    /// @brief Turn to a view over animationMs, emitting viewChanged at each step.
    void animateTo(float yawDeg, float pitchDeg);
    /// @brief Turn to look from a direction (target to eye, need not be unit). Straight up or down keeps the yaw.
    void lookFrom(float x, float y, float z);
    float yaw() const
    {
        return yaw_;
    }
    float pitch() const
    {
        return pitch_;
    }
    bool animating() const
    {
        return animating_;
    }
    /// @brief The text on a face (default Right, Left, Back, Front, Top, Bottom for +X, -X, +Y, -Y, +Z, -Z).
    void setFaceLabel(Face face, const char* text);
    /// @brief The duration of a turn (default 220 ms; 0: at once).
    void setAnimationMs(float ms)
    {
        animMs_ = ms;
    }
    /// @brief Degrees of orbit per pixel dragged (default 0.5).
    void setOrbitSpeed(float degPerPixel)
    {
        orbitSpeed_ = degPerPixel;
    }
    /// @brief Whether the axis balls are drawn and clickable (default true).
    void setAxesVisible(bool v)
    {
        axesVisible_ = v;
        markDirty();
    }

    /// @brief The view, yaw and pitch in degrees.
    Signal<float, float> viewChanged;

    /// @brief What the point (window coordinates) would look from if clicked: false outside every part.
    bool directionAt(float x, float y, int& dx, int& dy, int& dz) const;

    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseLeave() override;

private:
    struct Basis
    {
        Vec3f right, up, eye;
    };
    Basis basis() const;
    void project(const Basis& b, const Vec3f& p, float cx, float cy, float s, float& x, float& y) const;
    void step();
    void emitView();

    float yaw_ = 30.0f;
    float pitch_ = 25.0f;
    float fromYaw_ = 0, fromPitch_ = 0, toYaw_ = 0, toPitch_ = 0;
    float animStart_ = 0;
    float animMs_ = 220.0f;
    float orbitSpeed_ = 0.5f;
    bool animating_ = false;
    bool axesVisible_ = true;
    bool pressed_ = false;
    bool dragged_ = false;
    float pressX_ = 0, pressY_ = 0, lastX_ = 0, lastY_ = 0;
    int hover_[3] = { 0, 0, 0 };
    bool hovering_ = false;
    ct::String labels_[6];
};

} // namespace retained
} // namespace ig
