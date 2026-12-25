#include "game.h"
#include <fstream>
#include <cmath>
#include <cstdio>
#include <algorithm>

static const BoonInfo BOON_TABLE[(int)BoonType::Count] = {
    {BoonType::Thunderstep,      "THUNDERSTEP",       "MOBILITY", "Dash strikes nearby foes with",     "chain lightning bolts (+32 DMG).",    {0.35f, 0.85f, 1.45f, 1.0f}},
    {BoonType::VampiricEdge,     "VAMPIRIC EDGE",     "SUSTAIN",  "Critical hits & combo finishers",   "restore +7 HP per stack.",            {1.35f, 0.22f, 0.35f, 1.0f}},
    {BoonType::CrimsonWave,      "CRIMSON WAVE",      "OFFENSE",  "Every 3rd light slash unleashes",   "a piercing crescent blade wave.",     {1.45f, 0.32f, 0.22f, 1.0f}},
    {BoonType::IronRiposte,      "IRON RIPOSTE",      "PARRY",    "Parries blast a shockwave & grant", "2.5x explosive counter damage.",      {1.45f, 1.15f, 0.30f, 1.0f}},
    {BoonType::PhantomEcho,      "PHANTOM ECHO",      "SHADOW",   "Heavy attacks leave a shadow echo", "that slices again 0.22s later.",      {0.92f, 0.38f, 1.45f, 1.0f}},
    {BoonType::RelentlessTempo,  "RELENTLESS TEMPO",  "HASTE",    "+20% Attack Speed and +14% Move",   "Speed. Faster combo flow.",           {0.30f, 1.35f, 0.85f, 1.0f}},
    {BoonType::ExecutionersMark, "EXECUTIONER MARK",  "CRIT",     "+45% Critical Damage. Enemies",     "below 22% HP shatter instantly.",     {1.45f, 0.55f, 0.18f, 1.0f}},
    {BoonType::AegisPulse,       "AEGIS PULSE",       "DEFENSE",  "Gain an absorbing Soul Barrier",    "every 12s (faster per stack).",       {0.42f, 0.92f, 1.38f, 1.0f}},
    {BoonType::SoulSiphon,       "SOUL SIPHON",       "WRATH",    "+45% Wrath gain on hits and +3s",   "Eclipse Overdrive duration.",         {1.38f, 0.25f, 0.82f, 1.0f}}
};

const BoonInfo& Game::getBoonInfo(BoonType t) {
    int idx = clampf((float)(int)t, 0.0f, (float)((int)BoonType::Count - 1));
    return BOON_TABLE[idx];
}

void Game::loadHighScore() {
    std::ifstream f("eclipse_save.dat", std::ios::binary);
    if (f) {
        int hs = 0;
        f.read((char*)&hs, sizeof(hs));
        if (hs > 0 && hs < 99999999) highScore = hs;
    }
}

void Game::saveHighScore() {
    if (score > highScore) {
        highScore = score;
        std::ofstream f("eclipse_save.dat", std::ios::binary);
        if (f) f.write((const char*)&highScore, sizeof(highScore));
    }
}

void Game::init(Renderer* r, AudioEngine* a) {
    renderer = r;
    audio = a;
    rng.seed((uint32_t)GetTickCount());
    loadHighScore();

    // Seed ambient floating temple embers
    embers.clear();
    for (int i = 0; i < 65; ++i) {
        AmbientEmber e;
        e.pos = rng.inDisk(ARENA_RADIUS * 1.1f);
        e.vel = {rng.range(-18.0f, 18.0f), rng.range(10.0f, 38.0f)};
        e.size = rng.range(2.0f, 5.2f);
        e.phase = rng.range(0.0f, TWO_PI);
        e.col = (rng.next01() < 0.6f) ? Color(1.4f, 0.45f, 0.16f, 0.85f) : Color(0.35f, 0.85f, 1.35f, 0.65f);
        embers.push_back(e);
    }

    setupArenaProps();
    player = Player{};
    for (auto& s : player.scarf) s = player.pos;
    screen = GameScreen::Title;
}

void Game::setupArenaProps() {
    props.clear();
    // 4 Corner Sacred Fire Braziers
    for (int i = 0; i < 4; ++i) {
        float ang = PI * 0.25f + i * HALF_PI;
        Prop b;
        b.pos = fromAngle(ang) * 515.0f;
        b.radius = 28.0f;
        b.isBrazier = true;
        b.alive = true;
        b.flickerSeed = rng.range(0.0f, 100.0f);
        props.push_back(b);
    }
    // 6 Breakable Ancient Soul Urns
    for (int i = 0; i < 6; ++i) {
        float ang = (float)i * (TWO_PI / 6.0f) + 0.25f;
        Prop u;
        u.pos = fromAngle(ang) * rng.range(310.0f, 680.0f);
        u.radius = 18.0f;
        u.isBrazier = false;
        u.alive = true;
        props.push_back(u);
    }
}

void Game::startNewRun() {
    player = Player{};
    player.pos = {0, 0};
    for (auto& s : player.scarf) s = player.pos;

    enemies.clear();
    projectiles.clear();
    delayedSlashes.clear();
    lightnings.clear();
    hazards.clear();
    orbs.clear();
    particles.clear();
    afterimages.clear();
    decals.clear();
    floatTexts.clear();

    wave = 1;
    score = 0;
    comboCount = 0;
    maxCombo = 0;
    comboTimer = 0.0f;
    stylePoints = 0.0f;
    styleRank = 0;
    totalKills = 0;
    totalParries = 0;
    totalPerfectDodges = 0;
    runDuration = 0.0f;
    hitstopTimer = 0.0f;
    slowMoTimer = 0.0f;
    slowMoScale = 1.0f;
    cameraTrauma = 0.0f;
    bossActive = false;
    bossId = -1;

    renderer->camPos = {0, 0};
    renderer->camZoom = 1.0f;
    renderer->shockwaves.clear();

    setupArenaProps();
    startWave(1);
    screen = GameScreen::Playing;
    audio->play(SFX_OVERDRIVE, 0.65f, 1.15f);
}

void Game::startWave(int w) {
    wave = w;
    bossActive = false;
    bossId = -1;
    hazards.clear();

    // Respawn some breakable urns each wave
    int aliveUrns = 0;
    for (auto& p : props) if (!p.isBrazier && p.alive) aliveUrns++;
    for (auto& p : props) {
        if (!p.isBrazier && !p.alive && aliveUrns < 4) {
            p.alive = true;
            p.pos = rng.inDisk(660.0f);
            if (len(p.pos - player.pos) < 150.0f) p.pos = -p.pos;
            aliveUrns++;
        }
    }

    if (w % 5 == 0) {
        // EPIC BOSS WAVE!
        enemiesToSpawn = 0;
        spawnTimer = 0.0f;
        Vec2 bPos = {0.0f, 340.0f};
        if (dist(bPos, player.pos) < 220.0f) bPos = {0.0f, -340.0f};
        spawnEnemy(EnemyType::Boss, bPos);
        bossActive = true;
        waveBannerTitle = "BOSS: MALAKOR";
        waveBannerSub = "THE ECLIPSE ARCHON AWAKENS";
        waveBannerTimer = 3.2f;
        audio->play(SFX_BOSS_ROAR, 1.0f, 1.0f);
        addShake(0.65f);
        renderer->addShockwave(bPos, 480.0f, 0.7f, 0.048f);
    } else {
        enemiesToSpawn = 5 + w * 2 + (w / 3) * 2;
        spawnTimer = 0.35f;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "WAVE %d", w);
        waveBannerTitle = buf;
        const char* subs[] = {
            "CRIMSON COURTYARD", "BLADES IN THE ASH", "IRON VANGUARD", "ECLIPSE RISING",
            "BLOOD MOON TRIAL", "PHANTOM GAUNTLET", "NIGHTMARE LEGION"
        };
        waveBannerSub = subs[(w - 1) % 7];
        waveBannerTimer = 2.4f;
    }
}

void Game::spawnWaveEnemy() {
    float ang = rng.range(0.0f, TWO_PI);
    float rad = rng.range(360.0f, ARENA_RADIUS - 70.0f);
    Vec2 pos = fromAngle(ang) * rad;
    // Keep safe distance from player
    if (dist(pos, player.pos) < 250.0f) {
        pos = player.pos + normalize(pos - player.pos) * 320.0f;
        if (len(pos) > ARENA_RADIUS - 65.0f) pos = normalize(pos) * (ARENA_RADIUS - 65.0f);
    }

    float r = rng.next01();
    EnemyType t = EnemyType::Stalker;
    if (wave == 1) {
        t = (r < 0.72f) ? EnemyType::Stalker : EnemyType::Weaver;
    } else if (wave == 2) {
        if (r < 0.45f) t = EnemyType::Stalker;
        else if (r < 0.75f) t = EnemyType::Halberdier;
        else t = EnemyType::Weaver;
    } else if (wave == 3) {
        if (r < 0.32f) t = EnemyType::Stalker;
        else if (r < 0.56f) t = EnemyType::Halberdier;
        else if (r < 0.78f) t = EnemyType::Weaver;
        else t = EnemyType::Juggernaut;
    } else {
        if (r < 0.25f) t = EnemyType::Stalker;
        else if (r < 0.46f) t = EnemyType::Halberdier;
        else if (r < 0.65f) t = EnemyType::Weaver;
        else if (r < 0.82f) t = EnemyType::Juggernaut;
        else t = EnemyType::Assassin;
    }
    spawnEnemy(t, pos);
}

void Game::spawnEnemy(EnemyType type, Vec2 pos) {
    Enemy e;
    e.id = nextEnemyId++;
    e.type = type;
    e.pos = pos;
    e.state = EnemyState::Spawn;
    e.stateTimer = 0.0f;
    e.stateDur = (type == EnemyType::Boss) ? 1.1f : 0.55f;
    e.facing = toAngle(player.pos - pos);

    float scale = 1.0f + (wave - 1) * 0.12f;
    switch (type) {
        case EnemyType::Stalker:
            e.radius = 20.0f; e.maxHp = 52.0f * scale; e.speed = 215.0f; e.damage = 13.0f;
            break;
        case EnemyType::Halberdier:
            e.radius = 26.0f; e.maxHp = 115.0f * scale; e.speed = 128.0f; e.damage = 20.0f;
            e.shielded = true;
            break;
        case EnemyType::Weaver:
            e.radius = 21.0f; e.maxHp = 62.0f * scale; e.speed = 140.0f; e.damage = 16.0f;
            break;
        case EnemyType::Juggernaut:
            e.radius = 34.0f; e.maxHp = 210.0f * scale; e.speed = 105.0f; e.damage = 28.0f;
            break;
        case EnemyType::Assassin:
            e.radius = 20.0f; e.maxHp = 85.0f * scale; e.speed = 250.0f; e.damage = 22.0f;
            break;
        case EnemyType::Boss:
            e.radius = 44.0f; e.maxHp = 950.0f * (1.0f + (wave / 5 - 1) * 0.55f);
            e.speed = 168.0f; e.damage = 26.0f; e.bossPhase = 1;
            bossId = e.id;
            break;
    }
    e.hp = e.delayedHp = e.maxHp;
    e.attackCooldown = rng.range(0.35f, 0.95f);
    enemies.push_back(e);

    // Spawn portal ring burst
    Color sc = (type == EnemyType::Boss) ? Color(1.5f, 0.15f, 0.25f, 1.0f) : Color(0.9f, 0.25f, 1.3f, 0.9f);
    spawnRingFX(pos, 10.0f, e.radius * 2.4f, 0.45f, sc);
}

void Game::offerBoonDraft() {
    // Pick 3 unique random boons
    std::vector<int> pool;
    for (int i = 0; i < (int)BoonType::Count; ++i) pool.push_back(i);
    for (int i = 0; i < 3; ++i) {
        int pick = rng.rangeInt(0, (int)pool.size() - 1);
        offeredBoons[i] = (BoonType)pool[pick];
        pool.erase(pool.begin() + pick);
    }
    hoveredCard = -1;
    screen = GameScreen::BoonSelect;
    audio->play(SFX_WAVE_CLEAR, 0.85f, 1.0f);
}

void Game::pickBoon(int idx) {
    if (idx < 0 || idx > 2) return;
    BoonType b = offeredBoons[idx];
    player.boons[(int)b]++;
    // Immediate boon bonuses
    if (b == BoonType::AegisPulse) {
        player.hasBarrier = true;
        player.barrierTimer = 0.0f;
    }
    // Small wave-clear heal
    player.hp = std::min(player.maxHp, player.hp + 20.0f);
    player.delayedHp = std::max(player.delayedHp, player.hp);

    audio->play(SFX_BOON_PICK, 0.9f, 1.0f);
    spawnFloatText(player.pos + Vec2(0, 36), getBoonInfo(b).name, getBoonInfo(b).accent, 0.72f);
    spawnRingFX(player.pos, 18.0f, 150.0f, 0.45f, getBoonInfo(b).accent);

    screen = GameScreen::Playing;
    startWave(wave + 1);
}

