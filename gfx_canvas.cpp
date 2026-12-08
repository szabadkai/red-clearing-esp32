#include "gfx_canvas.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

static constexpr float PI_F = 3.14159265f;
static constexpr float TWO_PI_F = 6.28318530f;

// Fast 512-entry sin/cos lookup table in internal RAM
static constexpr int TRIG_N = 512;
static constexpr int TRIG_MASK = TRIG_N - 1;
static float g_sinLut[TRIG_N];

static inline float fastSin(float rad) {
    int idx = (int)(rad * (TRIG_N / TWO_PI_F));
    return g_sinLut[idx & TRIG_MASK];
}

static inline float fastCos(float rad) {
    int idx = (int)(rad * (TRIG_N / TWO_PI_F)) + (TRIG_N >> 2);
    return g_sinLut[idx & TRIG_MASK];
}

// Compact 5x7 uppercase + digit + punctuation bitmap font (ASCII 32..95)
static const uint8_t FONT5X7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
};

static inline uint16_t darken50BE(uint16_t dstBE) {
    uint16_t d = (uint16_t)((dstBE << 8) | (dstBE >> 8));
    d = (uint16_t)((d >> 1) & 0x7BEF);
    return (uint16_t)((d << 8) | (d >> 8));
}

static inline uint16_t blend50BE(uint16_t dstBE, uint16_t srcBE) {
    uint16_t d = (uint16_t)((dstBE << 8) | (dstBE >> 8));
    uint16_t s = (uint16_t)((srcBE << 8) | (srcBE >> 8));
    uint16_t out = (uint16_t)(((d & 0xF7DE) >> 1) + ((s & 0xF7DE) >> 1));
    return (uint16_t)((out << 8) | (out >> 8));
}

static inline uint32_t hash2d(int x, int y) {
    uint32_t h = (uint32_t)(x * 374761393 + y * 668265263);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

bool GfxCanvas::begin() {
    for (int i = 0; i < TRIG_N; ++i) {
        g_sinLut[i] = sinf((float)i * TWO_PI_F / (float)TRIG_N);
    }

    size_t fbBytes = CANVAS_W * CANVAS_H * sizeof(uint16_t); // 76,050 bytes

    // Put BOTH ping-pong framebuffers in fast internal SRAM (zero PSRAM latency!)
    _fb[0] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    _fb[1] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!_fb[0]) _fb[0] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!_fb[1]) _fb[1] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    // Put static background in internal SRAM if room, otherwise PSRAM (sequential 76KB copy is <0.7ms)
    _bg = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!_bg) _bg = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!_fb[0] || !_fb[1] || !_bg) {
        Serial.println("[GFX] Buffer allocation failed!");
        return false;
    }

    Serial.printf("[GFX] 195x195 buffers: fb0=%s fb1=%s bg=%s\n",
                  esp_ptr_internal(_fb[0]) ? "SRAM" : "PSRAM",
                  esp_ptr_internal(_fb[1]) ? "SRAM" : "PSRAM",
                  esp_ptr_internal(_bg)    ? "SRAM" : "PSRAM");

    // Precompute circular row spans for radius 97 (maps to r=194 physical)
    const int R = CANVAS_R;
    const int R2 = R * R;
    for (int y = 0; y < CANVAS_H; ++y) {
        int dy = y - CANVAS_CY;
        int rem = R2 - dy * dy;
        if (rem < 0) {
            _rowSpanMin[y] = CANVAS_W;
            _rowSpanMax[y] = 0;
        } else {
            int dx = (int)sqrtf((float)rem);
            int x0 = CANVAS_CX - dx;
            int x1 = CANVAS_CX + dx;
            if (x0 < 0) x0 = 0;
            if (x1 >= CANVAS_W) x1 = CANVAS_W - 1;
            _rowSpanMin[y] = (uint16_t)x0;
            _rowSpanMax[y] = (uint16_t)x1;
        }
    }

    buildForestBackground();
    memcpy(_fb[0], _bg, fbBytes);
    memcpy(_fb[1], _bg, fbBytes);
    _backIdx = 0;
    _cur = _fb[0];
    return true;
}

