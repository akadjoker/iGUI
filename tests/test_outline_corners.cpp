// Outlines of rectangles, drawn into a small pixel grid: closed, even at the
// four corners, and with no pixel painted twice.

#include "igui/DrawData.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{

const int Size = 64;
int g_failures = 0;

struct Grid
{
    float alpha[Size][Size];
    double tie = 0.00017; // which way a line between two pixels falls, downwards

    void draw(const ig::DrawData& data)
    {
        memset(alpha, 0, sizeof(alpha));
        for (size_t c = 0; c < data.commands.size(); ++c)
        {
            if (data.commands[c].type != ig::DrawCommandType::Geometry) continue;
            const ig::GeometryCommand& g = data.commands[c].payload.geometry;
            for (uint32_t t = 0; t + 2u < g.indexCount; t += 3u)
            {
                const ig::DrawVertex* v[3];
                for (uint32_t k = 0; k < 3u; ++k)
                    v[k] = &data.vertices[data.indices[g.firstIndex + t + k] + g.vertexOffset];
                triangle(*v[0], *v[1], *v[2]);
            }
        }
    }

    // One sample a pixel, a hair off the centre as a GPU breaks ties (OpenGL: upwards).
    void triangle(const ig::DrawVertex& a, const ig::DrawVertex& b, const ig::DrawVertex& c)
    {
        const double abx = b.position.x - a.position.x, aby = b.position.y - a.position.y;
        const double acx = c.position.x - a.position.x, acy = c.position.y - a.position.y;
        const double area = abx * acy - aby * acx;
        if (fabs(area) < 1e-9) return;
        for (int y = 0; y < Size; ++y)
            for (int x = 0; x < Size; ++x)
            {
                const double px = x + 0.50011 - a.position.x, py = y + 0.5 + tie - a.position.y;
                const double u = (px * acy - py * acx) / area;
                const double w = (abx * py - aby * px) / area;
                if (u < 0.0 || w < 0.0 || u + w > 1.0) continue;
                const double source =
                        (a.color.a * (1.0 - u - w) + b.color.a * u + c.color.a * w) / 255.0;
                alpha[y][x] = static_cast<float>(source + alpha[y][x] * (1.0 - source));
            }
    }

    // Whether the middle reaches the border through pixels fainter than `wall`.
    bool leaks(float wall) const
    {
        static bool seen[Size][Size];
        static int stack[Size * Size];
        memset(seen, 0, sizeof(seen));
        int count = 0;
        stack[count++] = (Size / 2) * Size + Size / 2;
        seen[Size / 2][Size / 2] = true;
        while (count > 0)
        {
            const int cell = stack[--count];
            const int x = cell % Size, y = cell / Size;
            if (x == 0 || y == 0 || x == Size - 1 || y == Size - 1) return true;
            const int nx[4] = { x + 1, x - 1, x, x }, ny[4] = { y, y, y + 1, y - 1 };
            for (int k = 0; k < 4; ++k)
            {
                if (seen[ny[k]][nx[k]] || alpha[ny[k]][nx[k]] >= wall) continue;
                seen[ny[k]][nx[k]] = true;
                stack[count++] = ny[k] * Size + nx[k];
            }
        }
        return false;
    }

    float peak() const
    {
        float most = 0.0f;
        for (int y = 0; y < Size; ++y)
            for (int x = 0; x < Size; ++x)
                most = alpha[y][x] > most ? alpha[y][x] : most;
        return most;
    }

    // The largest difference with the picture mirrored about its own extent.
    float skew() const
    {
        int left = Size, right = -1, top = Size, bottom = -1;
        for (int y = 0; y < Size; ++y)
            for (int x = 0; x < Size; ++x)
                if (alpha[y][x] > 0.02f)
                {
                    left = x < left ? x : left;
                    right = x > right ? x : right;
                    top = y < top ? y : top;
                    bottom = y > bottom ? y : bottom;
                }
        float most = 0.0f;
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x)
            {
                const float across = fabsf(alpha[y][x] - alpha[y][left + right - x]);
                const float down = fabsf(alpha[y][x] - alpha[top + bottom - y][x]);
                most = across > most ? across : most;
                most = down > most ? down : most;
            }
        return most;
    }
};

void check(bool ok, const char* what, float offset, float radius, float thickness, float value)
{
    if (ok) return;
    ++g_failures;
    printf("FAIL %s: offset %.2f radius %.1f thickness %.1f (%.3f)\n", what, offset, radius,
            thickness, value);
}

} // namespace

int main()
{
    const ig::Rect clip(0.0f, 0.0f, 64.0f, 64.0f);
    const float offsets[3] = { 0.0f, 0.5f, 0.25f };
    const float radii[6] = { 0.0f, 2.0f, 4.0f, 7.0f, 10.0f, 20.0f };
    const float thicknesses[6] = { 1.0f, 2.0f, 3.0f, 4.0f, 1.5f, 2.5f };
    static Grid grid;
    for (int o = 0; o < 6; ++o)
        for (int r = 0; r < 6; ++r)
            for (int t = 0; t < 6; ++t)
                for (int faint = 0; faint < 2; ++faint)
                {
                    const float offset = offsets[o % 3];
                    grid.tie = o < 3 ? 0.00017 : -0.00017;
                    const float thickness = thicknesses[t];
                    const ig::Color color(255, 255, 255, faint ? 128 : 255);
                    const float full = static_cast<float>(color.a) / 255.0f;
                    const ig::Rect rect(12.0f + offset, 12.0f + offset, 40.0f, 40.0f);
                    ig::DrawList list;
                    list.addRectRounded(rect, radii[r], color, clip, thickness);
                    grid.draw(list.data(ig::Vec2(64.0f, 64.0f), 1.0f));
                    const float peak = grid.peak();
                    check(peak > full * 0.95f, "colour", offset, radii[r], thickness, peak);
                    check(peak < full + 0.02f, "painted twice", offset, radii[r], thickness,
                            peak);
                    check(!grid.leaks(full * 0.3f), "hole", offset, radii[r], thickness, 0.0f);
                    // Off the grid the two sides sample the fringe differently.
                    if (offset != 0.25f && thickness == floorf(thickness))
                        check(grid.skew() < 0.05f, "uneven", offset, radii[r], thickness,
                                grid.skew());
                }

    grid.tie = 0.00017;
    // A square corner is a full one, whatever the thickness.
    ig::DrawList square;
    square.addRect(ig::Rect(12.0f, 12.0f, 40.0f, 40.0f), ig::Color(255, 255, 255, 255), clip, 3.0f);
    grid.draw(square.data(ig::Vec2(64.0f, 64.0f), 1.0f));
    check(grid.alpha[10][10] > 0.99f && grid.alpha[52][52] > 0.99f && grid.alpha[10][52] > 0.99f &&
                    grid.alpha[52][10] > 0.99f,
            "square corner", 0.0f, 0.0f, 3.0f, grid.alpha[10][10]);

    // Nothing to draw, or nothing sane: no crash.
    ig::DrawList odd;
    odd.addRectRounded(ig::Rect(0.0f, 0.0f, 10.0f, 10.0f), 4.0f, ig::Color(255, 255, 255, 255),
            clip, HUGE_VALF);
    odd.addRectRounded(ig::Rect(0.0f, 0.0f, 3.0f, 1.0f), 9.0f, ig::Color(255, 255, 255, 255), clip,
            6.0f);

    printf(g_failures ? "%d failures\n" : "outline corners: ok\n", g_failures);
    return g_failures ? 1 : 0;
}
