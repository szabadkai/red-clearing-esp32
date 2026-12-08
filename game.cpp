#include "game.h"
#include "pin_config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static constexpr float PI_F = 3.14159265f;
static constexpr float TWO_PI_F = 6.28318530f;

// Logical 195x195 arena radii (scaled crisp 2x to 390x390 AMOLED)
static constexpr float RED_ORBIT_R    = 44.5f;
static constexpr float GRANDMA_SAFE_R = 20.0f;
static constexpr float FOREST_SPAWN_R = 89.0f;

// 40 quadrature half-steps (20 mechanical detents) = 1 full 360° circle around screen!
static constexpr float RAD_PER_ENC_STEP = TWO_PI_F / 40.0f;

static Preferences g_prefs;

static inline float wrapPi(float a) {
    while (a > PI_F) a -= TWO_PI_F;
    while (a < -PI_F) a += TWO_PI_F;
    return a;
}

static inline float angleDiff(float a, float b) {
    return wrapPi(a - b);
}

static inline float randFloat(float lo, float hi) {
    return lo + ((float)random(0, 10000) / 10000.0f) * (hi - lo);
}

static uint8_t evalAnimFrame(SpriteId id, AnimId anim, float tSec, bool loop) {
    const SpriteSheet& sh = SPRITE_SHEETS[id];
    const AnimRange& ar = sh.anims[anim];
    if (ar.count <= 1) return ar.first;

    uint32_t totalMs = 0;
    for (uint8_t i = 0; i < ar.count; ++i) {
        totalMs += sh.frames[ar.first + i].durationMs;
    }
    if (totalMs == 0) return ar.first;

    uint32_t ms = (uint32_t)(tSec * 1000.0f);
    if (loop) {
        ms %= totalMs;
    } else if (ms >= totalMs) {
        return (uint8_t)(ar.first + ar.count - 1);
    }

    uint32_t acc = 0;
    for (uint8_t i = 0; i < ar.count; ++i) {
        acc += sh.frames[ar.first + i].durationMs;
        if (ms < acc) return (uint8_t)(ar.first + i);
    }
    return (uint8_t)(ar.first + ar.count - 1);
}

void RedClearingGame::begin(InputHardware* input) {
    _input = input;
    g_prefs.begin("redclearing", false);
    _bestScore = g_prefs.getInt("best", 0);

    _state = State::TITLE;
    _redAngle = -PI_F * 0.5f;
    _redTargetAngle = _redAngle;
    memset(_enemies, 0, sizeof(_enemies));
    memset(_orbs, 0, sizeof(_orbs));
    memset(_particles, 0, sizeof(_particles));
    memset(_warnings, 0, sizeof(_warnings));
    memset(_floats, 0, sizeof(_floats));
}

void RedClearingGame::saveBestScore() {
    if (_score > _bestScore) {
        _bestScore = _score;
        g_prefs.putInt("best", _bestScore);
    }
}

void RedClearingGame::startNewGame() {
    memset(_enemies, 0, sizeof(_enemies));
    memset(_orbs, 0, sizeof(_orbs));
    memset(_particles, 0, sizeof(_particles));
    memset(_warnings, 0, sizeof(_warnings));
    memset(_floats, 0, sizeof(_floats));

    _hp = MAX_HP;
    _lanternCharge = 35.0f;
    _score = 0;
    _combo = 0;
    _comboTimer = 0.0f;
    _slashTimer = 0.0f;
    _slashCooldown = 0.0f;
    _hurtTimer = 0.0f;
    _invulnTimer = 0.0f;
    _deathTimer = 0.0f;
    _grandmaNovaTimer = 0.0f;
    _grandmaHurtTimer = 0.0f;
    _novaWaveActive = false;
    _screenShake = 0.0f;
    _redTargetAngle = _redAngle;

    _state = State::PLAYING;
    startWave(1);
    if (_input) _input->playSfx(SfxId::START);
}

void RedClearingGame::startWave(int wave) {
    _wave = wave;
    _waveBannerTimer = 2.0f;
    _bossSpawnedThisWave = false;

    bool isBossWave = ((wave % 3) == 0);
    _waveToSpawn = isBossWave ? (5 + wave) : (6 + wave * 2);
    _waveKillsRemaining = _waveToSpawn + (isBossWave ? 1 : 0);
    _spawnTimer = 0.65f;

    if (isBossWave) {
        float bossAng = wrapPi(_redAngle + PI_F);
        for (int i = 0; i < MAX_WARNINGS; ++i) {
            if (!_warnings[i].active) {
                _warnings[i].active = true;
                _warnings[i].kind = EnemyKind::BOSS_WOLF;
                _warnings[i].angle = bossAng;
                _warnings[i].timer = 1.25f;
                _warnings[i].isBoss = true;
                break;
            }
        }
        _bossSpawnedThisWave = true;
        if (_input) _input->playSfx(SfxId::BOSS_WARN);
    } else if (wave > 1) {
        if (_input) _input->playSfx(SfxId::WAVE_CLEAR);
    }
}

void RedClearingGame::queueSpawn(EnemyKind kind) {
    float ang = wrapPi(_redAngle + randFloat(0.75f, TWO_PI_F - 0.75f));
    for (int i = 0; i < MAX_WARNINGS; ++i) {
        if (!_warnings[i].active) {
            _warnings[i].active = true;
            _warnings[i].kind = kind;
            _warnings[i].angle = ang;
            _warnings[i].timer = 0.75f;
            _warnings[i].isBoss = false;
            return;
        }
    }
    spawnEnemy(kind, ang);
}

