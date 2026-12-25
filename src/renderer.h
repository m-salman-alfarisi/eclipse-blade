#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "gl_loader.h"
#include "math_util.h"

struct PointLight {
    Vec2 pos;
    float radius = 200.0f;
    Color color = {1, 1, 1, 1};
    float intensity = 1.0f;
};

struct ShockwaveFX {
    Vec2 worldPos;
    float time = 0.0f;
    float duration = 0.45f;
    float maxRadius = 280.0f;
    float strength = 0.035f;
};

struct GlyphInfo {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    float w = 0, h = 0;
    float advance = 0;
    float xOff = 0, yOff = 0;
};

enum class BlendMode {
    Alpha,
    Additive
};

struct BatchVertex {
    float x, y;
    float u, v;
    float r, g, b, a;
    float p0, p1, p2, p3;
};

class Renderer {
public:
    static constexpr int MAX_VERTS = 65536;
    static constexpr int MAX_LIGHTS = 16;
    static constexpr int MAX_SHOCKWAVES = 4;

    int screenW = 1280;
    int screenH = 720;

    // Camera state
    Vec2 camPos = {0, 0};
    float camZoom = 1.0f;
    float camRot = 0.0f;

    // Post-FX state
    float chromaticAmt = 0.0f;
    float flashAmt = 0.0f;
    Color flashColor = {1, 1, 1, 1};
    float invertAmt = 0.0f;
    float slowMoGrade = 0.0f;
    float overdriveGrade = 0.0f;
    float bossBloodGrade = 0.0f;
    float lowHpPulse = 0.0f;
    float timeSec = 0.0f;

    std::vector<PointLight> lights;
    std::vector<ShockwaveFX> shockwaves;

    bool init(int w, int h) {
        screenW = std::max(w, 320);
        screenH = std::max(h, 240);

        if (!compileAllShaders()) return false;
        initGeometry();
        if (!buildFontAtlas()) return false;
        createFramebuffers(screenW, screenH);

        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        return true;
    }

    void shutdown() {
        destroyFramebuffers();
        if (fontTex) glDeleteTextures(1, &fontTex);
        if (batchVBO) glDeleteBuffers(1, &batchVBO);
        if (batchVAO) glDeleteVertexArrays(1, &batchVAO);
        if (fsVAO) glDeleteVertexArrays(1, &fsVAO);
        if (arenaProg) glDeleteProgram(arenaProg);
        if (batchProg) glDeleteProgram(batchProg);
        if (brightProg) glDeleteProgram(brightProg);
        if (blurProg) glDeleteProgram(blurProg);
        if (postProg) glDeleteProgram(postProg);
    }

    void resize(int w, int h) {
        if (w < 64 || h < 64) return;
        if (w == screenW && h == screenH) return;
        screenW = w;
        screenH = h;
        createFramebuffers(w, h);
    }

    void addLight(Vec2 pos, float radius, Color col, float intensity = 1.0f) {
        if ((int)lights.size() < MAX_LIGHTS) {
            lights.push_back({pos, radius, col, intensity});
        }
    }

    void addShockwave(Vec2 worldPos, float maxRadius = 260.0f, float duration = 0.42f, float strength = 0.032f) {
        if ((int)shockwaves.size() >= MAX_SHOCKWAVES) {
            shockwaves.erase(shockwaves.begin());
        }
        shockwaves.push_back({worldPos, 0.0f, duration, maxRadius, strength});
    }

    void updateShockwaves(float dt) {
        for (int i = (int)shockwaves.size() - 1; i >= 0; --i) {
            shockwaves[i].time += dt;
            if (shockwaves[i].time >= shockwaves[i].duration) {
                shockwaves.erase(shockwaves.begin() + i);
            }
        }
    }

    Vec2 screenToWorld(Vec2 screenPx) const {
        float nx = (screenPx.x / (float)screenW) * 2.0f - 1.0f;
        float ny = 1.0f - (screenPx.y / (float)screenH) * 2.0f;
        float halfH = (720.0f * 0.5f) / camZoom;
        float halfW = halfH * ((float)screenW / (float)screenH);
        Vec2 local = {nx * halfW, ny * halfH};
        if (std::fabs(camRot) > 1e-5f) local = rotate(local, camRot);
        return camPos + local;
    }

    Vec2 worldToScreenUV(Vec2 worldPos) const {
        Vec2 d = worldPos - camPos;
        if (std::fabs(camRot) > 1e-5f) d = rotate(d, -camRot);
        float halfH = (720.0f * 0.5f) / camZoom;
        float halfW = halfH * ((float)screenW / (float)screenH);
        return {(d.x / halfW) * 0.5f + 0.5f, (d.y / halfH) * 0.5f + 0.5f};
    }

