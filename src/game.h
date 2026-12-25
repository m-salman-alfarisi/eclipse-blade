#pragma once
#include <vector>
#include <string>
#include <array>
#include <cstdint>
#include "math_util.h"
#include "renderer.h"
#include "audio.h"

constexpr float ARENA_RADIUS = 880.0f;

struct InputState {
    Vec2 moveDir = {0, 0};
    Vec2 mouseScreen = {640, 360};
    Vec2 mouseWorld = {0, 0};
    Vec2 aimDir = {1, 0};
    bool usingGamepad = false;

    bool lightDown = false, lightPressed = false;
    bool heavyDown = false, heavyPressed = false, heavyReleased = false;
    bool dashPressed = false;
    bool parryPressed = false;
    bool overdrivePressed = false;
    bool pausePressed = false;
    bool mutePressed = false;
    bool confirmPressed = false;
    bool key1Pressed = false, key2Pressed = false, key3Pressed = false;
    bool mouseLeftClicked = false;
};

enum class GameScreen {
    Title,
    HowToPlay,
    Playing,
    BoonSelect,
    Paused,
    GameOver
};

enum class PlayerAction {
    Idle,
    LightSlash,
    HeavyCharge,
    HeavySlash,
    JudgmentDash,
    Dash,
    Parry,
    Hurt
};

enum class BufferedAction {
    None,
    Light,
    Heavy,
    Dash,
    Parry,
    Overdrive
};

enum class BoonType : int {
    Thunderstep = 0,     // Dash chains lightning to nearby enemies
    VampiricEdge,        // Crits & finishers heal HP
    CrimsonWave,         // Every 3rd light hit fires a crescent wave
    IronRiposte,         // Parry triggers explosive shockwave & 2x riposte
    PhantomEcho,         // Heavy attacks spawn a delayed shadow echo slash
    RelentlessTempo,     // +20% attack speed & +14% move speed
    ExecutionersMark,    // +45% crit dmg & execute enemies < 20% HP
    AegisPulse,          // Absorbing Soul Barrier recharges every 12s
    SoulSiphon,          // +45% Wrath gain & +3s Overdrive duration
    Count
};

struct BoonInfo {
    BoonType type;
    const char* name;
    const char* tag;
    const char* desc1;
    const char* desc2;
    Color accent;
};

enum class EnemyType {
    Stalker,
    Halberdier,
    Weaver,
    Juggernaut,
    Assassin,
    Boss
};

enum class EnemyState {
    Spawn,
    Chase,
    Windup,
    Attack,
    Recover,
    Staggered
};

struct BladeTrailNode {
    Vec2 hilt;
    Vec2 tip;
    float age = 0.0f;
    float maxAge = 0.16f;
    Color col;
};

struct Afterimage {
    Vec2 pos;
    float facing = 0.0f;
    float bladeAngle = 0.0f;
    float age = 0.0f;
    float maxAge = 0.25f;
    Color col;
};

struct Player {
    Vec2 pos = {0, 0};
    Vec2 vel = {0, 0};
    float facing = 0.0f;
    float radius = 22.0f;

    float hp = 120.0f;
    float maxHp = 120.0f;
    float delayedHp = 120.0f;
    bool hasBarrier = false;
    float barrierTimer = 0.0f;

    float stamina = 3.0f;
    float maxStamina = 3.0f;
    float wrath = 0.0f;
    float maxWrath = 100.0f;
    float overdriveTimer = 0.0f;

    PlayerAction action = PlayerAction::Idle;
    float actionTimer = 0.0f;
    float actionDuration = 0.0f;
    bool attackHitTriggered = false;
    int comboStep = 0;         // 0..3
    float comboResetTimer = 0.0f;
    int lightHitCounter = 0;

    float chargeTime = 0.0f;
    float dashCooldown = 0.0f;
    float parryCooldown = 0.0f;
    float iFrameTimer = 0.0f;
    float perfectDodgeEmpower = 0.0f; // guaranteed crit window after Shadow Step!
    float hitFlash = 0.0f;

    Vec2 dashDir = {1, 0};
    Vec2 judgmentStart = {0, 0};
    Vec2 judgmentEnd = {0, 0};

    // Input buffer
    BufferedAction buffered = BufferedAction::None;
    float bufferTimer = 0.0f;

    // Procedural animation state
    float walkPhase = 0.0f;
    float bladeAngle = 0.0f;
    float bladeSweepStart = 0.0f;
    float bladeSweepEnd = 0.0f;
    float squash = 1.0f;

