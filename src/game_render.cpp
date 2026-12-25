#include "game.h"
#include <cmath>
#include <cstdio>
#include <algorithm>

static Color getStyleColor(int rank) {
    switch (rank) {
        case 0: return {0.65f, 0.70f, 0.78f, 1.0f}; // D
        case 1: return {0.35f, 0.85f, 1.00f, 1.0f}; // C
        case 2: return {0.32f, 1.00f, 0.65f, 1.0f}; // B
        case 3: return {1.00f, 0.85f, 0.25f, 1.0f}; // A
        case 4: return {1.00f, 0.52f, 0.18f, 1.0f}; // S
        case 5: return {1.00f, 0.24f, 0.42f, 1.0f}; // SS
        default: return {1.00f, 0.88f, 0.35f, 1.0f}; // SSS
    }
}

static const char* getStyleLetter(int rank) {
    static const char* letters[] = {"D", "C", "B", "A", "S", "SS", "SSS"};
    return letters[clampf((float)rank, 0.0f, 6.0f) > 6 ? 6 : std::max(0, std::min(6, rank))];
}

static const char* getStyleName(int rank) {
    static const char* names[] = {"DISMAL", "CRUEL", "BRUTAL", "ANARCHIC", "SAVAGE", "SSADISTIC", "SSSUPREME"};
    return names[std::max(0, std::min(6, rank))];
}

void Game::render(const InputState& in) {
    Renderer& r = *renderer;

    // 1. Register Dynamic Point Lights for the Procedural Gothic Stone Arena Shader
    for (auto& pr : props) {
        if (!pr.alive || !pr.isBrazier) continue;
        float flick = 0.86f + 0.14f * std::sin(timeSec * 9.5f + pr.flickerSeed) * std::cos(timeSec * 14.3f + pr.flickerSeed);
        r.addLight(pr.pos, 410.0f * flick, Color(1.35f, 0.52f, 0.16f, 1.0f), 1.35f * flick);
    }

    if (screen != GameScreen::Title && screen != GameScreen::HowToPlay) {
        Color pLight = player.isOverdrive() ? Color(1.55f, 0.28f, 0.22f, 1.0f)
                     : (player.perfectDodgeEmpower > 0.0f ? Color(1.45f, 1.25f, 0.35f, 1.0f)
                     : Color(0.28f, 0.88f, 1.35f, 1.0f));
        r.addLight(player.pos, player.isOverdrive() ? 390.0f : 270.0f, pLight, player.isOverdrive() ? 1.55f : 1.05f);

        for (auto& e : enemies) {
            if (!e.alive) continue;
            if (e.type == EnemyType::Boss) {
                r.addLight(e.pos, 420.0f, Color(1.45f, 0.15f, 0.28f, 1.0f), e.bossPhase == 2 ? 1.75f : 1.15f);
            } else if (e.state == EnemyState::Windup) {
                r.addLight(e.pos, 180.0f, Color(1.4f, 0.25f, 0.22f, 1.0f), 0.9f);
            }
        }
        for (auto& pr : projectiles) {
            r.addLight(pr.pos, 165.0f, pr.col, 0.85f);
        }
        for (auto& l : lightnings) {
            if (!l.pts.empty()) r.addLight(l.pts.back(), 240.0f, l.col, 1.3f * (1.0f - l.age / l.maxAge));
        }
    }

    // 2. Begin HDR World Render Pass
    float arenaEnergy = (screen == GameScreen::Title) ? 0.55f : clampf(0.25f + styleRank * 0.12f + (player.isOverdrive() ? 0.5f : 0.0f), 0.0f, 1.2f);
    float eclipseTint = (screen == GameScreen::Title) ? 0.65f : clampf((player.isOverdrive() ? 0.85f : 0.0f) + r.bossBloodGrade * 0.95f + (bossActive ? 0.4f : 0.0f), 0.0f, 1.0f);
    r.beginWorldPass(ARENA_RADIUS, arenaEnergy, eclipseTint);

    renderWorld(in);

    // 3. Run Dual-Pass Gaussian Bloom + Filmic Post-Process -> Begin Crisp UI Pass
    r.endWorldAndBeginUIPass();

    switch (screen) {
        case GameScreen::Title:      renderTitleScreen(in); break;
        case GameScreen::HowToPlay:  renderHowToPlay(in); break;
        case GameScreen::Playing:    renderHUD(in); renderCrosshair(in); break;
        case GameScreen::BoonSelect: renderHUD(in); renderBoonScreen(in); renderCrosshair(in); break;
        case GameScreen::Paused:     renderHUD(in); renderPauseScreen(in); renderCrosshair(in); break;
        case GameScreen::GameOver:   renderGameOverScreen(in); renderCrosshair(in); break;
    }

    r.endFrame();
}

// ==================== WORLD RENDERING ====================

void Game::renderWorld(const InputState& /*in*/) {
    Renderer& r = *renderer;

    // 1. Floor Decals (Ichor splatters, blast craters)
    renderDecals();

    // 2. Floor Danger Hazards & Enemy Telegraphs (under entities!)
    r.setBlend(BlendMode::Alpha);
    for (auto& hz : hazards) {
        float t = clampf(hz.timer / hz.triggerTime, 0.0f, 1.0f);
        if (!hz.triggered) {
            r.drawCircle(hz.pos, hz.radius, Color(0.85f, 0.08f, 0.16f, 0.14f + 0.18f * t), 0.05f);
            r.drawRing(hz.pos, hz.radius, 3.5f, Color(1.65f, 0.22f, 0.30f, 0.85f));
            r.drawRing(hz.pos, hz.radius * t, 3.0f, Color(1.75f, 0.55f, 0.35f, 0.92f));
        } else {
            float fade = clampf(hz.linger / 0.25f, 0.0f, 1.0f);
            r.setBlend(BlendMode::Additive);
            r.drawCircle(hz.pos, hz.radius * 1.1f, Color(1.65f, 0.28f, 0.32f, 0.75f * fade), 0.65f);
            r.setBlend(BlendMode::Alpha);
        }
    }

    // Enemy Attack Telegraphs on Ground
    if (screen != GameScreen::Title && screen != GameScreen::HowToPlay) {
        for (auto& e : enemies) {
            if (!e.alive || e.state != EnemyState::Windup) continue;
            float t = clampf(e.stateTimer / std::max(e.stateDur, 0.001f), 0.0f, 1.0f);
            Color warnCol = Color(1.55f, 0.18f, 0.22f, 0.42f + 0.45f * t);

            if (e.type == EnemyType::Juggernaut || (e.type == EnemyType::Boss && e.attackVariant == 3)) {
                float slamR = (e.type == EnemyType::Boss) ? 195.0f : 135.0f;
                Vec2 slamPos = e.pos + fromAngle(e.facing) * ((e.type == EnemyType::Boss) ? 65.0f : 48.0f);
                r.drawCircle(slamPos, slamR, Color(0.95f, 0.22f, 0.10f, 0.12f + 0.20f * t), 0.04f);
                r.drawRing(slamPos, slamR, 3.5f, warnCol);
                r.drawRing(slamPos, slamR * t, 3.0f, Color(1.65f, 0.65f, 0.20f, 0.85f));
            } else if (e.type == EnemyType::Assassin || (e.type == EnemyType::Boss && e.attackVariant == 1)) {
                float dashLen = (e.type == EnemyType::Boss) ? 310.0f : 195.0f;
                Vec2 endP = e.pos + fromAngle(e.facing) * dashLen;
                r.drawLine(e.pos, endP, 38.0f * (1.0f - 0.3f * t), Color(1.25f, 0.14f, 0.25f, 0.18f + 0.22f * t));
                r.drawLine(e.pos, endP, 3.5f, Color(1.7f, 0.35f, 0.45f, 0.85f * t));
            } else if (e.type != EnemyType::Weaver) {
                float range = (e.type == EnemyType::Boss) ? 165.0f : (e.type == EnemyType::Halberdier ? 124.0f : 86.0f);
                float halfA = (e.type == EnemyType::Boss) ? 1.45f : (e.type == EnemyType::Halberdier ? 1.25f : 0.95f);
                r.drawArc(e.pos, range, 0.18f, e.facing, halfA, warnCol, true);
            }
        }
    }

    // 3. Props (Braziers & Urns)
    renderProps();

    // 4. Pickup Orbs
    for (auto& o : orbs) {
        float bob = std::sin(timeSec * 6.0f + o.age * 4.0f) * 3.0f;
        Color oc = o.isHealth ? Color(0.28f, 1.55f, 0.58f, 1.0f) : Color(1.45f, 0.35f, 1.55f, 1.0f);
        r.setBlend(BlendMode::Additive);
        r.drawGlow(o.pos + Vec2(0, bob), 26.0f, oc.withA(0.65f));
        r.drawCircle(o.pos + Vec2(0, bob), 7.5f, oc, 0.08f);
        r.drawCircle(o.pos + Vec2(0, bob), 3.8f, Color(1.8f, 1.8f, 1.8f, 1.0f), 0.1f);
        r.setBlend(BlendMode::Alpha);
    }

    // 5. Afterimages (Dash / Judgment Cut / Boss Dash)
    r.setBlend(BlendMode::Additive);
    for (auto& ai : afterimages) {
        float fade = 1.0f - clampf(ai.age / ai.maxAge, 0.0f, 1.0f);
        Color c = ai.col.withA(ai.col.a * fade * fade);
        r.drawCircle(ai.pos, 18.0f, c, 0.15f);
        Vec2 f = fromAngle(ai.facing);
        r.drawLine(ai.pos + fromAngle(ai.bladeAngle) * 18.0f, ai.pos + fromAngle(ai.bladeAngle) * 86.0f, 5.5f, c, c.withA(0));
        r.drawCircle(ai.pos + f * 4.0f, 11.0f, c.mulRGB(1.2f), 0.2f);
    }
    r.setBlend(BlendMode::Alpha);

    // 6. Enemies & Player (only render live combat entities outside Title/HowToPlay)
    if (screen != GameScreen::Title && screen != GameScreen::HowToPlay) {
        for (auto& e : enemies) renderEnemy(e);
        renderPlayer();
    } else {
        // On Title Screen, render the Ronin standing heroically in the sanctuary center!
        player.pos = {0, -15};
        player.facing = -HALF_PI + std::sin(timeSec * 0.6f) * 0.25f;
        player.bladeAngle = player.facing - 1.35f;
        for (size_t i = 0; i < player.scarf.size(); ++i) {
            player.scarf[i] = player.pos + Vec2(-i * 11.0f, 4.0f + std::sin(timeSec * 4.2f - i * 0.52f) * (3.5f + i * 1.4f));
        }
        renderPlayer();
    }

    // 7. Projectiles, Delayed Anime Cross-Slashes, and Chain Lightning
    renderProjectiles();

    r.setBlend(BlendMode::Additive);
    for (auto& ds : delayedSlashes) {
        if (!ds.triggered) {
            // Telegraph shimmering razor thread
            r.drawLine(ds.a, ds.b, 2.2f, ds.col.withA(0.55f));
        } else {
            float fade = clampf(ds.life / 0.24f, 0.0f, 1.0f);
            r.drawLine(ds.a, ds.b, 16.0f * fade, ds.col.withA(0.65f * fade));
            r.drawLine(ds.a, ds.b, 5.0f * fade, Color(1.9f, 1.9f, 1.9f, fade));
        }
    }

    for (auto& l : lightnings) {
        float fade = 1.0f - clampf(l.age / l.maxAge, 0.0f, 1.0f);
        for (size_t i = 1; i < l.pts.size(); ++i) {
            r.drawLine(l.pts[i - 1], l.pts[i], 9.0f * fade, l.col.withA(0.55f * fade));
            r.drawLine(l.pts[i - 1], l.pts[i], 2.8f * fade, Color(1.9f, 1.95f, 2.0f, fade));
        }
    }

    // 8. Particles (Alpha first, then Additive streaks/rings!)
    r.setBlend(BlendMode::Alpha);
    for (auto& pt : particles) {
        if (pt.additive) continue;
        float t = clampf(pt.age / pt.maxAge, 0.0f, 1.0f);
        float sz = lerpf(pt.size, pt.endSize, t);
        r.drawCircle(pt.pos, std::max(sz, 0.5f), pt.col.withA(pt.col.a * (1.0f - t)), 0.12f);
    }

    r.setBlend(BlendMode::Additive);
    for (auto& pt : particles) {
        if (!pt.additive) continue;
        float t = clampf(pt.age / pt.maxAge, 0.0f, 1.0f);
        float alpha = pt.col.a * (1.0f - t * t);
        if (pt.ring) {
            float rad = lerpf(pt.size, pt.endSize, easeOutCubic(t));
            r.drawRing(pt.pos, rad, lerpf(10.0f, 1.5f, t), pt.col.withA(alpha), 0.06f);
        } else if (pt.streak) {
            Vec2 tail = pt.pos - pt.vel * 0.032f;
            r.drawLine(tail, pt.pos, pt.size * (1.0f - t * 0.6f), pt.col.withA(0.0f), pt.col.withA(alpha));
        } else {
            float sz = lerpf(pt.size, pt.endSize, t);
            r.drawCircle(pt.pos, std::max(sz, 0.5f), pt.col.withA(alpha), 0.45f);
        }
    }

    // Ambient Floating Temple Embers
    for (auto& em : embers) {
        float pulse = 0.55f + 0.45f * std::sin(timeSec * 3.5f + em.phase);
        r.drawGlow(em.pos, em.size * 3.2f, em.col.withA(0.28f * pulse));
        r.drawCircle(em.pos, em.size * 0.6f, em.col.mulRGB(1.3f).withA(0.85f * pulse), 0.2f);
    }

    // 9. World-Space Floating Combat Numbers & Popups
    r.setBlend(BlendMode::Alpha);
    for (auto& ft : floatTexts) {
        float t = clampf(ft.age / ft.maxAge, 0.0f, 1.0f);
        float pop = (t < 0.15f) ? lerpf(0.6f, 1.18f, t / 0.15f) : lerpf(1.18f, 0.95f, (t - 0.15f) / 0.85f);
        float alpha = (t > 0.65f) ? (1.0f - (t - 0.65f) / 0.35f) : 1.0f;
        r.drawTextShadow(ft.text, ft.pos.x, ft.pos.y, ft.scale * 42.0f * pop, ft.col.withA(alpha), 1, 2.2f);
    }
}