    // Begin HDR World Pass
    void beginWorldPass(float arenaRadius, float arenaEnergy, float eclipseTint) {
        glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
        glViewport(0, 0, screenW, screenH);
        glClearColor(0.015f, 0.014f, 0.024f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        // Draw procedural Gothic Temple Arena Floor
        glDisable(GL_BLEND);
        glUseProgram(arenaProg);
        float aspect = (float)screenW / (float)screenH;
        float halfH = (720.0f * 0.5f) / camZoom;
        float halfW = halfH * aspect;

        glUniform2f(glGetUniformLocation(arenaProg, "uCamPos"), camPos.x, camPos.y);
        glUniform2f(glGetUniformLocation(arenaProg, "uHalfExtents"), halfW, halfH);
        glUniform1f(glGetUniformLocation(arenaProg, "uCamRot"), camRot);
        glUniform1f(glGetUniformLocation(arenaProg, "uTime"), timeSec);
        glUniform1f(glGetUniformLocation(arenaProg, "uArenaRadius"), arenaRadius);
        glUniform1f(glGetUniformLocation(arenaProg, "uArenaEnergy"), arenaEnergy);
        glUniform1f(glGetUniformLocation(arenaProg, "uEclipseTint"), eclipseTint);

        int numLights = std::min((int)lights.size(), MAX_LIGHTS);
        glUniform1i(glGetUniformLocation(arenaProg, "uNumLights"), numLights);
        float lightPosRad[MAX_LIGHTS * 4]{};
        float lightColInt[MAX_LIGHTS * 4]{};
        for (int i = 0; i < numLights; ++i) {
            lightPosRad[i * 4 + 0] = lights[i].pos.x;
            lightPosRad[i * 4 + 1] = lights[i].pos.y;
            lightPosRad[i * 4 + 2] = lights[i].radius;
            lightPosRad[i * 4 + 3] = 0.0f;
            lightColInt[i * 4 + 0] = lights[i].color.r;
            lightColInt[i * 4 + 1] = lights[i].color.g;
            lightColInt[i * 4 + 2] = lights[i].color.b;
            lightColInt[i * 4 + 3] = lights[i].intensity;
        }
        glUniform4fv(glGetUniformLocation(arenaProg, "uLightPosRad"), MAX_LIGHTS, lightPosRad);
        glUniform4fv(glGetUniformLocation(arenaProg, "uLightColInt"), MAX_LIGHTS, lightColInt);

        glBindVertexArray(fsVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_BLEND);

        // Setup World Batch Projection
        inUI = false;
        currentBlend = BlendMode::Alpha;
        applyBlend(currentBlend);
        verts.clear();
    }

    // End World Pass -> Run Bloom & Post-Process to Backbuffer -> Start UI Pass
    void endWorldAndBeginUIPass() {
        flush();

        // 1. Bright-Pass Extraction (half-res)
        glDisable(GL_BLEND);
        glBindFramebuffer(GL_FRAMEBUFFER, brightFBO);
        glViewport(0, 0, bloomW, bloomH);
        glUseProgram(brightProg);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        glUniform1i(glGetUniformLocation(brightProg, "uScene"), 0);
        glBindVertexArray(fsVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // 2. Separable Dual-Pass Gaussian Blur (quarter-res ping-pong)
        glUseProgram(blurProg);
        glUniform1i(glGetUniformLocation(blurProg, "uTex"), 0);
        GLuint srcTex = brightTex;
        for (int pass = 0; pass < 2; ++pass) {
            // Horizontal
            glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[0]);
            glViewport(0, 0, blurW, blurH);
            glBindTexture(GL_TEXTURE_2D, srcTex);
            glUniform2f(glGetUniformLocation(blurProg, "uDir"), 1.35f / (float)blurW, 0.0f);
            glDrawArrays(GL_TRIANGLES, 0, 3);

            // Vertical
            glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[1]);
            glViewport(0, 0, blurW, blurH);
            glBindTexture(GL_TEXTURE_2D, blurTex[0]);
            glUniform2f(glGetUniformLocation(blurProg, "uDir"), 0.0f, 1.35f / (float)blurH);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            srcTex = blurTex[1];
        }

        // 3. Final HDR Filmic Composite + Shockwaves + Chromatic Aberration -> Screen Backbuffer
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, screenW, screenH);
        glUseProgram(postProg);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        glUniform1i(glGetUniformLocation(postProg, "uScene"), 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, blurTex[1]);
        glUniform1i(glGetUniformLocation(postProg, "uBloom"), 1);

        float aspect = (float)screenW / (float)screenH;
        glUniform1f(glGetUniformLocation(postProg, "uAspect"), aspect);
        glUniform1f(glGetUniformLocation(postProg, "uTime"), timeSec);
        glUniform1f(glGetUniformLocation(postProg, "uChromatic"), chromaticAmt);
        glUniform4f(glGetUniformLocation(postProg, "uFlash"), flashColor.r, flashColor.g, flashColor.b, flashAmt);
        glUniform1f(glGetUniformLocation(postProg, "uInvert"), invertAmt);
        glUniform1f(glGetUniformLocation(postProg, "uSlowMo"), slowMoGrade);
        glUniform1f(glGetUniformLocation(postProg, "uOverdrive"), overdriveGrade);
        glUniform1f(glGetUniformLocation(postProg, "uBossBlood"), bossBloodGrade);
        glUniform1f(glGetUniformLocation(postProg, "uLowHp"), lowHpPulse);

        int numSW = std::min((int)shockwaves.size(), MAX_SHOCKWAVES);
        glUniform1i(glGetUniformLocation(postProg, "uNumSW"), numSW);
        float swData[MAX_SHOCKWAVES * 4]{};
        float swStr[MAX_SHOCKWAVES]{};
        float halfH = (720.0f * 0.5f) / camZoom;
        for (int i = 0; i < numSW; ++i) {
            Vec2 uv = worldToScreenUV(shockwaves[i].worldPos);
            float t = clampf(shockwaves[i].time / shockwaves[i].duration, 0.0f, 1.0f);
            float radUV = (easeOutCubic(t) * shockwaves[i].maxRadius) / (halfH * 2.0f);
            swData[i * 4 + 0] = uv.x;
            swData[i * 4 + 1] = uv.y;
            swData[i * 4 + 2] = radUV;
            swData[i * 4 + 3] = 1.0f - t;
            swStr[i] = shockwaves[i].strength;
        }
        glUniform4fv(glGetUniformLocation(postProg, "uSW"), MAX_SHOCKWAVES, swData);
        glUniform1fv(glGetUniformLocation(postProg, "uSWStr"), MAX_SHOCKWAVES, swStr);

        glBindVertexArray(fsVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // Prepare crisp 2D UI overlay pass
        glEnable(GL_BLEND);
        inUI = true;
        currentBlend = BlendMode::Alpha;
        applyBlend(currentBlend);
        verts.clear();
    }

    void endFrame() {
        flush();
        lights.clear();
    }

    void setBlend(BlendMode mode) {
        if (mode != currentBlend) {
            flush();
            currentBlend = mode;
            applyBlend(mode);
        }
    }

    // ==================== PRIMITIVE DRAWING API ====================