void GfxCanvas::buildForestBackground() {
    memset(_bg, 0, CANVAS_W * CANVAS_H * sizeof(uint16_t));

    for (int y = 0; y < CANVAS_H; ++y) {
        int x0 = _rowSpanMin[y];
        int x1 = _rowSpanMax[y];
        if (x0 > x1) continue;
        float dy = (float)(y - CANVAS_CY);

        for (int x = x0; x <= x1; ++x) {
            float dx = (float)(x - CANVAS_CX);
            float dist = sqrtf(dx * dx + dy * dy);
            float ang = atan2f(dy, dx);
            if (ang < 0) ang += TWO_PI_F;

            uint32_t h = hash2d(x, y);
            uint8_t r = 14, g = 28, b = 22;

            // 1. Moonlit midnight clearing gradient
            if (dist < 21.0f) {
                float t = 1.0f - (dist / 21.0f);
                r = (uint8_t)(30 + t * 44);
                g = (uint8_t)(36 + t * 34);
                b = (uint8_t)(24 + t * 10);
                if (dist > 17.5f && dist < 20.5f) {
                    int seg = (int)(ang * 16.0f / TWO_PI_F) & 1;
                    r = seg ? 58 : 48;
                    g = seg ? 56 : 50;
                    b = seg ? 48 : 44;
                }
            } else if (dist >= 37.5f && dist <= 51.5f) {
                // Red's circular forest footpath!
                float edge = fabsf(dist - 44.5f) / 7.0f;
                float dirt = 1.0f - edge * edge;
                r = (uint8_t)(24 + dirt * 28);
                g = (uint8_t)(30 + dirt * 16);
                b = (uint8_t)(22 + dirt * 10);
                if ((h & 0x3F) == 0 && edge < 0.72f) {
                    r += 16; g += 14; b += 11;
                } else if ((h & 0x3F) == 1 && edge < 0.85f) {
                    r -= 6; g -= 6; b -= 5;
                }
            } else {
                float t = (dist - 21.0f) / 75.0f;
                if (t < 0.0f) t = 0.0f;
                if (t > 1.0f) t = 1.0f;
                r = (uint8_t)(22 - t * 12);
                g = (uint8_t)(42 - t * 24);
                b = (uint8_t)(30 - t * 14);

                if ((h & 0x1F) == 0 && dist < 82.0f) {
                    g += 10; r += 4;
                } else if ((h & 0xFF) == 7 && dist > 24.0f && dist < 78.0f) {
                    r = 195; g = 165; b = 70;
                } else if ((h & 0xFF) == 13 && dist > 53.0f && dist < 78.0f) {
                    r = 165; g = 42; b = 48;
                }
            }

            // 2. Stylized pine silhouette canopy ringing the circular bezel
            float treeWave1 = sinf(ang * 18.0f) * 3.25f + cosf(ang * 9.0f + 0.7f) * 2.0f;
            float treeWave2 = sinf(ang * 28.0f + 1.4f) * 2.25f;
            float innerCanopy = 82.0f + treeWave1;
            float outerCanopy = 87.5f + treeWave2;

            if (dist > innerCanopy) {
                r = 8; g = 18; b = 15;
                if ((h & 0x0F) == 0) { g += 7; b += 5; }
            }
            if (dist > outerCanopy) {
                r = 4; g = 9; b = 10;
            }

            // 3. Subtle 24-tick rotary dial bezel framing the outer rim
            if (dist >= 93.0f && dist <= 96.5f) {
                float tickPhase = fmodf(ang * 24.0f / TWO_PI_F, 1.0f);
                if (tickPhase < 0.08f || tickPhase > 0.92f) {
                    r = 46; g = 60; b = 58;
                } else if (dist >= 95.5f) {
                    r = 22; g = 34; b = 36;
                }
            }

            _bg[y * CANVAS_W + x] = rgb565BE(r, g, b);
        }
    }
}