void RedClearingGame::spawnEnemy(EnemyKind kind, float angle) {
    int slot = -1;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (!_enemies[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    Enemy& e = _enemies[slot];
    memset(&e, 0, sizeof(e));
    e.active = true;
    e.kind = kind;
    e.angle = wrapPi(angle);
    e.radius = FOREST_SPAWN_R;
    e.wobblePhase = randFloat(0.0f, TWO_PI_F);

    float waveScale = 1.0f + (_wave - 1) * 0.07f;

    switch (kind) {
        case EnemyKind::WOLF:
            e.sprite = SPR_WOLF;
            e.speed = 13.0f * waveScale;
            e.maxHp = 2.0f;
            break;
        case EnemyKind::CROW:
            e.sprite = SPR_CROW;
            e.speed = 17.5f * waveScale;
            e.angSpeed = (random(0, 2) ? 0.55f : -0.55f);
            e.maxHp = 1.0f;
            break;
        case EnemyKind::WISP:
            e.sprite = SPR_WISP;
            e.speed = 11.0f * waveScale;
            e.angSpeed = (random(0, 2) ? 0.95f : -0.95f);
            e.maxHp = 1.0f;
            break;
        case EnemyKind::MUSHROOM:
            e.sprite = SPR_MUSHROOM;
            e.speed = 10.0f * waveScale;
            e.maxHp = 2.0f;
            break;
        case EnemyKind::BOAR:
            e.sprite = SPR_BOAR;
            e.speed = 15.0f * waveScale;
            e.maxHp = 3.0f;
            break;
        case EnemyKind::WITCH:
            e.sprite = SPR_WITCH;
            e.speed = 11.0f;
            e.angSpeed = (random(0, 2) ? 0.35f : -0.35f);
            e.maxHp = 2.0f;
            e.shootCooldown = 1.4f;
            break;
        case EnemyKind::BOSS_WOLF:
            e.sprite = SPR_WOLF_BOSS;
            e.speed = 9.5f + _wave * 0.4f;
            e.maxHp = 9.0f + _wave * 1.5f;
            e.radius = FOREST_SPAWN_R + 3.0f;
            break;
    }
    e.hp = e.maxHp;
}

void RedClearingGame::addParticles(float x, float y, int count, uint16_t colBE, float speed, uint8_t sz) {
    for (int c = 0; c < count; ++c) {
        for (int i = 0; i < MAX_PARTICLES; ++i) {
            if (!_particles[i].active) {
                float a = randFloat(0.0f, TWO_PI_F);
                float sp = randFloat(speed * 0.35f, speed);
                _particles[i].active = true;
                _particles[i].x = x;
                _particles[i].y = y;
                _particles[i].vx = cosf(a) * sp;
                _particles[i].vy = sinf(a) * sp;
                _particles[i].maxLife = randFloat(0.22f, 0.50f);
                _particles[i].life = _particles[i].maxLife;
                _particles[i].colBE = colBE;
                _particles[i].size = sz;
                break;
            }
        }
    }
}

void RedClearingGame::addFloatText(float x, float y, const char* txt, uint16_t colBE) {
    for (int i = 0; i < MAX_FLOATS; ++i) {
        if (!_floats[i].active) {
            _floats[i].active = true;
            _floats[i].x = x;
            _floats[i].y = y;
            _floats[i].vy = -17.0f;
            _floats[i].life = 0.72f;
            _floats[i].colBE = colBE;
            strncpy(_floats[i].text, txt, sizeof(_floats[i].text) - 1);
            _floats[i].text[sizeof(_floats[i].text) - 1] = '\0';
            return;
        }
    }
}

void RedClearingGame::performSlash() {
    if (_slashCooldown > 0.0f) return;

    _slashTimer = 0.30f;
    _slashCooldown = 0.24f;
    _slashAngle = _redAngle;
    _redAnimTime = 0.0f;
    _redFacingLeft = (cosf(_slashAngle) < 0.0f);

    float sx = CANVAS_CX + cosf(_slashAngle) * (RED_ORBIT_R + 14.0f);
    float sy = CANVAS_CY + sinf(_slashAngle) * (RED_ORBIT_R + 14.0f);
    addParticles(sx, sy, 7, rgb565BE(255, 220, 120), 48.0f, 1);

    bool hitAny = false;
    bool killedAny = false;

    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& e = _enemies[i];
        if (!e.active || e.dying) continue;

        float da = fabsf(angleDiff(e.angle, _slashAngle));
        float reachBonus = (e.kind == EnemyKind::BOSS_WOLF) ? 7.0f : 0.0f;
        if (da <= 0.74f && e.radius >= (GRANDMA_SAFE_R - 2.0f) && e.radius <= (80.0f + reachBonus)) {
            hitAny = true;
            e.hp -= 1.0f;
            e.hitFlash = 0.16f;
            e.lunging = false;
            e.telegraphing = false;
            float kb = (e.kind == EnemyKind::BOSS_WOLF) ? 28.0f :
                       (e.kind == EnemyKind::BOAR) ? 42.0f : 72.0f;
            e.knockVel = kb;

            float ex = CANVAS_CX + cosf(e.angle) * e.radius;
            float ey = CANVAS_CY + sinf(e.angle) * e.radius;
            addParticles(ex, ey, 8, rgb565BE(255, 110, 80), 60.0f, 2);

            if (e.hp <= 0.0f) {
                e.dying = true;
                e.animTimer = 0.0f;
                killedAny = true;

                _combo++;
                _comboTimer = 2.6f;
                int mult = (_combo >= 6) ? 3 : (_combo >= 3) ? 2 : 1;
                int pts = (e.kind == EnemyKind::BOSS_WOLF) ? 500 :
                          (e.kind == EnemyKind::BOAR || e.kind == EnemyKind::WITCH) ? 40 : 20;
                pts *= mult;
                _score += pts;

                float chargeGain = (e.kind == EnemyKind::WISP) ? 26.0f :
                                   (e.kind == EnemyKind::BOSS_WOLF) ? 50.0f : 12.0f;
                _lanternCharge += chargeGain;
                if (_lanternCharge > 100.0f) _lanternCharge = 100.0f;

                if (e.kind == EnemyKind::BOSS_WOLF) {
                    if (_hp < MAX_HP) _hp++;
                    _screenShake = 4.0f;
                    addParticles(ex, ey, 22, rgb565BE(255, 210, 90), 85.0f, 2);
                } else {
                    addParticles(ex, ey, 10, rgb565BE(245, 220, 150), 62.0f, 2);
                }

                char buf[12];
                snprintf(buf, sizeof(buf), "+%d", pts);
                addFloatText(ex, ey - 7.0f, buf,
                             (e.kind == EnemyKind::BOSS_WOLF) ? rgb565BE(255, 225, 90) : rgb565BE(255, 240, 195));

                if (_waveKillsRemaining > 0) _waveKillsRemaining--;
            }
        }
    }

    // Deflect Witch magic orbs
    for (int i = 0; i < MAX_ORBS; ++i) {
        Orb& o = _orbs[i];
        if (!o.active || o.reflected) continue;
        float da = fabsf(angleDiff(o.angle, _slashAngle));
        if (da <= 0.78f && o.radius <= 78.0f && o.radius >= 27.0f) {
            o.reflected = true;
            o.speed = -95.0f;
            hitAny = true;
            _score += 15;
            float ox = CANVAS_CX + cosf(o.angle) * o.radius;
            float oy = CANVAS_CY + sinf(o.angle) * o.radius;
            addParticles(ox, oy, 8, rgb565BE(210, 130, 255), 55.0f, 2);
            addFloatText(ox, oy - 5.0f, "PARRY!", rgb565BE(210, 160, 255));
        }
    }

    if (_input) {
        if (killedAny) _input->playSfx(SfxId::KILL);
        else if (hitAny) _input->playSfx(SfxId::HIT);
        else _input->playSfx(SfxId::SLASH);
    }
}

void RedClearingGame::performLanternNova() {
    if (_lanternCharge < 100.0f) return;

    _lanternCharge = 0.0f;
    _grandmaNovaTimer = 0.95f;
    _grandmaAnimTime = 0.0f;
    _dashVisualTimer = 0.65f;
    _novaWaveActive = true;
    _novaWaveRadius = 16.0f;
    _screenShake = 3.5f;

    addParticles(CANVAS_CX, CANVAS_CY, 24, rgb565BE(255, 215, 95), 92.0f, 2);
    addFloatText(CANVAS_CX, CANVAS_CY - 22.0f, "LANTERN NOVA!", rgb565BE(255, 225, 110));

    for (int i = 0; i < MAX_ORBS; ++i) _orbs[i].active = false;
    if (_input) _input->playSfx(SfxId::NOVA);
}

void RedClearingGame::hurtPlayer(float sourceAngle) {
    if (_invulnTimer > 0.0f || _state != State::PLAYING) return;

    _hp--;
    _hurtTimer = 0.35f;
    _grandmaHurtTimer = 0.35f;
    _invulnTimer = 1.15f;
    _combo = 0;
    _screenShake = 4.5f;

    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (_enemies[i].active && !_enemies[i].dying && _enemies[i].radius < 58.0f) {
            _enemies[i].knockVel = 60.0f;
        }
    }

    float hx = CANVAS_CX + cosf(sourceAngle) * 30.0f;
    float hy = CANVAS_CY + sinf(sourceAngle) * 30.0f;
    addParticles(hx, hy, 14, rgb565BE(255, 55, 65), 65.0f, 2);

    if (_hp <= 0) {
        _hp = 0;
        _state = State::DYING;
        _deathTimer = 1.15f;
        _redAnimTime = 0.0f;
        saveBestScore();
        if (_input) _input->playSfx(SfxId::GAME_OVER);
    } else {
        if (_input) _input->playSfx(SfxId::HURT);
    }
}