    // Flowing scarf physics chain
    std::array<Vec2, 10> scarf{};
    std::vector<BladeTrailNode> bladeTrail;

    // Boons (stack count per BoonType)
    std::array<int, (int)BoonType::Count> boons{};

    int boonLevel(BoonType b) const { return boons[(int)b]; }
    bool isOverdrive() const { return overdriveTimer > 0.0f; }
};

struct Enemy {
    int id = 0;
    EnemyType type = EnemyType::Stalker;
    EnemyState state = EnemyState::Spawn;

    Vec2 pos = {0, 0};
    Vec2 vel = {0, 0};
    Vec2 targetPos = {0, 0};
    float facing = 0.0f;
    float radius = 22.0f;

    float hp = 60.0f;
    float maxHp = 60.0f;
    float delayedHp = 60.0f;
    float speed = 150.0f;
    float damage = 14.0f;
    bool shielded = false;

    float stateTimer = 0.0f;
    float stateDur = 0.5f;
    float attackCooldown = 0.5f;
    bool didAttackHit = false;
    bool telegraphSoundPlayed = false;
    int attackVariant = 0; // Boss/Elite pattern selector
    int bossPhase = 1;
    int bossComboCount = 0;

    float hitFlash = 0.0f;
    float squash = 1.0f;
    float walkPhase = 0.0f;
    float bladeAngle = 0.0f;
    bool alive = true;
};

struct Projectile {
    Vec2 pos;
    Vec2 vel;
    float radius = 14.0f;
    float damage = 18.0f;
    float life = 2.0f;
    float maxLife = 2.0f;
    bool fromPlayer = false;
    bool deflected = false;
    bool isCrescent = false;
    bool piercing = false;
    float angle = 0.0f;
    Color col;
    std::vector<int> hitIds;
};

struct DelayedSlash {
    Vec2 a, b;
    float delay = 0.22f;
    float life = 0.24f;
    float damage = 35.0f;
    bool triggered = false;
    bool fromPlayer = true;
    Color col;
};

struct LightningArc {
    std::vector<Vec2> pts;
    float age = 0.0f;
    float maxAge = 0.22f;
    Color col;
};

struct HazardZone {
    Vec2 pos;
    float radius = 85.0f;
    float timer = 0.0f;
    float triggerTime = 0.9f;
    float damage = 24.0f;
    bool triggered = false;
    float linger = 0.25f;
};

struct Prop {
    Vec2 pos;
    float radius = 20.0f;
    bool isBrazier = false; // braziers are indestructible light sources; urns are breakable
    bool alive = true;
    float hitFlash = 0.0f;
    float flickerSeed = 0.0f;
};

struct PickupOrb {
    Vec2 pos;
    Vec2 vel;
    bool isHealth = false; // false = wrath/soul orb
    float age = 0.0f;
    float life = 12.0f;
};

struct Particle {
    Vec2 pos;
    Vec2 vel;
    float size = 4.0f;
    float endSize = 0.0f;
    float age = 0.0f;
    float maxAge = 0.4f;
    float drag = 4.0f;
    Color col;
    bool additive = true;
    bool streak = false; // velocity-stretched spark!
    bool ring = false;
};

struct Decal {
    Vec2 pos;
    float radius = 20.0f;
    float angle = 0.0f;
    float age = 0.0f;
    float maxAge = 24.0f;
    Color col;
    int kind = 0; // 0=splatter, 1=scorch crater, 2=slash gouge
};

struct FloatingText {
    Vec2 pos;
    Vec2 vel;
    std::string text;
    Color col;
    float scale = 0.55f;
    float age = 0.0f;
    float maxAge = 0.85f;
};

struct AmbientEmber {
    Vec2 pos;
    Vec2 vel;
    float size;
    float phase;
    Color col;
};

class Game {
public:
    GameScreen screen = GameScreen::Title;
    Player player;
    std::vector<Enemy> enemies;
    std::vector<Projectile> projectiles;
    std::vector<DelayedSlash> delayedSlashes;
    std::vector<LightningArc> lightnings;
    std::vector<HazardZone> hazards;
    std::vector<Prop> props;
    std::vector<PickupOrb> orbs;
    std::vector<Particle> particles;
    std::vector<Afterimage> afterimages;
    std::vector<Decal> decals;
    std::vector<FloatingText> floatTexts;
    std::vector<AmbientEmber> embers;

    RNG rng;
    AudioEngine* audio = nullptr;
    Renderer* renderer = nullptr;