// ==================== MAIN UPDATE LOOP ====================

void Game::update(float rawDt, const InputState& in) {
    rawDt = clampf(rawDt, 0.0001f, 0.05f);
    timeSec += rawDt;
    renderer->timeSec = timeSec;

    if (in.mutePressed && audio) audio->toggleMute();

    // Update ambient embers in all screens
    for (auto& em : embers) {
        em.pos += em.vel * rawDt;
        em.pos.x += std::sin(timeSec * 1.4f + em.phase) * 14.0f * rawDt;
        if (len(em.pos) > ARENA_RADIUS * 1.15f) {
            em.pos = rng.inDisk(ARENA_RADIUS * 0.95f);
        }
    }

    // Rumble decay
    if (rumbleTimer > 0.0f) {
        rumbleTimer -= rawDt;
        if (rumbleTimer <= 0.0f) rumbleStrength = 0.0f;
    }

    // Screen-specific logic
    if (screen == GameScreen::Title || screen == GameScreen::HowToPlay) {
        audio->bgmIntensity.store(0.08f);
        audio->timeScale.store(1.0f);
        // Gentle orbital camera over the live sanctuary arena!
        renderer->camPos = {std::cos(timeSec * 0.22f) * 140.0f, std::sin(timeSec * 0.17f) * 90.0f};
        renderer->camZoom = 0.95f;
        renderer->camRot = 0.0f;
        renderer->chromaticAmt *= std::exp(-rawDt * 8.0f);
        renderer->flashAmt *= std::exp(-rawDt * 12.0f);
        renderer->invertAmt = 0.0f;
        renderer->slowMoGrade = 0.0f;
        renderer->overdriveGrade = 0.0f;
        renderer->bossBloodGrade = 0.15f + 0.1f * std::sin(timeSec * 0.6f);
        renderer->lowHpPulse = 0.0f;
        if (screen == GameScreen::HowToPlay && in.pausePressed) screen = GameScreen::Title;
        return;
    }

    if (screen == GameScreen::Paused) {
        audio->bgmIntensity.store(0.12f);
        audio->timeScale.store(0.55f);
        if (in.pausePressed) {
            screen = GameScreen::Playing;
            audio->play(SFX_UI_CLICK, 0.7f);
        }
        return;
    }

    if (screen == GameScreen::BoonSelect) {
        audio->bgmIntensity.store(0.18f);
        audio->timeScale.store(0.75f);
        updateParticlesAndFX(rawDt * 0.35f);
        if (in.key1Pressed) pickBoon(0);
        else if (in.key2Pressed) pickBoon(1);
        else if (in.key3Pressed) pickBoon(2);
        return;
    }

    if (screen == GameScreen::GameOver) {
        audio->bgmIntensity.store(0.05f);
        audio->timeScale.store(0.6f);
        updateParticlesAndFX(rawDt * 0.5f);
        renderer->lowHpPulse = 0.45f + 0.15f * std::sin(timeSec * 2.5f);
        if (in.confirmPressed) startNewRun();
        return;
    }

    // Playing state
    if (in.pausePressed) {
        screen = GameScreen::Paused;
        audio->play(SFX_UI_CLICK, 0.65f);
        return;
    }

    // Post-FX decay (real time)
    renderer->chromaticAmt *= std::exp(-rawDt * 10.0f);
    renderer->flashAmt *= std::exp(-rawDt * 16.0f);
    renderer->invertAmt = std::max(0.0f, renderer->invertAmt - rawDt * 16.0f);
    if (waveBannerTimer > 0.0f) waveBannerTimer -= rawDt;
    stylePopScale = lerpf(stylePopScale, 1.0f, clampf(rawDt * 10.0f, 0.0f, 1.0f));

    // Buffer player inputs even during hitstop!
    if (in.dashPressed)       { player.buffered = BufferedAction::Dash; player.bufferTimer = 0.17f; }
    else if (in.parryPressed) { player.buffered = BufferedAction::Parry; player.bufferTimer = 0.17f; }
    else if (in.overdrivePressed && player.wrath >= player.maxWrath) {
        player.buffered = BufferedAction::Overdrive; player.bufferTimer = 0.2f;
    }
    else if (in.lightPressed) { player.buffered = BufferedAction::Light; player.bufferTimer = 0.16f; }
    else if (in.heavyPressed) { player.buffered = BufferedAction::Heavy; player.bufferTimer = 0.16f; }

    // Hitstop (directional freeze frames on crunchy impacts!)
    if (hitstopTimer > 0.0f) {
        hitstopTimer -= rawDt;
        // Keep tiny micro-shake active during hitstop for visceral impact!
        float shake = cameraTrauma * cameraTrauma;
        renderer->camPos += Vec2(rng.range(-1, 1), rng.range(-1, 1)) * (shake * 4.5f);
        return;
    }

    // Eclipse Slow-Motion (Perfect Dodge Witch-Time!)
    if (slowMoTimer > 0.0f) {
        slowMoTimer -= rawDt;
        slowMoScale = lerpf(slowMoScale, 0.26f, clampf(rawDt * 22.0f, 0.0f, 1.0f));
    } else {
        slowMoScale = lerpf(slowMoScale, 1.0f, clampf(rawDt * 9.0f, 0.0f, 1.0f));
    }

    float dt = rawDt * slowMoScale;
    runDuration += dt;

    // Adaptive BGM Intensity
    float targetInt = 0.28f + (float)styleRank * 0.11f;
    if (bossActive) targetInt = std::max(targetInt, 0.85f);
    if (player.isOverdrive()) targetInt = 1.0f;
    audio->bgmIntensity.store(clampf(targetInt, 0.2f, 1.0f));
    audio->timeScale.store(slowMoScale);

    // Update Game Systems
    updatePlayer(dt, in);
    updateEnemies(dt);
    updateProjectiles(dt);
    updateDelayedSlashes(dt);
    updateHazards(dt);
    updateOrbs(dt);
    updateParticlesAndFX(dt);
    renderer->updateShockwaves(rawDt);

    // Wave Spawning & Progression
    if (enemiesToSpawn > 0) {
        spawnTimer -= dt;
        int aliveCount = (int)enemies.size();
        int maxConcurrent = 5 + wave + (wave / 2);
        if (spawnTimer <= 0.0f && aliveCount < maxConcurrent) {
            spawnWaveEnemy();
            enemiesToSpawn--;
            spawnTimer = std::max(0.45f, 1.45f - wave * 0.07f);
        }
    } else if (enemies.empty() && screen == GameScreen::Playing) {
        // Wave Cleared!
        score += 250 * wave * (1 + styleRank);
        saveHighScore();
        offerBoonDraft();
        return;
    }

    // Combo & Style Rank Decay
    if (comboTimer > 0.0f) {
        comboTimer -= dt;
        if (comboTimer <= 0.0f) comboCount = 0;
    }
    float decayRate = (14.0f + styleRank * 7.5f) * (player.isOverdrive() ? 0.35f : 1.0f);
    stylePoints = std::max(0.0f, stylePoints - decayRate * dt);
    int newRank = std::min(6, (int)(stylePoints / 100.0f));
    if (newRank > styleRank) {
        stylePopScale = 1.55f;
        audio->play(SFX_UI_CLICK, 0.55f, 1.0f + newRank * 0.12f);
    }
    styleRank = newRank;

    // Camera Spring Look-Ahead + Trauma Shake + Dynamic Zoom
    Vec2 lookAhead = (in.aimDir) * (in.usingGamepad ? 55.0f : clampf(dist(in.mouseWorld, player.pos) * 0.14f, 0.0f, 88.0f));
    Vec2 desiredCam = player.pos + lookAhead;
    // Softly bias camera toward Boss if active
    if (bossActive) {
        for (auto& e : enemies) {
            if (e.id == bossId && e.alive) {
                desiredCam = lerp(desiredCam, e.pos, 0.24f);
                break;
            }
        }
    }
    renderer->camPos = lerp(renderer->camPos, desiredCam, clampf(rawDt * 8.5f, 0.0f, 1.0f));

    cameraTrauma = std::max(0.0f, cameraTrauma - rawDt * 1.9f);
    float shake = cameraTrauma * cameraTrauma;
    if (shake > 0.001f) {
        renderer->camPos.x += std::sin(timeSec * 67.0f) * shake * 22.0f;
        renderer->camPos.y += std::cos(timeSec * 73.0f) * shake * 22.0f;
        renderer->camRot = std::sin(timeSec * 53.0f) * shake * 0.028f;
    } else {
        renderer->camRot = lerpf(renderer->camRot, 0.0f, clampf(rawDt * 12.0f, 0.0f, 1.0f));
    }

    targetZoom = bossActive ? 0.90f : 1.0f;
    if (slowMoTimer > 0.0f) targetZoom += 0.08f;
    if (player.isOverdrive()) targetZoom += 0.04f;
    if (player.action == PlayerAction::HeavyCharge) targetZoom += clampf(player.chargeTime * 0.12f, 0.0f, 0.09f);
    renderer->camZoom = lerpf(renderer->camZoom, targetZoom, clampf(rawDt * 6.0f, 0.0f, 1.0f));

    // Post-processing atmospheric grades
    renderer->slowMoGrade = lerpf(renderer->slowMoGrade, (slowMoTimer > 0.0f) ? 1.0f : 0.0f, clampf(rawDt * 10.0f, 0.0f, 1.0f));
    renderer->overdriveGrade = lerpf(renderer->overdriveGrade, player.isOverdrive() ? 1.0f : 0.0f, clampf(rawDt * 6.0f, 0.0f, 1.0f));
    float bossBloodTarget = 0.0f;
    for (auto& e : enemies) if (e.type == EnemyType::Boss && e.bossPhase >= 2) bossBloodTarget = 1.0f;
    renderer->bossBloodGrade = lerpf(renderer->bossBloodGrade, bossBloodTarget, clampf(rawDt * 3.0f, 0.0f, 1.0f));

    float hpRatio = player.hp / player.maxHp;
    float lowTarget = (hpRatio < 0.32f) ? ((1.0f - hpRatio / 0.32f) * (0.65f + 0.35f * std::sin(timeSec * 7.0f))) : 0.0f;
    renderer->lowHpPulse = lerpf(renderer->lowHpPulse, lowTarget, clampf(rawDt * 8.0f, 0.0f, 1.0f));
}

// ==================== PLAYER COMBAT & MOVEMENT ====================