void GfxCanvas::restoreBackground(int shakeX, int shakeY) {
    if (shakeX == 0 && shakeY == 0) {
        memcpy(_cur, _bg, CANVAS_W * CANVAS_H * sizeof(uint16_t));
        return;
    }
    memset(_cur, 0, CANVAS_W * CANVAS_H * sizeof(uint16_t));
    for (int y = 0; y < CANVAS_H; ++y) {
        int sy = y - shakeY;
        if (sy < 0 || sy >= CANVAS_H) continue;
        int x0 = _rowSpanMin[y];
        int x1 = _rowSpanMax[y];
        if (x0 > x1) continue;
        int sx0 = x0 - shakeX;
        int sx1 = x1 - shakeX;
        if (sx0 < 0) { x0 -= sx0; sx0 = 0; }
        if (sx1 >= CANVAS_W) { x1 -= (sx1 - (CANVAS_W - 1)); }
        int cnt = x1 - x0 + 1;
        if (cnt > 0) {
            memcpy(&_cur[y * CANVAS_W + x0], &_bg[sy * CANVAS_W + sx0], (size_t)cnt * sizeof(uint16_t));
        }
    }
}

void GfxCanvas::putPixel(int x, int y, uint16_t colBE) {
    if ((unsigned)x >= CANVAS_W || (unsigned)y >= CANVAS_H) return;
    if (x < _rowSpanMin[y] || x > _rowSpanMax[y]) return;
    _cur[y * CANVAS_W + x] = colBE;
}

void GfxCanvas::fillRect(int x, int y, int w, int h, uint16_t colBE) {
    int y0 = y < 0 ? 0 : y;
    int y1 = (y + h > CANVAS_H) ? CANVAS_H : (y + h);
    for (int ry = y0; ry < y1; ++ry) {
        int rx0 = x;
        int rx1 = x + w - 1;
        if (rx0 < _rowSpanMin[ry]) rx0 = _rowSpanMin[ry];
        if (rx1 > _rowSpanMax[ry]) rx1 = _rowSpanMax[ry];
        if (rx0 > rx1) continue;
        uint16_t* row = &_cur[ry * CANVAS_W];
        for (int rx = rx0; rx <= rx1; ++rx) row[rx] = colBE;
    }
}

void GfxCanvas::fillCircle(int cx, int cy, int r, uint16_t colBE) {
    int r2 = r * r;
    int y0 = cy - r; if (y0 < 0) y0 = 0;
    int y1 = cy + r; if (y1 >= CANVAS_H) y1 = CANVAS_H - 1;
    for (int y = y0; y <= y1; ++y) {
        int dy = y - cy;
        int rem = r2 - dy * dy;
        if (rem < 0) continue;
        int dxMax = (int)sqrtf((float)rem);
        int x0 = cx - dxMax;
        int x1 = cx + dxMax;
        if (x0 < _rowSpanMin[y]) x0 = _rowSpanMin[y];
        if (x1 > _rowSpanMax[y]) x1 = _rowSpanMax[y];
        uint16_t* row = &_cur[y * CANVAS_W];
        for (int x = x0; x <= x1; ++x) row[x] = colBE;
    }
}

void GfxCanvas::drawCircleRing(int cx, int cy, int r, int thickness, uint16_t colBE) {
    if (r <= 0 || thickness <= 0) return;
    int steps = (int)(r * 6.6f) + 12;
    float dAng = TWO_PI_F / (float)steps;
    int rIn = r - thickness / 2;
    int rOut = rIn + thickness - 1;
    if (rIn < 0) rIn = 0;
    for (int i = 0; i < steps; ++i) {
        float a = dAng * i;
        float ca = fastCos(a);
        float sa = fastSin(a);
        for (int rr = rIn; rr <= rOut; ++rr) {
            int px = cx + (int)(ca * rr + 0.5f);
            int py = cy + (int)(sa * rr + 0.5f);
            putPixel(px, py, colBE);
        }
    }
}

void GfxCanvas::fillEllipseShadow(int cx, int cy, int rx, int ry) {
    if (rx <= 0 || ry <= 0) return;
    int y0 = cy - ry; if (y0 < 0) y0 = 0;
    int y1 = cy + ry; if (y1 >= CANVAS_H) y1 = CANVAS_H - 1;
    float invRx2 = 1.0f / (float)(rx * rx);
    float invRy2 = 1.0f / (float)(ry * ry);
    for (int y = y0; y <= y1; ++y) {
        float fy = (float)(y - cy);
        float termY = fy * fy * invRy2;
        if (termY >= 1.0f) continue;
        int dxMax = (int)sqrtf((1.0f - termY) / invRx2);
        int x0 = cx - dxMax; if (x0 < _rowSpanMin[y]) x0 = _rowSpanMin[y];
        int x1 = cx + dxMax; if (x1 > _rowSpanMax[y]) x1 = _rowSpanMax[y];
        uint16_t* row = &_cur[y * CANVAS_W];
        for (int x = x0; x <= x1; ++x) {
            row[x] = darken50BE(row[x]);
        }
    }
}