void Game::renderDecals() {
    Renderer& r = *renderer;
    r.setBlend(BlendMode::Alpha);
    for (auto& dc : decals) {
        float fade = (dc.age > dc.maxAge - 4.0f) ? clampf((dc.maxAge - dc.age) / 4.0f, 0.0f, 1.0f) : 1.0f;
        Color c = dc.col.withA(dc.col.a * fade);
        if (dc.kind == 1) {
            r.drawCircle(dc.pos, dc.radius, c, 0.55f);
            r.drawRing(dc.pos, dc.radius * 0.82f, 4.0f, Color(0.02f, 0.02f, 0.03f, c.a * 0.7f), 0.2f);
        } else {
            r.drawEllipse(dc.pos, dc.radius, dc.radius * 0.62f, dc.angle, c, 0.35f);
            r.drawCircle(dc.pos + fromAngle(dc.angle) * (dc.radius * 0.65f), dc.radius * 0.32f, c, 0.25f);
        }
    }
}

void Game::renderProps() {
    Renderer& r = *renderer;
    for (auto& pr : props) {
        if (!pr.alive) continue;
        r.setBlend(BlendMode::Alpha);
        // Contact shadow
        r.drawCircle(pr.pos + Vec2(4, -5), pr.radius * 1.15f, Color(0.0f, 0.0f, 0.0f, 0.45f), 0.35f);

        if (pr.isBrazier) {
            // Ornate Gothic Iron Brazier Pedestal with 4 iron prongs
            r.drawCircle(pr.pos, pr.radius * 1.05f, Color(0.11f, 0.11f, 0.15f, 1.0f), 0.06f);
            for (int k = 0; k < 4; ++k) {
                float a = k * HALF_PI + 0.785f;
                r.drawLine(pr.pos + fromAngle(a) * 14.0f, pr.pos + fromAngle(a) * (pr.radius + 7.0f), 5.5f, Color(0.24f, 0.22f, 0.26f, 1.0f));
            }
            r.drawRing(pr.pos, pr.radius, 4.5f, Color(0.32f, 0.26f, 0.24f, 1.0f), 0.06f);
            r.drawCircle(pr.pos, pr.radius * 0.72f, Color(0.22f, 0.06f, 0.03f, 1.0f), 0.12f);

            // Dancing Multi-Tongue HDR Fire!
            float f1 = std::sin(timeSec * 11.0f + pr.flickerSeed);
            float f2 = std::cos(timeSec * 15.0f + pr.flickerSeed * 1.7f);
            float f3 = std::sin(timeSec * 19.0f + pr.flickerSeed * 0.6f);
            r.setBlend(BlendMode::Additive);
            r.drawGlow(pr.pos, 105.0f + f1 * 12.0f, Color(1.55f, 0.42f, 0.10f, 0.48f));
            r.drawEllipse(pr.pos + Vec2(f1 * 3.5f, 5.0f + f2 * 3.0f), 11.0f, 18.0f + f3 * 3.0f, f1 * 0.18f, Color(1.65f, 0.45f, 0.10f, 0.92f), 0.52f);
            r.drawEllipse(pr.pos + Vec2(f2 * 2.5f, 7.0f), 7.5f, 12.0f, -f2 * 0.2f, Color(1.85f, 1.25f, 0.35f, 0.95f), 0.45f);
            r.drawCircle(pr.pos + Vec2(0, 3.0f), 5.5f, Color(2.0f, 1.85f, 1.2f, 0.95f), 0.35f);
            r.setBlend(BlendMode::Alpha);
        } else {
            // Breakable Ancient Soul Urn with Gold Rim & Glowing Rune Core
            r.drawCircle(pr.pos, pr.radius, Color(0.16f, 0.14f, 0.22f, 1.0f), 0.08f);
            r.drawRing(pr.pos, pr.radius, 3.0f, Color(0.72f, 0.56f, 0.28f, 0.9f), 0.08f);
            r.setBlend(BlendMode::Additive);
            r.drawGlow(pr.pos, pr.radius * 1.45f, Color(0.28f, 0.85f, 1.35f, 0.35f));
            r.drawGlint(pr.pos, pr.radius * 0.72f, timeSec * 0.6f, Color(0.45f, 1.25f, 1.65f, 0.85f));
            r.setBlend(BlendMode::Alpha);
        }
    }
}