void RedClearingGame::update(float dt, const InputState& in) {
    if (dt > 0.05f) dt = 0.05f;
    _clock += dt;

    // 1. Rotary encoder wheel drives Red's circular orbit in TITLE and PLAYING
    if (in.encoderDelta != 0 && (_state == State::TITLE || _state == State::PLAYING)) {
        _redTargetAngle = wrapPi(_redTargetAngle + (float)in.encoderDelta * RAD_PER_ENC_STEP);
        if (abs(in.encoderDelta) >= 3 && _state == State::PLAYING) {
            _dashVisualTimer = 0.25f;
        }
    }

    // Silky 60Hz angular interpolation
    float diff = angleDiff(_redTargetAngle, _redAngle);
    float step = diff * fminf(1.0f, dt * 26.0f);
    if (fabsf(diff) < 0.002f) {
        _redAngle = _redTargetAngle;
        _redAngVel = 0.0f;
    } else {
        _redAngle = wrapPi(_redAngle + step);
        _redAngVel = step / dt;
    }

    if (_slashTimer <= 0.0f && fabsf(_redAngVel) > 0.35f) {
        float vx = -sinf(_redAngle) * _redAngVel;
        if (fabsf(vx) > 0.15f) _redFacingLeft = (vx < 0.0f);
    }

    if (_screenShake > 0.0f) {
        _screenShake -= dt * 15.0f;
        if (_screenShake < 0.0f) _screenShake = 0.0f;
    }

    // Update particles
    float drag = powf(0.06f, dt);
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        Particle& p = _particles[i];
        if (!p.active) continue;
        p.life -= dt;
        if (p.life <= 0.0f) { p.active = false; continue; }
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.vx *= drag;
        p.vy *= drag;
    }

    // Update floating combat text
    for (int i = 0; i < MAX_FLOATS; ++i) {
        FloatText& f = _floats[i];
        if (!f.active) continue;
        f.life -= dt;
        if (f.life <= 0.0f) { f.active = false; continue; }
        f.y += f.vy * dt;
    }

    if (_state == State::TITLE) {
        _redAnimTime += dt;
        _grandmaAnimTime += dt;
        if (in.encoderDelta == 0 && fabsf(_redAngVel) < 0.1f) {
            _redTargetAngle = wrapPi(_redTargetAngle + dt * 0.55f);
        }
        if (in.btnJustPressed || in.touchJustPressed) {
            startNewGame();
        }
        return;
    }

    if (_state == State::DYING) {
        _redAnimTime += dt;
        _grandmaAnimTime += dt;
        _deathTimer -= dt;
        if (_deathTimer <= 0.0f) _state = State::GAME_OVER;
        return;
    }

    if (_state == State::GAME_OVER) {
        _grandmaAnimTime += dt;
        if (in.btnJustPressed || in.touchJustPressed) startNewGame();
        return;
    }

    // PLAYING
    _redAnimTime += dt;
    _grandmaAnimTime += dt;

    if (_slashTimer > 0.0f) _slashTimer -= dt;
    if (_slashCooldown > 0.0f) _slashCooldown -= dt;
    if (_dashVisualTimer > 0.0f) _dashVisualTimer -= dt;
    if (_hurtTimer > 0.0f) _hurtTimer -= dt;
    if (_invulnTimer > 0.0f) _invulnTimer -= dt;
    if (_grandmaNovaTimer > 0.0f) _grandmaNovaTimer -= dt;
    if (_grandmaHurtTimer > 0.0f) _grandmaHurtTimer -= dt;
    if (_waveBannerTimer > 0.0f) _waveBannerTimer -= dt;

    if (_comboTimer > 0.0f) {
        _comboTimer -= dt;
        if (_comboTimer <= 0.0f) _combo = 0;
    }

    if (fabsf(_redAngVel) > 2.2f && random(0, 5) == 0) {
        float px = CANVAS_CX + cosf(_redAngle) * RED_ORBIT_R;
        float py = CANVAS_CY + sinf(_redAngle) * RED_ORBIT_R + 9.0f;
        addParticles(px, py, 1, rgb565BE(155, 140, 120), 14.0f, 1);
    }

    if (in.touchJustPressed) {
        // Touch coordinates are in physical 390x390 pixels
        float tdx = (float)(in.touchX - SCREEN_CENTER);
        float tdy = (float)(in.touchY - SCREEN_CENTER);
        float tDist = sqrtf(tdx * tdx + tdy * tdy);
        if (tDist <= 64.0f && _lanternCharge >= 100.0f) {
            performLanternNova();
        } else {
            performSlash();
        }
    }

    if (in.btnJustPressed) {
        _novaTriggeredOnHold = false;
        performSlash();
    }
    if (in.btnDown && !_novaTriggeredOnHold && in.btnHoldMs >= 320 && _lanternCharge >= 100.0f) {
        _novaTriggeredOnHold = true;
        performLanternNova();
    }

    if (_novaWaveActive) {
        float prevR = _novaWaveRadius;
        _novaWaveRadius += dt * 180.0f;
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            Enemy& e = _enemies[i];
            if (!e.active || e.dying) continue;
            if (e.radius >= prevR - 9.0f && e.radius <= _novaWaveRadius + 7.0f) {
                e.hp -= 5.0f;
                e.hitFlash = 0.22f;
                e.knockVel = (e.kind == EnemyKind::BOSS_WOLF) ? 45.0f : 90.0f;
                float ex = CANVAS_CX + cosf(e.angle) * e.radius;
                float ey = CANVAS_CY + sinf(e.angle) * e.radius;
                addParticles(ex, ey, 10, rgb565BE(255, 220, 95), 70.0f, 2);
                if (e.hp <= 0.0f) {
                    e.dying = true;
                    e.animTimer = 0.0f;
                    _score += (e.kind == EnemyKind::BOSS_WOLF) ? 500 : 30;
                    if (_waveKillsRemaining > 0) _waveKillsRemaining--;
                }
            }
        }
        if (_novaWaveRadius >= 98.0f) _novaWaveActive = false;
    }

    int aliveEnemies = 0, activeWarnings = 0;
    for (int i = 0; i < MAX_ENEMIES; ++i) if (_enemies[i].active && !_enemies[i].dying) aliveEnemies++;
    for (int i = 0; i < MAX_WARNINGS; ++i) if (_warnings[i].active) activeWarnings++;

    if (_waveToSpawn > 0 && (aliveEnemies + activeWarnings) < 6) {
        _spawnTimer -= dt;
        if (_spawnTimer <= 0.0f) {
            _waveToSpawn--;
            float interval = fmaxf(0.65f, 1.85f - _wave * 0.12f);
            _spawnTimer = randFloat(interval * 0.75f, interval * 1.15f);

            int roll = (int)random(0, 100);
            EnemyKind k = EnemyKind::WOLF;
            if (_wave == 1) {
                k = (roll < 62) ? EnemyKind::WOLF : EnemyKind::CROW;
            } else if (_wave == 2) {
                if (roll < 36) k = EnemyKind::WOLF;
                else if (roll < 62) k = EnemyKind::CROW;
                else if (roll < 82) k = EnemyKind::MUSHROOM;
                else k = EnemyKind::WISP;
            } else if (_wave == 3) {
                if (roll < 34) k = EnemyKind::WOLF;
                else if (roll < 58) k = EnemyKind::CROW;
                else if (roll < 78) k = EnemyKind::WISP;
                else k = EnemyKind::BOAR;
            } else {
                if (roll < 24) k = EnemyKind::WOLF;
                else if (roll < 42) k = EnemyKind::CROW;
                else if (roll < 56) k = EnemyKind::MUSHROOM;
                else if (roll < 70) k = EnemyKind::WISP;
                else if (roll < 86) k = EnemyKind::BOAR;
                else k = EnemyKind::WITCH;
            }
            queueSpawn(k);
        }
    }

    for (int i = 0; i < MAX_WARNINGS; ++i) {
        WarningPip& w = _warnings[i];
        if (!w.active) continue;
        w.timer -= dt;
        if (w.timer <= 0.0f) {
            w.active = false;
            spawnEnemy(w.kind, w.angle);
        }
    }

    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& e = _enemies[i];
        if (!e.active) continue;
        e.animTimer += dt;
        if (e.hitFlash > 0.0f) e.hitFlash -= dt;

        if (e.dying) {
            if (e.animTimer > 0.55f) e.active = false;
            continue;
        }

        if (e.knockVel > 0.5f) {
            e.radius += e.knockVel * dt;
            e.knockVel *= powf(0.015f, dt);
            if (e.radius > FOREST_SPAWN_R + 2.0f) e.radius = FOREST_SPAWN_R + 2.0f;
            continue;
        }

        if (e.kind == EnemyKind::WITCH) {
            if (e.radius > 72.0f) {
                e.radius -= e.speed * dt;
            } else {
                e.angle = wrapPi(e.angle + e.angSpeed * dt);
                e.shootCooldown -= dt;
                if (e.shootCooldown <= 0.0f) {
                    e.shootCooldown = 2.6f;
                    for (int k = 0; k < MAX_ORBS; ++k) {
                        if (!_orbs[k].active) {
                            _orbs[k].active = true;
                            _orbs[k].angle = e.angle;
                            _orbs[k].radius = e.radius - 5.0f;
                            _orbs[k].speed = 38.0f;
                            _orbs[k].reflected = false;
                            _orbs[k].life = 4.0f;
                            break;
                        }
                    }
                }
            }
        } else if (e.kind == EnemyKind::WISP) {
            e.radius -= e.speed * dt;
            e.wobblePhase += dt * 4.0f;
            e.angle = wrapPi(e.angle + sinf(e.wobblePhase) * 1.15f * dt);
        } else if (e.kind == EnemyKind::CROW) {
            e.radius -= e.speed * dt;
            e.angle = wrapPi(e.angle + e.angSpeed * dt);
        } else if (e.kind == EnemyKind::BOSS_WOLF) {
            e.stateTimer += dt;
            if (e.lunging) {
                e.radius -= e.speed * 2.7f * dt;
                if (e.stateTimer > 0.45f) { e.lunging = false; e.stateTimer = 0.0f; }
            } else if (e.telegraphing) {
                if (e.stateTimer > 0.55f) { e.telegraphing = false; e.lunging = true; e.stateTimer = 0.0f; }
            } else {
                e.radius -= e.speed * dt;
                e.angle = wrapPi(e.angle + sinf(_clock * 1.3f) * 0.28f * dt);
                if (e.stateTimer > 2.2f && e.radius < 78.0f && e.radius > 35.0f) {
                    e.telegraphing = true;
                    e.stateTimer = 0.0f;
                }
            }
        } else {
            e.radius -= e.speed * dt;
        }

        if (e.radius <= GRANDMA_SAFE_R) {
            hurtPlayer(e.angle);
            if (e.kind == EnemyKind::BOSS_WOLF) {
                e.knockVel = 82.0f;
            } else {
                e.active = false;
                if (_waveKillsRemaining > 0) _waveKillsRemaining--;
            }
            continue;
        }

        if (_slashTimer <= 0.0f && fabsf(e.radius - RED_ORBIT_R) < 9.0f &&
            fabsf(angleDiff(e.angle, _redAngle)) < 0.24f) {
            hurtPlayer(e.angle);
            e.knockVel = 60.0f;
        }
    }

    for (int i = 0; i < MAX_ORBS; ++i) {
        Orb& o = _orbs[i];
        if (!o.active) continue;
        o.life -= dt;
        o.radius -= o.speed * dt;
        if (o.life <= 0.0f || o.radius > 96.0f) { o.active = false; continue; }
        if (o.reflected) {
            for (int j = 0; j < MAX_ENEMIES; ++j) {
                Enemy& e = _enemies[j];
                if (!e.active || e.dying) continue;
                if (fabsf(e.radius - o.radius) < 10.0f && fabsf(angleDiff(e.angle, o.angle)) < 0.28f) {
                    e.hp -= 2.0f;
                    e.hitFlash = 0.18f;
                    o.active = false;
                    if (e.hp <= 0.0f) {
                        e.dying = true;
                        e.animTimer = 0.0f;
                        _score += 50;
                        if (_waveKillsRemaining > 0) _waveKillsRemaining--;
                    }
                    if (_input) _input->playSfx(SfxId::KILL);
                    break;
                }
            }
        } else if (o.radius <= GRANDMA_SAFE_R) {
            o.active = false;
            hurtPlayer(o.angle);
        }
    }

    bool anyActiveEnemy = false, anyWarning = false;
    for (int i = 0; i < MAX_ENEMIES; ++i) if (_enemies[i].active) { anyActiveEnemy = true; break; }
    for (int i = 0; i < MAX_WARNINGS; ++i) if (_warnings[i].active) { anyWarning = true; break; }
    if (_waveToSpawn <= 0 && !anyActiveEnemy && !anyWarning) {
        startWave(_wave + 1);
    }
}

