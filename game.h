#pragma once
#include <stdint.h>
#include "gfx_canvas.h"
#include "input_hw.h"

class RedClearingGame {
public:
    void begin(InputHardware* input);
    void update(float dt, const InputState& in);
    void render(GfxCanvas& gfx);

private:
    enum class State : uint8_t {
        TITLE = 0,
        PLAYING,
        DYING,
        GAME_OVER
    };

    enum class EnemyKind : uint8_t {
        WOLF = 0,
        CROW,
        WISP,
        MUSHROOM,
        BOAR,
        WITCH,
        BOSS_WOLF
    };

    struct Enemy {
        bool active;
        EnemyKind kind;
        SpriteId sprite;
        float angle;
        float radius;
        float speed;
        float angSpeed;
        float wobblePhase;
        float hp;
        float maxHp;
        float knockVel;
        float stateTimer;
        float animTimer;
        float hitFlash;
        float shootCooldown;
        bool dying;
        bool telegraphing;
        bool lunging;
    };

    struct Orb {
        bool active;
        float angle;
        float radius;
        float speed;
        bool reflected;
        float life;
    };

    struct Particle {
        bool active;
        float x, y;
        float vx, vy;
        float life, maxLife;
        uint16_t colBE;
        uint8_t size;
    };

    struct WarningPip {
        bool active;
        EnemyKind kind;
        float angle;
        float timer;
        bool isBoss;
    };

    struct FloatText {
        bool active;
        float x, y;
        float vy;
        float life;
        uint16_t colBE;
        char text[12];
    };

    void startNewGame();
    void startWave(int wave);
    void spawnEnemy(EnemyKind kind, float angle);
    void queueSpawn(EnemyKind kind);
    void performSlash();
    void performLanternNova();
    void hurtPlayer(float sourceAngle);
    void addParticles(float x, float y, int count, uint16_t colBE, float speed = 95.0f, uint8_t sz = 3);
    void addFloatText(float x, float y, const char* txt, uint16_t colBE);
    void saveBestScore();

    InputHardware* _input = nullptr;
    State _state = State::TITLE;

    // Player (Little Red Riding Hood)
    float _redAngle = -1.570796f;       // visual angle (radians)
    float _redTargetAngle = -1.570796f; // encoder-driven target angle
    float _redAngVel = 0.0f;
    bool  _redFacingLeft = false;
    float _redAnimTime = 0.0f;
    float _slashTimer = 0.0f;           // >0 while swinging basket
    float _slashCooldown = 0.0f;
    float _slashAngle = 0.0f;
    float _dashVisualTimer = 0.0f;
    float _hurtTimer = 0.0f;
    float _invulnTimer = 0.0f;
    float _deathTimer = 0.0f;
    bool  _novaTriggeredOnHold = false;

    // Grandmother in center sanctuary
    float _grandmaAnimTime = 0.0f;
    float _grandmaNovaTimer = 0.0f;
    float _grandmaHurtTimer = 0.0f;

    // Lantern Nova expanding shockwave
    float _novaWaveRadius = 0.0f;
    bool  _novaWaveActive = false;

    // Game progress
    int _hp = 5;
    static constexpr int MAX_HP = 5;
    float _lanternCharge = 0.0f; // 0..100
    int _score = 0;
    int _bestScore = 0;
    int _wave = 1;
    int _combo = 0;
    float _comboTimer = 0.0f;
    int _waveKillsRemaining = 0;
    int _waveToSpawn = 0;
    float _spawnTimer = 0.0f;
    float _waveBannerTimer = 0.0f;
    float _screenShake = 0.0f;
    float _clock = 0.0f;
    bool  _bossSpawnedThisWave = false;

    static constexpr int MAX_ENEMIES = 16;
    static constexpr int MAX_ORBS = 10;
    static constexpr int MAX_PARTICLES = 64;
    static constexpr int MAX_WARNINGS = 6;
    static constexpr int MAX_FLOATS = 8;

    Enemy _enemies[MAX_ENEMIES];
    Orb _orbs[MAX_ORBS];
    Particle _particles[MAX_PARTICLES];
    WarningPip _warnings[MAX_WARNINGS];
    FloatText _floats[MAX_FLOATS];
};
