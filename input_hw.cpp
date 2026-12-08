#include "input_hw.h"
#include "pin_config.h"
#include <Arduino.h>
#include <Wire.h>

// Quadrature ISR state
static portMUX_TYPE g_encMux = portMUX_INITIALIZER_UNLOCKED;
static volatile int32_t g_encAccum = 0;
static volatile uint8_t g_encPrev = 0;
static volatile bool g_touchIrq = false;

// Matches LilyGO T-Encoder-Pro Rotary_Encoder.ino:
// CW:  00 -> 10 -> 11 -> 01 -> 00 (+1 per transition, +2 per detent)
// CCW: 00 -> 01 -> 11 -> 10 -> 00 (-1 per transition, -2 per detent)
static const int8_t QUAD_LUT[16] = {
     0, -1, +1,  0,
    +1,  0,  0, -1,
    -1,  0,  0, +1,
     0, +1, -1,  0
};

static void IRAM_ATTR isrEncoder() {
    uint8_t curr = (uint8_t)((digitalRead(KNOB_DATA_A) << 1) | digitalRead(KNOB_DATA_B));
    uint8_t idx = (uint8_t)((g_encPrev << 2) | curr);
    int8_t d = QUAD_LUT[idx];
    if (d != 0) {
        g_encAccum += d;
    }
    g_encPrev = curr;
}

static void IRAM_ATTR isrTouch() {
    g_touchIrq = true;
}

// Non-blocking buzzer melodies
static const InputHardware::ToneStep SFX_SLASH[] = {
    {620, 22, 22}, {980, 28, 22}, {440, 22, 14}
};
static const InputHardware::ToneStep SFX_HIT[] = {
    {320, 28, 26}, {220, 32, 20}
};
static const InputHardware::ToneStep SFX_KILL[] = {
    {523, 35, 22}, {659, 35, 22}, {1046, 60, 24}
};
static const InputHardware::ToneStep SFX_HURT[] = {
    {260, 65, 32}, {180, 90, 32}, {130, 110, 28}
};
static const InputHardware::ToneStep SFX_NOVA[] = {
    {440, 45, 26}, {554, 45, 26}, {659, 45, 28}, {880, 75, 30}, {1318, 120, 26}
};
static const InputHardware::ToneStep SFX_WAVE[] = {
    {523, 60, 22}, {659, 60, 22}, {784, 60, 24}, {1046, 130, 26}
};
static const InputHardware::ToneStep SFX_BOSS[] = {
    {196, 110, 32}, {0, 35, 0}, {185, 110, 32}, {0, 35, 0}, {147, 190, 36}
};
static const InputHardware::ToneStep SFX_GAMEOVER[] = {
    {392, 110, 26}, {349, 110, 26}, {330, 120, 26}, {262, 240, 24}
};
static const InputHardware::ToneStep SFX_START[] = {
    {523, 50, 22}, {784, 55, 22}, {1046, 95, 24}
};
static const InputHardware::ToneStep SFX_TICK[] = {
    {1400, 10, 10}
};