void GfxCanvas::drawArcThick(float rInner, float rOuter, float angStart, float angEnd, uint16_t colBE) {
    float span = angEnd - angStart;
    if (span <= 0.001f) return;
    if (span > TWO_PI_F) span = TWO_PI_F;
    float rMid = 0.5f * (rInner + rOuter);
    int steps = (int)(span * rMid * 1.3f) + 2;
    int radSteps = (int)(rOuter - rInner) + 1;
    if (radSteps < 1) radSteps = 1;
    float dAng = span / (float)steps;
    float dRad = (rOuter - rInner) / (float)radSteps;
    for (int i = 0; i <= steps; ++i) {
        float a = angStart + dAng * i;
        float ca = fastCos(a);
        float sa = fastSin(a);
        for (int k = 0; k <= radSteps; ++k) {
            float r = rInner + dRad * k;
            int px = CANVAS_CX + (int)(ca * r + 0.5f);
            int py = CANVAS_CY + (int)(sa * r + 0.5f);
            putPixel(px, py, colBE);
        }
    }
}

void GfxCanvas::drawArcBlend50(float rInner, float rOuter, float angStart, float angEnd, uint16_t colBE) {
    float span = angEnd - angStart;
    if (span <= 0.001f) return;
    if (span > TWO_PI_F) span = TWO_PI_F;
    float rMid = 0.5f * (rInner + rOuter);
    int steps = (int)(span * rMid * 1.15f) + 2;
    int radSteps = (int)(rOuter - rInner) + 1;
    if (radSteps < 1) radSteps = 1;
    float dAng = span / (float)steps;
    float dRad = (rOuter - rInner) / (float)radSteps;
    for (int i = 0; i <= steps; ++i) {
        float a = angStart + dAng * i;
        float ca = fastCos(a);
        float sa = fastSin(a);
        for (int k = 0; k <= radSteps; ++k) {
            float r = rInner + dRad * k;
            int px = CANVAS_CX + (int)(ca * r + 0.5f);
            int py = CANVAS_CY + (int)(sa * r + 0.5f);
            if ((unsigned)px < CANVAS_W && (unsigned)py < CANVAS_H &&
                px >= _rowSpanMin[py] && px <= _rowSpanMax[py]) {
                uint16_t& dst = _cur[py * CANVAS_W + px];
                dst = blend50BE(dst, colBE);
            }
        }
    }
}