void Game::updatePlayer(float dt, const InputState& in) {
    Player& p = player;

    float tempoMult = 1.0f + p.boonLevel(BoonType::RelentlessTempo) * 0.20f + (p.isOverdrive() ? 0.35f : 0.0f);
    float moveMult  = 1.0f + p.boonLevel(BoonType::RelentlessTempo) * 0.14f + (p.isOverdrive() ? 0.18f : 0.0f);

    // Delayed white HP drain bar
    if (p.delayedHp > p.hp) {
        p.delayedHp = std::max(p.hp, p.delayedHp - 42.0f * dt);
    } else {
        p.delayedHp = p.hp;
    }

    // Timers
    if (p.bufferTimer > 0.0f) { p.bufferTimer -= dt; if (p.bufferTimer <= 0.0f) p.buffered = BufferedAction::None; }
    if (p.dashCooldown > 0.0f) p.dashCooldown -= dt;
    if (p.parryCooldown > 0.0f) p.parryCooldown -= dt;
    if (p.iFrameTimer > 0.0f) p.iFrameTimer -= dt;
    if (p.perfectDodgeEmpower > 0.0f) p.perfectDodgeEmpower -= dt;
    if (p.hitFlash > 0.0f) p.hitFlash -= dt * 5.0f;
    if (p.comboResetTimer > 0.0f) {
        p.comboResetTimer -= dt;
        if (p.comboResetTimer <= 0.0f) p.comboStep = 0;
    }
    if (p.overdriveTimer > 0.0f) {
        p.overdriveTimer -= dt;
        p.wrath = std::max(0.0f, (p.overdriveTimer / (8.0f + p.boonLevel(BoonType::SoulSiphon) * 3.0f)) * p.maxWrath);
        if (rng.next01() < dt * 28.0f) {
            Particle pt;
            pt.pos = p.pos + rng.inDisk(20.0f);
            pt.vel = {rng.range(-40, 40), rng.range(45, 115)};
            pt.size = rng.range(3.0f, 6.5f);
            pt.maxAge = rng.range(0.22f, 0.45f);
            pt.col = (rng.next01() < 0.5f) ? Color(1.6f, 0.25f, 0.22f, 0.9f) : Color(1.5f, 1.15f, 0.25f, 0.9f);
            particles.push_back(pt);
        }
    }

    // Stamina regeneration
    float stamRegen = 0.88f * (p.isOverdrive() ? 1.55f : 1.0f);
    p.stamina = std::min(p.maxStamina, p.stamina + stamRegen * dt);

    // Aegis Pulse barrier recharge
    if (p.boonLevel(BoonType::AegisPulse) > 0 && !p.hasBarrier) {
        float cd = std::max(5.0f, 12.0f - (p.boonLevel(BoonType::AegisPulse) - 1) * 2.5f);
        p.barrierTimer += dt;
        if (p.barrierTimer >= cd) {
            p.hasBarrier = true;
            p.barrierTimer = 0.0f;
            audio->play(SFX_ORB_PICKUP, 0.7f, 0.85f);
            spawnRingFX(p.pos, 10.0f, 52.0f, 0.35f, Color(0.4f, 1.1f, 1.6f, 0.9f));
        }
    }

    p.squash = lerpf(p.squash, 1.0f, clampf(dt * 14.0f, 0.0f, 1.0f));

    // Aim direction
    float aimAngle = toAngle(in.aimDir);

    // Action State Machine
    p.actionTimer += dt;
    switch (p.action) {
        case PlayerAction::Idle: {
            float maxSpd = 325.0f * moveMult;
            Vec2 targetVel = in.moveDir * maxSpd;
            p.vel = lerp(p.vel, targetVel, clampf(dt * 16.0f, 0.0f, 1.0f));
            p.facing = lerpAngle(p.facing, aimAngle, clampf(dt * 20.0f, 0.0f, 1.0f));
            p.bladeAngle = lerpAngle(p.bladeAngle, p.facing - 1.35f, clampf(dt * 14.0f, 0.0f, 1.0f));
            if (len(p.vel) > 35.0f) p.walkPhase += dt * len(p.vel) * 0.042f;
            triggerBufferedOrNewAction(in);
            break;
        }

        case PlayerAction::LightSlash: {
            float u = clampf(p.actionTimer / std::max(p.actionDuration, 0.001f), 0.0f, 1.0f);
            p.vel *= std::exp(-dt * 11.0f);

            // Smooth snappy swing curve + 4x sub-stepped silky blade arc ribbon!
            float prevAng = p.bladeAngle;
            float swingT = easeOutQuint(clampf((u - 0.14f) / 0.50f, 0.0f, 1.0f));
            p.bladeAngle = lerpf(p.bladeSweepStart, p.bladeSweepEnd, swingT);

            // Emit blazing HDR blade ribbon trail during active swing
            if (u >= 0.10f && u <= 0.75f) {
                float bladeLen = (p.comboStep == 3) ? 112.0f : 94.0f;
                Color tc = p.isOverdrive() ? Color(1.75f, 0.32f, 0.20f, 0.98f)
                         : (p.comboStep == 3 ? Color(1.65f, 0.22f, 0.36f, 0.98f)
                         : (p.perfectDodgeEmpower > 0.0f ? Color(1.65f, 1.32f, 0.35f, 0.98f)
                         : Color(0.32f, 1.25f, 1.75f, 0.95f)));
                int subSteps = 4;
                for (int s = 1; s <= subSteps; ++s) {
                    float st = (float)s / (float)subSteps;
                    float a = lerpf(prevAng, p.bladeAngle, st);
                    Vec2 dir = fromAngle(a);
                    p.bladeTrail.push_back({p.pos + dir * 20.0f, p.pos + dir * bladeLen, 0.0f, 0.18f, tc});
                }
            }

            // Active hit frame
            if (!p.attackHitTriggered && u >= 0.26f) {
                p.attackHitTriggered = true;
                bool isFinisher = (p.comboStep == 3);
                bool isSpin = (p.comboStep == 2);
                float dmg = isFinisher ? 44.0f : (isSpin ? 26.0f : 22.0f);
                float halfArc = isSpin ? PI : (isFinisher ? 1.35f : 1.15f);
                float range = isFinisher ? 132.0f : (isSpin ? 115.0f : 108.0f);
                float kb = isFinisher ? 520.0f : 240.0f;

                executeMeleeArcHit(p.pos, p.facing, halfArc, range, dmg, kb, isFinisher, false, isFinisher);

                // Crescent wave on Combo Finisher, Overdrive, or CrimsonWave boon every 3rd hit!
                p.lightHitCounter++;
                bool shootWave = isFinisher || p.isOverdrive() ||
                                 (p.boonLevel(BoonType::CrimsonWave) > 0 && (p.lightHitCounter % 3 == 0));
                if (shootWave) {
                    Projectile waveP;
                    waveP.pos = p.pos + fromAngle(p.facing) * 44.0f;
                    waveP.vel = fromAngle(p.facing) * (isFinisher ? 780.0f : 680.0f);
                    waveP.radius = isFinisher ? 44.0f : 34.0f;
                    waveP.damage = (isFinisher ? 34.0f : 24.0f) + p.boonLevel(BoonType::CrimsonWave) * 10.0f;
                    waveP.life = waveP.maxLife = 0.55f;
                    waveP.fromPlayer = true;
                    waveP.isCrescent = true;
                    waveP.piercing = true;
                    waveP.angle = p.facing;
                    waveP.col = (isFinisher || p.isOverdrive()) ? Color(1.65f, 0.28f, 0.30f, 1.0f) : Color(0.4f, 1.25f, 1.65f, 1.0f);
                    projectiles.push_back(waveP);
                }
            }

            // Dash/Parry cancel anytime after 38%; combo cancel after 62%
            if (u >= 0.38f && (p.buffered == BufferedAction::Dash || p.buffered == BufferedAction::Parry || p.buffered == BufferedAction::Overdrive)) {
                triggerBufferedOrNewAction(in);
            } else if (u >= 0.62f && (p.buffered == BufferedAction::Light || p.buffered == BufferedAction::Heavy)) {
                triggerBufferedOrNewAction(in);
            } else if (p.actionTimer >= p.actionDuration) {
                p.action = PlayerAction::Idle;
                triggerBufferedOrNewAction(in);
            }
            break;
        }

        case PlayerAction::HeavyCharge: {
            p.chargeTime += dt * tempoMult;
            p.vel = lerp(p.vel, in.moveDir * 110.0f, clampf(dt * 12.0f, 0.0f, 1.0f));
            p.facing = lerpAngle(p.facing, aimAngle, clampf(dt * 16.0f, 0.0f, 1.0f));
            // Sheathed Iaijutsu draw stance!
            p.bladeAngle = p.facing - 2.35f;

            // Emit gathering charge sparks!
            if (rng.next01() < dt * 36.0f) {
                float a = rng.range(0.0f, TWO_PI);
                Vec2 offset = fromAngle(a) * rng.range(40.0f, 75.0f);
                Particle pt;
                pt.pos = p.pos + offset;
                pt.vel = -offset * 3.8f;
                pt.size = 3.2f;
                pt.maxAge = 0.22f;
                pt.col = (p.chargeTime >= 0.42f) ? Color(1.65f, 1.25f, 0.32f, 1.0f) : Color(0.4f, 1.1f, 1.6f, 0.9f);
                particles.push_back(pt);
            }
            // Flash glint when Judgment Cut becomes fully charged!
            if (p.chargeTime >= 0.42f && p.chargeTime - dt * tempoMult < 0.42f) {
                audio->play(SFX_ENEMY_TELEGRAPH, 0.85f, 1.25f);
                spawnRingFX(p.pos, 14.0f, 78.0f, 0.25f, Color(1.65f, 1.35f, 0.4f, 1.0f));
            }

            // Can dash-cancel charge
            if (p.buffered == BufferedAction::Dash || p.buffered == BufferedAction::Parry) {
                triggerBufferedOrNewAction(in);
                break;
            }
            // Release or auto-fire at max charge (1.1s)
            if (!in.heavyDown || p.chargeTime >= 1.15f) {
                bool isJudgment = (p.chargeTime >= 0.42f);
                performHeavySlash(isJudgment, clampf(p.chargeTime / 0.65f, 0.0f, 1.0f));
            }
            break;
        }

        case PlayerAction::HeavySlash: {
            float u = clampf(p.actionTimer / std::max(p.actionDuration, 0.001f), 0.0f, 1.0f);
            p.vel *= std::exp(-dt * 9.0f);
            float prevAng = p.bladeAngle;
            float swingT = easeOutQuint(clampf((u - 0.16f) / 0.45f, 0.0f, 1.0f));
            p.bladeAngle = lerpf(p.bladeSweepStart, p.bladeSweepEnd, swingT);

            if (u >= 0.12f && u <= 0.72f) {
                for (int s = 1; s <= 4; ++s) {
                    float a = lerpf(prevAng, p.bladeAngle, (float)s / 4.0f);
                    Vec2 dir = fromAngle(a);
                    p.bladeTrail.push_back({p.pos + dir * 20.0f, p.pos + dir * 124.0f, 0.0f, 0.24f, Color(1.75f, 0.72f, 0.18f, 1.0f)});
                }
            }

            if (!p.attackHitTriggered && u >= 0.28f) {
                p.attackHitTriggered = true;
                executeMeleeArcHit(p.pos, p.facing, 1.38f, 142.0f, 54.0f, 580.0f, true, true, true);
                addShake(0.32f);
                renderer->addShockwave(p.pos + fromAngle(p.facing) * 55.0f, 220.0f, 0.38f, 0.028f);

                // Phantom Echo boon!
                if (p.boonLevel(BoonType::PhantomEcho) > 0) {
                    DelayedSlash ds;
                    Vec2 f = fromAngle(p.facing);
                    Vec2 side = perp(f) * 85.0f;
                    ds.a = p.pos + f * 65.0f - side;
                    ds.b = p.pos + f * 65.0f + side;
                    ds.delay = 0.22f;
                    ds.damage = 38.0f * p.boonLevel(BoonType::PhantomEcho);
                    ds.col = Color(1.1f, 0.42f, 1.65f, 1.0f);
                    delayedSlashes.push_back(ds);
                }
            }

            if (u >= 0.50f && (p.buffered == BufferedAction::Dash || p.buffered == BufferedAction::Parry)) {
                triggerBufferedOrNewAction(in);
            } else if (p.actionTimer >= p.actionDuration) {
                p.action = PlayerAction::Idle;
                triggerBufferedOrNewAction(in);
            }
            break;
        }

        case PlayerAction::JudgmentDash: {
            // Blistering Iaijutsu Flash-Cut across the arena!
            float u = clampf(p.actionTimer / std::max(p.actionDuration, 0.001f), 0.0f, 1.0f);
            Vec2 prevPos = p.pos;
            p.pos = lerp(p.judgmentStart, p.judgmentEnd, easeOutCubic(u));
            p.vel = {0, 0};
            p.bladeAngle = p.facing + 1.85f;

            // Spawn dense golden-cyan afterimages along the flash path
            if (u < 0.85f) {
                Afterimage ai;
                ai.pos = prevPos;
                ai.facing = p.facing;
                ai.bladeAngle = p.bladeAngle;
                ai.maxAge = 0.32f;
                ai.col = Color(1.55f, 1.25f, 0.42f, 0.72f);
                afterimages.push_back(ai);
            }

            if (!p.attackHitTriggered && u >= 0.55f) {
                p.attackHitTriggered = true;
                // Slice EVERY enemy along the dash corridor!
                Vec2 d = normalize(p.judgmentEnd - p.judgmentStart);
                int hitCount = 0;
                for (auto& e : enemies) {
                    if (!e.alive || e.state == EnemyState::Spawn) continue;
                    if (distPointSegment(e.pos, p.judgmentStart, p.judgmentEnd) <= e.radius + 58.0f) {
                        damageEnemy(e, 76.0f, d, 420.0f, true, true, true);
                        hitCount++;
                        // Spawn anime delayed cross-slashes on every sliced victim!
                        for (int k = 0; k < 2; ++k) {
                            float ang = rng.range(0.0f, PI);
                            Vec2 sDir = fromAngle(ang) * 70.0f;
                            DelayedSlash ds;
                            ds.a = e.pos - sDir;
                            ds.b = e.pos + sDir;
                            ds.delay = 0.24f + k * 0.09f;
                            ds.damage = 28.0f + p.boonLevel(BoonType::PhantomEcho) * 24.0f;
                            ds.col = (k == 0) ? Color(1.65f, 1.35f, 0.4f, 1.0f) : Color(0.45f, 1.35f, 1.75f, 1.0f);
                            delayedSlashes.push_back(ds);
                        }
                    }
                }
                if (hitCount > 0) {
                    spawnFloatText(p.pos + Vec2(0, 42), "JUDGMENT CUT!", Color(1.6f, 1.3f, 0.35f, 1.0f), 0.75f);
                    addStyle(45.0f + hitCount * 15.0f, 2);
                    addHitstop(0.065f);
                    renderer->chromaticAmt = std::max(renderer->chromaticAmt, 0.75f);
                }
            }

            if (p.actionTimer >= p.actionDuration) {
                p.action = PlayerAction::Idle;
                triggerBufferedOrNewAction(in);
            }
            break;
        }

        case PlayerAction::Dash: {
            float u = clampf(p.actionTimer / std::max(p.actionDuration, 0.001f), 0.0f, 1.0f);
            float spd = lerpf(1040.0f, 260.0f, u * u);
            p.vel = p.dashDir * spd;
            p.bladeAngle = p.facing - 2.1f;

            // Leave translucent cyan/crimson shadow afterimages
            if ((int)(p.actionTimer * 48.0f) != (int)((p.actionTimer - dt) * 48.0f)) {
                Afterimage ai;
                ai.pos = p.pos;
                ai.facing = p.facing;
                ai.bladeAngle = p.bladeAngle;
                ai.maxAge = 0.22f;
                ai.col = p.isOverdrive() ? Color(1.5f, 0.3f, 0.3f, 0.55f) : Color(0.28f, 1.05f, 1.55f, 0.55f);
                afterimages.push_back(ai);
            }

            // Can attack-cancel late dash for ultra-fluid combat!
            if (u >= 0.65f && (p.buffered == BufferedAction::Light || p.buffered == BufferedAction::Heavy)) {
                triggerBufferedOrNewAction(in);
            } else if (p.actionTimer >= p.actionDuration) {
                p.action = PlayerAction::Idle;
                p.vel *= 0.45f;
                triggerBufferedOrNewAction(in);
            }
            break;
        }

        case PlayerAction::Parry: {
            p.vel *= std::exp(-dt * 14.0f);
            p.facing = lerpAngle(p.facing, aimAngle, clampf(dt * 18.0f, 0.0f, 1.0f));
            // Raised diagonal guard blade!
            p.bladeAngle = p.facing + 0.85f;
            if (p.actionTimer >= p.actionDuration) {
                p.action = PlayerAction::Idle;
                triggerBufferedOrNewAction(in);
            }
            break;
        }

        case PlayerAction::Hurt: {
            p.vel *= std::exp(-dt * 10.0f);
            if (p.actionTimer >= p.actionDuration) {
                p.action = PlayerAction::Idle;
            }
            break;
        }
    }

    // Integrate position & collide with Arena Boundary + Braziers
    p.pos += p.vel * dt;

    for (auto& pr : props) {
        if (!pr.alive) continue;
        Vec2 d = p.pos - pr.pos;
        float distC = len(d);
        float minD = p.radius + pr.radius;
        if (distC < minD && distC > 0.001f) {
            p.pos = pr.pos + (d / distC) * minD;
        }
    }

    float r = len(p.pos);
    if (r > ARENA_RADIUS - p.radius) {
        p.pos = (p.pos / r) * (ARENA_RADIUS - p.radius);
    }

    // Update flowing crimson scarf Verlet-like chain
    Vec2 scarfAnchor = p.pos - fromAngle(p.facing) * 10.0f;
    p.scarf[0] = scarfAnchor;
    Vec2 wind = Vec2(std::sin(timeSec * 3.1f) * 35.0f, std::cos(timeSec * 2.4f) * 20.0f);
    for (size_t i = 1; i < p.scarf.size(); ++i) {
        p.scarf[i] += wind * dt;
        Vec2 seg = p.scarf[i] - p.scarf[i - 1];
        float d = len(seg);
        float targetLen = 7.8f;
        if (d > targetLen) {
            p.scarf[i] = p.scarf[i - 1] + (seg / d) * targetLen;
        }
    }

    // Age blade trails
    for (int i = (int)p.bladeTrail.size() - 1; i >= 0; --i) {
        p.bladeTrail[i].age += dt;
        if (p.bladeTrail[i].age >= p.bladeTrail[i].maxAge) {
            p.bladeTrail.erase(p.bladeTrail.begin() + i);
        }
    }
}