static bool i2cProbe(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

PanelDriver InputHardware::begin() {
    // Rotary encoder & knob click button
    pinMode(KNOB_DATA_A, INPUT_PULLUP);
    pinMode(KNOB_DATA_B, INPUT_PULLUP);
    pinMode(KNOB_KEY, INPUT_PULLUP);

    g_encPrev = (uint8_t)((digitalRead(KNOB_DATA_A) << 1) | digitalRead(KNOB_DATA_B));
    g_encAccum = 0;
    attachInterrupt(digitalPinToInterrupt(KNOB_DATA_A), isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(KNOB_DATA_B), isrEncoder, CHANGE);

    // Buzzer (10-bit resolution supports down to ~78 Hz cleanly on ESP32-S3)
    pinMode(BUZZER_DATA, OUTPUT);
    ledcAttach(BUZZER_DATA, 2000, 10);
    ledcWrite(BUZZER_DATA, 0);

    // Touch controller reset & auto-detection
    pinMode(TOUCH_INT, INPUT_PULLUP);
    pinMode(TOUCH_RST, OUTPUT);
    digitalWrite(TOUCH_RST, HIGH);
    delay(50);
    digitalWrite(TOUCH_RST, LOW);
    delay(15);
    digitalWrite(TOUCH_RST, HIGH);
    delay(220);

    Wire.begin(IIC_SDA, IIC_SCL, 400000);
    Wire.setTimeOut(20);

    Serial.print("[I2C] Scan:");
    for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
        if (i2cProbe(addr)) {
            Serial.printf(" 0x%02X", addr);
        }
    }
    Serial.println();

    PanelDriver detectedPanel = PanelDriver::CO5300;
    if (i2cProbe(CST816_ADDR)) {
        _touchType = TouchType::CST816D;
        detectedPanel = PanelDriver::CO5300;

        // Read chip ID (reg 0xA7)
        Wire.beginTransmission(CST816_ADDR);
        Wire.write(0xA7);
        if (Wire.endTransmission(false) == 0 && Wire.requestFrom((uint8_t)CST816_ADDR, (uint8_t)1) == 1) {
            _chipId = Wire.read();
        }
        // Enable periodic interrupt pulse on touch (reg 0xFA = 0x40), matches LilyGO Lvgl_CIT
        Wire.beginTransmission(CST816_ADDR);
        Wire.write(0xFA);
        Wire.write(0x40);
        Wire.endTransmission();

        // Disable auto-sleep (reg 0xFE = 0x01) so touch polling stays responsive
        Wire.beginTransmission(CST816_ADDR);
        Wire.write(0xFE);
        Wire.write(0x01);
        Wire.endTransmission();

        Serial.printf("[TOUCH] Detected CST816D @ 0x15 (chipId=0x%02X) -> Panel CO5300\n", _chipId);
    } else if (i2cProbe(CHSC5816_ADDR)) {
        _touchType = TouchType::CHSC5816;
        detectedPanel = PanelDriver::SH8601;
        Serial.println("[TOUCH] Detected CHSC5816 @ 0x2E -> Panel SH8601");
    } else {
        // Default to CO5300 (newer T-Encoder-Pro revision)
        _touchType = TouchType::CST816D;
        detectedPanel = PanelDriver::CO5300;
        Serial.println("[TOUCH] No touch IC ACK at boot (may be asleep); defaulting to CO5300 + CST816D");
    }

    attachInterrupt(digitalPinToInterrupt(TOUCH_INT), isrTouch, FALLING);
    return detectedPanel;
}

bool InputHardware::readCst816(bool& down, int16_t& x, int16_t& y) {
    Wire.beginTransmission(CST816_ADDR);
    Wire.write(0x01);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    if (Wire.requestFrom((uint8_t)CST816_ADDR, (uint8_t)6) != 6) {
        return false;
    }
    (void)Wire.read(); // 0x01 gesture
    uint8_t fingers = Wire.read(); // 0x02 finger count
    uint8_t xh = Wire.read();      // 0x03
    uint8_t xl = Wire.read();      // 0x04
    uint8_t yh = Wire.read();      // 0x05
    uint8_t yl = Wire.read();      // 0x06

    down = (fingers > 0 && fingers <= 2);
    if (down) {
        x = (int16_t)(((xh & 0x0F) << 8) | xl);
        y = (int16_t)(((yh & 0x0F) << 8) | yl);
    }
    return true;
}

bool InputHardware::readChsc5816(bool& down, int16_t& x, int16_t& y) {
    // 4-byte register address 0x2000002C
    Wire.beginTransmission(CHSC5816_ADDR);
    Wire.write(0x20);
    Wire.write(0x00);
    Wire.write(0x00);
    Wire.write(0x2C);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    if (Wire.requestFrom((uint8_t)CHSC5816_ADDR, (uint8_t)8) != 8) {
        return false;
    }
    uint8_t buf[8];
    for (int i = 0; i < 8; ++i) buf[i] = Wire.read();
    if (buf[0] == 0xFF && buf[1] == 0) {
        down = false;
        return true;
    }
    down = (buf[1] > 0);
    if (down) {
        x = (int16_t)(((buf[5] & 0x0F) << 8) | buf[2]);
        y = (int16_t)(((buf[5] >> 4) << 8) | buf[3]);
    }
    return true;
}

