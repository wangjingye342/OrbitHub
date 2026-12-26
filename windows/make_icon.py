"""Build the Windows application and installer icon. Requires Pillow."""

from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "shared"))
from orbit_icon import ANGLE, CURVES, mark_image, orbit_icon


def write_path():
    """Generate GDI+ calls once. The Hub never decodes a bitmap during a frame."""
    lines = [
        "// Generated from shared/art/orbit-arc.svg by windows/make_icon.py",
        "#pragma once",
        "#include <gdiplus.h>",
        "namespace OrbitMark {",
        "inline bool draw(Gdiplus::Graphics &g, float cx, float cy, float size,",
        "                 Gdiplus::Color ink = Gdiplus::Color(255, 232, 239, 247)) {",
        "    using namespace Gdiplus;",
        "    GraphicsPath path;",
    ]
    for curve in CURVES:
        lines.append("    path.StartFigure();")
        for start in range(0, len(curve)-1, 3):
            coords = ", ".join(f"{x:.2f}f, {y:.2f}f" for x, y in curve[start:start+4])
            lines.append(f"    path.AddBezier({coords});")
        lines.append("    path.CloseFigure();")
    lines.extend([
        "    const auto state = g.Save();",
        "    g.SetSmoothingMode(SmoothingModeAntiAlias);",
        "    g.TranslateTransform(cx, cy);",
        f"    g.RotateTransform({ANGLE:.2f}f);",
        "    g.ScaleTransform(size / 32.f, size / 32.f);",
        "    SolidBrush paint(ink);",
        "    const bool ok = g.FillPath(&paint, &path) == Ok;",
        "    g.Restore(state);",
        "    return ok;",
        "}",
        "} // namespace OrbitMark",
    ])
    (HERE / "orbit_mark.h").write_bytes(("\n".join(lines) + "\n").encode("ascii"))


def main():
    # Supply exact bitmaps for common display scale factors. Asking Pillow to
    # downsample a single 256 px master would lose the optical size adjustments.
    sizes = (16, 20, 24, 28, 32, 40, 48, 56, 64, 80, 96, 128, 256)
    write_path()
    for filename, frames in [
        ("app.ico", [orbit_icon(s, mac=False) for s in sizes]),
        ("tray-dark.ico", [mark_image(s, "white") for s in sizes if s <= 64]),
        ("tray-light.ico", [mark_image(s, "black") for s in sizes if s <= 64]),
    ]:
        frames[-1].save(HERE / filename, "ICO", append_images=frames[:-1],
                        sizes=[frame.size for frame in frames])
        print(f"{filename} 已生成，包含 {len(frames)} 个尺寸")


if __name__ == "__main__":
    main()