void Game::triggerBufferedOrNewAction(const InputState& in) {
    Player& p = player;
    BufferedAction act = p.buffered;
    if (act == BufferedAction::None) {
        if (in.overdrivePressed && p.wrath >= p.maxWrath) act = BufferedAction::Overdrive;
        else if (in.dashPressed) act = BufferedAction::Dash;
        else if (in.parryPressed) act = BufferedAction::Parry;
        else if (in.heavyPressed) act = BufferedAction::Heavy;
        else if (in.lightPressed || (in.lightDown && p.action == PlayerAction::Idle)) act = BufferedAction::Light;
    }

    if (act == BufferedAction::None) return;

    if (act == BufferedAction::Overdrive && p.wrath >= p.maxWrath) {
        p.buffered = BufferedAction::None;
        performOverdrive();
    } else if (act == BufferedAction::Dash && p.stamina >= 1.0f && p.dashCooldown <= 0.0f) {
        p.buffered = BufferedAction::None;
        Vec2 dDir = (lenSq(in.moveDir) > 0.05f) ? normalize(in.moveDir) : normalize(in.aimDir);
        performDash(dDir);
    } else if (act == BufferedAction::Parry && p.parryCooldown <= 0.0f) {
        p.buffered = BufferedAction::None;
        performParry();
    } else if (act == BufferedAction::Heavy) {
        p.buffered = BufferedAction::None;
        p.action = PlayerAction::HeavyCharge;
        p.actionTimer = 0.0f;
        p.chargeTime = 0.0f;
        p.facing = toAngle(in.aimDir);
    } else if (act == BufferedAction::Light) {
        p.buffered = BufferedAction::None;
        p.facing = toAngle(in.aimDir);
        performLightSlash(p.comboStep);
        p.comboStep = (p.comboStep + 1) % 4;
        p.comboResetTimer = 0.95f;
    }
}

void Game::performLightSlash(int step) {
    Player& p = player;
    float tempoMult = 1.0f + p.boonLevel(BoonType::RelentlessTempo) * 0.20f + (p.isOverdrive() ? 0.35f : 0.0f);

    p.action = PlayerAction::LightSlash;
    p.actionTimer = 0.0f;
    p.attackHitTriggered = false;
    p.squash = 1.24f;

    float baseDur = (step == 3) ? 0.36f : (step == 2 ? 0.30f : 0.23f);
    p.actionDuration = baseDur / tempoMult;

    // Lunge forward subtly on each swing for weighty hack-and-slash momentum!
    float lunge = (step == 3) ? 480.0f : (step == 2 ? 220.0f : 280.0f);
    p.vel = fromAngle(p.facing) * lunge;

    if (step == 0) {
        p.bladeSweepStart = p.facing - 1.75f;
        p.bladeSweepEnd   = p.facing + 1.55f;
    } else if (step == 1) {
        p.bladeSweepStart = p.facing + 1.75f;
        p.bladeSweepEnd   = p.facing - 1.55f;
    } else if (step == 2) {
        // 360-degree whirlwind!
        p.bladeSweepStart = p.facing - PI;
        p.bladeSweepEnd   = p.facing + PI + 0.6f;
    } else {
        // Crimson Crescent Finisher!
        p.bladeSweepStart = p.facing - 2.15f;
        p.bladeSweepEnd   = p.facing + 1.95f;
    }

    float pitch = (step == 3) ? 0.82f : (0.94f + step * 0.11f + rng.range(-0.04f, 0.04f));
    audio->play((step == 3) ? SFX_SLASH_HEAVY : SFX_SLASH_LIGHT, (step == 3) ? 0.95f : 0.78f, pitch);
}

void Game::performHeavySlash(bool isJudgment, float /*chargeRatio*/) {
    Player& p = player;
    float tempoMult = 1.0f + p.boonLevel(BoonType::RelentlessTempo) * 0.20f + (p.isOverdrive() ? 0.35f : 0.0f);

    if (isJudgment) {
        // JUDGMENT CUT — Iaijutsu Flash Dash-Cut!
        p.action = PlayerAction::JudgmentDash;
        p.actionTimer = 0.0f;
        p.actionDuration = 0.22f;
        p.attackHitTriggered = false;
        p.iFrameTimer = 0.32f;
        p.judgmentStart = p.pos;
        Vec2 endPos = p.pos + fromAngle(p.facing) * 340.0f;
        float r = len(endPos);
        if (r > ARENA_RADIUS - p.radius) endPos = (endPos / r) * (ARENA_RADIUS - p.radius);
        p.judgmentEnd = endPos;

        audio->play(SFX_JUDGMENT_CUT, 1.0f, 1.0f);
        renderer->addShockwave(p.pos, 300.0f, 0.45f, 0.038f);
        addShake(0.45f);
        triggerRumble(0.8f, 0.22f);
    } else {
        // Guard-Breaking Eclipse Cleave
        p.action = PlayerAction::HeavySlash;
        p.actionTimer = 0.0f;
        p.actionDuration = 0.42f / tempoMult;
        p.attackHitTriggered = false;
        p.vel = fromAngle(p.facing) * 440.0f;
        p.bladeSweepStart = p.facing - 2.2f;
        p.bladeSweepEnd   = p.facing + 2.0f;
        p.squash = 1.32f;
        audio->play(SFX_SLASH_HEAVY, 0.95f, 0.85f);
    }
}

void Game::performDash(Vec2 dir) {
    Player& p = player;
    p.stamina -= 1.0f;
    p.action = PlayerAction::Dash;
    p.actionTimer = 0.0f;
    p.actionDuration = 0.19f;
    p.dashCooldown = 0.14f;
    p.iFrameTimer = 0.24f;
    p.dashDir = normalize(dir);
    p.facing = toAngle(p.dashDir);
    p.squash = 1.35f;

    audio->play(SFX_DASH, 0.8f, rng.range(0.95f, 1.12f));
    spawnRingFX(p.pos, 8.0f, 52.0f, 0.22f, Color(0.35f, 1.15f, 1.65f, 0.8f));

    // Check if dashing right through an imminent enemy attack -> SHADOW STEP (Perfect Dodge)!
    bool perfectDodge = false;
    for (auto& e : enemies) {
        if (!e.alive) continue;
        if ((e.state == EnemyState::Windup && e.stateTimer >= e.stateDur * 0.55f) || e.state == EnemyState::Attack) {
            if (dist(p.pos, e.pos) < e.radius + 135.0f) {
                perfectDodge = true;
                break;
            }
        }
    }
    if (!perfectDodge) {
        for (auto& pr : projectiles) {
            if (!pr.fromPlayer && dist(p.pos, pr.pos) < pr.radius + 78.0f) {
                perfectDodge = true;
                break;
            }
        }
    }

    if (perfectDodge) {
        slowMoTimer = 0.68f;
        p.stamina = p.maxStamina; // Instant stamina refill!
        p.perfectDodgeEmpower = 2.8f;
        totalPerfectDodges++;
        addStyle(55.0f, 3);
        audio->play(SFX_PERFECT_DODGE, 0.95f, 1.0f);
        renderer->addShockwave(p.pos, 320.0f, 0.45f, 0.032f);
        renderer->flashColor = Color(0.35f, 0.95f, 1.4f, 1.0f);
        renderer->flashAmt = 0.22f;
        spawnFloatText(p.pos + Vec2(0, 38), "SHADOW STEP!", Color(0.4f, 1.35f, 1.75f, 1.0f), 0.72f);
    }

    // Thunderstep Boon: Chain lightning from dash start!
    int thunderLv = p.boonLevel(BoonType::Thunderstep);
    if (thunderLv > 0) {
        Vec2 prevPt = p.pos;
        int chains = 2 + thunderLv;
        std::vector<int> hitIds;
        for (int c = 0; c < chains; ++c) {
            Enemy* best = nullptr;
            float bestD = 260.0f;
            for (auto& e : enemies) {
                if (!e.alive || e.state == EnemyState::Spawn) continue;
                if (std::find(hitIds.begin(), hitIds.end(), e.id) != hitIds.end()) continue;
                float d = dist(prevPt, e.pos);
                if (d < bestD) { bestD = d; best = &e; }
            }
            if (!best) break;
            hitIds.push_back(best->id);
            spawnLightning(prevPt, best->pos, Color(0.45f, 1.25f, 1.85f, 1.0f));
            damageEnemy(*best, 28.0f + thunderLv * 12.0f, normalize(best->pos - prevPt), 140.0f, false, false, false);
            prevPt = best->pos;
        }
        if (!hitIds.empty()) audio->play(SFX_LIGHTNING, 0.78f, rng.range(0.9f, 1.15f));
    }
}