    void pushTri(Vec2 a, Vec2 b, Vec2 c, Color ca, Color cb, Color cc) {
        if (verts.size() + 3 > MAX_VERTS) flush();
        verts.push_back({a.x, a.y, 0, 0, ca.r, ca.g, ca.b, ca.a, 0, 0, 0, 0});
        verts.push_back({b.x, b.y, 0, 0, cb.r, cb.g, cb.b, cb.a, 0, 0, 0, 0});
        verts.push_back({c.x, c.y, 0, 0, cc.r, cc.g, cc.b, cc.a, 0, 0, 0, 0});
    }

    void pushQuad(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3,
                  Vec2 uv0, Vec2 uv1, Vec2 uv2, Vec2 uv3,
                  Color c0, Color c1, Color c2, Color c3,
                  float sType, float p1f = 0, float p2f = 0, float p3f = 0) {
        if (verts.size() + 6 > MAX_VERTS) flush();
        BatchVertex v0 = {p0.x, p0.y, uv0.x, uv0.y, c0.r, c0.g, c0.b, c0.a, sType, p1f, p2f, p3f};
        BatchVertex v1 = {p1.x, p1.y, uv1.x, uv1.y, c1.r, c1.g, c1.b, c1.a, sType, p1f, p2f, p3f};
        BatchVertex v2 = {p2.x, p2.y, uv2.x, uv2.y, c2.r, c2.g, c2.b, c2.a, sType, p1f, p2f, p3f};
        BatchVertex v3 = {p3.x, p3.y, uv3.x, uv3.y, c3.r, c3.g, c3.b, c3.a, sType, p1f, p2f, p3f};
        verts.push_back(v0); verts.push_back(v1); verts.push_back(v2);
        verts.push_back(v0); verts.push_back(v2); verts.push_back(v3);
    }

    void drawCircle(Vec2 center, float radius, Color col, float softness = 0.03f) {
        Vec2 p0 = {center.x - radius, center.y - radius};
        Vec2 p1 = {center.x + radius, center.y - radius};
        Vec2 p2 = {center.x + radius, center.y + radius};
        Vec2 p3 = {center.x - radius, center.y + radius};
        pushQuad(p0, p1, p2, p3, {-1,-1}, {1,-1}, {1,1}, {-1,1}, col, col, col, col, 1.0f, softness, 0, 0);
    }

    void drawGlow(Vec2 center, float radius, Color col) {
        drawCircle(center, radius, col, 0.96f);
    }

    void drawEllipse(Vec2 center, float rx, float ry, float angle, Color col, float softness = 0.05f) {
        Vec2 ax = fromAngle(angle) * rx;
        Vec2 ay = perp(fromAngle(angle)) * ry;
        Vec2 p0 = center - ax - ay;
        Vec2 p1 = center + ax - ay;
        Vec2 p2 = center + ax + ay;
        Vec2 p3 = center - ax + ay;
        pushQuad(p0, p1, p2, p3, {-1,-1}, {1,-1}, {1,1}, {-1,1}, col, col, col, col, 1.0f, softness, 0, 0);
    }

    void drawRing(Vec2 center, float outerRadius, float thickness, Color col, float softness = 0.04f) {
        float innerRatio = clampf(1.0f - thickness / std::max(outerRadius, 0.001f), 0.0f, 0.99f);
        Vec2 p0 = {center.x - outerRadius, center.y - outerRadius};
        Vec2 p1 = {center.x + outerRadius, center.y - outerRadius};
        Vec2 p2 = {center.x + outerRadius, center.y + outerRadius};
        Vec2 p3 = {center.x - outerRadius, center.y + outerRadius};
        pushQuad(p0, p1, p2, p3, {-1,-1}, {1,-1}, {1,1}, {-1,1}, col, col, col, col, 2.0f, innerRatio, softness, 0);
    }

    void drawRoundedBox(Vec2 center, float w, float h, float angle, float cornerRadius, Color col, float borderThickness = 0.0f) {
        float hw = w * 0.5f, hh = h * 0.5f;
        Vec2 ux = fromAngle(angle);
        Vec2 uy = perp(ux);
        Vec2 p0 = center - ux * hw - uy * hh;
        Vec2 p1 = center + ux * hw - uy * hh;
        Vec2 p2 = center + ux * hw + uy * hh;
        Vec2 p3 = center - ux * hw + uy * hh;
        float aspect = w / std::max(h, 0.001f);
        float crNorm = clampf(cornerRadius / std::max(hh, 0.001f), 0.0f, std::min(1.0f, aspect));
        float bwNorm = (borderThickness > 0.0f) ? clampf(borderThickness / std::max(hh, 0.001f), 0.01f, 0.99f) : 0.0f;
        pushQuad(p0, p1, p2, p3, {-aspect,-1}, {aspect,-1}, {aspect,1}, {-aspect,1}, col, col, col, col, 3.0f, aspect, crNorm, bwNorm);
    }

    // UI convenience (top-left x,y in pixel space where Y goes DOWN)
    void drawUIRect(float x, float y, float w, float h, float cornerRadius, Color col, float border = 0.0f) {
        drawRoundedBox({x + w * 0.5f, y + h * 0.5f}, w, h, 0.0f, cornerRadius, col, border);
    }

    void drawUIParallelogram(float x, float y, float w, float h, float skew, Color cLeft, Color cRight) {
        Vec2 p0 = {x + skew, y};
        Vec2 p1 = {x + w + skew, y};
        Vec2 p2 = {x + w, y + h};
        Vec2 p3 = {x, y + h};
        pushQuad(p0, p1, p2, p3, {0,0}, {1,0}, {1,1}, {0,1}, cLeft, cRight, cRight, cLeft, 0.0f);
    }