void Game::renderPlayer() {
    Renderer& r = *renderer;
    const Player& p = player;
    Vec2 fwd = fromAngle(p.facing);
    Vec2 right = perp(fwd);

    // 1. Soft Ground Shadow
    r.setBlend(BlendMode::Alpha);
    r.drawEllipse(p.pos + Vec2(0, -8), 26.0f, 16.0f, 0.0f, Color(0.0f, 0.0f, 0.0f, 0.52f), 0.38f);

    // 2. Overdrive / Empowered Floor Aura
    if (p.isOverdrive() || p.perfectDodgeEmpower > 0.0f) {
        r.setBlend(BlendMode::Additive);
        Color auraC = p.isOverdrive() ? Color(1.6f, 0.25f, 0.22f, 0.55f) : Color(1.5f, 1.25f, 0.35f, 0.48f);
        r.drawGlow(p.pos, 72.0f + std::sin(timeSec * 12.0f) * 8.0f, auraC);
        r.drawRing(p.pos, 36.0f + std::sin(timeSec * 8.0f) * 3.0f, 2.8f, auraC.withA(0.85f));
        r.setBlend(BlendMode::Alpha);
    }

    // 3. Flowing Crimson Scarf Ribbon (seamless connected silk cloth strip!)
    Color scarfBase = p.isOverdrive() ? Color(1.65f, 0.28f, 0.16f, 0.95f) : Color(0.92f, 0.10f, 0.22f, 0.95f);
    Color scarfTip  = p.isOverdrive() ? Color(1.85f, 0.95f, 0.25f, 0.45f) : Color(0.45f, 0.04f, 0.10f, 0.45f);
    for (size_t i = 1; i < p.scarf.size(); ++i) {
        float t0 = (float)(i - 1) / (float)(p.scarf.size() - 1);
        float t1 = (float)i / (float)(p.scarf.size() - 1);
        Vec2 d0 = (i >= 2) ? normalize(p.scarf[i] - p.scarf[i - 2]) : normalize(p.scarf[i] - p.scarf[i - 1]);
        Vec2 d1 = (i + 1 < p.scarf.size()) ? normalize(p.scarf[i + 1] - p.scarf[i - 1]) : normalize(p.scarf[i] - p.scarf[i - 1]);
        Vec2 n0 = perp(d0) * lerpf(6.5f, 1.2f, t0);
        Vec2 n1 = perp(d1) * lerpf(6.5f, 1.2f, t1);
        Color c0 = lerpColor(scarfBase, scarfTip, t0);
        Color c1 = lerpColor(scarfBase, scarfTip, t1);
        r.pushQuad(p.scarf[i - 1] - n0, p.scarf[i] - n1, p.scarf[i] + n1, p.scarf[i - 1] + n0,
                   {0,0}, {1,0}, {1,1}, {0,1}, c0, c1, c1, c0, 0.0f);
    }

    // 4. HDR Luminous Blade Arc Ribbon Trail!
    if (p.bladeTrail.size() >= 2) {
        r.setBlend(BlendMode::Additive);
        for (size_t i = 1; i < p.bladeTrail.size(); ++i) {
            const auto& a = p.bladeTrail[i - 1];
            const auto& b = p.bladeTrail[i];
            float fa = 1.0f - clampf(a.age / a.maxAge, 0.0f, 1.0f);
            float fb = 1.0f - clampf(b.age / b.maxAge, 0.0f, 1.0f);
            Color caOut = a.col.withA(a.col.a * fa);
            Color cbOut = b.col.withA(b.col.a * fb);
            Color caIn  = a.col.withA(0.0f);
            Color cbIn  = b.col.withA(0.0f);
            // Outer glowing blade sweep quad
            r.pushQuad(a.hilt, a.tip, b.tip, b.hilt, {0,0}, {1,0}, {1,1}, {0,1}, caIn, caOut, cbOut, cbIn, 0.0f);
            // Razor white-hot leading edge line!
            r.drawLine(a.tip, b.tip, 4.5f * fb, Color(1.9f, 1.95f, 2.0f, fa * 0.9f), Color(1.9f, 1.95f, 2.0f, fb * 0.9f));
        }
        r.setBlend(BlendMode::Alpha);
    }

    // 5. Articulated Ronin Body (Feet, Armored Torso, Pauldrons, Visored Ronin Helm)
    Color flashAdd = (p.hitFlash > 0.05f) ? Color(1.8f, 1.8f, 1.8f, 1.0f) : Color(0, 0, 0, 0);
    auto tint = [&](Color base) {
        return (p.hitFlash > 0.05f) ? lerpColor(base, flashAdd, clampf(p.hitFlash, 0.0f, 1.0f)) : base;
    };

    // Animated striding boots
    float stride = std::sin(p.walkPhase) * 9.0f;
    r.drawCircle(p.pos + right * 8.0f + fwd * stride, 5.5f, tint({0.12f, 0.13f, 0.18f, 1.0f}), 0.1f);
    r.drawCircle(p.pos - right * 8.0f - fwd * stride, 5.5f, tint({0.12f, 0.13f, 0.18f, 1.0f}), 0.1f);

    // Armored Torso + Glowing Trim
    float bodyW = 28.0f * p.squash;
    float bodyH = 22.0f / p.squash;
    r.drawRoundedBox(p.pos, bodyH, bodyW, p.facing, 8.0f, tint({0.14f, 0.15f, 0.22f, 1.0f}));
    // Shoulder Pauldrons
    r.drawEllipse(p.pos + right * 13.0f, 8.5f, 6.0f, p.facing + 0.35f, tint({0.22f, 0.24f, 0.34f, 1.0f}), 0.08f);
    r.drawEllipse(p.pos - right * 13.0f, 8.5f, 6.0f, p.facing - 0.35f, tint({0.22f, 0.24f, 0.34f, 1.0f}), 0.08f);

    // Ronin Helm / Dark Conical Kasa + Glowing Cyan/Crimson Eye-Visor
    r.drawCircle(p.pos + fwd * 2.0f, 13.5f, tint({0.09f, 0.10f, 0.15f, 1.0f}), 0.06f);
    r.drawRing(p.pos + fwd * 2.0f, 13.5f, 2.4f, p.isOverdrive() ? Color(1.6f, 0.35f, 0.25f, 1.0f) : Color(0.32f, 1.15f, 1.65f, 0.9f), 0.06f);
    // Glowing Eye Visor Slit
    Color eyeC = p.isOverdrive() ? Color(1.85f, 0.32f, 0.22f, 1.0f) : Color(0.45f, 1.55f, 1.95f, 1.0f);
    r.drawLine(p.pos + fwd * 10.5f - right * 5.0f, p.pos + fwd * 10.5f + right * 5.0f, 3.0f, eyeC);

    // 6. Oversized Luminous Odachi / Katana
    Vec2 bDir = fromAngle(p.bladeAngle);
    Vec2 bPerp = perp(bDir);
    Vec2 hilt = p.pos + bDir * 14.0f;
    Vec2 guard = p.pos + bDir * 24.0f;
    float bLen = (p.action == PlayerAction::HeavySlash || p.action == PlayerAction::JudgmentDash) ? 94.0f : 80.0f;
    Vec2 tip = p.pos + bDir * bLen;

    // Hilt & Golden Tsuba Guard
    r.drawLine(hilt, guard, 4.2f, Color(0.28f, 0.12f, 0.14f, 1.0f));
    r.drawLine(guard - bPerp * 7.5f, guard + bPerp * 7.5f, 3.4f, Color(1.35f, 1.05f, 0.35f, 1.0f));

    // Tapered Steel Blade + Luminous Cutting Edge
    Color edgeCol = p.isOverdrive() ? Color(1.75f, 0.32f, 0.22f, 1.0f)
                  : (p.chargeTime >= 0.42f || p.perfectDodgeEmpower > 0.0f ? Color(1.75f, 1.42f, 0.38f, 1.0f)
                  : Color(0.45f, 1.38f, 1.85f, 1.0f));
    r.pushTri(guard - bPerp * 3.8f, guard + bPerp * 2.2f, tip,
              Color(0.28f, 0.32f, 0.42f, 1.0f), Color(0.85f, 0.92f, 1.0f, 1.0f), Color(1.6f, 1.65f, 1.75f, 1.0f));
    r.setBlend(BlendMode::Additive);
    r.drawLine(guard + bPerp * 1.5f, tip, 3.2f, edgeCol.withA(0.85f), Color(1.9f, 1.95f, 2.0f, 1.0f));

    // Parry Stance Golden Guard Halo!
    if (p.action == PlayerAction::Parry) {
        r.drawArc(p.pos, 46.0f, 0.76f, p.facing, 1.15f, Color(1.7f, 1.38f, 0.42f, 0.92f), false);
    }

    // Charge Glint Star when Heavy Judgment Cut is Ready!
    if (p.action == PlayerAction::HeavyCharge) {
        float cRatio = clampf(p.chargeTime / 0.42f, 0.0f, 1.0f);
        r.drawRing(p.pos, lerpf(56.0f, 24.0f, cRatio), 2.5f,
                   cRatio >= 1.0f ? Color(1.75f, 1.4f, 0.38f, 0.95f) : Color(0.4f, 1.15f, 1.65f, 0.75f));
        if (cRatio >= 1.0f) {
            r.drawGlint(guard, 44.0f + std::sin(timeSec * 24.0f) * 6.0f, timeSec * 2.0f, Color(1.85f, 1.55f, 0.52f, 1.0f));
        }
    }

    // Aegis Soul Barrier Ring!
    if (p.hasBarrier) {
        r.drawRing(p.pos, 36.0f, 2.8f, Color(0.45f, 1.35f, 1.85f, 0.8f));
        r.drawGlow(p.pos, 42.0f, Color(0.3f, 0.95f, 1.45f, 0.22f));
    }
    r.setBlend(BlendMode::Alpha);
}