void Game::performParry() {
    Player& p = player;
    p.action = PlayerAction::Parry;
    p.actionTimer = 0.0f;
    p.actionDuration = 0.25f;
    p.parryCooldown = 0.42f;
    audio->play(SFX_SLASH_LIGHT, 0.48f, 1.55f);
    spawnRingFX(p.pos, 14.0f, 54.0f, 0.22f, Color(1.55f, 1.28f, 0.42f, 0.88f));

    // Immediately deflect any enemy projectiles within parry reach!
    for (auto& pr : projectiles) {
        if (pr.fromPlayer) continue;
        if (dist(p.pos, pr.pos) <= pr.radius + 72.0f) {
            checkPlayerParryOrDodge(pr.pos, pr.damage, nullptr, &pr);
        }
    }
}

void Game::performOverdrive() {
    Player& p = player;
    p.overdriveTimer = 8.0f + p.boonLevel(BoonType::SoulSiphon) * 3.0f;
    p.iFrameTimer = 0.65f;
    p.stamina = p.maxStamina;
    p.hp = std::min(p.maxHp, p.hp + 15.0f);

    audio->play(SFX_OVERDRIVE, 1.0f, 1.0f);
    addHitstop(0.075f);
    addShake(0.65f);
    triggerRumble(1.0f, 0.35f);
    renderer->addShockwave(p.pos, 460.0f, 0.58f, 0.048f);
    renderer->chromaticAmt = 0.9f;
    renderer->flashColor = Color(1.5f, 0.28f, 0.22f, 1.0f);
    renderer->flashAmt = 0.42f;
    spawnRingFX(p.pos, 15.0f, 290.0f, 0.45f, Color(1.65f, 0.35f, 0.22f, 1.0f));
    spawnFloatText(p.pos + Vec2(0, 48), "ECLIPSE OVERDRIVE!", Color(1.65f, 0.35f, 0.25f, 1.0f), 0.85f);
    addStyle(80.0f, 4);

    // Blast all nearby enemies outward + deal burst damage!
    for (auto& e : enemies) {
        if (!e.alive || e.state == EnemyState::Spawn) continue;
        float d = dist(p.pos, e.pos);
        if (d < 290.0f) {
            damageEnemy(e, 55.0f, normalize(e.pos - p.pos), 620.0f, true, true, false);
        }
    }
}

void Game::executeMeleeArcHit(Vec2 origin, float angle, float halfArc, float range,
                              float baseDmg, float knockback, bool guardBreak, bool heavy, bool isFinisher) {
    bool hitAny = false;
    bool hitCritAny = false;

    // Also allow slashing projectiles to deflect them with precise timing!
    for (auto& pr : projectiles) {
        if (pr.fromPlayer) continue;
        if (hitArcCircle(origin, angle, halfArc, range + 14.0f, pr.pos, pr.radius)) {
            pr.fromPlayer = true;
            pr.deflected = true;
            pr.vel = fromAngle(angle) * 760.0f;
            pr.damage = 52.0f;
            pr.life = pr.maxLife = 1.6f;
            pr.col = Color(1.65f, 1.32f, 0.35f, 1.0f);
            audio->play(SFX_PARRY, 0.8f, 1.2f);
            spawnSparks(pr.pos, fromAngle(angle), 12, Color(1.65f, 1.35f, 0.4f, 1.0f));
            spawnFloatText(pr.pos + Vec2(0, 22), "DEFLECT!", Color(1.6f, 1.35f, 0.38f, 1.0f), 0.58f);
            addStyle(35.0f, 3);
        }
    }

    // Smash breakable urns
    for (auto& pr : props) {
        if (!pr.alive || pr.isBrazier) continue;
        if (hitArcCircle(origin, angle, halfArc, range, pr.pos, pr.radius)) {
            pr.alive = false;
            audio->play(SFX_HIT_ARMOR, 0.7f, 1.35f);
            spawnSparks(pr.pos, fromAngle(angle), 14, Color(0.85f, 0.72f, 0.52f, 1.0f));
            PickupOrb orb;
            orb.pos = pr.pos;
            orb.vel = rng.unitCircle() * 120.0f;
            orb.isHealth = (player.hp < player.maxHp * 0.75f) ? (rng.next01() < 0.65f) : (rng.next01() < 0.30f);
            orbs.push_back(orb);
        }
    }

    for (auto& e : enemies) {
        if (!e.alive || e.state == EnemyState::Spawn) continue;
        if (hitArcCircle(origin, angle, halfArc, range, e.pos, e.radius)) {
            bool crit = (player.perfectDodgeEmpower > 0.0f) || (e.state == EnemyState::Staggered) || (rng.next01() < 0.16f);
            float dmg = baseDmg;
            if (e.state == EnemyState::Staggered) {
                dmg *= (player.boonLevel(BoonType::IronRiposte) > 0) ? 2.6f : 1.9f;
            }
            if (player.isOverdrive()) dmg *= 1.35f;

            Vec2 kDir = normalize(e.pos - origin);
            damageEnemy(e, dmg, kDir, knockback, crit, guardBreak, true);
            hitAny = true;
            if (crit) hitCritAny = true;
        }
    }

    if (hitAny) {
        if (player.perfectDodgeEmpower > 0.0f) player.perfectDodgeEmpower = 0.0f;
        addHitstop(heavy || isFinisher ? 0.052f : (hitCritAny ? 0.036f : 0.022f));
        addShake(heavy || isFinisher ? 0.34f : 0.16f);
        triggerRumble(heavy ? 0.65f : 0.3f, heavy ? 0.16f : 0.08f);
        if (heavy || isFinisher || hitCritAny) {
            renderer->chromaticAmt = std::max(renderer->chromaticAmt, heavy ? 0.45f : 0.22f);
        }
        if (isFinisher && player.boonLevel(BoonType::VampiricEdge) > 0) {
            player.hp = std::min(player.maxHp, player.hp + 7.0f * player.boonLevel(BoonType::VampiricEdge));
        }
    }
}

void Game::damageEnemy(Enemy& e, float dmg, Vec2 knockDir, float knockForce, bool crit, bool guardBreak, bool fromPlayerMelee) {
    if (!e.alive) return;

    // Check Halberdier front shield block!
    if (e.shielded && e.state != EnemyState::Staggered) {
        Vec2 toAttacker = normalize(player.pos - e.pos);
        bool frontal = dot(fromAngle(e.facing), toAttacker) > 0.15f;
        if (frontal) {
            if (guardBreak) {
                e.shielded = false;
                e.state = EnemyState::Staggered;
                e.stateTimer = 0.0f;
                e.stateDur = 2.0f;
                audio->play(SFX_GUARD_BREAK, 0.95f, 1.0f);
                spawnSparks(e.pos, knockDir, 22, Color(0.55f, 1.25f, 1.75f, 1.0f), 200, 620);
                spawnFloatText(e.pos + Vec2(0, 34), "GUARD BREAK!", Color(0.45f, 1.35f, 1.75f, 1.0f), 0.68f);
                addStyle(40.0f, 2);
                renderer->addShockwave(e.pos, 180.0f, 0.32f, 0.025f);
            } else {
                // Clanked off shield!
                e.vel += knockDir * 110.0f;
                e.hitFlash = 0.5f;
                audio->play(SFX_HIT_ARMOR, 0.85f, rng.range(0.92f, 1.08f));
                spawnSparks(e.pos + fromAngle(e.facing) * 20.0f, -knockDir, 12, Color(1.4f, 1.2f, 0.6f, 1.0f));
                spawnFloatText(e.pos + Vec2(0, 26), "BLOCKED", Color(0.75f, 0.82f, 0.92f, 0.9f), 0.45f);
                return;
            }
        }
    }

    // Critical Multiplier + Executioner's Mark Boon
    if (crit) {
        float critMult = 1.55f + player.boonLevel(BoonType::ExecutionersMark) * 0.45f;
        dmg *= critMult;
        if (player.boonLevel(BoonType::VampiricEdge) > 0) {
            player.hp = std::min(player.maxHp, player.hp + 5.0f * player.boonLevel(BoonType::VampiricEdge));
        }
    }

    // Overdrive slight lifesteal
    if (player.isOverdrive() && fromPlayerMelee) {
        player.hp = std::min(player.maxHp, player.hp + 1.8f);
    }

    // Apply damage
    e.hp -= dmg;
    e.hitFlash = 1.0f;
    e.squash = 1.32f;

    // Executioner's Mark shatter below 22% HP (non-boss, or boss < 8%)
    bool executed = false;
    if (player.boonLevel(BoonType::ExecutionersMark) > 0 && e.hp > 0.0f) {
        float thresh = (e.type == EnemyType::Boss) ? 0.08f : 0.22f;
        if (e.hp / e.maxHp <= thresh) {
            e.hp = 0.0f;
            executed = true;
        }
    }

    float kbResist = (e.type == EnemyType::Boss) ? 0.14f : (e.type == EnemyType::Juggernaut ? 0.35f : 1.0f);
    e.vel += knockDir * (knockForce * kbResist);

    // Interrupt weak enemies on heavy/crit
    if (e.type == EnemyType::Stalker || e.type == EnemyType::Weaver) {
        if (e.state == EnemyState::Windup && (crit || knockForce > 350.0f)) {
            e.state = EnemyState::Recover;
            e.stateTimer = 0.0f;
            e.stateDur = 0.35f;
        }
    }

    // Wrath gain & Combo & Style
    if (!player.isOverdrive()) {
        float wrathGain = (fromPlayerMelee ? 4.8f : 2.6f) * (1.0f + player.boonLevel(BoonType::SoulSiphon) * 0.45f);
        player.wrath = std::min(player.maxWrath, player.wrath + wrathGain);
    }
    comboCount++;
    if (comboCount > maxCombo) maxCombo = comboCount;
    comboTimer = 3.2f;
    addStyle(crit ? 22.0f : 11.0f, fromPlayerMelee ? 0 : 1);
    score += (int)(dmg * (1.0f + styleRank * 0.4f));

    // Audio & Sparks & Blood & Damage Numbers
    float pan = clampf((e.pos.x - renderer->camPos.x) / 500.0f, -0.8f, 0.8f);
    audio->play(crit ? SFX_HIT_CRIT : SFX_HIT_LIGHT, crit ? 0.95f : 0.82f, rng.range(0.92f, 1.12f), pan);

    Color bloodCol = (e.type == EnemyType::Boss) ? Color(1.45f, 0.12f, 0.28f, 0.9f)
                   : (e.type == EnemyType::Weaver ? Color(0.95f, 0.22f, 1.35f, 0.9f)
                   : Color(1.25f, 0.14f, 0.18f, 0.9f));
    spawnSparks(e.pos, knockDir, crit ? 18 : 10, crit ? Color(1.65f, 1.35f, 0.38f, 1.0f) : Color(1.55f, 0.85f, 0.38f, 1.0f));
    spawnBlood(e.pos, knockDir, crit ? 12 : 6, bloodCol);

    char numBuf[32];
    std::snprintf(numBuf, sizeof(numBuf), "%d%s", (int)std::round(dmg), crit ? "!" : "");
    spawnFloatText(e.pos + Vec2(rng.range(-14, 14), 24), numBuf,
                   crit ? Color(1.65f, 1.35f, 0.28f, 1.0f) : Color(1.0f, 0.97f, 0.92f, 1.0f),
                   crit ? 0.68f : 0.48f);

    if (executed) {
        spawnFloatText(e.pos + Vec2(0, 44), "EXECUTION!", Color(1.65f, 0.25f, 0.22f, 1.0f), 0.72f);
    }

    if (e.hp <= 0.0f) {
        killEnemy(e, knockDir);
    }
}