    void drawLine(Vec2 a, Vec2 b, float thickness, Color cA, Color cB) {
        Vec2 d = b - a;
        float l = len(d);
        if (l < 1e-4f) return;
        Vec2 n = perp(d / l) * (thickness * 0.5f);
        pushQuad(a - n, b - n, b + n, a + n, {0,0}, {1,0}, {1,1}, {0,1}, cA, cB, cB, cA, 0.0f);
    }

    void drawLine(Vec2 a, Vec2 b, float thickness, Color col) {
        drawLine(a, b, thickness, col, col);
    }

    // Anti-aliased SDF Crescent Slash or Cone Telegraph
    void drawArc(Vec2 center, float radius, float innerRatio, float angle, float halfArcRad, Color col, bool isConeTelegraph = false) {
        Vec2 ux = fromAngle(angle);
        Vec2 uy = perp(ux);
        Vec2 p0 = center - ux * radius - uy * radius;
        Vec2 p1 = center + ux * radius - uy * radius;
        Vec2 p2 = center + ux * radius + uy * radius;
        Vec2 p3 = center - ux * radius + uy * radius;
        pushQuad(p0, p1, p2, p3, {-1,-1}, {1,-1}, {1,1}, {-1,1},
                 col, col, col, col, 5.0f, innerRatio, halfArcRad, isConeTelegraph ? 1.0f : 0.0f);
    }

    // Crisp Cross Glint Star (parry/telegraph flare!)
    void drawGlint(Vec2 center, float radius, float angle, Color col) {
        Vec2 ux = fromAngle(angle);
        Vec2 uy = perp(ux);
        float w = radius * 0.14f;
        // Horizontal diamond
        pushTri(center - ux * radius, center + uy * w, center + ux * radius, col.withA(0), col, col.withA(0));
        pushTri(center - ux * radius, center - uy * w, center + ux * radius, col.withA(0), col, col.withA(0));
        // Vertical diamond
        pushTri(center - uy * radius * 0.8f, center + ux * w, center + uy * radius * 0.8f, col.withA(0), col, col.withA(0));
        pushTri(center - uy * radius * 0.8f, center - ux * w, center + uy * radius * 0.8f, col.withA(0), col, col.withA(0));
    }

    // ==================== CRISP FONT RENDERING ====================

    float measureText(const std::string& text, float scale) const {
        float x = 0.0f;
        for (char c : text) {
            if (c >= 32 && c < 127) {
                x += glyphs[c - 32].advance * scale;
            }
        }
        return x;
    }

    // align: 0 = left, 1 = center, 2 = right. Coordinates in UI pixels (Y down) or World (Y up).
    void drawText(const std::string& text, float x, float y, float scale, Color col, int align = 0) {
        if (text.empty()) return;
        float totalW = measureText(text, scale);
        float curX = x;
        if (align == 1) curX -= totalW * 0.5f;
        else if (align == 2) curX -= totalW;

        float yDir = inUI ? 1.0f : -1.0f;
        for (char c : text) {
            if (c < 32 || c >= 127) continue;
            const GlyphInfo& g = glyphs[c - 32];
            if (g.w > 0.0f && g.h > 0.0f) {
                float gx = curX + g.xOff * scale;
                float gy = y + g.yOff * scale * yDir;
                float gw = g.w * scale;
                float gh = g.h * scale * yDir;

                Vec2 p0 = {gx, gy};
                Vec2 p1 = {gx + gw, gy};
                Vec2 p2 = {gx + gw, gy + gh};
                Vec2 p3 = {gx, gy + gh};
                pushQuad(p0, p1, p2, p3,
                         {g.u0, g.v0}, {g.u1, g.v0}, {g.u1, g.v1}, {g.u0, g.v1},
                         col, col, col, col, 4.0f, 0, 0, 0);
            }
            curX += g.advance * scale;
        }
    }

    void drawTextShadow(const std::string& text, float x, float y, float scale, Color col, int align = 0, float shadowOff = 2.0f) {
        float yDir = inUI ? 1.0f : -1.0f;
        drawText(text, x + shadowOff, y + shadowOff * yDir, scale, Color(0.0f, 0.0f, 0.0f, col.a * 0.78f), align);
        drawText(text, x, y, scale, col, align);
    }

private:
    GLuint arenaProg = 0;
    GLuint batchProg = 0;
    GLuint brightProg = 0;
    GLuint blurProg = 0;
    GLuint postProg = 0;

    GLuint fsVAO = 0;
    GLuint batchVAO = 0;
    GLuint batchVBO = 0;

    GLuint sceneFBO = 0, sceneTex = 0;
    GLuint brightFBO = 0, brightTex = 0;
    GLuint blurFBO[2]{}, blurTex[2]{};
    int bloomW = 640, bloomH = 360;
    int blurW = 320, blurH = 180;

    GLuint fontTex = 0;
    GlyphInfo glyphs[96]{};

    std::vector<BatchVertex> verts;
    BlendMode currentBlend = BlendMode::Alpha;
    bool inUI = false;