void Game::renderEnemy(const Enemy& e) {
    Renderer& r = *renderer;
    Vec2 fwd = fromAngle(e.facing);
    Vec2 right = perp(fwd);

    float spawnScale = (e.state == EnemyState::Spawn) ? easeOutCubic(clampf(e.stateTimer / std::max(e.stateDur, 0.01f), 0.0f, 1.0f)) : 1.0f;
    float R = e.radius * spawnScale;

    auto tint = [&](Color base) {
        if (e.hitFlash > 0.05f) return lerpColor(base, Color(1.9f, 1.9f, 1.9f, 1.0f), clampf(e.hitFlash, 0.0f, 1.0f));
        if (e.state == EnemyState::Staggered) return lerpColor(base, Color(1.3f, 1.1f, 0.45f, 1.0f), 0.35f);
        return base;
    };

    // Contact shadow
    r.setBlend(BlendMode::Alpha);
    r.drawEllipse(e.pos + Vec2(0, -R * 0.38f), R * 1.2f, R * 0.7f, 0.0f, Color(0.0f, 0.0f, 0.0f, 0.5f), 0.38f);

    if (e.type == EnemyType::Boss) {
        // ========== MALAKOR, THE ECLIPSE ARCHON ==========
        bool p2 = (e.bossPhase >= 2);
        Color coreCol = p2 ? Color(1.85f, 0.16f, 0.26f, 1.0f) : Color(1.45f, 0.25f, 0.65f, 1.0f);

        // Rotating Sacred Dark-Sun Halo behind Boss!
        r.setBlend(BlendMode::Additive);
        r.drawGlow(e.pos, 115.0f, coreCol.withA(p2 ? 0.55f : 0.35f));
        r.drawRing(e.pos, 64.0f, 3.5f, coreCol.withA(0.85f));
        for (int i = 0; i < 8; ++i) {
            float a = timeSec * (p2 ? 1.8f : 0.9f) + i * (PI * 0.25f);
            Vec2 sp = e.pos + fromAngle(a) * 64.0f;
            r.drawCircle(sp, 5.0f, coreCol, 0.25f);
        }
        r.setBlend(BlendMode::Alpha);

        // Sweeping dark mantle
        Vec2 back = e.pos - fwd * 22.0f;
        r.pushTri(e.pos - right * 32.0f, e.pos + right * 32.0f, back - fwd * 30.0f + right * std::sin(timeSec * 5.0f) * 10.0f,
                  tint({0.14f, 0.06f, 0.10f, 0.95f}), tint({0.14f, 0.06f, 0.10f, 0.95f}), Color(0.04f, 0.02f, 0.04f, 0.2f));

        // Armored Lord Body + Massive Spiked Pauldrons
        r.drawRoundedBox(e.pos, R * 1.15f, R * 1.55f * e.squash, e.facing, 14.0f, tint({0.12f, 0.10f, 0.16f, 1.0f}));
        r.drawEllipse(e.pos + right * 32.0f, 18.0f, 12.0f, e.facing + 0.4f, tint({0.22f, 0.16f, 0.26f, 1.0f}), 0.08f);
        r.drawEllipse(e.pos - right * 32.0f, 18.0f, 12.0f, e.facing - 0.4f, tint({0.22f, 0.16f, 0.26f, 1.0f}), 0.08f);

        // Horned Obsidian Crown & Burning Eyes
        r.drawCircle(e.pos + fwd * 4.0f, 20.0f, tint({0.07f, 0.06f, 0.10f, 1.0f}), 0.06f);
        r.drawLine(e.pos + right * 14.0f, e.pos + right * 32.0f - fwd * 12.0f, 6.0f, tint({0.28f, 0.12f, 0.18f, 1.0f}));
        r.drawLine(e.pos - right * 14.0f, e.pos - right * 32.0f - fwd * 12.0f, 6.0f, tint({0.28f, 0.12f, 0.18f, 1.0f}));
        r.drawCircle(e.pos + fwd * 14.0f + right * 6.0f, 3.8f, coreCol, 0.15f);
        r.drawCircle(e.pos + fwd * 14.0f - right * 6.0f, 3.8f, coreCol, 0.15f);

        // Colossal Eclipse Greatsword
        Vec2 bDir = fromAngle(e.bladeAngle);
        Vec2 bPerp = perp(bDir);
        Vec2 hilt = e.pos + bDir * 28.0f;
        Vec2 tip = e.pos + bDir * 145.0f;
        r.pushTri(hilt - bPerp * 11.0f, hilt + bPerp * 11.0f, tip,
                  tint({0.14f, 0.12f, 0.18f, 1.0f}), tint({0.26f, 0.16f, 0.24f, 1.0f}), coreCol);
        r.setBlend(BlendMode::Additive);
        r.drawLine(hilt, tip, 4.5f, coreCol, Color(1.9f, 1.85f, 1.85f, 1.0f));
        r.setBlend(BlendMode::Alpha);
    } else if (e.type == EnemyType::Stalker) {
        // Fast Ash Stalker Demon (spiked back silhouette, swept horns, twin glowing claws)
        r.pushTri(e.pos - right * (R * 0.7f), e.pos + right * (R * 0.7f), e.pos - fwd * (R * 1.45f),
                  tint({0.14f, 0.09f, 0.14f, 1.0f}), tint({0.14f, 0.09f, 0.14f, 1.0f}), tint({0.06f, 0.04f, 0.08f, 0.8f}));
        r.drawEllipse(e.pos, R * 1.1f * e.squash, R * 0.82f, e.facing, tint({0.16f, 0.10f, 0.16f, 1.0f}), 0.08f);
        r.drawRing(e.pos, R * 0.78f, 2.4f, Color(0.95f, 0.22f, 0.16f, 0.65f), 0.1f);
        r.drawCircle(e.pos + fwd * 9.0f, R * 0.52f, tint({0.10f, 0.07f, 0.12f, 1.0f}), 0.08f);
        // Swept demon horns + blazing amber twin claws
        r.drawLine(e.pos + fwd * 6.0f + right * 7.0f, e.pos - fwd * 8.0f + right * 16.0f, 3.2f, tint({0.35f, 0.18f, 0.22f, 1.0f}));
        r.drawLine(e.pos + fwd * 6.0f - right * 7.0f, e.pos - fwd * 8.0f - right * 16.0f, 3.2f, tint({0.35f, 0.18f, 0.22f, 1.0f}));
        r.pushTri(e.pos + fwd * 8.0f + right * 10.0f, e.pos + fwd * 14.0f + right * 16.0f, e.pos + fwd * 32.0f + right * 13.0f,
                  Color(0.5f, 0.15f, 0.1f, 1.0f), Color(1.55f, 0.45f, 0.15f, 1.0f), Color(1.9f, 0.85f, 0.28f, 1.0f));
        r.pushTri(e.pos + fwd * 8.0f - right * 10.0f, e.pos + fwd * 14.0f - right * 16.0f, e.pos + fwd * 32.0f - right * 13.0f,
                  Color(0.5f, 0.15f, 0.1f, 1.0f), Color(1.55f, 0.45f, 0.15f, 1.0f), Color(1.9f, 0.85f, 0.28f, 1.0f));
        r.drawCircle(e.pos + fwd * 14.0f + right * 4.5f, 2.8f, Color(1.85f, 0.72f, 0.20f, 1.0f), 0.15f);
        r.drawCircle(e.pos + fwd * 14.0f - right * 4.5f, 2.8f, Color(1.85f, 0.72f, 0.20f, 1.0f), 0.15f);
    } else if (e.type == EnemyType::Halberdier) {
        // Shielded Iron Vanguard
        r.drawRoundedBox(e.pos, R * 1.2f, R * 1.45f * e.squash, e.facing, 9.0f, tint({0.20f, 0.24f, 0.30f, 1.0f}));
        r.drawCircle(e.pos, R * 0.58f, tint({0.12f, 0.15f, 0.20f, 1.0f}), 0.06f);
        r.drawLine(e.pos + fwd * 10.0f - right * 6.0f, e.pos + fwd * 10.0f + right * 6.0f, 3.0f, Color(1.55f, 0.32f, 0.22f, 1.0f));
        // Halberd Polearm
        Vec2 hDir = fromAngle(e.bladeAngle);
        r.drawLine(e.pos - hDir * 24.0f, e.pos + hDir * 95.0f, 4.5f, Color(0.45f, 0.48f, 0.55f, 1.0f));
        r.drawEllipse(e.pos + hDir * 85.0f, 14.0f, 7.0f, e.bladeAngle + 0.5f, Color(1.1f, 0.95f, 0.85f, 1.0f), 0.06f);
        // Front Energy Shield Arc!
        if (e.shielded) {
            r.setBlend(BlendMode::Additive);
            r.drawArc(e.pos, R + 12.0f, 0.78f, e.facing, 1.05f, Color(0.45f, 1.25f, 1.85f, 0.92f), false);
            r.setBlend(BlendMode::Alpha);
        }
    } else if (e.type == EnemyType::Weaver) {
        // Floating Hex Acolyte
        float hover = std::sin(timeSec * 5.0f + e.id) * 4.5f;
        Vec2 p = e.pos + Vec2(0, hover);
        r.drawCircle(p, R * 0.92f, tint({0.16f, 0.08f, 0.24f, 1.0f}), 0.08f);
        r.drawRing(p, R * 0.92f, 3.0f, Color(1.15f, 0.35f, 1.65f, 0.9f), 0.06f);
        r.drawCircle(p + fwd * 8.0f, 4.5f, Color(1.65f, 0.45f, 1.85f, 1.0f), 0.2f);
        // Orbiting hex crystals
        r.setBlend(BlendMode::Additive);
        for (int k = 0; k < 2; ++k) {
            float a = timeSec * 3.8f + k * PI + e.id;
            r.drawCircle(p + fromAngle(a) * (R + 10.0f), 5.0f, Color(1.35f, 0.35f, 1.75f, 0.95f), 0.25f);
        }
        r.setBlend(BlendMode::Alpha);
    } else if (e.type == EnemyType::Juggernaut) {
        // Towering Molten Brute
        r.drawRoundedBox(e.pos, R * 1.25f, R * 1.55f * e.squash, e.facing, 12.0f, tint({0.20f, 0.13f, 0.12f, 1.0f}));
        r.drawRing(e.pos, R * 0.72f, 4.0f, Color(1.55f, 0.45f, 0.12f, 0.85f), 0.1f);
        r.drawCircle(e.pos + fwd * 12.0f + right * 7.0f, 3.8f, Color(1.75f, 0.65f, 0.15f, 1.0f), 0.15f);
        r.drawCircle(e.pos + fwd * 12.0f - right * 7.0f, 3.8f, Color(1.75f, 0.65f, 0.15f, 1.0f), 0.15f);
        // Molten Great-Hammer
        Vec2 hDir = fromAngle(e.bladeAngle);
        r.drawLine(e.pos, e.pos + hDir * 72.0f, 7.0f, Color(0.28f, 0.22f, 0.22f, 1.0f));
        r.drawRoundedBox(e.pos + hDir * 72.0f, 24.0f, 42.0f, e.bladeAngle, 5.0f, Color(1.45f, 0.42f, 0.14f, 1.0f));
    } else if (e.type == EnemyType::Assassin) {
        // Violet Phantom Shinobi
        r.drawEllipse(e.pos, R * 1.05f, R * 0.78f, e.facing, tint({0.14f, 0.08f, 0.20f, 0.95f}), 0.08f);
        r.drawCircle(e.pos + fwd * 4.0f, R * 0.55f, tint({0.09f, 0.06f, 0.14f, 1.0f}), 0.06f);
        r.drawLine(e.pos + fwd * 9.0f - right * 5.0f, e.pos + fwd * 9.0f + right * 5.0f, 3.0f, Color(1.75f, 0.25f, 0.55f, 1.0f));
        // Twin crimson daggers
        Vec2 d1 = fromAngle(e.facing + 0.55f);
        Vec2 d2 = fromAngle(e.facing - 0.55f);
        r.drawLine(e.pos + d1 * 12.0f, e.pos + d1 * 48.0f, 3.5f, Color(1.65f, 0.22f, 0.55f, 1.0f));
        r.drawLine(e.pos + d2 * 12.0f, e.pos + d2 * 48.0f, 3.5f, Color(1.65f, 0.22f, 0.55f, 1.0f));
    }

    // Cross Glint Star right before enemy strikes (Parry timing cue!)
    if (e.state == EnemyState::Windup && e.stateTimer >= e.stateDur * 0.48f) {
        float gt = clampf((e.stateTimer - e.stateDur * 0.48f) / (e.stateDur * 0.52f), 0.0f, 1.0f);
        r.setBlend(BlendMode::Additive);
        r.drawGlint(e.pos + fwd * (R + 8.0f), (26.0f + 22.0f * gt) * (e.type == EnemyType::Boss ? 1.6f : 1.0f),
                    timeSec * 3.0f, Color(1.9f, 1.25f, 0.35f, 1.0f));
        r.setBlend(BlendMode::Alpha);
    }

    // Staggered / Guard-Broken Dizzy Golden Halo!
    if (e.state == EnemyState::Staggered) {
        r.setBlend(BlendMode::Additive);
        r.drawRing(e.pos, R + 14.0f, 3.0f, Color(1.75f, 1.42f, 0.35f, 0.9f));
        r.setBlend(BlendMode::Alpha);
    }

    // Clean Compact Floating Health Bar (for damaged non-boss enemies)
    if (e.type != EnemyType::Boss && e.hp < e.maxHp && e.state != EnemyState::Spawn) {
        float bw = R * 2.1f;
        float bh = 5.5f;
        Vec2 bp = e.pos + Vec2(0, R + 16.0f);
        r.drawRoundedBox(bp, bw + 3.0f, bh + 3.0f, 0.0f, 2.0f, Color(0.03f, 0.03f, 0.05f, 0.85f));
        float delFrac = clampf(e.delayedHp / e.maxHp, 0.0f, 1.0f);
        float hpFrac = clampf(e.hp / e.maxHp, 0.0f, 1.0f);
        if (delFrac > 0.01f) {
            r.drawRoundedBox(bp - Vec2(bw * (1.0f - delFrac) * 0.5f, 0), bw * delFrac, bh, 0.0f, 1.5f, Color(0.95f, 0.92f, 0.85f, 0.9f));
        }
        if (hpFrac > 0.01f) {
            r.drawRoundedBox(bp - Vec2(bw * (1.0f - hpFrac) * 0.5f, 0), bw * hpFrac, bh, 0.0f, 1.5f, Color(1.35f, 0.22f, 0.26f, 1.0f));
        }
    }
}

