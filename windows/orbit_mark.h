// Generated from shared/art/orbit-arc.svg by windows/make_icon.py
#pragma once
#include <gdiplus.h>
namespace OrbitMark {
inline bool draw(Gdiplus::Graphics &g, float cx, float cy, float size,
                 Gdiplus::Color ink = Gdiplus::Color(255, 232, 239, 247)) {
    using namespace Gdiplus;
    GraphicsPath path;
    path.StartFigure();
    path.AddBezier(-10.14f, 0.96f, -10.70f, -4.50f, -6.42f, -10.24f, 0.00f, -10.24f);
    path.AddBezier(0.00f, -10.24f, 4.50f, -10.24f, 8.20f, -7.55f, 9.52f, -3.42f);
    path.AddBezier(9.52f, -3.42f, 8.90f, -2.87f, 8.10f, -2.40f, 6.80f, -1.94f);
    path.AddBezier(6.80f, -1.94f, 6.08f, -5.15f, 3.26f, -7.40f, 0.00f, -7.40f);
    path.AddBezier(0.00f, -7.40f, -4.22f, -7.40f, -7.92f, -3.72f, -7.20f, 1.12f);
    path.AddBezier(-7.20f, 1.12f, -8.18f, 1.18f, -9.23f, 1.18f, -10.14f, 0.96f);
    path.CloseFigure();
    path.StartFigure();
    path.AddBezier(-12.55f, -2.55f, -20.18f, 2.71f, -11.47f, 4.92f, 0.60f, 2.33f);
    path.AddBezier(0.60f, 2.33f, 9.50f, 0.43f, 18.94f, -4.13f, 10.43f, -6.42f);
    path.AddBezier(10.43f, -6.42f, 22.75f, -6.04f, 18.48f, 0.86f, 2.30f, 5.27f);
    path.AddBezier(2.30f, 5.27f, -13.50f, 9.58f, -24.15f, 4.36f, -12.55f, -2.55f);
    path.CloseFigure();
    path.StartFigure();
    path.AddBezier(-5.12f, 8.82f, -0.76f, 8.73f, 6.20f, 6.78f, 9.89f, 3.05f);
    path.AddBezier(9.89f, 3.05f, 8.00f, 9.43f, 0.73f, 12.26f, -5.12f, 8.82f);
    path.CloseFigure();
    const auto state = g.Save();
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.TranslateTransform(cx, cy);
    g.RotateTransform(-31.00f);
    g.ScaleTransform(size / 32.f, size / 32.f);
    SolidBrush paint(ink);
    const bool ok = g.FillPath(&paint, &path) == Ok;
    g.Restore(state);
    return ok;
}
} // namespace OrbitMark