void Game::killEnemy(Enemy& e, Vec2 hitDir) {
    e.alive = false;
    totalKills++;
    bool isBoss = (e.type == EnemyType::Boss);
    score += (isBoss ? 2500 : 120) * (1 + styleRank);
    addStyle(isBoss ? 150.0f : 28.0f, 4);

    audio->play(SFX_ENEMY_DEATH, isBoss ? 1.1f : 0.85f, isBoss ? 0.65f : rng.range(0.88f, 1.15f));
    spawnBlood(e.pos, hitDir, isBoss ? 48 : 18, isBoss ? Color(1.5f, 0.15f, 0.3f, 1.0f) : Color(1.2f, 0.12f, 0.18f, 0.95f));
    spawnSparks(e.pos, hitDir, isBoss ? 45 : 18, Color(1.65f, 0.65f, 0.25f, 1.0f), 180, 680);
    spawnRingFX(e.pos, 12.0f, isBoss ? 260.0f : 86.0f, isBoss ? 0.55f : 0.30f, Color(1.55f, 0.28f, 0.32f, 0.95f));

    // Persistent floor ichor decal
    if (decals.size() > 160) decals.erase(decals.begin());
    Decal dc;
    dc.pos = e.pos;
    dc.radius = isBoss ? 92.0f : rng.range(26.0f, 44.0f);
    dc.angle = rng.range(0.0f, TWO_PI);
    dc.col = (e.type == EnemyType::Weaver) ? Color(0.28f, 0.06f, 0.36f, 0.58f) : Color(0.32f, 0.03f, 0.05f, 0.62f);
    dc.kind = 0;
    decals.push_back(dc);

    if (isBoss) {
        bossActive = false;
        addHitstop(0.14f);
        addShake(0.95f);
        triggerRumble(1.0f, 0.45f);
        renderer->addShockwave(e.pos, 600.0f, 0.75f, 0.055f);
        renderer->invertAmt = 0.85f;
        renderer->flashColor = Color(1.0f, 0.95f, 0.85f, 1.0f);
        renderer->flashAmt = 0.65f;
        spawnFloatText(e.pos + Vec2(0, 50), "ARCHON VANQUISHED!", Color(1.65f, 1.32f, 0.35f, 1.0f), 0.92f);
        // Drop shower of orbs!
        for (int i = 0; i < 6; ++i) {
            PickupOrb o;
            o.pos = e.pos;
            o.vel = rng.unitCircle() * rng.range(120.0f, 260.0f);
            o.isHealth = (i < 3);
            orbs.push_back(o);
        }
    } else if (rng.next01() < 0.26f) {
        PickupOrb o;
        o.pos = e.pos;
        o.vel = rng.unitCircle() * 110.0f;
        o.isHealth = (player.hp < player.maxHp * 0.65f && rng.next01() < 0.55f);
        orbs.push_back(o);
    }
}

bool Game::checkPlayerParryOrDodge(Vec2 threatPos, float dmg, Enemy* attacker, Projectile* proj) {
    Player& p = player;
    // 1. Check Perfect Parry stance!
    if (p.action == PlayerAction::Parry && p.actionTimer <= 0.23f) {
        totalParries++;
        p.parryCooldown = 0.05f; // Instant chain-parry allowed like Sekiro!
        p.stamina = p.maxStamina;
        if (!p.isOverdrive()) {
            p.wrath = std::min(p.maxWrath, p.wrath + 22.0f * (1.0f + p.boonLevel(BoonType::SoulSiphon) * 0.45f));
        }
        p.iFrameTimer = 0.35f;

        audio->play(SFX_PARRY, 1.0f, rng.range(0.96f, 1.06f));
        addHitstop(0.088f);
        addShake(0.55f);
        triggerRumble(0.9f, 0.22f);
        renderer->addShockwave(p.pos, 380.0f, 0.45f, 0.044f);
        renderer->chromaticAmt = 0.85f;
        renderer->invertAmt = 0.65f; // Iconic 1-2 frame parry flash!
        renderer->flashColor = Color(1.6f, 1.4f, 0.7f, 1.0f);
        renderer->flashAmt = 0.38f;
        spawnSparks(lerp(p.pos, threatPos, 0.5f), normalize(threatPos - p.pos), 32, Color(1.75f, 1.48f, 0.48f, 1.0f), 240, 740);
        spawnRingFX(p.pos, 18.0f, 165.0f, 0.32f, Color(1.7f, 1.42f, 0.45f, 1.0f));
        spawnFloatText(p.pos + Vec2(0, 44), "PERFECT PARRY!", Color(1.7f, 1.42f, 0.38f, 1.0f), 0.78f);
        addStyle(75.0f, 3);

        // Stagger melee attacker + break shields!
        if (attacker && attacker->alive) {
            attacker->shielded = false;
            attacker->state = EnemyState::Staggered;
            attacker->stateTimer = 0.0f;
            attacker->stateDur = (attacker->type == EnemyType::Boss) ? 1.55f : 2.35f;
            attacker->vel = normalize(attacker->pos - p.pos) * 420.0f;
        }
        // Deflect projectile back!
        if (proj) {
            proj->fromPlayer = true;
            proj->deflected = true;
            Vec2 dir = normalize(threatPos - p.pos);
            // Aim toward nearest enemy if possible!
            Enemy* best = nullptr;
            float bestD = 900.0f;
            for (auto& e : enemies) {
                if (!e.alive || e.state == EnemyState::Spawn) continue;
                float d = dist(p.pos, e.pos);
                if (d < bestD) { bestD = d; best = &e; }
            }
            if (best) dir = normalize(best->pos - p.pos);
            proj->vel = dir * 880.0f;
            proj->damage = 75.0f;
            proj->life = proj->maxLife = 2.0f;
            proj->col = Color(1.7f, 1.38f, 0.35f, 1.0f);
        }

        // Iron Riposte Boon: Explosive shockwave damages all nearby foes!
        int riposteLv = p.boonLevel(BoonType::IronRiposte);
        if (riposteLv > 0) {
            spawnRingFX(p.pos, 20.0f, 230.0f, 0.36f, Color(1.65f, 1.15f, 0.28f, 1.0f));
            for (auto& e : enemies) {
                if (!e.alive || e.state == EnemyState::Spawn) continue;
                if (dist(p.pos, e.pos) < 230.0f) {
                    damageEnemy(e, 45.0f * riposteLv, normalize(e.pos - p.pos), 450.0f, true, true, false);
                }
            }
        }
        return true;
    }

    // 2. Check I-Frames (Dash / Judgment Cut)
    if (p.iFrameTimer > 0.0f) {
        return true;
    }

    (void)dmg;
    return false;
}

void Game::damagePlayer(float dmg, Vec2 hitDir, Enemy* attacker) {
    Player& p = player;
    if (checkPlayerParryOrDodge(attacker ? attacker->pos : (p.pos - hitDir * 40.0f), dmg, attacker, nullptr)) {
        return;
    }

    // Soul Barrier absorbs hit!
    if (p.hasBarrier) {
        p.hasBarrier = false;
        p.barrierTimer = 0.0f;
        p.iFrameTimer = 0.55f;
        audio->play(SFX_GUARD_BREAK, 0.9f, 1.25f);
        spawnRingFX(p.pos, 16.0f, 140.0f, 0.35f, Color(0.45f, 1.25f, 1.75f, 1.0f));
        spawnFloatText(p.pos + Vec2(0, 38), "AEGIS ABSORBED!", Color(0.45f, 1.25f, 1.75f, 1.0f), 0.65f);
        addShake(0.3f);
        return;
    }

    p.hp -= dmg;
    p.hitFlash = 1.0f;
    p.iFrameTimer = 0.62f;
    p.vel = hitDir * 360.0f;
    p.action = PlayerAction::Hurt;
    p.actionTimer = 0.0f;
    p.actionDuration = 0.18f;

    // Style penalty on hit
    comboCount = 0;
    stylePoints = std::max(0.0f, stylePoints - 130.0f);

    audio->play(SFX_PLAYER_HURT, 0.95f, 1.0f);
    addHitstop(0.055f);
    addShake(0.55f);
    triggerRumble(0.85f, 0.25f);
    renderer->chromaticAmt = 0.85f;
    renderer->flashColor = Color(1.2f, 0.1f, 0.14f, 1.0f);
    renderer->flashAmt = 0.42f;
    spawnBlood(p.pos, hitDir, 14, Color(1.35f, 0.12f, 0.18f, 0.95f));

    char buf[32];
    std::snprintf(buf, sizeof(buf), "-%d", (int)std::round(dmg));
    spawnFloatText(p.pos + Vec2(0, 32), buf, Color(1.55f, 0.25f, 0.25f, 1.0f), 0.68f);

    if (p.hp <= 0.0f) {
        p.hp = 0.0f;
        saveHighScore();
        screen = GameScreen::GameOver;
        audio->play(SFX_BOSS_ROAR, 0.9f, 0.72f);
        addShake(0.9f);
    }
}

// ==================== ENEMY & BOSS AI ====================