void Game::renderProjectiles() {
    Renderer& r = *renderer;
    r.setBlend(BlendMode::Additive);
    for (auto& pr : projectiles) {
        float fade = clampf(pr.life / 0.18f, 0.0f, 1.0f);
        if (pr.isCrescent) {
            r.drawArc(pr.pos, pr.radius * 1.45f, 0.52f, pr.angle, 1.08f, pr.col.withA(fade), false);
            r.drawGlow(pr.pos, pr.radius * 1.4f, pr.col.withA(0.35f * fade));
        } else {
            r.drawGlow(pr.pos, pr.radius * 2.4f, pr.col.withA(0.55f * fade));
            r.drawCircle(pr.pos, pr.radius, pr.col.withA(fade), 0.14f);
            r.drawCircle(pr.pos, pr.radius * 0.48f, Color(1.9f, 1.9f, 1.95f, fade), 0.2f);
        }
    }
    r.setBlend(BlendMode::Alpha);
}

// ==================== AAA HUD & MENUS ====================

void Game::renderHUD(const InputState& /*in*/) {
    Renderer& r = *renderer;
    float W = (float)r.screenW;
    float H = (float)r.screenH;

    // 1. TOP-LEFT: Angled Health Bar + Stamina Pips + Wrath Gauge
    float bx = 34.0f, by = 28.0f;
    float hpW = 290.0f, hpH = 20.0f;

    // Dark glass backdrop plate
    r.drawUIRect(bx - 12.0f, by - 10.0f, hpW + 46.0f, 102.0f, 8.0f, Color(0.04f, 0.045f, 0.07f, 0.72f));
    r.drawUIRect(bx - 12.0f, by - 10.0f, hpW + 46.0f, 102.0f, 8.0f, Color(0.28f, 0.34f, 0.48f, 0.35f), 1.5f);

    // HP Bar Track + Delayed White Bar + Crimson Gradient Fill
    r.drawUIParallelogram(bx, by, hpW, hpH, 8.0f, Color(0.08f, 0.07f, 0.10f, 0.95f), Color(0.08f, 0.07f, 0.10f, 0.95f));
    float delPct = clampf(player.delayedHp / player.maxHp, 0.0f, 1.0f);
    float hpPct  = clampf(player.hp / player.maxHp, 0.0f, 1.0f);
    if (delPct > 0.005f) {
        r.drawUIParallelogram(bx, by, hpW * delPct, hpH, 8.0f, Color(0.95f, 0.92f, 0.85f, 0.92f), Color(0.95f, 0.92f, 0.85f, 0.92f));
    }
    if (hpPct > 0.005f) {
        r.drawUIParallelogram(bx, by, hpW * hpPct, hpH, 8.0f, Color(0.82f, 0.11f, 0.18f, 1.0f), Color(1.0f, 0.28f, 0.24f, 1.0f));
    }
    if (player.hasBarrier) {
        r.drawUIRect(bx - 2.0f, by - 2.0f, hpW + 12.0f, hpH + 4.0f, 4.0f, Color(0.35f, 0.92f, 1.0f, 0.9f), 2.0f);
    }

    char hpTxt[32];
    std::snprintf(hpTxt, sizeof(hpTxt), "%d / %d", (int)std::ceil(player.hp), (int)player.maxHp);
    r.drawTextShadow(hpTxt, bx + 14.0f, by + 1.0f, 18.0f, Color(1.0f, 0.98f, 0.96f, 0.95f), 0, 1.5f);

    // Stamina / Shadow Dash Pips (3 sleek bars)
    float sy = by + 29.0f;
    float pipW = (hpW - 16.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        float px = bx + i * (pipW + 8.0f);
        float fill = clampf(player.stamina - (float)i, 0.0f, 1.0f);
        r.drawUIParallelogram(px, sy, pipW, 9.0f, 5.0f, Color(0.08f, 0.10f, 0.15f, 0.9f), Color(0.08f, 0.10f, 0.15f, 0.9f));
        if (fill > 0.01f) {
            Color cA = (fill >= 0.99f) ? Color(0.22f, 0.78f, 1.0f, 1.0f) : Color(0.18f, 0.42f, 0.62f, 0.85f);
            Color cB = (fill >= 0.99f) ? Color(0.55f, 0.96f, 1.0f, 1.0f) : Color(0.24f, 0.55f, 0.78f, 0.85f);
            r.drawUIParallelogram(px, sy, pipW * fill, 9.0f, 5.0f, cA, cB);
        }
    }

    // Wrath / Eclipse Overdrive Gauge
    float wy = by + 48.0f;
    float wPct = clampf(player.wrath / player.maxWrath, 0.0f, 1.0f);
    bool ready = (wPct >= 0.999f) || player.isOverdrive();
    r.drawUIParallelogram(bx, wy, hpW, 13.0f, 6.0f, Color(0.08f, 0.06f, 0.12f, 0.95f), Color(0.08f, 0.06f, 0.12f, 0.95f));
    if (wPct > 0.005f) {
        float pulse = ready ? (0.78f + 0.22f * std::sin(timeSec * 12.0f)) : 1.0f;
        Color wA = ready ? Color(1.0f, 0.22f, 0.18f, pulse) : Color(0.68f, 0.18f, 0.82f, 0.95f);
        Color wB = ready ? Color(1.0f, 0.85f, 0.25f, pulse) : Color(1.0f, 0.28f, 0.62f, 0.95f);
        r.drawUIParallelogram(bx, wy, hpW * wPct, 13.0f, 6.0f, wA, wB);
    }
    if (player.isOverdrive()) {
        r.drawTextShadow("ECLIPSE OVERDRIVE ACTIVE!", bx + 6.0f, wy + 17.0f, 15.0f, Color(1.0f, 0.78f, 0.28f, 1.0f), 0, 1.5f);
    } else if (wPct >= 0.999f) {
        float blink = 0.65f + 0.35f * std::sin(timeSec * 10.0f);
        r.drawTextShadow("PRESS [R] ECLIPSE OVERDRIVE!", bx + 6.0f, wy + 17.0f, 15.0f, Color(1.0f, 0.88f, 0.35f, blink), 0, 1.5f);
    } else {
        r.drawTextShadow("ECLIPSE WRATH", bx + 6.0f, wy + 17.0f, 13.5f, Color(0.75f, 0.68f, 0.85f, 0.78f), 0, 1.0f);
    }

    // 2. TOP-CENTER: Boss Health Bar OR Wave Indicator
    Enemy* bossPtr = nullptr;
    if (bossActive) {
        for (auto& e : enemies) if (e.id == bossId && e.alive) { bossPtr = &e; break; }
    }
    if (bossPtr) {
        float bw = std::min(560.0f, W * 0.48f);
        float bh = 18.0f;
        float cx = W * 0.5f;
        r.drawTextShadow(bossPtr->bossPhase >= 2 ? "MALAKOR, BLOOD ECLIPSE ARCHON" : "MALAKOR, THE ECLIPSE ARCHON",
                         cx, 20.0f, 20.0f, Color(1.0f, 0.85f, 0.82f, 0.98f), 1, 2.0f);
        r.drawUIRect(cx - bw * 0.5f - 4, 46.0f, bw + 8, bh + 8, 5.0f, Color(0.05f, 0.04f, 0.07f, 0.88f));
        float bDel = clampf(bossPtr->delayedHp / bossPtr->maxHp, 0.0f, 1.0f);
        float bHp  = clampf(bossPtr->hp / bossPtr->maxHp, 0.0f, 1.0f);
        r.drawUIRect(cx - bw * 0.5f, 50.0f, bw * bDel, bh, 3.0f, Color(0.95f, 0.90f, 0.82f, 0.9f));
        r.drawUIRect(cx - bw * 0.5f, 50.0f, bw * bHp, bh, 3.0f,
                     bossPtr->bossPhase >= 2 ? Color(0.98f, 0.14f, 0.24f, 1.0f) : Color(0.78f, 0.16f, 0.45f, 1.0f));
        // 50% Phase II notch
        r.drawUIRect(cx - 1.5f, 47.0f, 3.0f, bh + 6.0f, 1.0f, Color(1.0f, 0.88f, 0.55f, 0.85f));
    } else {
        char wTxt[64];
        int rem = enemiesToSpawn + (int)enemies.size();
        std::snprintf(wTxt, sizeof(wTxt), "WAVE %d   |   FOES: %d", wave, rem);
        r.drawUIRect(W * 0.5f - 125.0f, 20.0f, 250.0f, 34.0f, 17.0f, Color(0.04f, 0.05f, 0.08f, 0.75f));
        r.drawUIRect(W * 0.5f - 125.0f, 20.0f, 250.0f, 34.0f, 17.0f, Color(0.32f, 0.42f, 0.58f, 0.4f), 1.5f);
        r.drawTextShadow(wTxt, W * 0.5f, 27.0f, 18.0f, Color(0.92f, 0.95f, 1.0f, 0.95f), 1, 1.5f);
    }

    // Dramatic Wave / Boss Intro Banner
    if (waveBannerTimer > 0.0f) {
        float fade = clampf(std::min(waveBannerTimer, 0.55f) / 0.55f, 0.0f, 1.0f);
        r.drawUIRect(W * 0.5f - 280.0f, H * 0.20f, 560.0f, 82.0f, 6.0f, Color(0.03f, 0.03f, 0.06f, 0.68f * fade));
        r.drawLine({W * 0.5f - 240.0f, H * 0.20f + 4.0f}, {W * 0.5f + 240.0f, H * 0.20f + 4.0f}, 2.0f, Color(1.0f, 0.3f, 0.35f, 0.8f * fade));
        r.drawTextShadow(waveBannerTitle, W * 0.5f, H * 0.20f + 12.0f, 36.0f, Color(1.0f, 0.95f, 0.92f, fade), 1, 2.5f);
        r.drawTextShadow(waveBannerSub, W * 0.5f, H * 0.20f + 54.0f, 16.0f, Color(0.95f, 0.55f, 0.45f, 0.92f * fade), 1, 1.5f);
    }

    // 3. TOP-RIGHT: Iconic DMC-Style Rank Emblem, Combo Counter & Score
    float rx = W - 36.0f;
    char scBuf[64];
    std::snprintf(scBuf, sizeof(scBuf), "SCORE  %07d", score);
    r.drawTextShadow(scBuf, rx, 22.0f, 20.0f, Color(0.95f, 0.96f, 1.0f, 0.95f), 2, 2.0f);

    if (stylePoints > 2.0f || comboCount > 0) {
        Color sCol = getStyleColor(styleRank);
        float rankY = 74.0f;
        r.drawUIRect(rx - 135.0f, rankY - 12.0f, 145.0f, 96.0f, 10.0f, Color(0.04f, 0.04f, 0.07f, 0.74f));
        r.drawUIRect(rx - 135.0f, rankY - 12.0f, 145.0f, 96.0f, 10.0f, sCol.withA(0.55f), 1.8f);

        // Big Animated Rank Letter
        r.drawTextShadow(getStyleLetter(styleRank), rx - 62.0f, rankY - 6.0f, 52.0f * stylePopScale, sCol, 1, 3.0f);
        r.drawTextShadow(getStyleName(styleRank), rx - 62.0f, rankY + 46.0f, 14.0f, Color(1.0f, 0.98f, 0.95f, 0.92f), 1, 1.5f);

        // Style progress bar inside emblem
        float subPct = (styleRank >= 6) ? 1.0f : std::fmod(stylePoints, 100.0f) / 100.0f;
        r.drawUIRect(rx - 122.0f, rankY + 67.0f, 120.0f, 6.0f, 3.0f, Color(0.12f, 0.12f, 0.18f, 0.9f));
        r.drawUIRect(rx - 122.0f, rankY + 67.0f, 120.0f * subPct, 6.0f, 3.0f, sCol);

        if (comboCount > 1) {
            char cbBuf[32];
            std::snprintf(cbBuf, sizeof(cbBuf), "%d HITS", comboCount);
            r.drawTextShadow(cbBuf, rx - 6.0f, rankY + 94.0f, 24.0f, Color(1.0f, 0.88f, 0.35f, 0.98f), 2, 2.0f);
        }
    }

    // Active Boon Compact Pills on Right Side
    float boonY = 205.0f;
    for (int i = 0; i < (int)BoonType::Count; ++i) {
        int lv = player.boons[i];
        if (lv <= 0) continue;
        const BoonInfo& bi = getBoonInfo((BoonType)i);
        char bt[48];
        std::snprintf(bt, sizeof(bt), "%s x%d", bi.name, lv);
        r.drawUIRect(rx - 148.0f, boonY, 152.0f, 22.0f, 5.0f, Color(0.05f, 0.05f, 0.09f, 0.72f));
        r.drawUIRect(rx - 148.0f, boonY, 4.0f, 22.0f, 2.0f, bi.accent);
        r.drawTextShadow(bt, rx - 138.0f, boonY + 3.0f, 13.0f, Color(0.92f, 0.94f, 0.98f, 0.92f), 0, 1.0f);
        boonY += 26.0f;
    }

    // 4. BOTTOM-CENTER: Sleek Minimalist Skill Dock
    struct DockItem { const char* key; const char* name; bool ready; Color col; };
    DockItem dock[5] = {
        {"LMB",   "SLASH",    true,                                              {0.35f, 0.88f, 1.0f, 1.0f}},
        {"RMB",   "HEAVY/HOLD", true,                                            {1.0f, 0.68f, 0.25f, 1.0f}},
        {"SPACE", "DASH",     player.stamina >= 1.0f,                            {0.32f, 0.92f, 1.0f, 1.0f}},
        {"Q / E", "PARRY",    player.parryCooldown <= 0.0f,                      {1.0f, 0.85f, 0.32f, 1.0f}},
        {"R",     "ECLIPSE",  player.wrath >= player.maxWrath || player.isOverdrive(), {1.0f, 0.25f, 0.32f, 1.0f}}
    };
    float slotW = 104.0f, gap = 10.0f;
    float totalW = slotW * 5 + gap * 4;
    float sx = (W - totalW) * 0.5f;
    float dy = H - 62.0f;
    for (int i = 0; i < 5; ++i) {
        float x = sx + i * (slotW + gap);
        Color bg = dock[i].ready ? Color(0.05f, 0.06f, 0.10f, 0.82f) : Color(0.03f, 0.03f, 0.05f, 0.55f);
        Color bd = dock[i].ready ? dock[i].col.withA(0.68f) : Color(0.25f, 0.26f, 0.32f, 0.3f);
        r.drawUIRect(x, dy, slotW, 44.0f, 7.0f, bg);
        r.drawUIRect(x, dy, slotW, 44.0f, 7.0f, bd, 1.6f);
        r.drawTextShadow(dock[i].key, x + slotW * 0.5f, dy + 5.0f, 15.0f,
                         dock[i].ready ? dock[i].col : Color(0.45f, 0.48f, 0.55f, 0.7f), 1, 1.2f);
        r.drawTextShadow(dock[i].name, x + slotW * 0.5f, dy + 23.0f, 12.5f,
                         dock[i].ready ? Color(0.92f, 0.94f, 0.98f, 0.92f) : Color(0.45f, 0.48f, 0.55f, 0.6f), 1, 1.0f);
    }

    // Mute hint bottom-left
    r.drawTextShadow(audio->muted.load() ? "[M] AUDIO: MUTED   [ESC] PAUSE" : "[M] AUDIO: ON   [ESC] PAUSE",
                     24.0f, H - 28.0f, 13.5f, Color(0.65f, 0.70f, 0.80f, 0.65f), 0, 1.0f);
}

