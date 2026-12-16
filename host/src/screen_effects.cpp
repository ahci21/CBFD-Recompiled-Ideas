// What lands on the screen and what happens to the picture as player 1 plays (the Visuals tab's Blood, Water, Dirt and
// Low Health; drawn by RT64, rt64.patch, render/rt64_conker_post.h). Each thing that lands does so by itself, and the
// shader (ConkerPostPS) works out from how long ago it was what has become of every part of it: this file only says
// when, and how much.
// - Blood as their health goes down (+0x1CA of object 0): a splash of its own each time, up to four at once.
// - Under water the picture sways and turns blue; coming up, it runs down the screen and leaves drops that dry. Being in
//   the water (+0xAD) isn't enough, as swimming on top of it is too: the game counts the breath held (+0xB2) with the
//   head under only, and sets it back to 0 above.
// - In the game's own rain drops keep landing. It keeps up to 300 of its drops around the camera (how many, 0x800DD436),
//   letting them come and go a few at a time, and while there are any func_15179B14 puts their splashes on the ground
//   every frame: the hook there (conker_rain in conker.toml) tells how hard it rains. In cutscenes too.
// - Dirt, with a shake, when the game rumbles the controller for a while, as it does for explosions and heavy blows
//   (rumble.cpp: it asks for it whatever is plugged in). Not while a weapon is fired, which rumbles too.
// - With one or two chocolates left the colours fade, and the edges beat.
//
// The game's memory is only read, once a frame (game_frame, its thread); how long each thing lasts goes by the clock on
// the main thread (update). Only while one player has the whole screen, in play: not as a level starts, nor on the
// netplay harness, where object 0 needn't be this machine's player.
//
// Started with CONKER_SCREEN_TEST set, they come round one after the other, four seconds each, to look at them.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "recomp.h"

#include "conker.hpp"

namespace RT64 {
    // landed: 4 of blood, 2 of dirt, then coming up out of the water, each packed (pack below). values: rain, underwater,
    // low health, the shake's x and y, the time.
    void setPostMoment(const uint32_t* landed, const float* values);
}

namespace {
    using clock = std::chrono::steady_clock;

    constexpr gpr player = (gpr)(int32_t)0x800CC2D0;
    constexpr gpr player_camera = (gpr)(int32_t)0x800DBFF0;
    constexpr gpr scene_address = (gpr)(int32_t)0x800BE9F0;
    constexpr uint16_t fire_buttons = 0x6000; // B and Z
    constexpr gpr rain_drops = (gpr)(int32_t)0x800DD436;
    constexpr float most_rain_drops = 300.0f;

    // From the game's thread.
    std::atomic<bool> playing = false;
    std::atomic<uint32_t> health = 0;
    std::atomic<int> health_lost = 0;       // since update last took it
    std::atomic<bool> head_under = false;
    std::atomic<bool> firing = false;
    std::atomic<float> raining = 0.0f;      // 0 to 1, as of:
    std::atomic<clock::time_point> rained{ clock::time_point{} };

    bool in_ram(uint32_t address) { return address >= 0x80000000u && address < 0x80800000u; }

    // Something that landed on the screen: how much of it, 0 to 1, and when.
    struct Landed {
        uint32_t seed = 0;
        float amount = 0.0f;
        clock::time_point when{};
    };

    void land(Landed& landed, float amount, clock::time_point now) {
        static uint32_t seed = 11;
        seed = (seed * 73 + 29) & 0xFF;
        landed = { seed, std::clamp(amount, 0.0f, 1.0f), now };
    }

    // In the place of the oldest.
    template <size_t N>
    void land(std::array<Landed, N>& all, float amount, clock::time_point now) {
        land(*std::min_element(all.begin(), all.end(), [](const Landed& a, const Landed& b) { return a.when < b.when; }), amount, now);
    }

    // As the shader takes it (shared/rt64_conker_post.h), or 0 once it's gone, `lasts` seconds after.
    uint32_t pack(const Landed& landed, float strength, float lasts, clock::time_point now) {
        const float age = std::chrono::duration<float>(now - landed.when).count();
        const uint32_t amount = (uint32_t)std::lround(std::clamp(landed.amount * strength, 0.0f, 1.0f) * 255.0f);
        if (amount == 0 || age < 0.0f || age > lasts) {
            return 0;
        }
        return (landed.seed << 24) | (amount << 16) | (uint32_t)std::min(age * 2048.0f, 65535.0f);
    }

    // Toward `target`, all the way in about `seconds`.
    void approach(float& value, float target, float seconds, float elapsed) {
        const float step = elapsed / seconds;
        value = value < target ? std::min(value + step, target) : std::max(value - step, target);
    }
}