void InputHardware::poll(InputState& out) {
    uint32_t now = millis();

    // 1. Atomic encoder delta read
    portENTER_CRITICAL(&g_encMux);
    out.encoderDelta = g_encAccum;
    g_encAccum = 0;
    portEXIT_CRITICAL(&g_encMux);

    // 2. Debounced knob button (GPIO 0, active LOW)
    bool rawDown = (digitalRead(KNOB_KEY) == LOW);
    if (rawDown != _prevBtnRaw) {
        _prevBtnRaw = rawDown;
        _btnDebounceMs = now;
    }
    bool prevStable = _btnStable;
    if ((now - _btnDebounceMs) >= 22) {
        _btnStable = rawDown;
    }
    out.btnDown = _btnStable;
    out.btnJustPressed = (_btnStable && !prevStable);
    out.btnJustReleased = (!_btnStable && prevStable);
    if (out.btnJustPressed) {
        _btnPressStartMs = now;
    }
    out.btnHoldMs = _btnStable ? (now - _btnPressStartMs) : 0;

    // 3. Touch read (IRQ-driven + active hold tracking)
    bool irq = g_touchIrq;
    if (irq) g_touchIrq = false;

    bool shouldRead = irq || (digitalRead(TOUCH_INT) == LOW) ||
                      (_prevTouchDown && (now - _lastTouchPollMs >= 16)) ||
                      (now - _lastTouchPollMs >= 60);

    bool curDown = _prevTouchDown;
    int16_t tx = _lastTouchX;
    int16_t ty = _lastTouchY;

    if (shouldRead) {
        _lastTouchPollMs = now;
        bool ok = false;
        if (_touchType == TouchType::CST816D) {
            ok = readCst816(curDown, tx, ty);
        } else if (_touchType == TouchType::CHSC5816) {
            if (irq || digitalRead(TOUCH_INT) == LOW) {
                ok = readChsc5816(curDown, tx, ty);
            } else {
                curDown = false;
                ok = true;
            }
        }
        if (!ok) {
            curDown = false;
        }
        if (curDown) {
            _lastTouchX = tx;
            _lastTouchY = ty;
        }
    }

    out.touchDown = curDown;
    out.touchJustPressed = (curDown && !_prevTouchDown);
    out.touchJustReleased = (!curDown && _prevTouchDown);
    out.touchX = _lastTouchX;
    out.touchY = _lastTouchY;
    _prevTouchDown = curDown;
}

void InputHardware::playSfx(SfxId sfx) {
    const ToneStep* seq = nullptr;
    uint8_t len = 0;
    uint8_t prio = 1;
    switch (sfx) {
        case SfxId::TICK:       seq = SFX_TICK;     len = 1; prio = 1; break;
        case SfxId::SLASH:      seq = SFX_SLASH;    len = 3; prio = 2; break;
        case SfxId::HIT:        seq = SFX_HIT;      len = 2; prio = 2; break;
        case SfxId::KILL:       seq = SFX_KILL;     len = 3; prio = 3; break;
        case SfxId::HURT:       seq = SFX_HURT;     len = 3; prio = 4; break;
        case SfxId::NOVA:       seq = SFX_NOVA;     len = 5; prio = 5; break;
        case SfxId::WAVE_CLEAR: seq = SFX_WAVE;     len = 4; prio = 5; break;
        case SfxId::BOSS_WARN:  seq = SFX_BOSS;     len = 5; prio = 5; break;
        case SfxId::GAME_OVER:  seq = SFX_GAMEOVER; len = 4; prio = 6; break;
        case SfxId::START:      seq = SFX_START;    len = 3; prio = 5; break;
        default: return;
    }
    if (_sfxSeq && prio < _sfxPrio) return;
    _sfxSeq = seq;
    _sfxLen = len;
    _sfxIdx = 0;
    _sfxPrio = prio;
    _sfxNextMs = 0;
    updateAudio();
}

void InputHardware::updateAudio() {
    if (!_sfxSeq) return;
    uint32_t now = millis();
    if (_sfxNextMs != 0 && (int32_t)(now - _sfxNextMs) < 0) return;

    if (_sfxIdx >= _sfxLen) {
        ledcWrite(BUZZER_DATA, 0);
        _sfxSeq = nullptr;
        _sfxPrio = 0;
        return;
    }

    const ToneStep& st = _sfxSeq[_sfxIdx++];
    if (st.freq == 0 || st.duty == 0) {
        ledcWrite(BUZZER_DATA, 0);
    } else {
        ledcChangeFrequency(BUZZER_DATA, st.freq, 10);
        ledcWrite(BUZZER_DATA, (uint32_t)st.duty * 4u);
    }
    _sfxNextMs = now + st.durMs;
}