bool Game::drawUIButton(float x, float y, float w, float h, const char* label, const InputState& in, int btnIdx, Color accent) {
    Renderer& r = *renderer;
    bool hover = (in.mouseScreen.x >= x && in.mouseScreen.x <= x + w &&
                  in.mouseScreen.y >= y && in.mouseScreen.y <= y + h);
    if (hover && hoveredMenuBtn != btnIdx) {
        hoveredMenuBtn = btnIdx;
        audio->play(SFX_UI_HOVER, 0.65f, 1.05f);
    }

    float lift = hover ? -2.5f : 0.0f;
    Color bg = hover ? Color(0.11f, 0.12f, 0.18f, 0.94f) : Color(0.05f, 0.055f, 0.09f, 0.86f);
    Color bd = hover ? accent : Color(0.32f, 0.36f, 0.48f, 0.55f);

    r.drawUIRect(x, y + lift, w, h, 8.0f, bg);
    r.drawUIRect(x, y + lift, w, h, 8.0f, bd, hover ? 2.4f : 1.5f);
    if (hover) {
        r.drawUIRect(x + 6.0f, y + lift + 8.0f, 4.0f, h - 16.0f, 2.0f, accent);
    }
    r.drawTextShadow(label, x + w * 0.5f, y + lift + (h - 24.0f) * 0.5f, 22.0f,
                     hover ? Color(1.0f, 0.98f, 0.96f, 1.0f) : Color(0.84f, 0.87f, 0.94f, 0.92f), 1, 2.0f);

    if (hover && in.mouseLeftClicked) {
        audio->play(SFX_UI_CLICK, 0.85f, 1.0f);
        return true;
    }
    return false;
}