    // Combat / Feel Juice
    float timeSec = 0.0f;
    float hitstopTimer = 0.0f;
    float slowMoTimer = 0.0f;
    float slowMoScale = 1.0f;
    float cameraTrauma = 0.0f;
    Vec2 camVel = {0, 0};
    float targetZoom = 1.0f;
    float rumbleStrength = 0.0f;
    float rumbleTimer = 0.0f;

    // Wave & Score & Style Rank
    int wave = 1;
    int enemiesToSpawn = 0;
    float spawnTimer = 0.0f;
    float waveBannerTimer = 0.0f;
    std::string waveBannerTitle;
    std::string waveBannerSub;
    bool bossActive = false;
    int bossId = -1;

    int score = 0;
    int highScore = 0;
    int comboCount = 0;
    int maxCombo = 0;
    float comboTimer = 0.0f;
    float stylePoints = 0.0f; // 0..700 -> D, C, B, A, S, SS, SSS
    int styleRank = 0;        // 0..6
    float stylePopScale = 1.0f;
    int lastActionCategory = -1;

    int totalKills = 0;
    int totalParries = 0;
    int totalPerfectDodges = 0;
    float runDuration = 0.0f;
    int nextEnemyId = 1;

    // Boon draft state
    BoonType offeredBoons[3] = {BoonType::Thunderstep, BoonType::VampiricEdge, BoonType::CrimsonWave};
    int hoveredCard = -1;
    int hoveredMenuBtn = -1;
    bool requestQuit = false;

    void init(Renderer* r, AudioEngine* a);
    void startNewRun();
    void update(float rawDt, const InputState& in);
    void render(const InputState& in);

    static const BoonInfo& getBoonInfo(BoonType t);
    void loadHighScore();
    void saveHighScore();

private:
    void setupArenaProps();
    void startWave(int w);
    void spawnWaveEnemy();
    void spawnEnemy(EnemyType type, Vec2 pos);
    void offerBoonDraft();
    void pickBoon(int idx);

    void updatePlayer(float dt, const InputState& in);
    void triggerBufferedOrNewAction(const InputState& in);
    void performLightSlash(int step);
    void performHeavySlash(bool isJudgment, float chargeRatio);
    void performDash(Vec2 dir);
    void performParry();
    void performOverdrive();

    void executeMeleeArcHit(Vec2 origin, float angle, float halfArc, float range,
                            float baseDmg, float knockback, bool guardBreak, bool heavy, bool isFinisher);
    void damageEnemy(Enemy& e, float dmg, Vec2 knockDir, float knockForce, bool crit, bool guardBreak, bool fromPlayerMelee);
    void killEnemy(Enemy& e, Vec2 hitDir);
    void damagePlayer(float dmg, Vec2 hitDir, Enemy* attacker);
    bool checkPlayerParryOrDodge(Vec2 threatPos, float dmg, Enemy* attacker, Projectile* proj);

    void updateEnemies(float dt);
    void updateBossAI(Enemy& e, float dt, Vec2 toP, float d);
    void updateProjectiles(float dt);
    void updateDelayedSlashes(float dt);
    void updateHazards(float dt);
    void updateOrbs(float dt);
    void updateParticlesAndFX(float dt);

    void addStyle(float pts, int category);
    void addShake(float trauma);
    void addHitstop(float sec);
    void triggerRumble(float strength, float dur);
    void spawnSparks(Vec2 pos, Vec2 dir, int count, Color col, float speedMin = 160, float speedMax = 520);
    void spawnBlood(Vec2 pos, Vec2 dir, int count, Color col);
    void spawnRingFX(Vec2 pos, float startR, float endR, float dur, Color col);
    void spawnLightning(Vec2 from, Vec2 to, Color col);
    void spawnFloatText(Vec2 pos, const std::string& txt, Color col, float scale = 0.55f);

    // Rendering helpers
    void renderWorld(const InputState& in);
    void renderProps();
    void renderDecals();
    void renderPlayer();
    void renderEnemy(const Enemy& e);
    void renderProjectiles();
    void renderHUD(const InputState& in);
    void renderTitleScreen(const InputState& in);
    void renderHowToPlay(const InputState& in);
    void renderBoonScreen(const InputState& in);
    void renderPauseScreen(const InputState& in);
    void renderGameOverScreen(const InputState& in);
    void renderCrosshair(const InputState& in);
    bool drawUIButton(float x, float y, float w, float h, const char* label, const InputState& in, int btnIdx, Color accent);
};
