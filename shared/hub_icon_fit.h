#pragma once
#include <stddef.h>

// A native icon's canvas includes transparent padding and often a faint
// shadow. Measure its visible body once, then paint the original at uniform
// scale. Coordinates are fractions of the square destination, top-left origin.
#define MI_HUB_ICON_CANVAS 32
#define MI_HUB_ICON_BODY 26

typedef struct {
    double x, y, side;
} MIHubIconFit;

static inline MIHubIconFit mi_hub_icon_fit(const unsigned char *alpha, int width,
                                          int height, int rowBytes, int pixelBytes) {
    MIHubIconFit fit = {0,0,1};
    if (!alpha || width <= 0 || height != width || pixelBytes <= 0 ||
        rowBytes <= 0 || rowBytes / pixelBytes < width) return fit;

    int left = width, top = height, right = 0, bottom = 0;
    for (int y = 0; y < height; ++y) {
        const unsigned char *row = alpha + (size_t)y * rowBytes;
        for (int x = 0; x < width; ++x) {
            if (row[x * pixelBytes] < 64) continue;
            if (x < left) left = x;
            if (y < top) top = y;
            if (x >= right) right = x + 1;
            if (y >= bottom) bottom = y + 1;
        }
    }
    if (right <= left || bottom <= top) return fit;
    const int w = right - left, h = bottom - top;
    const int span = w > h ? w : h;
    // Give narrow documents up to one extra point of height to compensate
    // for their smaller area, without stretching them into square icons.
    double extra = (double)(span - (w < h ? w : h)) * 4 / span;
    if (extra > 1) extra = 1;
    fit.side = (MI_HUB_ICON_BODY + extra) / MI_HUB_ICON_CANVAS * width / span;
    // Bound magnification for broken or nearly empty system images.
    if (fit.side > 2.5) fit.side = 2.5;
    fit.x = 0.5 - (left + (double)right) * 0.5 / width * fit.side;
    fit.y = 0.5 - (top + (double)bottom) * 0.5 / height * fit.side;
    return fit;
}
