// SPDX-License-Identifier: GPL-3.0-or-later
// Flamingo FM's own picture: a white flamingo in front of a setting sun.
// Drawn by code, for the radio wheel (station.h) and the panel (ui.h).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <atomic>

namespace logo {
static const int SIDE = 256;
static inline float cover(float d) { return d <= -.5f ? 1.f : d >= .5f ? 0.f : .5f - d; } // d: distance outside an edge
static inline float line(float x, float y, float x1, float y1, float x2, float y2, float r) {
    const float dx = x2 - x1, dy = y2 - y1;
    float t = ((x - x1) * dx + (y - y1) * dy) / (dx * dx + dy * dy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return hypotf(x - x1 - dx * t, y - y1 - dy * t) - r;
}
static inline float path(float x, float y, const float (*p)[2], int n, float r) {
    float d = 1e9f;
    for (int i = 0; i + 1 < n; i++) d = fminf(d, line(x, y, p[i][0], p[i][1], p[i + 1][0], p[i + 1][1], r));
    return d;
}
// Four bytes a pixel; bgr: blue first.
static inline void paint(uint8_t *px, bool bgr) {
    static const float neck[][2] = {{112, 142}, {99, 132}, {93, 119}, {97, 106}, {107, 96}, {113, 85}, {110, 73}, {101, 67}, {91, 70}, {86, 78}};
    static const float leg[][2] = {{140, 158}, {140, 222}}, bent[][2] = {{150, 156}, {170, 180}, {143, 192}}, foot[][2] = {{140, 222}, {130, 223}};
    for (int i = 0; i < SIDE * SIDE; i++, px += 4) {
        const float x = i % SIDE + .5f, y = i / SIDE + .5f;
        const float sun = cover(hypotf(x - 128, y - 128) - 104);
        const float body = (hypotf((x - 140) / 40, (y - 143 + (x - 140) * .12f) / 21) - 1) * 21;
        const float tail = line(x, y, 160, 140, 188, 152, 6);
        float bird = fminf(fminf(body, tail), path(x, y, neck, 10, 6.5f));
        bird = fminf(bird, hypotf(x - 100, y - 70) - 10);
        bird = fminf(bird, fminf(path(x, y, leg, 2, 2.6f), fminf(path(x, y, bent, 3, 2.6f), path(x, y, foot, 2, 2.6f))));
        const float white = cover(bird) * sun, beak = cover(line(x, y, 88, 74, 84, 86, 4.2f)) * sun;
        const float down = (y - 24) / 208;
        const float top[3] = {0xFF, 0x9A, 0x3C}, low[3] = {0xF0, 0x1E, 0x79}, dark[3] = {0x14, 0x12, 0x16};
        for (int c = 0; c < 3; c++) {
            float v = dark[c] + (top[c] + (low[c] - top[c]) * down - dark[c]) * sun;
            v += (255 - v) * white;
            v += (dark[c] - v) * beak;
            px[bgr ? 2 - c : c] = (uint8_t)lroundf(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        px[3] = 255;
    }
}

// The wheel's copy. Painting takes some 40 ms, so the plugin does it on its own thread, not on the game's.
static uint8_t wheel[SIDE * SIDE * 4];
static std::atomic<bool> painted{false};
static inline void prepare() { if (!painted) { paint(wheel, false); painted = true; } }
}