    void applyBlend(BlendMode m) {
        if (m == BlendMode::Alpha) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        }
    }

    void flush() {
        if (verts.empty()) return;
        glUseProgram(batchProg);

        if (inUI) {
            glUniform1i(glGetUniformLocation(batchProg, "uIsUI"), 1);
            glUniform2f(glGetUniformLocation(batchProg, "uScreenSize"), (float)screenW, (float)screenH);
        } else {
            float aspect = (float)screenW / (float)screenH;
            float halfH = (720.0f * 0.5f) / camZoom;
            float halfW = halfH * aspect;
            glUniform1i(glGetUniformLocation(batchProg, "uIsUI"), 0);
            glUniform2f(glGetUniformLocation(batchProg, "uCamPos"), camPos.x, camPos.y);
            glUniform2f(glGetUniformLocation(batchProg, "uHalfExtents"), halfW, halfH);
            glUniform1f(glGetUniformLocation(batchProg, "uCamRot"), camRot);
        }

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, fontTex);
        glUniform1i(glGetUniformLocation(batchProg, "uFontTex"), 0);

        glBindVertexArray(batchVAO);
        glBindBuffer(GL_ARRAY_BUFFER, batchVBO);
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(verts.size() * sizeof(BatchVertex)), verts.data());
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts.size());
        verts.clear();
    }

    void initGeometry() {
        glGenVertexArrays(1, &fsVAO);

        glGenVertexArrays(1, &batchVAO);
        glGenBuffers(1, &batchVBO);
        glBindVertexArray(batchVAO);
        glBindBuffer(GL_ARRAY_BUFFER, batchVBO);
        glBufferData(GL_ARRAY_BUFFER, MAX_VERTS * sizeof(BatchVertex), nullptr, GL_DYNAMIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(BatchVertex), (void*)(4 * sizeof(float)));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(BatchVertex), (void*)(8 * sizeof(float)));
        glBindVertexArray(0);
    }

    void destroyFramebuffers() {
        if (sceneFBO) glDeleteFramebuffers(1, &sceneFBO);
        if (sceneTex) glDeleteTextures(1, &sceneTex);
        if (brightFBO) glDeleteFramebuffers(1, &brightFBO);
        if (brightTex) glDeleteTextures(1, &brightTex);
        if (blurFBO[0]) glDeleteFramebuffers(2, blurFBO);
        if (blurTex[0]) glDeleteTextures(2, blurTex);
        sceneFBO = sceneTex = brightFBO = brightTex = 0;
        blurFBO[0] = blurFBO[1] = blurTex[0] = blurTex[1] = 0;
    }

    void makeFBO(GLuint& fbo, GLuint& tex, int w, int h) {
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void createFramebuffers(int w, int h) {
        destroyFramebuffers();
        bloomW = std::max(w / 2, 128);
        bloomH = std::max(h / 2, 128);
        blurW = std::max(w / 4, 64);
        blurH = std::max(h / 4, 64);
        makeFBO(sceneFBO, sceneTex, w, h);
        makeFBO(brightFBO, brightTex, bloomW, bloomH);
        makeFBO(blurFBO[0], blurTex[0], blurW, blurH);
        makeFBO(blurFBO[1], blurTex[1], blurW, blurH);
    }

    bool buildFontAtlas() {
        constexpr int ATLAS_W = 1024;
        constexpr int ATLAS_H = 512;
        constexpr int FONT_PX = 48;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = ATLAS_W;
        bmi.bmiHeader.biHeight = -ATLAS_H; // top-down DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        HDC memDC = CreateCompatibleDC(nullptr);
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) { DeleteDC(memDC); return false; }

        HGDIOBJ oldBmp = SelectObject(memDC, dib);
        std::memset(bits, 0, ATLAS_W * ATLAS_H * 4);

        // Sleek geometric modern font (Bahnschrift SemiBold -> fallback Segoe UI Bold)
        HFONT font = CreateFontW(
            -FONT_PX, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Bahnschrift"
        );
        HGDIOBJ oldFont = SelectObject(memDC, font);

        SetBkMode(memDC, TRANSPARENT);
        SetTextColor(memDC, RGB(255, 255, 255));

        TEXTMETRICW tm{};
        GetTextMetricsW(memDC, &tm);
        int cellH = tm.tmHeight + 10;

        int penX = 4, penY = 4;
        for (int c = 32; c < 127; ++c) {
            wchar_t wc = (wchar_t)c;
            SIZE sz{};
            GetTextExtentPoint32W(memDC, &wc, 1, &sz);
            int padW = sz.cx + 12;

            if (penX + padW >= ATLAS_W - 4) {
                penX = 4;
                penY += cellH;
            }

            TextOutW(memDC, penX + 4, penY + 2, &wc, 1);

            GlyphInfo& g = glyphs[c - 32];
            g.u0 = (float)penX / (float)ATLAS_W;
            g.v0 = (float)penY / (float)ATLAS_H;
            g.u1 = (float)(penX + padW) / (float)ATLAS_W;
            g.v1 = (float)(penY + cellH) / (float)ATLAS_H;
            g.w = (float)padW / (float)FONT_PX;
            g.h = (float)cellH / (float)FONT_PX;
            g.advance = (float)sz.cx / (float)FONT_PX;
            g.xOff = -4.0f / (float)FONT_PX;
            g.yOff = -2.0f / (float)FONT_PX;

            penX += padW + 2;
        }

        // Convert RGB DIB to single-channel R8 alpha atlas
        std::vector<uint8_t> alphaData(ATLAS_W * ATLAS_H);
        const uint8_t* src = (const uint8_t*)bits;
        for (int i = 0; i < ATLAS_W * ATLAS_H; ++i) {
            alphaData[i] = src[i * 4 + 1]; // green channel
        }

        glGenTextures(1, &fontTex);
        glBindTexture(GL_TEXTURE_2D, fontTex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, ATLAS_W, ATLAS_H, 0, GL_RED, GL_UNSIGNED_BYTE, alphaData.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        SelectObject(memDC, oldFont);
        SelectObject(memDC, oldBmp);
        DeleteObject(font);
        DeleteObject(dib);
        DeleteDC(memDC);
        return true;
    }

    GLuint compileShader(GLenum type, const char* src, const char* label) {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024];
            glGetShaderInfoLog(s, sizeof(log), nullptr, log);
            std::string msg = std::string("Shader compile error (") + label + "):\n" + log;
            MessageBoxA(nullptr, msg.c_str(), "EclipseBlade GLSL Error", MB_OK | MB_ICONERROR);
            glDeleteShader(s);
            return 0;
        }
        return s;
    }

    GLuint linkProgram(const char* vsSrc, const char* fsSrc, const char* label) {
        GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc, label);
        if (!vs) return 0;
        GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc, label);
        if (!fs) { glDeleteShader(vs); return 0; }
        GLuint p = glCreateProgram();
        glAttachShader(p, vs);
        glAttachShader(p, fs);
        glLinkProgram(p);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[1024];
            glGetProgramInfoLog(p, sizeof(log), nullptr, log);
            std::string msg = std::string("Program link error (") + label + "):\n" + log;
            MessageBoxA(nullptr, msg.c_str(), "EclipseBlade GLSL Error", MB_OK | MB_ICONERROR);
            glDeleteProgram(p);
            return 0;
        }
        return p;
    }

    bool compileAllShaders() {
        // Shared full-screen triangle VS
        const char* fsTriangleVS = R"GLSL(
#version 330 core
out vec2 vUV;
void main() {
    vec2 pos[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
    gl_Position = vec4(pos[gl_VertexID], 0.0, 1.0);
    vUV = pos[gl_VertexID] * 0.5 + 0.5;
}
)GLSL";

        // 1. Procedural Gothic Temple Arena Shader with Dynamic Point Lights & Specular Wet Stone
        const char* arenaFS = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform vec2 uCamPos;
uniform vec2 uHalfExtents;
uniform float uCamRot;
uniform float uTime;
uniform float uArenaRadius;
uniform float uArenaEnergy;
uniform float uEclipseTint;
uniform int uNumLights;
uniform vec4 uLightPosRad[16];
uniform vec4 uLightColInt[16];

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x),
        u.y
    );
}

