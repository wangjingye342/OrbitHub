"""Build the macOS application icon and its preview. Requires Pillow."""

import io
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "shared"))
from orbit_icon import ART, mark_image, orbit_icon


def main():
    mark_image(128, "#e8eff7").save(ART / "orbit-arc.png", "PNG")
    # The Retina entries use the same pixel counts under distinct ICNS tags.
    entries = [
        (b"icp4", 16), (b"icp5", 32), (b"icp6", 64),
        (b"ic07", 128), (b"ic08", 256), (b"ic09", 512),
        (b"ic11", 32), (b"ic12", 64), (b"ic13", 256),
        (b"ic14", 512), (b"ic10", 1024),
    ]
    pngs = {}
    blocks = bytearray()
    for tag, size in entries:
        if size not in pngs:
            buf = io.BytesIO()
            orbit_icon(size, mac=True).save(buf, "PNG")
            pngs[size] = buf.getvalue()
        png = pngs[size]
        blocks.extend(struct.pack(">4sI", tag, 8 + len(png)))
        blocks.extend(png)

    data = struct.pack(">4sI", b"icns", 8 + len(blocks)) + blocks
    (HERE / "AppIcon.icns").write_bytes(data)
    (HERE / "icon_preview.png").write_bytes(pngs[256])
    print(f"AppIcon.icns 已生成，包含 {len(entries)} 项")


if __name__ == "__main__":
    main()