void RedClearingGame::render(GfxCanvas& gfx) {
    int shakeX = 0, shakeY = 0;
    if (_screenShake > 0.4f) {
        int mag = (int)(_screenShake + 0.5f);
        shakeX = (int)random(-mag, mag + 1);
        shakeY = (int)random(-mag, mag + 1);
    }

    gfx.restoreBackground(shakeX, shakeY);

    // 1. Dynamic warm golden lantern halo rings in center clearing
    float pulse = 0.5f + 0.5f * sinf(_clock * 4.2f);
    int haloR = (_lanternCharge >= 100.0f) ? (21 + (int)(pulse * 4.0f)) : (18 + (int)(pulse * 2.0f));
    uint16_t haloCol = (_lanternCharge >= 100.0f) ? rgb565BE(255, 225, 95) : rgb565BE(215, 165, 68);
    gfx.drawCircleRing(CANVAS_CX + shakeX, CANVAS_CY + shakeY, haloR,
                       (_lanternCharge >= 100.0f) ? 2 : 1, haloCol);
    if (_state == State::PLAYING && _lanternCharge >= 100.0f) {
        gfx.drawCircleRing(CANVAS_CX + shakeX, CANVAS_CY + shakeY, haloR + 4, 1, rgb565BE(255, 240, 150));
    }

    // 2. Crimson-gold aim arc right outside Red's wheel bearing
    if (_state == State::PLAYING || _state == State::TITLE) {
        gfx.drawArcThick(RED_ORBIT_R + 11.0f, RED_ORBIT_R + 12.5f,
                         _redAngle - 0.52f, _redAngle + 0.52f, rgb565BE(195, 58, 62));
        int tipX = CANVAS_CX + (int)(cosf(_redAngle) * (RED_ORBIT_R + 15.5f));
        int tipY = CANVAS_CY + (int)(sinf(_redAngle) * (RED_ORBIT_R + 15.5f));
        gfx.fillCircle(tipX, tipY, 2, rgb565BE(255, 210, 110));
    }

    // 3. Expanding Lantern Nova shockwave ring
    if (_novaWaveActive) {
        gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, (int)_novaWaveRadius, 4, rgb565BE(255, 220, 95));
        if (_novaWaveRadius > 7.0f) {
            gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, (int)_novaWaveRadius - 5, 2, rgb565BE(235, 65, 65));
        }
    }

    // 4. Red's sweeping Basket Slash VFX arc
    if (_slashTimer > 0.0f) {
        float t = 1.0f - (_slashTimer / 0.30f);
        float rOuter = RED_ORBIT_R + 17.0f + t * 19.0f;
        float rInner = RED_ORBIT_R + 6.0f + t * 9.0f;
        gfx.drawArcBlend50(rInner, rOuter, _slashAngle - 0.72f, _slashAngle + 0.72f, rgb565BE(235, 55, 55));
        gfx.drawArcThick(rOuter - 2.0f, rOuter, _slashAngle - 0.68f, _slashAngle + 0.68f, rgb565BE(255, 232, 155));
    }

    // 5. Depth-sorted characters (1:1 in 195x195 => crisp 2x physical pixels on 390x390!)
    struct DrawEnt {
        SpriteId sprite;
        uint8_t frame;
        int x, y;
        int shadowRx;
        bool flipX;
        bool whiteFlash;
        bool redTint;
        bool isBoss;
        float bossHpFrac;
    };
    DrawEnt ents[MAX_ENEMIES + 2];
    int entCount = 0;

    // Grandmother
    {
        AnimId ga = ANIM_IDLE;
        if (_grandmaHurtTimer > 0.0f) ga = ANIM_HIT;
        else if (_grandmaNovaTimer > 0.0f || _lanternCharge >= 100.0f) ga = ANIM_SPECIAL;
        DrawEnt& d = ents[entCount++];
        d.sprite = SPR_GRANDMA;
        d.frame = evalAnimFrame(SPR_GRANDMA, ga, _grandmaAnimTime, true);
        d.x = CANVAS_CX + shakeX;
        d.y = CANVAS_CY - 2 + shakeY;
        d.shadowRx = 9;
        d.flipX = (cosf(_redAngle) < 0.0f);
        d.whiteFlash = (_grandmaHurtTimer > 0.22f);
        d.redTint = false;
        d.isBoss = false;
        d.bossHpFrac = 0.0f;
    }

    // Little Red Riding Hood
    bool blinkSkip = (_invulnTimer > 0.0f && ((int)(_invulnTimer * 18.0f) & 1) == 0 && _state == State::PLAYING);
    if (!blinkSkip) {
        AnimId ra = ANIM_IDLE;
        bool loop = true;
        if (_state == State::DYING || _state == State::GAME_OVER) { ra = ANIM_DEATH; loop = false; }
        else if (_hurtTimer > 0.0f) { ra = ANIM_HIT; loop = false; }
        else if (_slashTimer > 0.0f) { ra = ANIM_ATTACK; loop = false; }
        else if (_dashVisualTimer > 0.0f) { ra = ANIM_SPECIAL; loop = true; }
        else if (fabsf(_redAngVel) > 0.25f) { ra = ANIM_RUN; loop = true; }

        DrawEnt& d = ents[entCount++];
        d.sprite = SPR_RED;
        d.frame = evalAnimFrame(SPR_RED, ra, _redAnimTime, loop);
        d.x = CANVAS_CX + (int)(cosf(_redAngle) * RED_ORBIT_R) + shakeX;
        d.y = CANVAS_CY + (int)(sinf(_redAngle) * RED_ORBIT_R) - 2 + shakeY;
        d.shadowRx = 9;
        d.flipX = _redFacingLeft;
        d.whiteFlash = (_hurtTimer > 0.25f);
        d.redTint = false;
        d.isBoss = false;
        d.bossHpFrac = 0.0f;
    }

    // Enemies
    float activeBossHpFrac = -1.0f;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        const Enemy& e = _enemies[i];
        if (!e.active) continue;
        AnimId ea = ANIM_RUN;
        bool loop = true;
        if (e.dying) { ea = ANIM_DEATH; loop = false; }
        else if (e.hitFlash > 0.0f) { ea = ANIM_HIT; loop = false; }
        else if (e.lunging) { ea = ANIM_SPECIAL; loop = true; }
        else if (e.telegraphing) { ea = ANIM_ATTACK; loop = true; }
        else if (e.kind == EnemyKind::WITCH && e.radius <= 73.0f) { ea = ANIM_SPECIAL; loop = true; }

        DrawEnt& d = ents[entCount++];
        d.sprite = e.sprite;
        d.frame = evalAnimFrame(e.sprite, ea, e.animTimer, loop);
        d.x = CANVAS_CX + (int)(cosf(e.angle) * e.radius) + shakeX;
        d.y = CANVAS_CY + (int)(sinf(e.angle) * e.radius) - 2 + shakeY;
        d.shadowRx = (e.kind == EnemyKind::BOSS_WOLF) ? 15 : 8;
        d.flipX = (cosf(e.angle) > 0.0f);
        d.whiteFlash = (e.hitFlash > 0.07f);
        d.redTint = e.telegraphing;
        d.isBoss = (e.kind == EnemyKind::BOSS_WOLF);
        d.bossHpFrac = e.hp / e.maxHp;
        if (d.isBoss && !e.dying) activeBossHpFrac = d.bossHpFrac;
    }

    for (int i = 1; i < entCount; ++i) {
        DrawEnt key = ents[i];
        int j = i - 1;
        while (j >= 0 && ents[j].y > key.y) { ents[j + 1] = ents[j]; j--; }
        ents[j + 1] = key;
    }

    for (int i = 0; i < entCount; ++i) {
        const DrawEnt& d = ents[i];
        int footOff = (d.isBoss ? 19 : 12);
        gfx.fillEllipseShadow(d.x, d.y + footOff, d.shadowRx, d.shadowRx / 3 + 1);
        gfx.drawSprite(d.sprite, d.frame, d.x, d.y, 1, d.flipX, d.whiteFlash, d.redTint);
    }

    // 6. Witch Magic Orbs
    for (int i = 0; i < MAX_ORBS; ++i) {
        const Orb& o = _orbs[i];
        if (!o.active) continue;
        int ox = CANVAS_CX + (int)(cosf(o.angle) * o.radius) + shakeX;
        int oy = CANVAS_CY + (int)(sinf(o.angle) * o.radius) + shakeY;
        uint16_t outerC = o.reflected ? rgb565BE(255, 215, 95) : rgb565BE(185, 65, 245);
        uint16_t coreC  = o.reflected ? rgb565BE(255, 255, 220) : rgb565BE(245, 195, 255);
        gfx.fillCircle(ox, oy, 3, outerC);
        gfx.fillCircle(ox, oy, 1, coreC);
    }

    // 7. Particles
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        const Particle& p = _particles[i];
        if (!p.active) continue;
        if (p.size <= 1) gfx.putPixel((int)p.x, (int)p.y, p.colBE);
        else gfx.fillRect((int)p.x, (int)p.y, p.size, p.size, p.colBE);
    }

    // 8. 360° Rim Threat Pips
    for (int i = 0; i < MAX_WARNINGS; ++i) {
        const WarningPip& w = _warnings[i];
        if (!w.active) continue;
        bool flash = ((int)(w.timer * 14.0f) & 1) == 0;
        uint16_t pipCol = w.isBoss ? (flash ? rgb565BE(255, 60, 60) : rgb565BE(255, 210, 70))
                                   : (w.kind == EnemyKind::WISP ? rgb565BE(95, 235, 235)
                                   : (w.kind == EnemyKind::WITCH ? rgb565BE(195, 95, 250)
                                   : rgb565BE(255, 130, 50)));
        float span = w.isBoss ? 0.22f : 0.11f;
        gfx.drawArcThick(90.5f, 94.5f, w.angle - span, w.angle + span, pipCol);
    }

    // 9. Floating score/event text
    for (int i = 0; i < MAX_FLOATS; ++i) {
        const FloatText& f = _floats[i];
        if (!f.active) continue;
        gfx.drawTextCentered((int)f.x, (int)f.y, f.text, f.colBE, 1, true);
    }

    // 10. CIRCULAR RIM HUD
    if (_state == State::PLAYING || _state == State::DYING) {
        if (activeBossHpFrac >= 0.0f) {
            float aStart = -PI_F * 0.72f;
            float aEnd   = -PI_F * 0.28f;
            gfx.drawArcThick(89.5f, 93.5f, aStart, aEnd, rgb565BE(55, 20, 24));
            gfx.drawArcThick(90.0f, 93.0f, aStart, aStart + (aEnd - aStart) * activeBossHpFrac,
                             rgb565BE(240, 48, 56));
        }

        char hudBuf[32];
        snprintf(hudBuf, sizeof(hudBuf), "W%d  %d", _wave, _score);
        gfx.drawTextCentered(CANVAS_CX, 11, hudBuf, rgb565BE(255, 242, 210), 1, true);

        if (_combo >= 3) {
            snprintf(hudBuf, sizeof(hudBuf), "X%d COMBO!", (_combo >= 6) ? 3 : 2);
            gfx.drawTextCentered(CANVAS_CX, 21, hudBuf, rgb565BE(255, 205, 85), 1, true);
        }

        // Bottom-left curved HP arc
        for (int h = 0; h < MAX_HP; ++h) {
            float segStart = PI_F * 0.58f + h * 0.16f;
            float segEnd   = segStart + 0.125f;
            uint16_t c = (h < _hp) ? rgb565BE(235, 48, 62) : rgb565BE(52, 24, 28);
            gfx.drawArcThick(88.0f, 92.5f, segStart, segEnd, c);
        }

        // Bottom-right curved Lantern Charge arc
        float nStart = PI_F * 0.08f;
        float nEnd   = PI_F * 0.42f;
        gfx.drawArcThick(88.0f, 92.5f, nStart, nEnd, rgb565BE(44, 38, 22));
        float fillFrac = _lanternCharge / 100.0f;
        if (fillFrac > 0.01f) {
            uint16_t nc = (_lanternCharge >= 100.0f)
                ? (((int)(_clock * 10.0f) & 1) ? rgb565BE(255, 245, 160) : rgb565BE(255, 195, 50))
                : rgb565BE(245, 185, 55);
            gfx.drawArcThick(88.5f, 92.0f, nEnd - (nEnd - nStart) * fillFrac, nEnd, nc);
        }

        if (_lanternCharge >= 100.0f) {
            gfx.drawTextCentered(CANVAS_CX, 172, "TAP CENTER: NOVA!", rgb565BE(255, 225, 95), 1, true);
        } else {
            for (int h = 0; h < MAX_HP; ++h) {
                int hx = CANVAS_CX + (h - 2) * 9;
                uint16_t hc = (h < _hp) ? rgb565BE(235, 48, 62) : rgb565BE(58, 30, 34);
                gfx.drawHeart(hx, 177, hc);
            }
        }

        if (_waveBannerTimer > 0.0f) {
            if ((_wave % 3) == 0) {
                gfx.drawTextCentered(CANVAS_CX, 63, "ALPHA WOLF!", rgb565BE(255, 78, 72), 2, true);
            } else {
                snprintf(hudBuf, sizeof(hudBuf), "WAVE %d", _wave);
                gfx.drawTextCentered(CANVAS_CX, 63, hudBuf, rgb565BE(255, 232, 165), 2, true);
            }
        }
    }

    // 11. TITLE OVERLAY
    if (_state == State::TITLE) {
        gfx.drawTextCentered(CANVAS_CX, 22, "RED'S", rgb565BE(240, 52, 60), 2, true);
        gfx.drawTextCentered(CANVAS_CX, 40, "CLEARING", rgb565BE(255, 224, 130), 2, true);

        gfx.drawTextCentered(CANVAS_CX, 143, "SPIN WHEEL: RUN", rgb565BE(215, 235, 215), 1, true);
        gfx.drawTextCentered(CANVAS_CX, 153, "TAP/CLICK: SLASH", rgb565BE(215, 235, 215), 1, true);

        if (((int)(_clock * 3.0f) & 1) == 0) {
            gfx.drawTextCentered(CANVAS_CX, 167, "TAP TO PLAY", rgb565BE(255, 215, 85), 1, true);
        }
        if (_bestScore > 0) {
            char bbuf[24];
            snprintf(bbuf, sizeof(bbuf), "BEST %d", _bestScore);
            gfx.drawTextCentered(CANVAS_CX, 179, bbuf, rgb565BE(175, 195, 175), 1, true);
        }
    }

    // 12. GAME OVER OVERLAY
    if (_state == State::GAME_OVER) {
        gfx.fillCircle(CANVAS_CX, CANVAS_CY, 66, rgb565BE(14, 10, 18));
        gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, 66, 2, rgb565BE(215, 55, 62));
        gfx.drawCircleRing(CANVAS_CX, CANVAS_CY, 62, 1, rgb565BE(245, 195, 85));

        gfx.drawTextCentered(CANVAS_CX, 54, "FALLEN!", rgb565BE(245, 68, 72), 2, true);

        char buf[32];
        snprintf(buf, sizeof(buf), "SCORE %d", _score);
        gfx.drawTextCentered(CANVAS_CX, 79, buf, rgb565BE(255, 240, 200), 1, true);

        snprintf(buf, sizeof(buf), "WAVE %d", _wave);
        gfx.drawTextCentered(CANVAS_CX, 92, buf, rgb565BE(210, 225, 210), 1, true);

        snprintf(buf, sizeof(buf), "BEST %d", _bestScore);
        gfx.drawTextCentered(CANVAS_CX, 107, buf, rgb565BE(255, 205, 85), 1, true);

        if (((int)(_clock * 3.0f) & 1) == 0) {
            gfx.drawTextCentered(CANVAS_CX, 128, "TAP / CLICK RETRY", rgb565BE(255, 245, 215), 1, true);
        }
    }
}