void GfxCanvas::drawSprite(SpriteId id, uint8_t frameIdx, int centerX, int centerY,
                           int scale, bool flipX, bool whiteFlash, bool redTint) {
    const SpriteSheet& sh = SPRITE_SHEETS[id];
    if (frameIdx >= sh.frameCount) frameIdx = 0;

    const FrameBBox& bb = sh.frames[frameIdx];
    const uint8_t* framePix = sh.pixels + ((size_t)frameIdx * sh.w * sh.h);
    const uint16_t* pal = sh.palette;

    int dstW = sh.w * scale;
    int dstH = sh.h * scale;
    int topLeftX = centerX - (dstW >> 1);
    int topLeftY = centerY - (dstH >> 1);

    const uint16_t flashCol = rgb565BE(255, 248, 240);
    const uint16_t tintCol  = rgb565BE(255, 70, 70);

    if (scale == 1) {
        // Ultra-fast 1:1 sprite blit inside internal SRAM (becomes crisp 2x on 390x390!)
        for (int sy = bb.y0; sy <= bb.y1; ++sy) {
            int py = topLeftY + sy;
            if ((unsigned)py >= CANVAS_H) continue;
            int mn = _rowSpanMin[py];
            int mx = _rowSpanMax[py];
            uint16_t* row = &_cur[py * CANVAS_W];
            const uint8_t* srcRow = framePix + sy * sh.w;

            if (!flipX) {
                for (int sx = bb.x0; sx <= bb.x1; ++sx) {
                    uint8_t idx = srcRow[sx];
                    if (idx == 0) continue;
                    int px = topLeftX + sx;
                    if (px >= mn && px <= mx) {
                        uint16_t col = whiteFlash ? flashCol : pal[idx];
                        if (!whiteFlash && redTint) col = blend50BE(col, tintCol);
                        row[px] = col;
                    }
                }
            } else {
                int flipBase = topLeftX + sh.w - 1;
                for (int sx = bb.x0; sx <= bb.x1; ++sx) {
                    uint8_t idx = srcRow[sx];
                    if (idx == 0) continue;
                    int px = flipBase - sx;
                    if (px >= mn && px <= mx) {
                        uint16_t col = whiteFlash ? flashCol : pal[idx];
                        if (!whiteFlash && redTint) col = blend50BE(col, tintCol);
                        row[px] = col;
                    }
                }
            }
        }
        return;
    }

    for (int sy = bb.y0; sy <= bb.y1; ++sy) {
        const uint8_t* srcRow = framePix + sy * sh.w;
        int pyBase = topLeftY + sy * scale;
        if (pyBase + scale <= 0 || pyBase >= CANVAS_H) continue;
        for (int sx = bb.x0; sx <= bb.x1; ++sx) {
            uint8_t idx = srcRow[sx];
            if (idx == 0) continue;
            uint16_t col = whiteFlash ? flashCol : pal[idx];
            if (!whiteFlash && redTint) col = blend50BE(col, tintCol);
            int drawSx = flipX ? (sh.w - 1 - sx) : sx;
            int pxBase = topLeftX + drawSx * scale;
            for (int dy = 0; dy < scale; ++dy) {
                int py = pyBase + dy;
                if ((unsigned)py >= CANVAS_H) continue;
                int mn = _rowSpanMin[py], mx = _rowSpanMax[py];
                uint16_t* row = &_cur[py * CANVAS_W];
                for (int dx = 0; dx < scale; ++dx) {
                    int px = pxBase + dx;
                    if (px >= mn && px <= mx) row[px] = col;
                }
            }
        }
    }
}

void GfxCanvas::drawText(int x, int y, const char* txt, uint16_t colBE, int scale, bool shadow) {
    const uint16_t shadowCol = rgb565BE(8, 10, 12);
    int cx = x;
    while (*txt) {
        char ch = *txt++;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (ch < 32 || ch > 95) ch = ' ';
        const uint8_t* glyph = FONT5X7[ch - 32];
        for (int col = 0; col < 5; ++col) {
            uint8_t bits = glyph[col];
            if (!bits) continue;
            for (int row = 0; row < 7; ++row) {
                if (bits & (1 << row)) {
                    int px = cx + col * scale;
                    int py = y + row * scale;
                    if (scale == 1) {
                        if (shadow) putPixel(px + 1, py + 1, shadowCol);
                        putPixel(px, py, colBE);
                    } else {
                        if (shadow) fillRect(px + scale, py + scale, scale, scale, shadowCol);
                        fillRect(px, py, scale, scale, colBE);
                    }
                }
            }
        }
        cx += 6 * scale;
    }
}

void GfxCanvas::drawTextCentered(int cx, int y, const char* txt, uint16_t colBE, int scale, bool shadow) {
    int len = (int)strlen(txt);
    if (len == 0) return;
    int w = len * 6 * scale - scale;
    drawText(cx - w / 2, y, txt, colBE, scale, shadow);
}

void GfxCanvas::drawHeart(int cx, int cy, uint16_t colBE) {
    static const uint8_t HEART[6] = {
        0b0110110,
        0b1111111,
        0b1111111,
        0b0111110,
        0b0011100,
        0b0001000,
    };
    int ox = cx - 3;
    int oy = cy - 3;
    for (int r = 0; r < 6; ++r) {
        for (int c = 0; c < 7; ++c) {
            if (HEART[r] & (1 << (6 - c))) {
                putPixel(ox + c, oy + r, colBE);
            }
        }
    }
}