float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise(p);
        p *= 2.03;
        a *= 0.5;
    }
    return v;
}

void main() {
    vec2 ndc = vUV * 2.0 - 1.0;
    vec2 local = ndc * uHalfExtents;
    float c = cos(uCamRot), s = sin(uCamRot);
    vec2 wp = uCamPos + vec2(local.x * c - local.y * s, local.x * s + local.y * c);

    float r = length(wp);
    float ang = atan(wp.y, wp.x);

    // Abyssal void outside arena
    if (r > uArenaRadius + 28.0) {
        float mist = fbm(wp * 0.0045 + vec2(uTime * 0.04, -uTime * 0.03));
        float edgeGlow = exp(-(r - uArenaRadius - 28.0) * 0.015);
        vec3 voidCol = mix(vec3(0.014, 0.016, 0.032), vec3(0.06, 0.025, 0.045), uEclipseTint);
        vec3 rimCol = mix(vec3(0.08, 0.24, 0.36), vec3(0.42, 0.06, 0.12), uEclipseTint);
        FragColor = vec4(voidCol + rimCol * edgeGlow * (0.35 + 0.65 * mist), 1.0);
        return;
    }

    // Obsidian Stone Tiles (staggered masonry)
    float tileSize = 96.0;
    vec2 tp = wp / tileSize;
    float row = floor(tp.y);
    tp.x += mod(row, 2.0) * 0.5;
    vec2 tileID = floor(tp);
    vec2 tileUV = fract(tp);

    float tileRand = hash21(tileID);
    float mortar = smoothstep(0.0, 0.045, tileUV.x) * smoothstep(1.0, 0.955, tileUV.x)
                 * smoothstep(0.0, 0.045, tileUV.y) * smoothstep(1.0, 0.955, tileUV.y);

    float stoneGrain = fbm(wp * 0.035);
    float fineCrack = smoothstep(0.46, 0.50, abs(fbm(wp * 0.018 + tileRand * 4.0) - 0.5));
    float wetPuddle = smoothstep(0.56, 0.72, fbm(wp * 0.0075 + 2.7));

    vec3 baseStone = mix(vec3(0.048, 0.052, 0.072), vec3(0.078, 0.082, 0.105), tileRand * 0.6 + stoneGrain * 0.4);
    baseStone *= mix(0.38, 1.0, mortar);
    baseStone *= mix(0.62, 1.0, fineCrack);

    // Temple Sanctuary Concentric Sacred Runes
    float runeGlow = 0.0;
    float ring1 = smoothstep(4.5, 1.0, abs(r - 170.0));
    float ring2 = smoothstep(3.5, 0.8, abs(r - 188.0));
    float ring3 = smoothstep(5.0, 1.2, abs(r - 470.0));
    float ringEdge = smoothstep(10.0, 1.5, abs(r - (uArenaRadius - 12.0)));
    float spokes = smoothstep(0.016, 0.003, abs(sin(ang * 4.0))) * smoothstep(168.0, 175.0, r) * smoothstep(475.0, 465.0, r);
    float glyphs = smoothstep(0.55, 0.85, sin(ang * 24.0 + sin(ang * 8.0)) * 0.5 + 0.5)
                 * smoothstep(172.0, 178.0, r) * smoothstep(186.0, 180.0, r);
    float pulse = 0.65 + 0.35 * sin(uTime * 2.2 - r * 0.008);
    runeGlow = (ring1 * 0.75 + ring2 * 0.5 + ring3 * 0.45 + spokes * 0.35 + glyphs * 0.9) * pulse * (0.28 + 0.72 * uArenaEnergy);

    vec3 runeCol = mix(vec3(0.15, 0.68, 1.0), vec3(1.25, 0.16, 0.24), uEclipseTint);
    vec3 edgeWall = mix(vec3(0.18, 0.72, 0.95), vec3(1.1, 0.18, 0.22), uEclipseTint) * ringEdge * (0.7 + 0.3 * sin(uTime * 3.0 + ang * 6.0));

    // Rim curb bevel
    float rimShade = smoothstep(uArenaRadius + 24.0, uArenaRadius - 8.0, r);
    baseStone *= mix(0.45, 1.0, rimShade);

    // Moonlight Ambient + Dynamic Point Lights
    vec3 ambient = mix(vec3(0.28, 0.34, 0.48), vec3(0.42, 0.18, 0.22), uEclipseTint);
    vec3 lit = baseStone * ambient;

    for (int i = 0; i < uNumLights; ++i) {
        vec2 lp = uLightPosRad[i].xy;
        float lr = max(uLightPosRad[i].z, 1.0);
        vec3 lc = uLightColInt[i].rgb;
        float li = uLightColInt[i].a;

        vec2 d = wp - lp;
        float dist = length(d);
        if (dist < lr) {
            float atten = 1.0 - dist / lr;
            atten = atten * atten;
            // Diffuse + wet puddle specular sheen!
            float spec = wetPuddle * pow(atten, 1.6) * 0.65 * mortar;
            lit += (baseStone * 1.45 + vec3(spec)) * lc * li * atten;
        }
    }

    // Subtle animated drifting temple fog
    float fog = fbm(wp * 0.004 + vec2(uTime * 0.055, uTime * 0.02));
    vec3 fogCol = mix(vec3(0.03, 0.06, 0.10), vec3(0.10, 0.02, 0.03), uEclipseTint);
    lit += fogCol * fog * 0.22;

    lit += runeCol * runeGlow + edgeWall * 0.85;
    FragColor = vec4(lit, 1.0);
}
)GLSL";

        // 2. Super-Batched Anti-Aliased SDF & Ribbon Shader
        const char* batchVS = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aCol;