void Game::renderTitleScreen(const InputState& in) {
    Renderer& r = *renderer;
    float W = (float)r.screenW, H = (float)r.screenH;
    float cx = W * 0.5f;

    // Subtle atmospheric dark gradient vignette overlay
    r.drawUIRect(0, 0, W, H, 0, Color(0.015f, 0.016f, 0.028f, 0.44f));

    // Iconic Crimson Eclipse Sun Emblem
    float ey = H * 0.23f;
    float pulse = 1.0f + 0.05f * std::sin(timeSec * 2.4f);
    r.setBlend(BlendMode::Additive);
    r.drawGlow({cx, ey}, 175.0f * pulse, Color(1.0f, 0.14f, 0.22f, 0.72f));
    r.drawRing({cx, ey}, 72.0f * pulse, 7.0f, Color(1.0f, 0.38f, 0.22f, 0.95f), 0.18f);
    r.setBlend(BlendMode::Alpha);
    r.drawCircle({cx, ey}, 66.0f, Color(0.015f, 0.015f, 0.028f, 0.99f), 0.04f);
    // Razor-sharp glowing energy slash cleaving the eclipse!
    r.setBlend(BlendMode::Additive);
    r.drawEllipse({cx, ey}, 165.0f, 4.5f, -0.26f, Color(0.35f, 0.88f, 1.0f, 0.72f), 0.55f);
    r.drawEllipse({cx, ey}, 148.0f, 2.0f, -0.26f, Color(1.0f, 0.96f, 0.98f, 0.95f), 0.35f);
    r.drawGlint({cx + 42.0f, ey - 11.0f}, 36.0f, timeSec * 0.5f, Color(1.0f, 0.45f, 0.48f, 0.92f));
    r.setBlend(BlendMode::Alpha);

    // Title Typography
    r.drawTextShadow("ECLIPSE BLADE", cx, ey + 78.0f, 62.0f, Color(1.0f, 0.97f, 0.95f, 1.0f), 1, 4.0f);
    r.drawTextShadow("CRIMSON SANCTUARY   //   HACK & SLASH", cx, ey + 148.0f, 18.0f, Color(0.95f, 0.42f, 0.42f, 0.92f), 1, 2.0f);

    if (highScore > 0) {
        char hs[64];
        std::snprintf(hs, sizeof(hs), "BEST SCORE: %07d", highScore);
        r.drawTextShadow(hs, cx, ey + 180.0f, 16.0f, Color(1.0f, 0.84f, 0.38f, 0.92f), 1, 1.5f);
    }

    // Menu Buttons
    float bw = 270.0f, bh = 52.0f;
    float by = H * 0.58f;
    if (drawUIButton(cx - bw * 0.5f, by, bw, bh, "ENTER SANCTUARY", in, 0, Color(1.0f, 0.28f, 0.32f, 1.0f)) || in.confirmPressed) {
        startNewRun();
        return;
    }
    if (drawUIButton(cx - bw * 0.5f, by + 66.0f, bw, bh, "COMBAT CODEX", in, 1, Color(0.32f, 0.88f, 1.0f, 1.0f))) {
        screen = GameScreen::HowToPlay;
        return;
    }
    if (drawUIButton(cx - bw * 0.5f, by + 132.0f, bw, bh, "QUIT TO DESKTOP", in, 2, Color(0.75f, 0.78f, 0.88f, 1.0f))) {
        requestQuit = true;
        return;
    }

    r.drawTextShadow("WASD Move  |  LMB Slash  |  RMB Heavy / Hold Judgment Cut  |  SPACE Shadow Dash  |  Q/E Parry  |  R Overdrive  |  F11 Fullscreen",
                     cx, H - 34.0f, 14.0f, Color(0.72f, 0.76f, 0.86f, 0.78f), 1, 1.5f);

    renderCrosshair(in);
}

void Game::renderHowToPlay(const InputState& in) {
    Renderer& r = *renderer;
    float W = (float)r.screenW, H = (float)r.screenH;
    float cx = W * 0.5f;
    float pw = 760.0f, ph = 520.0f;
    float px = cx - pw * 0.5f, py = (H - ph) * 0.5f;

    r.drawUIRect(0, 0, W, H, 0, Color(0.01f, 0.012f, 0.02f, 0.68f));
    r.drawUIRect(px, py, pw, ph, 12.0f, Color(0.045f, 0.05f, 0.085f, 0.94f));
    r.drawUIRect(px, py, pw, ph, 12.0f, Color(0.35f, 0.82f, 1.0f, 0.55f), 2.0f);

    r.drawTextShadow("COMBAT CODEX", cx, py + 24.0f, 36.0f, Color(1.0f, 0.96f, 0.92f, 1.0f), 1, 2.5f);

    const char* lines[][2] = {
        {"WASD / ARROWS",        "Move Ronin  (Gamepad Left Stick also supported)"},
        {"LMB / J",              "4-Hit Blade Combo — 3rd spins 360, 4th unleashes Crimson Crescent"},
        {"RMB / K (TAP)",        "Eclipse Guard-Breaker — shatters Vanguard shields & staggers foes"},
        {"RMB / K (HOLD 0.4s)",  "JUDGMENT CUT — Flash dash through foes with delayed cross-slashes!"},
        {"SPACE / SHIFT",        "Shadow Dash — Dash right before impact for SHADOW STEP Slow-Mo!"},
        {"Q / E / MMB",          "PERFECT PARRY — Staggers attackers & deflects enemy orbs back!"},
        {"R / F (100% WRATH)",   "ECLIPSE OVERDRIVE — Massive speed, crimson blade waves & lifesteal"},
        {"STYLE RANK (D -> SSS)","Mix attacks, parries & dodges for higher Score & dynamic BGM!"}
    };

    float ly = py + 90.0f;
    for (int i = 0; i < 8; ++i) {
        r.drawUIRect(px + 34.0f, ly - 4.0f, pw - 68.0f, 38.0f, 6.0f, Color(0.08f, 0.09f, 0.14f, 0.68f));
        r.drawTextShadow(lines[i][0], px + 52.0f, ly + 4.0f, 17.0f, Color(0.42f, 0.92f, 1.0f, 1.0f), 0, 1.5f);
        r.drawTextShadow(lines[i][1], px + 265.0f, ly + 4.0f, 16.5f, Color(0.92f, 0.93f, 0.96f, 0.95f), 0, 1.2f);
        ly += 44.0f;
    }

    if (drawUIButton(cx - 120.0f, py + ph - 68.0f, 240.0f, 48.0f, "BACK", in, 10, Color(1.0f, 0.35f, 0.38f, 1.0f))) {
        screen = GameScreen::Title;
    }
    renderCrosshair(in);
}