void conker::screen_effects::game_frame(uint8_t* rdram) {
    static uint32_t last_scene = ~0u, last_health = 0;
    static int settled = 0;    // frames since the level started
    const uint32_t camera = (uint32_t)MEM_W(0, player_camera);
    const uint32_t own = (uint32_t)MEM_W(0x31C, player);
    const uint32_t scene = (uint32_t)MEM_W(0, scene_address);
    if (scene != last_scene) {
        last_scene = scene;
        settled = 0;
    }
    if (conker::netplay_profile::active() || MEM_W(0, player) == 0 || !in_ram(camera) || !in_ram(own) ||
        !conker::reticle::whole_screen(rdram, (gpr)(int32_t)camera)) {
        playing = false;
        settled = 0;
        return;
    }
    const uint32_t now = MEM_BU(0x1CA, player);
    if (settled < 45) {
        settled++;
        last_health = now;
        playing = false;
        return;
    }
    if (now < last_health) {
        health_lost += (int)(last_health - now);
    }
    last_health = now;
    health = now;
    head_under = MEM_HU(0xB2, player) > 4;
    const uint32_t buttons = (uint32_t)MEM_W(0x36C, (gpr)(int32_t)camera);
    firing = in_ram(buttons) && (MEM_HU(0, (gpr)(int32_t)buttons) & fire_buttons) != 0;
    playing = true;
}

// func_15179B14, as it starts.
extern "C" void conker_rain(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t camera = (uint32_t)MEM_W(0, player_camera);
    if (conker::netplay_profile::active() || !in_ram(camera) || !conker::reticle::whole_screen(rdram, (gpr)(int32_t)camera)) {
        return;
    }
    raining = std::clamp((float)MEM_H(0, rain_drops) / most_rain_drops, 0.0f, 1.0f);
    rained = clock::now();
}

void conker::screen_effects::update(const Strengths& strengths) {
    static clock::time_point last = clock::now(), started = last, last_fired = last, rumbling_since = last, last_dirt = last;
    static std::array<Landed, 4> blood;
    static std::array<Landed, 2> dirt;
    static Landed surfaced;
    static float rain = 0.0f, underwater = 0.0f, low = 0.0f, shake = 0.0f;
    static bool was_under = false, was_rumbling = false;

    const clock::time_point now = clock::now();
    const float elapsed = std::min(std::chrono::duration<float>(now - last).count(), 0.1f);
    const float time = std::fmod(std::chrono::duration<float>(now - started).count(), 1000.0f);
    last = now;
    auto since = [&](clock::time_point then) { return std::chrono::duration<float>(now - then).count(); };

    bool play = playing, under = play && head_under;
    float rains = since(rained) < 0.25f ? (float)raining : 0.0f;
    int lost = health_lost.exchange(0);
    uint32_t left = health;
    bool blast = false;

    static const bool test = std::getenv("CONKER_SCREEN_TEST") != nullptr;
    if (test) {
        static int last_turn = -1;
        const int turn = (int)(time / 4.0f) % 5;
        play = true;
        left = turn == 4 ? 1 : 6;
        lost = turn != last_turn && turn == 0 ? 2 : 0;
        under = turn == 1;
        blast = turn != last_turn && turn == 3;
        rains = turn == 4 ? 1.0f : 0.0f;
        last_turn = turn;
    }

    if (play && lost > 0) {
        land(blood, left == 0 ? 1.0f : 0.40f + 0.18f * (float)lost, now);
    }

    approach(underwater, under ? 1.0f : 0.0f, under ? 0.5f : 0.25f, elapsed);
    if (was_under && !under && play) {
        land(surfaced, 1.0f, now);
    }
    was_under = under;
    approach(rain, under ? 0.0f : rains, 1.5f, elapsed);

    if (firing) {
        last_fired = now;
    }
    const bool rumbling = play && conker::rumble::wanted(0);
    if (rumbling && !was_rumbling) {
        rumbling_since = now;
    }
    was_rumbling = rumbling;
    if (rumbling && since(rumbling_since) > 0.15f && since(last_fired) > 0.5f && !under) {
        shake = std::max(shake, 0.7f);
        blast = since(last_dirt) > 2.0f;
    }
    if (blast) {
        last_dirt = now;
        shake = 0.8f;
        land(dirt, 0.95f, now);
    }
    approach(shake, 0.0f, 0.5f, elapsed);

    approach(low, !play ? 0.0f : left == 1 ? 1.0f : left == 2 ? 0.55f : 0.0f, 0.8f, elapsed);

    // Out of play (a menu's level, loading) nothing stays on the screen. Under water it's washed off.
    if (!play) {
        blood = {};
        dirt = {};
        surfaced = {};
    }
    else if (under && underwater > 0.95f) {
        dirt = {};
        surfaced = {};
    }

    const std::array<uint32_t, 7> landed = {
        pack(blood[0], strengths.blood, 7.0f, now), pack(blood[1], strengths.blood, 7.0f, now),
        pack(blood[2], strengths.blood, 7.0f, now), pack(blood[3], strengths.blood, 7.0f, now),
        pack(dirt[0], strengths.dirt, 5.0f, now), pack(dirt[1], strengths.dirt, 5.0f, now),
        pack(surfaced, strengths.water, 9.5f, now),
    };
    const float sway = shake * shake * 0.006f * strengths.dirt;
    const std::array<float, 6> values = {
        rain * strengths.water, underwater * strengths.water, low * strengths.low_health,
        sway * std::sin(time * 61.0f), sway * std::sin(time * 47.0f + 1.3f), time,
    };
    RT64::setPostMoment(landed.data(), values.data());
}
