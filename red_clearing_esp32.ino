#include <Arduino.h>
#include "pin_config.h"
#include "display_qspi.h"
#include "input_hw.h"
#include "gfx_canvas.h"
#include "game.h"

static InputHardware   g_input;
static DisplayQSPI     g_display;
static GfxCanvas       g_canvas;
static RedClearingGame g_game;

static constexpr uint32_t TARGET_FRAME_US = 16667; // Locked 60.0 Hz

static uint32_t g_lastFrameUs = 0;
static uint32_t g_nextFrameUs = 0;
static uint32_t g_fpsTimerMs  = 0;
static uint32_t g_frameCount  = 0;
static uint32_t g_renderSumUs = 0;

void setup() {
    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0) < 1200) {
        delay(10);
    }

    Serial.println();
    Serial.println("============================================");
    Serial.println("  RED'S CLEARING 60Hz - LILYGO T-Encoder-Pro");
    Serial.println("============================================");
    Serial.printf("[SYS] CPU=%u MHz, FreeHeap=%u, FreePSRAM=%u\n",
                  ESP.getCpuFreqMHz(), ESP.getFreeHeap(), ESP.getFreePsram());

    randomSeed((uint32_t)esp_random());

    // 1. Initialize encoder, buzzer, and auto-detect touch IC (CST816D vs CHSC5816)
    PanelDriver panel = g_input.begin();

    // 2. Initialize matching round 390x390 AMOLED panel over 80MHz QSPI
    if (!g_display.begin(panel)) {
        Serial.println("[ERR] DisplayQSPI::begin failed!");
    } else {
        Serial.printf("[DISP] Initialized %s 390x390 80MHz QSPI AMOLED OK\n",
                      panel == PanelDriver::CO5300 ? "CO5300" : "SH8601");
    }

    // 3. Allocate double-buffered 195x195 internal-SRAM framebuffers
    if (!g_canvas.begin()) {
        Serial.println("[ERR] GfxCanvas::begin failed!");
        while (true) { delay(1000); }
    }
    Serial.printf("[GFX] Ready. FreeHeap=%u FreePSRAM=%u\n", ESP.getFreeHeap(), ESP.getFreePsram());

    // 4. Initialize Red's Clearing game & render splash frame
    g_game.begin(&g_input);
    g_display.setBrightness(0);
    g_game.render(g_canvas);
    g_display.flushFrame2x(g_canvas.backBuffer());
    for (int b = 0; b <= 240; b += 16) {
        g_display.setBrightness((uint8_t)b);
        delay(6);
    }
    g_display.setBrightness(240);

    // 5. Launch Core 0 async QSPI display task for parallel double-buffered 60Hz
    if (!g_display.startAsyncTask()) {
        Serial.println("[ERR] Failed to start Core 0 display task!");
        while (true) { delay(1000); }
    }

    g_lastFrameUs = micros();
    g_nextFrameUs = g_lastFrameUs + TARGET_FRAME_US;
    g_fpsTimerMs = millis();
    Serial.println("[GAME] Running dual-core 60Hz pipeline!");
}

void loop() {
    uint32_t nowUs = micros();
    float dt = (float)(nowUs - g_lastFrameUs) * 1e-6f;
    g_lastFrameUs = nowUs;

    InputState in = {};
    g_input.poll(in);

    g_game.update(dt, in);
    g_input.updateAudio();

    uint32_t r0 = micros();
    g_game.render(g_canvas);
    g_renderSumUs += (micros() - r0);

    // Hand completed backbuffer to Core 0 QSPI task, flip immediately to the other buffer
    g_display.waitFlushDone();
    g_display.submitFrame2x(g_canvas.backBuffer());
    g_canvas.swapBuffers();

    g_frameCount++;
    uint32_t nowMs = millis();
    if (nowMs - g_fpsTimerMs >= 3000) {
        float fps = (float)g_frameCount * 1000.0f / (float)(nowMs - g_fpsTimerMs);
        float avgRenderMs = (float)g_renderSumUs / (float)(g_frameCount * 1000);
        float flushMs = (float)g_display.lastFlushUs() / 1000.0f;
        Serial.printf("[PERF] %.1f FPS | render=%.2fms flush=%.2fms | FreeHeap=%u\n",
                      fps, avgRenderMs, flushMs, ESP.getFreeHeap());
        g_frameCount = 0;
        g_renderSumUs = 0;
        g_fpsTimerMs = nowMs;
    }

    // Smooth locked 60.0 Hz frame pacer (16,667 us per frame)
    int32_t remUs = (int32_t)(g_nextFrameUs - micros());
    if (remUs > 2500) {
        delay((uint32_t)((remUs - 1500) / 1000));
    }
    while ((int32_t)(g_nextFrameUs - micros()) > 0) {
        // Fine spin for jitter-free 60.0 Hz cadence
    }
    g_nextFrameUs += TARGET_FRAME_US;
    // Resync if ever delayed >2 frames
    if ((int32_t)(micros() - g_nextFrameUs) > (int32_t)(TARGET_FRAME_US * 2)) {
        g_nextFrameUs = micros() + TARGET_FRAME_US;
    }
}