void Game::renderBoonScreen(const InputState& in) {
    Renderer& r = *renderer;
    float W = (float)r.screenW, H = (float)r.screenH;
    float cx = W * 0.5f;

    r.drawUIRect(0, 0, W, H, 0, Color(0.01f, 0.012f, 0.022f, 0.72f));

    char head[64];
    std::snprintf(head, sizeof(head), "WAVE %d CLEARED  —  CHOOSE AN ECLIPSE BOON", wave);
    r.drawTextShadow(head, cx, H * 0.13f, 32.0f, Color(1.0f, 0.95f, 0.90f, 1.0f), 1, 2.5f);
    r.drawTextShadow("Click a card or press [1]  [2]  [3]   (+20 HP Restored)", cx, H * 0.13f + 44.0f, 17.0f, Color(0.75f, 0.80f, 0.90f, 0.88f), 1, 1.5f);

    float cardW = 285.0f, cardH = 340.0f, gap = 28.0f;
    float startX = cx - (cardW * 3 + gap * 2) * 0.5f;
    float cardY = H * 0.27f;

    for (int i = 0; i < 3; ++i) {
        const BoonInfo& bi = getBoonInfo(offeredBoons[i]);
        float x = startX + i * (cardW + gap);
        bool hover = (in.mouseScreen.x >= x && in.mouseScreen.x <= x + cardW &&
                      in.mouseScreen.y >= cardY && in.mouseScreen.y <= cardY + cardH);
        if (hover && hoveredCard != i) {
            hoveredCard = i;
            audio->play(SFX_UI_HOVER, 0.7f, 1.0f + i * 0.08f);
        }

        float lift = hover ? -10.0f : 0.0f;
        float y = cardY + lift;
        Color accent = Color(clampf(bi.accent.r, 0, 1), clampf(bi.accent.g, 0, 1), clampf(bi.accent.b, 0, 1), 1.0f);

        r.drawUIRect(x, y, cardW, cardH, 12.0f, hover ? Color(0.09f, 0.10f, 0.16f, 0.96f) : Color(0.05f, 0.055f, 0.095f, 0.92f));
        r.drawUIRect(x, y, cardW, cardH, 12.0f, hover ? accent : accent.withA(0.45f), hover ? 2.8f : 1.6f);

        // Key badge
        char kStr[8]; std::snprintf(kStr, sizeof(kStr), "[%d]", i + 1);
        r.drawTextShadow(kStr, x + cardW - 18.0f, y + 14.0f, 16.0f, accent, 2, 1.2f);
        r.drawTextShadow(bi.tag, x + 20.0f, y + 14.0f, 14.0f, accent.withA(0.88f), 0, 1.0f);

        // Stylized Geometric Emblem
        Vec2 ic = {x + cardW * 0.5f, y + 112.0f};
        r.drawCircle(ic, 44.0f, accent.withA(0.14f), 0.15f);
        r.drawRing(ic, 42.0f, 3.0f, accent.withA(0.85f));
        r.drawGlint(ic, 32.0f, timeSec * 0.8f + i, accent);

        // Boon Name & Stack Count
        int curLv = player.boonLevel(bi.type);
        r.drawTextShadow(bi.name, x + cardW * 0.5f, y + 178.0f, 22.0f, Color(1.0f, 0.98f, 0.95f, 1.0f), 1, 2.0f);
        if (curLv > 0) {
            char lvTxt[32]; std::snprintf(lvTxt, sizeof(lvTxt), "CURRENT STACK: %d -> %d", curLv, curLv + 1);
            r.drawTextShadow(lvTxt, x + cardW * 0.5f, y + 208.0f, 13.5f, Color(1.0f, 0.85f, 0.35f, 0.95f), 1, 1.0f);
        }

        // Descriptions
        r.drawTextShadow(bi.desc1, x + cardW * 0.5f, y + 240.0f, 16.0f, Color(0.86f, 0.89f, 0.95f, 0.95f), 1, 1.2f);
        r.drawTextShadow(bi.desc2, x + cardW * 0.5f, y + 264.0f, 16.0f, Color(0.86f, 0.89f, 0.95f, 0.95f), 1, 1.2f);

        if (hover && in.mouseLeftClicked) {
            pickBoon(i);
            return;
        }
    }
}

void Game::renderPauseScreen(const InputState& in) {
    Renderer& r = *renderer;
    float W = (float)r.screenW, H = (float)r.screenH;
    float cx = W * 0.5f;

    r.drawUIRect(0, 0, W, H, 0, Color(0.01f, 0.012f, 0.02f, 0.68f));
    r.drawUIRect(cx - 190.0f, H * 0.28f, 380.0f, 310.0f, 12.0f, Color(0.045f, 0.05f, 0.085f, 0.95f));
    r.drawUIRect(cx - 190.0f, H * 0.28f, 380.0f, 310.0f, 12.0f, Color(0.4f, 0.85f, 1.0f, 0.5f), 2.0f);

    r.drawTextShadow("PAUSED", cx, H * 0.28f + 26.0f, 38.0f, Color(1.0f, 0.97f, 0.95f, 1.0f), 1, 2.5f);

    float by = H * 0.28f + 98.0f;
    if (drawUIButton(cx - 135.0f, by, 270.0f, 48.0f, "RESUME", in, 20, Color(0.32f, 0.92f, 1.0f, 1.0f))) {
        screen = GameScreen::Playing;
    }
    if (drawUIButton(cx - 135.0f, by + 62.0f, 270.0f, 48.0f, "RESTART RUN", in, 21, Color(1.0f, 0.65f, 0.25f, 1.0f))) {
        startNewRun();
    }
    if (drawUIButton(cx - 135.0f, by + 124.0f, 270.0f, 48.0f, "RETURN TO TITLE", in, 22, Color(1.0f, 0.28f, 0.32f, 1.0f))) {
        screen = GameScreen::Title;
    }
}

void Game::renderGameOverScreen(const InputState& in) {
    Renderer& r = *renderer;
    float W = (float)r.screenW, H = (float)r.screenH;
    float cx = W * 0.5f;

    r.drawUIRect(0, 0, W, H, 0, Color(0.03f, 0.008f, 0.014f, 0.78f));
    float pw = 520.0f, ph = 430.0f;
    float px = cx - pw * 0.5f, py = (H - ph) * 0.5f;
    r.drawUIRect(px, py, pw, ph, 12.0f, Color(0.05f, 0.04f, 0.065f, 0.95f));
    r.drawUIRect(px, py, pw, ph, 12.0f, Color(1.0f, 0.22f, 0.28f, 0.7f), 2.2f);

    r.drawTextShadow("YOU FELL TO THE ECLIPSE", cx, py + 28.0f, 34.0f, Color(1.0f, 0.28f, 0.32f, 1.0f), 1, 3.0f);

    char b1[64], b2[64], b3[64], b4[64], b5[64], b6[64];
    std::snprintf(b1, sizeof(b1), "FINAL SCORE:  %07d", score);
    std::snprintf(b2, sizeof(b2), "HIGH SCORE:   %07d", highScore);
    std::snprintf(b3, sizeof(b3), "WAVE REACHED: %d", wave);
    std::snprintf(b4, sizeof(b4), "FOES SLAIN:   %d   |   MAX COMBO: %d", totalKills, maxCombo);
    std::snprintf(b5, sizeof(b5), "PARRIES: %d   |   SHADOW STEPS: %d", totalParries, totalPerfectDodges);
    std::snprintf(b6, sizeof(b6), "SURVIVAL TIME: %02d:%02d", (int)runDuration / 60, (int)runDuration % 60);

    r.drawTextShadow(b1, cx, py + 96.0f,  26.0f, Color(1.0f, 0.88f, 0.38f, 1.0f), 1, 2.0f);
    r.drawTextShadow(b2, cx, py + 132.0f, 18.0f, Color(0.82f, 0.85f, 0.94f, 0.9f), 1, 1.5f);
    r.drawTextShadow(b3, cx, py + 174.0f, 19.0f, Color(0.95f, 0.95f, 0.98f, 0.95f), 1, 1.5f);
    r.drawTextShadow(b4, cx, py + 206.0f, 17.5f, Color(0.88f, 0.90f, 0.96f, 0.92f), 1, 1.5f);
    r.drawTextShadow(b5, cx, py + 236.0f, 17.5f, Color(0.45f, 0.92f, 1.0f, 0.95f), 1, 1.5f);
    r.drawTextShadow(b6, cx, py + 266.0f, 16.5f, Color(0.75f, 0.78f, 0.86f, 0.85f), 1, 1.2f);

    if (drawUIButton(cx - 210.0f, py + ph - 82.0f, 200.0f, 50.0f, "RETRY [ENTER]", in, 30, Color(1.0f, 0.28f, 0.32f, 1.0f))) {
        startNewRun();
    }
    if (drawUIButton(cx + 10.0f, py + ph - 82.0f, 200.0f, 50.0f, "TITLE MENU", in, 31, Color(0.42f, 0.88f, 1.0f, 1.0f))) {
        screen = GameScreen::Title;
    }
}

void Game::renderCrosshair(const InputState& in) {
    Renderer& r = *renderer;
    Vec2 m = in.mouseScreen;
    Color c = (screen == GameScreen::Playing && player.chargeTime >= 0.42f) ? Color(1.0f, 0.88f, 0.32f, 0.95f)
            : (screen == GameScreen::Playing && player.isOverdrive())      ? Color(1.0f, 0.28f, 0.28f, 0.95f)
            : Color(0.45f, 0.95f, 1.0f, 0.92f);

    float rad = (screen == GameScreen::Playing && player.action == PlayerAction::LightSlash) ? 14.0f : 10.0f;
    r.drawRing(m, rad, 2.0f, c, 0.08f);
    r.drawCircle(m, 2.4f, Color(1.0f, 1.0f, 1.0f, 0.95f), 0.1f);
    r.drawLine(m + Vec2(-rad - 6, 0), m + Vec2(-rad + 2, 0), 2.0f, c);
    r.drawLine(m + Vec2(rad - 2, 0),  m + Vec2(rad + 6, 0),  2.0f, c);
    r.drawLine(m + Vec2(0, -rad - 6), m + Vec2(0, -rad + 2), 2.0f, c);
    r.drawLine(m + Vec2(0, rad - 2),  m + Vec2(0, rad + 6),  2.0f, c);
}