void Game::updateEnemies(float dt) {
    for (auto& e : enemies) {
        if (!e.alive) continue;

        if (e.delayedHp > e.hp) e.delayedHp = std::max(e.hp, e.delayedHp - e.maxHp * 0.45f * dt);
        if (e.hitFlash > 0.0f) e.hitFlash -= dt * 6.0f;
        e.squash = lerpf(e.squash, 1.0f, clampf(dt * 12.0f, 0.0f, 1.0f));
        if (e.attackCooldown > 0.0f) e.attackCooldown -= dt;

        e.stateTimer += dt;
        Vec2 toP = player.pos - e.pos;
        float d = len(toP);
        Vec2 dirP = (d > 1e-4f) ? (toP / d) : Vec2(1, 0);

        if (e.state == EnemyState::Spawn) {
            if (e.stateTimer >= e.stateDur) {
                e.state = EnemyState::Chase;
                e.stateTimer = 0.0f;
            }
            continue;
        }

        if (e.state == EnemyState::Staggered) {
            e.vel *= std::exp(-dt * 8.0f);
            e.pos += e.vel * dt;
            if (e.stateTimer >= e.stateDur) {
                e.state = EnemyState::Chase;
                e.stateTimer = 0.0f;
                e.attackCooldown = 0.65f;
            }
            goto clamp_enemy;
        }

        if (e.type == EnemyType::Boss) {
            updateBossAI(e, dt, toP, d);
            goto clamp_enemy;
        }

        // Standard Archetype Behaviors
        switch (e.state) {
            case EnemyState::Chase: {
                e.facing = lerpAngle(e.facing, toAngle(dirP), clampf(dt * 8.5f, 0.0f, 1.0f));
                e.bladeAngle = e.facing - 1.1f;

                float desiredRange = 75.0f;
                if (e.type == EnemyType::Halberdier) desiredRange = 108.0f;
                else if (e.type == EnemyType::Weaver) desiredRange = 340.0f;
                else if (e.type == EnemyType::Juggernaut) desiredRange = 138.0f;
                else if (e.type == EnemyType::Assassin) desiredRange = 240.0f;

                Vec2 moveVec = dirP;
                if (e.type == EnemyType::Weaver && d < 240.0f) {
                    // Orbit & kite!
                    moveVec = -dirP * 0.65f + perp(dirP) * 0.75f;
                } else if (e.type == EnemyType::Weaver && d < desiredRange) {
                    moveVec = perp(dirP) * 0.75f;
                }

                // Soft enemy-enemy separation
                Vec2 sep = {0, 0};
                for (auto& other : enemies) {
                    if (&other == &e || !other.alive) continue;
                    Vec2 diff = e.pos - other.pos;
                    float od = len(diff);
                    float minD = e.radius + other.radius + 14.0f;
                    if (od < minD && od > 0.01f) sep += (diff / od) * ((minD - od) / minD) * 180.0f;
                }

                e.vel = lerp(e.vel, moveVec * e.speed + sep, clampf(dt * 7.0f, 0.0f, 1.0f));
                e.pos += e.vel * dt;
                e.walkPhase += dt * len(e.vel) * 0.04f;

                // Trigger attack windup when in range
                if (e.attackCooldown <= 0.0f && d <= desiredRange + 40.0f) {
                    e.state = EnemyState::Windup;
                    e.stateTimer = 0.0f;
                    e.didAttackHit = false;
                    e.telegraphSoundPlayed = false;
                    e.targetPos = player.pos;

                    if (e.type == EnemyType::Stalker)     e.stateDur = 0.42f;
                    else if (e.type == EnemyType::Halberdier) e.stateDur = 0.64f;
                    else if (e.type == EnemyType::Weaver)     e.stateDur = 0.58f;
                    else if (e.type == EnemyType::Juggernaut) e.stateDur = 0.82f;
                    else if (e.type == EnemyType::Assassin) {
                        // Teleport behind player in violet smoke!
                        spawnRingFX(e.pos, 8.0f, 48.0f, 0.25f, Color(0.95f, 0.32f, 1.55f, 0.9f));
                        Vec2 behind = player.pos - fromAngle(player.facing) * 145.0f;
                        if (len(behind) > ARENA_RADIUS - 40.0f) behind = normalize(behind) * (ARENA_RADIUS - 40.0f);
                        e.pos = behind;
                        e.facing = toAngle(player.pos - e.pos);
                        e.targetPos = player.pos;
                        e.stateDur = 0.54f;
                        spawnRingFX(e.pos, 8.0f, 52.0f, 0.28f, Color(1.55f, 0.25f, 0.65f, 0.95f));
                    }
                }
                break;
            }

            case EnemyState::Windup: {
                e.vel *= std::exp(-dt * 12.0f);
                e.pos += e.vel * dt;
                if (e.stateTimer < e.stateDur * 0.55f) {
                    e.facing = lerpAngle(e.facing, toAngle(player.pos - e.pos), clampf(dt * 9.0f, 0.0f, 1.0f));
                    e.targetPos = player.pos;
                }
                e.bladeAngle = e.facing - 1.95f;

                if (!e.telegraphSoundPlayed && e.stateTimer >= e.stateDur * 0.45f) {
                    e.telegraphSoundPlayed = true;
                    float pan = clampf((e.pos.x - renderer->camPos.x) / 500.0f, -0.8f, 0.8f);
                    audio->play(SFX_ENEMY_TELEGRAPH, 0.58f, (e.type == EnemyType::Juggernaut) ? 0.72f : 1.08f, pan);
                }

                if (e.stateTimer >= e.stateDur) {
                    e.state = EnemyState::Attack;
                    e.stateTimer = 0.0f;
                    if (e.type == EnemyType::Stalker)         { e.stateDur = 0.22f; e.vel = fromAngle(e.facing) * 580.0f; }
                    else if (e.type == EnemyType::Halberdier) { e.stateDur = 0.26f; e.vel = fromAngle(e.facing) * 240.0f; }
                    else if (e.type == EnemyType::Weaver)     { e.stateDur = 0.20f; }
                    else if (e.type == EnemyType::Juggernaut) { e.stateDur = 0.30f; e.vel = fromAngle(e.facing) * 260.0f; }
                    else if (e.type == EnemyType::Assassin)   { e.stateDur = 0.20f; e.vel = fromAngle(e.facing) * 860.0f; }
                }
                break;
            }

            case EnemyState::Attack: {
                float u = clampf(e.stateTimer / std::max(e.stateDur, 0.001f), 0.0f, 1.0f);
                e.pos += e.vel * dt;
                e.vel *= std::exp(-dt * 6.5f);
                e.bladeAngle = lerpf(e.facing - 1.9f, e.facing + 1.8f, easeOutCubic(u));

                if (!e.didAttackHit && u >= 0.22f) {
                    e.didAttackHit = true;
                    if (e.type == EnemyType::Weaver) {
                        // Fire 3-orb hex spread (parryable/deflectable!)
                        int count = (wave >= 4) ? 3 : 1;
                        for (int k = 0; k < count; ++k) {
                            float spread = (count == 1) ? 0.0f : ((float)(k - 1) * 0.26f);
                            Projectile pr;
                            pr.pos = e.pos + fromAngle(e.facing + spread) * 24.0f;
                            pr.vel = fromAngle(e.facing + spread) * 380.0f;
                            pr.radius = 13.0f;
                            pr.damage = e.damage;
                            pr.life = pr.maxLife = 3.2f;
                            pr.fromPlayer = false;
                            pr.col = Color(1.35f, 0.25f, 1.65f, 1.0f);
                            projectiles.push_back(pr);
                        }
                        audio->play(SFX_SLASH_LIGHT, 0.65f, 1.35f);
                    } else if (e.type == EnemyType::Juggernaut) {
                        // Massive Ground Slam Shockwave!
                        Vec2 slamPos = e.pos + fromAngle(e.facing) * 48.0f;
                        audio->play(SFX_BOSS_SLAM, 0.85f, 1.05f);
                        addShake(0.38f);
                        renderer->addShockwave(slamPos, 240.0f, 0.4f, 0.032f);
                        spawnRingFX(slamPos, 16.0f, 138.0f, 0.35f, Color(1.6f, 0.55f, 0.18f, 1.0f));
                        spawnSparks(slamPos, {0, 1}, 18, Color(1.6f, 0.65f, 0.22f, 1.0f));
                        if (decals.size() > 160) decals.erase(decals.begin());
                        decals.push_back({slamPos, 78.0f, rng.range(0, TWO_PI), 0, 20.0f, Color(0.05f, 0.03f, 0.03f, 0.65f), 1});

                        if (dist(player.pos, slamPos) <= 135.0f + player.radius) {
                            damagePlayer(e.damage, normalize(player.pos - slamPos), &e);
                        }
                    } else {
                        // Melee arc check (Stalker, Halberdier, Assassin)
                        float range = (e.type == EnemyType::Halberdier) ? 124.0f : (e.type == EnemyType::Assassin ? 96.0f : 86.0f);
                        float halfArc = (e.type == EnemyType::Halberdier) ? 1.25f : 0.95f;
                        audio->play(SFX_SLASH_LIGHT, 0.65f, (e.type == EnemyType::Halberdier) ? 0.72f : 1.15f);
                        if (hitArcCircle(e.pos, e.facing, halfArc, range, player.pos, player.radius)) {
                            damagePlayer(e.damage, normalize(player.pos - e.pos), &e);
                        }
                    }
                }

                if (e.stateTimer >= e.stateDur) {
                    e.state = EnemyState::Recover;
                    e.stateTimer = 0.0f;
                    e.stateDur = (e.type == EnemyType::Juggernaut) ? 0.95f : 0.52f;
                    e.attackCooldown = rng.range(0.65f, 1.35f);
                }
                break;
            }

            case EnemyState::Recover: {
                e.vel *= std::exp(-dt * 10.0f);
                e.pos += e.vel * dt;
                if (e.stateTimer >= e.stateDur) {
                    e.state = EnemyState::Chase;
                    e.stateTimer = 0.0f;
                }
                break;
            }
            default: break;
        }

    clamp_enemy:
        float r = len(e.pos);
        if (r > ARENA_RADIUS - e.radius) {
            e.pos = (e.pos / r) * (ARENA_RADIUS - e.radius);
        }
    }

    // Remove dead enemies cleanly
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(), [](const Enemy& e){ return !e.alive; }), enemies.end());
}

void Game::updateBossAI(Enemy& e, float dt, Vec2 toP, float d) {
    Vec2 dirP = (d > 1e-4f) ? (toP / d) : Vec2(1, 0);

    // Phase 2 transition at 50% HP: BLOOD ECLIPSE!
    if (e.bossPhase == 1 && e.hp <= e.maxHp * 0.5f) {
        e.bossPhase = 2;
        e.speed = 205.0f;
        audio->play(SFX_BOSS_ROAR, 1.0f, 0.85f);
        addHitstop(0.09f);
        addShake(0.75f);
        renderer->addShockwave(e.pos, 560.0f, 0.65f, 0.052f);
        spawnRingFX(e.pos, 25.0f, 340.0f, 0.5f, Color(1.65f, 0.14f, 0.25f, 1.0f));
        waveBannerTitle = "PHASE II: BLOOD ECLIPSE";
        waveBannerSub = "MALAKOR UNLEASHES HIS WRATH";
        waveBannerTimer = 2.6f;

        // Summon 4 Crimson Lightning Pillars around player!
        for (int i = 0; i < 4; ++i) {
            HazardZone hz;
            hz.pos = player.pos + fromAngle(i * HALF_PI + rng.range(-0.3f, 0.3f)) * rng.range(95.0f, 220.0f);
            hz.radius = 86.0f;
            hz.triggerTime = 1.05f;
            hz.damage = 28.0f;
            hazards.push_back(hz);
        }
    }

    float spdMult = (e.bossPhase == 2) ? 1.24f : 1.0f;

    switch (e.state) {
        case EnemyState::Chase: {
            e.facing = lerpAngle(e.facing, toAngle(dirP), clampf(dt * 7.0f, 0.0f, 1.0f));
            e.bladeAngle = e.facing - 1.35f;
            e.vel = lerp(e.vel, dirP * e.speed, clampf(dt * 6.0f, 0.0f, 1.0f));
            e.pos += e.vel * dt;
            e.walkPhase += dt * len(e.vel) * 0.032f;

            if (e.attackCooldown <= 0.0f) {
                e.state = EnemyState::Windup;
                e.stateTimer = 0.0f;
                e.didAttackHit = false;
                e.telegraphSoundPlayed = false;
                e.bossComboCount = 0;

                // Choose pattern smartly by range!
                // 0 = Wide Greatsword Sweeps (2-3 hit combo), 1 = Eclipse Dash-Cleave, 2 = Void Nova (deflectable orbs!), 3 = Blood Slam + Pillars
                if (d < 210.0f) {
                    e.attackVariant = (rng.next01() < 0.65f) ? 0 : 3;
                } else {
                    float r = rng.next01();
                    e.attackVariant = (r < 0.45f) ? 1 : (r < 0.78f ? 2 : 3);
                }
                e.stateDur = (e.attackVariant == 1 ? 0.62f : (e.attackVariant == 3 ? 0.85f : 0.68f)) / spdMult;
                e.targetPos = player.pos;
            }
            break;
        }

        case EnemyState::Windup: {
            e.vel *= std::exp(-dt * 10.0f);
            e.pos += e.vel * dt;
            if (e.stateTimer < e.stateDur * 0.6f) {
                e.facing = lerpAngle(e.facing, toAngle(player.pos - e.pos), clampf(dt * 8.0f, 0.0f, 1.0f));
                e.targetPos = player.pos;
            }
            e.bladeAngle = e.facing - 2.15f;

            if (!e.telegraphSoundPlayed && e.stateTimer >= e.stateDur * 0.4f) {
                e.telegraphSoundPlayed = true;
                audio->play(SFX_ENEMY_TELEGRAPH, 0.85f, 0.82f);
            }

            if (e.stateTimer >= e.stateDur) {
                e.state = EnemyState::Attack;
                e.stateTimer = 0.0f;
                if (e.attackVariant == 0) {
                    e.stateDur = 0.28f / spdMult;
                    e.vel = fromAngle(e.facing) * 340.0f;
                } else if (e.attackVariant == 1) {
                    e.stateDur = 0.30f;
                    e.vel = fromAngle(e.facing) * 1020.0f;
                } else if (e.attackVariant == 2) {
                    e.stateDur = 0.35f;
                } else {
                    e.stateDur = 0.34f;
                    e.vel = fromAngle(e.facing) * 280.0f;
                }
            }
            break;
        }

        case EnemyState::Attack: {
            float u = clampf(e.stateTimer / std::max(e.stateDur, 0.001f), 0.0f, 1.0f);
            e.pos += e.vel * dt;
            e.vel *= std::exp(-dt * 6.0f);
            e.bladeAngle = lerpf(e.facing - 2.1f, e.facing + 2.0f, easeOutCubic(u));

            if (e.attackVariant == 1 && u < 0.8f) {
                // Boss Dash afterimages
                Afterimage ai;
                ai.pos = e.pos; ai.facing = e.facing; ai.bladeAngle = e.bladeAngle; ai.maxAge = 0.25f;
                ai.col = Color(1.55f, 0.16f, 0.28f, 0.55f);
                afterimages.push_back(ai);
            }

            if (!e.didAttackHit && u >= 0.24f) {
                e.didAttackHit = true;
                if (e.attackVariant == 0 || e.attackVariant == 1) {
                    audio->play(SFX_SLASH_HEAVY, 1.0f, 0.68f);
                    addShake(0.28f);
                    float range = (e.attackVariant == 1) ? 155.0f : 165.0f;
                    float halfArc = (e.attackVariant == 1) ? 1.15f : 1.45f;
                    if (hitArcCircle(e.pos, e.facing, halfArc, range, player.pos, player.radius)) {
                        damagePlayer(e.damage, normalize(player.pos - e.pos), &e);
                    }
                    // Send a crimson crescent in Phase 2!
                    if (e.bossPhase == 2) {
                        Projectile pr;
                        pr.pos = e.pos + fromAngle(e.facing) * 52.0f;
                        pr.vel = fromAngle(e.facing) * 520.0f;
                        pr.radius = 28.0f; pr.damage = 22.0f; pr.life = pr.maxLife = 2.0f;
                        pr.fromPlayer = false; pr.isCrescent = true; pr.angle = e.facing;
                        pr.col = Color(1.65f, 0.16f, 0.28f, 1.0f);
                        projectiles.push_back(pr);
                    }
                } else if (e.attackVariant == 2) {
                    // Radial Void Nova (all orbs deflectable!)
                    int n = (e.bossPhase == 2) ? 10 : 7;
                    for (int i = 0; i < n; ++i) {
                        float a = e.facing + (float)i * (TWO_PI / (float)n);
                        Projectile pr;
                        pr.pos = e.pos + fromAngle(a) * 44.0f;
                        pr.vel = fromAngle(a) * (e.bossPhase == 2 ? 410.0f : 340.0f);
                        pr.radius = 15.0f; pr.damage = 20.0f; pr.life = pr.maxLife = 3.5f;
                        pr.fromPlayer = false;
                        pr.col = Color(1.55f, 0.22f, 0.72f, 1.0f);
                        projectiles.push_back(pr);
                    }
                    audio->play(SFX_OVERDRIVE, 0.78f, 0.82f);
                    spawnRingFX(e.pos, 24.0f, 180.0f, 0.35f, Color(1.55f, 0.22f, 0.65f, 0.95f));
                } else {
                    // Cataclysm Slam + Lightning Pillars!
                    Vec2 slam = e.pos + fromAngle(e.facing) * 65.0f;
                    audio->play(SFX_BOSS_SLAM, 1.0f, 0.85f);
                    addShake(0.62f);
                    renderer->addShockwave(slam, 380.0f, 0.55f, 0.045f);
                    spawnRingFX(slam, 20.0f, 200.0f, 0.42f, Color(1.65f, 0.28f, 0.22f, 1.0f));
                    if (dist(player.pos, slam) <= 195.0f + player.radius) {
                        damagePlayer(e.damage * 1.25f, normalize(player.pos - slam), &e);
                    }
                    int pillars = (e.bossPhase == 2) ? 4 : 2;
                    for (int i = 0; i < pillars; ++i) {
                        HazardZone hz;
                        hz.pos = player.pos + rng.inDisk(200.0f);
                        if (len(hz.pos) > ARENA_RADIUS - 80.0f) hz.pos = normalize(hz.pos) * (ARENA_RADIUS - 80.0f);
                        hz.radius = 84.0f;
                        hz.triggerTime = 0.95f + i * 0.16f;
                        hz.damage = 26.0f;
                        hazards.push_back(hz);
                    }
                }
            }

            if (e.stateTimer >= e.stateDur) {
                // Chain combo follow-up on variant 0!
                int maxChain = (e.bossPhase == 2) ? 2 : 1;
                if (e.attackVariant == 0 && e.bossComboCount < maxChain) {
                    e.bossComboCount++;
                    e.state = EnemyState::Windup;
                    e.stateTimer = 0.0f;
                    e.stateDur = 0.36f / spdMult;
                    e.didAttackHit = false;
                    e.telegraphSoundPlayed = false;
                } else {
                    e.state = EnemyState::Recover;
                    e.stateTimer = 0.0f;
                    e.stateDur = (e.bossPhase == 2) ? 0.58f : 0.85f;
                    e.attackCooldown = (e.bossPhase == 2) ? 0.45f : 0.78f;
                }
            }
            break;
        }

        case EnemyState::Recover: {
            e.vel *= std::exp(-dt * 9.0f);
            e.pos += e.vel * dt;
            if (e.stateTimer >= e.stateDur) {
                e.state = EnemyState::Chase;
                e.stateTimer = 0.0f;
            }
            break;
        }
        default: break;
    }
}