layout(location = 3) in vec4 aParams;

uniform int uIsUI;
uniform vec2 uScreenSize;
uniform vec2 uCamPos;
uniform vec2 uHalfExtents;
uniform float uCamRot;

out vec2 vUV;
out vec4 vCol;
out vec4 vParams;

void main() {
    vUV = aUV;
    vCol = aCol;
    vParams = aParams;

    if (uIsUI == 1) {
        float nx = (aPos.x / uScreenSize.x) * 2.0 - 1.0;
        float ny = 1.0 - (aPos.y / uScreenSize.y) * 2.0;
        gl_Position = vec4(nx, ny, 0.0, 1.0);
    } else {
        vec2 d = aPos - uCamPos;
        float c = cos(-uCamRot), s = sin(-uCamRot);
        vec2 r = vec2(d.x * c - d.y * s, d.x * s + d.y * c);
        gl_Position = vec4(r / uHalfExtents, 0.0, 1.0);
    }
}
)GLSL";

        const char* batchFS = R"GLSL(
#version 330 core
in vec2 vUV;
in vec4 vCol;
in vec4 vParams;

uniform sampler2D uFontTex;
out vec4 FragColor;

void main() {
    float type = vParams.x;
    vec4 col = vCol;

    if (type < 0.5) {
        // 0: Solid / Gradient geometry (sword ribbons, capes, shards)
        FragColor = col;
    } else if (type < 1.5) {
        // 1: Anti-aliased SDF Circle or Soft Radial Glow
        float d = length(vUV);
        float soft = max(vParams.y, fwidth(d) * 1.25);
        float alpha;
        if (vParams.y > 0.5) {
            // Smooth radial light/glow falloff
            alpha = clamp(1.0 - d, 0.0, 1.0);
            alpha = pow(alpha, 2.2);
        } else {
            alpha = 1.0 - smoothstep(1.0 - soft, 1.0, d);
        }
        if (alpha <= 0.001) discard;
        FragColor = vec4(col.rgb, col.a * alpha);
    } else if (type < 2.5) {
        // 2: Anti-aliased SDF Ring
        float d = length(vUV);
        float innerR = vParams.y;
        float aa = max(vParams.z, fwidth(d) * 1.4);
        float outer = 1.0 - smoothstep(1.0 - aa, 1.0, d);
        float inner = smoothstep(innerR - aa, innerR, d);
        float alpha = outer * inner;
        if (alpha <= 0.001) discard;
        FragColor = vec4(col.rgb, col.a * alpha);
    } else if (type < 3.5) {
        // 3: Anti-aliased SDF Rounded Box (filled or hollow border)
        float aspect = vParams.y;
        float cr = vParams.z;
        float bw = vParams.w;
        vec2 b = vec2(aspect, 1.0) - vec2(cr);
        vec2 q = abs(vUV) - b;
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - cr;
        float aa = max(0.015, fwidth(d) * 1.35);
        float alpha = 1.0 - smoothstep(-aa, aa, d);
        if (bw > 0.001) {
            float inner = smoothstep(-bw - aa, -bw + aa, d);
            alpha *= inner;
        }
        if (alpha <= 0.001) discard;
        FragColor = vec4(col.rgb, col.a * alpha);
    } else if (type < 4.5) {
        // 4: Crisp Font Atlas Glyph
        float a = texture(uFontTex, vUV).r;
        if (a <= 0.01) discard;
        FragColor = vec4(col.rgb, col.a * a);
    } else {
        // 5: Anti-aliased SDF Slash Crescent or Cone Telegraph
        float r = length(vUV);
        float ang = abs(atan(vUV.y, vUV.x));
        float innerR = vParams.y;
        float halfAng = vParams.z;
        float isCone = vParams.w;
        float aaR = max(0.025, fwidth(r) * 1.5);
        float aaA = max(0.03, fwidth(ang) * 1.5);

        float angMask = 1.0 - smoothstep(halfAng - aaA, halfAng + aaA, ang);
        if (isCone > 0.5) {
            // Telegraph Danger Cone (bright outer rim + translucent fill)
            float radMask = (1.0 - smoothstep(1.0 - aaR, 1.0, r)) * smoothstep(innerR, innerR + aaR, r);
            float rim = smoothstep(0.86, 0.96, r) + smoothstep(halfAng - 0.08, halfAng, ang);
            float alpha = radMask * angMask * (0.38 + 0.62 * clamp(rim, 0.0, 1.0));
            if (alpha <= 0.001) discard;
            FragColor = vec4(col.rgb, col.a * alpha);
        } else {
            // Razor Crescent Slash Wave (tapers cleanly at tips!)
            float taper = clamp(1.0 - (ang / max(halfAng, 0.001)), 0.0, 1.0);
            float dynInner = mix(0.98, innerR, pow(taper, 0.55));
            float outer = 1.0 - smoothstep(1.0 - aaR * 1.4, 1.0, r);
            float inner = smoothstep(dynInner - aaR * 2.5, dynInner + aaR, r);
            float core = smoothstep(0.75, 0.96, r) * taper;
            float alpha = outer * inner * angMask * pow(taper, 0.35);
            if (alpha <= 0.001) discard;
            vec3 c = col.rgb + vec3(core * 0.85);
            FragColor = vec4(c, col.a * alpha);
        }
    }
}
)GLSL";

        // 3. Bloom Bright-Pass Extraction Shader (soft knee)
        const char* brightFS = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uScene;