// ==================== PROJECTILES, HAZARDS, ORBS & VFX ====================

void Game::updateProjectiles(float dt) {
    for (int i = (int)projectiles.size() - 1; i >= 0; --i) {
        auto& pr = projectiles[i];
        pr.pos += pr.vel * dt;
        pr.life -= dt;

        // Trail spark
        if (rng.next01() < dt * 35.0f) {
            Particle pt;
            pt.pos = pr.pos + rng.inDisk(pr.radius * 0.4f);
            pt.vel = -pr.vel * 0.15f + rng.inDisk(40.0f);
            pt.size = 3.5f;
            pt.maxAge = 0.18f;
            pt.col = pr.col;
            particles.push_back(pt);
        }

        bool dead = (pr.life <= 0.0f || len(pr.pos) > ARENA_RADIUS + 40.0f);

        if (!dead && pr.fromPlayer) {
            for (auto& e : enemies) {
                if (!e.alive || e.state == EnemyState::Spawn) continue;
                if (std::find(pr.hitIds.begin(), pr.hitIds.end(), e.id) != pr.hitIds.end()) continue;
                if (dist(pr.pos, e.pos) <= pr.radius + e.radius) {
                    pr.hitIds.push_back(e.id);
                    damageEnemy(e, pr.damage, normalize(pr.vel), pr.deflected ? 460.0f : 220.0f, pr.deflected, pr.deflected, false);
                    if (pr.deflected) {
                        spawnRingFX(pr.pos, 14.0f, 110.0f, 0.28f, Color(1.65f, 1.35f, 0.35f, 1.0f));
                        renderer->addShockwave(pr.pos, 180.0f, 0.32f, 0.025f);
                    }
                    if (!pr.piercing) { dead = true; break; }
                }
            }
        } else if (!dead && !pr.fromPlayer) {
            if (dist(pr.pos, player.pos) <= pr.radius + player.radius) {
                if (checkPlayerParryOrDodge(pr.pos, pr.damage, nullptr, &pr)) {
                    // Either deflected (now fromPlayer=true) or dodged through i-frames!
                } else {
                    damagePlayer(pr.damage, normalize(pr.vel), nullptr);
                    dead = true;
                }
            }
        }

        if (dead) projectiles.erase(projectiles.begin() + i);
    }
}

void Game::updateDelayedSlashes(float dt) {
    for (int i = (int)delayedSlashes.size() - 1; i >= 0; --i) {
        auto& ds = delayedSlashes[i];
        if (!ds.triggered) {
            ds.delay -= dt;
            if (ds.delay <= 0.0f) {
                ds.triggered = true;
                audio->play(SFX_SLASH_LIGHT, 0.72f, rng.range(1.25f, 1.55f));
                Vec2 mid = (ds.a + ds.b) * 0.5f;
                spawnSparks(mid, normalize(ds.b - ds.a), 10, ds.col, 140, 420);
                for (auto& e : enemies) {
                    if (!e.alive || e.state == EnemyState::Spawn) continue;
                    if (distPointSegment(e.pos, ds.a, ds.b) <= e.radius + 26.0f) {
                        damageEnemy(e, ds.damage, normalize(ds.b - ds.a), 180.0f, true, false, false);
                    }
                }
            }
        } else {
            ds.life -= dt;
            if (ds.life <= 0.0f) delayedSlashes.erase(delayedSlashes.begin() + i);
        }
    }
}

void Game::updateHazards(float dt) {
    for (int i = (int)hazards.size() - 1; i >= 0; --i) {
        auto& hz = hazards[i];
        hz.timer += dt;
        if (!hz.triggered && hz.timer >= hz.triggerTime) {
            hz.triggered = true;
            audio->play(SFX_LIGHTNING, 0.92f, 0.75f);
            addShake(0.32f);
            spawnLightning(hz.pos + Vec2(0, 460.0f), hz.pos, Color(1.65f, 0.25f, 0.35f, 1.0f));
            spawnRingFX(hz.pos, 14.0f, hz.radius * 1.25f, 0.30f, Color(1.65f, 0.25f, 0.32f, 1.0f));
            spawnSparks(hz.pos, {0, 1}, 16, Color(1.65f, 0.35f, 0.28f, 1.0f));
            if (dist(player.pos, hz.pos) <= hz.radius + player.radius * 0.6f) {
                damagePlayer(hz.damage, normalize(player.pos - hz.pos), nullptr);
            }
        } else if (hz.triggered) {
            hz.linger -= dt;
            if (hz.linger <= 0.0f) hazards.erase(hazards.begin() + i);
        }
    }
}

void Game::updateOrbs(float dt) {
    for (int i = (int)orbs.size() - 1; i >= 0; --i) {
        auto& o = orbs[i];
        o.age += dt;
        Vec2 toP = player.pos - o.pos;
        float d = len(toP);
        if (d < 210.0f && d > 1.0f) {
            o.vel += (toP / d) * (1600.0f * dt);
        }
        o.vel *= std::exp(-dt * 3.8f);
        o.pos += o.vel * dt;

        if (d < player.radius + 16.0f) {
            if (o.isHealth) {
                player.hp = std::min(player.maxHp, player.hp + 22.0f);
                spawnFloatText(player.pos + Vec2(0, 30), "+22 HP", Color(0.35f, 1.5f, 0.65f, 1.0f), 0.55f);
            } else {
                player.wrath = std::min(player.maxWrath, player.wrath + 20.0f);
                spawnFloatText(player.pos + Vec2(0, 30), "+WRATH", Color(1.55f, 0.42f, 1.25f, 1.0f), 0.52f);
            }
            audio->play(SFX_ORB_PICKUP, 0.72f, o.isHealth ? 1.1f : 1.35f);
            orbs.erase(orbs.begin() + i);
        } else if (o.age >= o.life) {
            orbs.erase(orbs.begin() + i);
        }
    }
}

void Game::updateParticlesAndFX(float dt) {
    for (int i = (int)particles.size() - 1; i >= 0; --i) {
        auto& pt = particles[i];
        pt.age += dt;
        if (pt.age >= pt.maxAge) {
            particles.erase(particles.begin() + i);
            continue;
        }
        pt.vel *= std::exp(-dt * pt.drag);
        pt.pos += pt.vel * dt;
    }

    for (int i = (int)afterimages.size() - 1; i >= 0; --i) {
        afterimages[i].age += dt;
        if (afterimages[i].age >= afterimages[i].maxAge) afterimages.erase(afterimages.begin() + i);
    }

    for (int i = (int)lightnings.size() - 1; i >= 0; --i) {
        lightnings[i].age += dt;
        if (lightnings[i].age >= lightnings[i].maxAge) lightnings.erase(lightnings.begin() + i);
    }

    for (int i = (int)floatTexts.size() - 1; i >= 0; --i) {
        auto& ft = floatTexts[i];
        ft.age += dt;
        ft.pos += ft.vel * dt;
        ft.vel *= std::exp(-dt * 4.5f);
        if (ft.age >= ft.maxAge) floatTexts.erase(floatTexts.begin() + i);
    }

    for (int i = (int)decals.size() - 1; i >= 0; --i) {
        decals[i].age += dt;
        if (decals[i].age >= decals[i].maxAge) decals.erase(decals.begin() + i);
    }
}

// ==================== JUICE & FX HELPERS ====================

void Game::addStyle(float pts, int category) {
    float mult = (category != lastActionCategory) ? 1.32f : 0.85f;
    lastActionCategory = category;
    stylePoints = std::min(699.0f, stylePoints + pts * mult);
}

void Game::addShake(float trauma) {
    cameraTrauma = std::min(1.0f, cameraTrauma + trauma);
}

void Game::addHitstop(float sec) {
    hitstopTimer = std::max(hitstopTimer, sec);
}

void Game::triggerRumble(float strength, float dur) {
    rumbleStrength = std::max(rumbleStrength, clampf(strength, 0.0f, 1.0f));
    rumbleTimer = std::max(rumbleTimer, dur);
}

void Game::spawnSparks(Vec2 pos, Vec2 dir, int count, Color col, float speedMin, float speedMax) {
    float baseA = toAngle(dir);
    for (int i = 0; i < count; ++i) {
        Particle p;
        p.pos = pos;
        float a = baseA + rng.range(-1.1f, 1.1f);
        p.vel = fromAngle(a) * rng.range(speedMin, speedMax);
        p.size = rng.range(2.2f, 4.8f);
        p.maxAge = rng.range(0.16f, 0.36f);
        p.drag = 5.5f;
        p.col = col;
        p.additive = true;
        p.streak = true;
        particles.push_back(p);
    }
}

void Game::spawnBlood(Vec2 pos, Vec2 dir, int count, Color col) {
    float baseA = toAngle(dir);
    for (int i = 0; i < count; ++i) {
        Particle p;
        p.pos = pos + rng.inDisk(8.0f);
        float a = baseA + rng.range(-0.95f, 0.95f);
        p.vel = fromAngle(a) * rng.range(90.0f, 360.0f);
        p.size = rng.range(3.5f, 8.0f);
        p.maxAge = rng.range(0.24f, 0.52f);
        p.drag = 6.2f;
        p.col = col;
        p.additive = false;
        particles.push_back(p);
    }
}

void Game::spawnRingFX(Vec2 pos, float startR, float endR, float dur, Color col) {
    Particle p;
    p.pos = pos;
    p.vel = {0, 0};
    p.size = startR;
    p.endSize = endR;
    p.maxAge = dur;
    p.col = col;
    p.additive = true;
    p.ring = true;
    particles.push_back(p);
}

void Game::spawnLightning(Vec2 from, Vec2 to, Color col) {
    LightningArc arc;
    arc.col = col;
    arc.maxAge = 0.22f;
    int segs = 7;
    Vec2 d = to - from;
    Vec2 n = perp(normalize(d));
    arc.pts.push_back(from);
    for (int i = 1; i < segs; ++i) {
        float t = (float)i / (float)segs;
        arc.pts.push_back(lerp(from, to, t) + n * rng.range(-24.0f, 24.0f));
    }
    arc.pts.push_back(to);
    lightnings.push_back(arc);
}

void Game::spawnFloatText(Vec2 pos, const std::string& txt, Color col, float scale) {
    FloatingText ft;
    ft.pos = pos;
    ft.vel = {rng.range(-28.0f, 28.0f), 85.0f};
    ft.text = txt;
    ft.col = col;
    ft.scale = scale;
    ft.maxAge = 0.88f;
    floatTexts.push_back(ft);
}