out vec4 FragColor;

void main() {
    vec3 col = texture(uScene, vUV).rgb;
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float threshold = 0.78;
    float knee = 0.35;
    float soft = clamp(lum - threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 0.0001);
    float contrib = max(soft, lum - threshold) / max(lum, 0.0001);
    FragColor = vec4(col * max(contrib, 0.0), 1.0);
}
)GLSL";

        // 4. Separable 9-Tap Gaussian Blur Shader
        const char* blurFS = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uDir;
out vec4 FragColor;

void main() {
    vec3 res = texture(uTex, vUV).rgb * 0.227027;
    res += texture(uTex, vUV + uDir * 1.0).rgb * 0.1945946;
    res += texture(uTex, vUV - uDir * 1.0).rgb * 0.1945946;
    res += texture(uTex, vUV + uDir * 2.0).rgb * 0.1216216;
    res += texture(uTex, vUV - uDir * 2.0).rgb * 0.1216216;
    res += texture(uTex, vUV + uDir * 3.0).rgb * 0.054054;
    res += texture(uTex, vUV - uDir * 3.0).rgb * 0.054054;
    res += texture(uTex, vUV + uDir * 4.0).rgb * 0.016216;
    res += texture(uTex, vUV - uDir * 4.0).rgb * 0.016216;
    FragColor = vec4(res, 1.0);
}
)GLSL";

        // 5. AAA Post-Processing Compositor (Shockwaves, Chromatic Aberration, Bloom, ACES Tone Mapping, Grading)
        const char* postFS = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform float uAspect;
uniform float uTime;
uniform float uChromatic;
uniform vec4 uFlash;
uniform float uInvert;
uniform float uSlowMo;
uniform float uOverdrive;
uniform float uBossBlood;
uniform float uLowHp;
uniform int uNumSW;
uniform vec4 uSW[4];
uniform float uSWStr[4];
out vec4 FragColor;

vec3 acesFilm(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

float rand(vec2 co) {
    return fract(sin(dot(co, vec2(12.9898, 78.233))) * 43758.5453);
}

void main() {
    vec2 uv = vUV;

    // Radial Shockwave Refraction Ripples
    for (int i = 0; i < uNumSW; ++i) {
        vec2 center = uSW[i].xy;
        float radius = uSW[i].z;
        float fade = uSW[i].w;
        vec2 diff = uv - center;
        vec2 diffAspect = vec2(diff.x * uAspect, diff.y);
        float d = length(diffAspect);
        float band = 0.048;
        float ring = exp(-pow((d - radius) / band, 2.0));
        if (d > 0.0001) {
            uv -= (diff / d) * ring * uSWStr[i] * fade;
        }
    }

    // Radial Chromatic Aberration
    vec2 fromCenter = uv - 0.5;
    float distC = length(fromCenter);
    float ca = (0.0012 + uChromatic * 0.014) * distC;
    vec3 sceneCol;
    sceneCol.r = texture(uScene, clamp(uv + fromCenter * ca, 0.001, 0.999)).r;
    sceneCol.g = texture(uScene, clamp(uv, 0.001, 0.999)).g;
    sceneCol.b = texture(uScene, clamp(uv - fromCenter * ca, 0.001, 0.999)).b;

    vec3 bloomCol = texture(uBloom, clamp(uv, 0.001, 0.999)).rgb;
    vec3 hdr = sceneCol + bloomCol * 0.72;

    // Cinematic Color Grading
    if (uSlowMo > 0.001) {
        float lum = dot(hdr, vec3(0.299, 0.587, 0.114));
        vec3 cool = mix(vec3(lum), hdr, 0.55) * vec3(0.78, 1.02, 1.24);
        hdr = mix(hdr, cool, uSlowMo * 0.75);
    }
    if (uOverdrive > 0.001) {
        hdr *= mix(vec3(1.0), vec3(1.16, 0.94, 0.90), uOverdrive * 0.75);
    }
    if (uBossBlood > 0.001) {
        hdr *= mix(vec3(1.0), vec3(1.10, 0.93, 0.96), uBossBlood * 0.65);
    }

    // ACES Filmic Tone Mapping + Gamma Correction
    vec3 col = acesFilm(hdr * 1.08);
    col = pow(col, vec3(1.0 / 2.2));

    // Vignette
    float vig = 1.0 - smoothstep(0.45, 1.18, distC * 1.28);
    col *= mix(0.42, 1.0, vig);

    // Low HP Crimson Edge Pulse
    if (uLowHp > 0.001) {
        float edge = smoothstep(0.32, 0.85, distC);
        col = mix(col, vec3(0.75, 0.04, 0.07), edge * uLowHp * 0.55);
    }

    // Impact Flash & Perfect-Parry Brief Invert Frame
    col = mix(col, uFlash.rgb, clamp(uFlash.a, 0.0, 0.85));
    if (uInvert > 0.01) {
        col = mix(col, vec3(1.0) - col, uInvert * 0.75);
    }

    // Subtle film grain
    col += (rand(uv * 320.0 + fract(uTime)) - 0.5) * 0.018;

    FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)GLSL";

        arenaProg  = linkProgram(fsTriangleVS, arenaFS, "Arena");
        batchProg  = linkProgram(batchVS, batchFS, "Batch");
        brightProg = linkProgram(fsTriangleVS, brightFS, "BrightPass");
        blurProg   = linkProgram(fsTriangleVS, blurFS, "Blur");
        postProg   = linkProgram(fsTriangleVS, postFS, "PostFX");
        return arenaProg && batchProg && brightProg && blurProg && postProg;
    }
};
