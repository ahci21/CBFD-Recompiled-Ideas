// Melee in multiplayer, being worked out: for now, keys to look at the weapons and strikes with, only when the program
// is started with CONKER_AIM_LOG set. From hooks in conker.toml.
//
// A character's weapon is +0x75 of its +0x31C (0 for none, then +0x7C, one to go by when there's none, counts), and
// func_1506045C runs it each frame: the weapon's own code (func_15065A5C, a case for each number), then, with B pressed
// or +0x7B set, the strike without one (func_150642AC). That strike is left out with a weapon in hand, and in scenes
// 0x2B, 0x2D, 0x30 and 0x34. In the other arenas it's animation 0x354, or with one of two cheats on (bits 0x400 and
// 0x800 of D_800E9D00) 0x355 or 0x1DC, the story's.
//
// - F9 puts the next weapon in player 1's hands, of those with a picture in multiplayer's HUD (func_150918EC).
// - F10 does the next of the three strikes, whatever the scene. A weapon in hand is put aside while it lasts, and comes
//   back after it.
// Each is named by its number in the corner and in the log. Neither while aiming (+0x78), nor dead, nor on the harness.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>

#include "recomp.h"

#include "conker.hpp"

#if defined(CONKER_RT64)
#include <SDL.h>

namespace {
    const bool testing = std::getenv("CONKER_AIM_LOG") != nullptr;

    constexpr uint32_t player_one = 0x800CC2D0;
    constexpr gpr in_arena = (gpr)(int32_t)0x800BE616;
    constexpr gpr scene = (gpr)(int32_t)0x800BE9F0;
    constexpr uint8_t weapons[] = { 0x09, 0x14, 0x15, 0x16, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x32, 0x33, 0x3F, 0x40, 0x41 };
    constexpr uint16_t strikes[] = { 0x354, 0x355, 0x1DC };
    // A strike that hasn't ended by itself gives the weapon back after this many frames.
    constexpr int longest_strike = 90;
    constexpr float strike_speed = 1.35f;   // D_800997E4, the game's for these

    size_t next_weapon = 0, next_strike = 0;
    uint16_t strike_wanted = 0;     // the animation to start this frame
    uint16_t striking = 0;          // the one under way
    int strike_frames = 0;
    uint8_t weapon_aside = 0, usual_aside = 0;

    // Whether a key went down since the last call.
    bool pressed(SDL_Scancode key, bool& was) {
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        const bool down = keys != nullptr && keys[key] != 0;
        const bool now = down && !was;
        was = down;
        return now;
    }

    void tell(uint8_t* rdram, gpr character, const char* what, uint32_t number, size_t index, size_t count) {
        char text[64];
        std::snprintf(text, sizeof(text), "%s %X (%zu of %zu)", what, number, index + 1, count);
        conker::notices::show(text, true);
        std::printf("[melee] %s, model %02X, scene %X\n", text, (uint32_t)MEM_BU(0x4, character), (uint32_t)MEM_W(0, scene));
        std::fflush(stdout);
    }

    void end_strike(uint8_t* rdram, gpr own, const char* why) {
        // Not over a weapon picked up meanwhile.
        if (MEM_BU(0x75, own) == 0) {
            MEM_B(0x75, own) = (int8_t)weapon_aside;
        }
        MEM_B(0x7C, own) = (int8_t)usual_aside;
        std::printf("[melee] strike %X over after %d frames: %s; weapon %X back\n", striking, strike_frames, why, weapon_aside);
        std::fflush(stdout);
        striking = 0;
    }
}
#endif

// func_1506045C at its start (0x15060498, $v1 about to be loaded): $s1 the character, before its weapon runs.
extern "C" void conker_mp_melee_frame(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    // 0x60($sp): set when the function calls itself, to put a weapon away.
    if (!testing || (uint32_t)ctx->r17 != player_one || MEM_W(0x60, ctx->r29) != 0) {
        return;
    }
    const gpr character = ctx->r17;
    const gpr own = (gpr)(int32_t)MEM_W(0x31C, character);
    static bool weapon_key = false, strike_key = false;
    const bool weapon_pressed = pressed(SDL_SCANCODE_F9, weapon_key), strike_pressed = pressed(SDL_SCANCODE_F10, strike_key);
    strike_wanted = 0;
    const bool arena = MEM_BU(0, in_arena) != 0 && !conker::netplay_profile::active();
    const bool dead = MEM_BU(0x1CA, character) == 0;
    if (striking != 0) {
        strike_frames++;
        if (!arena) {
            striking = 0;   // another level: what was put aside is gone with it
        }
        else if (dead) {
            end_strike(rdram, own, "dead");
        }
        else if (strike_frames > 2 && MEM_HU(0x84, character) != striking) {
            end_strike(rdram, own, "ended");
        }
        else if (strike_frames > longest_strike) {
            end_strike(rdram, own, "too long");
        }
        return;
    }
    if (!arena || dead || MEM_BU(0x78, own) != 0) {
        return;
    }
    if (weapon_pressed) {
        MEM_B(0x75, own) = (int8_t)weapons[next_weapon];
        tell(rdram, character, "Weapon", weapons[next_weapon], next_weapon, std::size(weapons));
        next_weapon = (next_weapon + 1) % std::size(weapons);
    }
    else if (strike_pressed) {
        strike_wanted = strikes[next_strike];
        tell(rdram, character, "Strike", strike_wanted, next_strike, std::size(strikes));
        next_strike = (next_strike + 1) % std::size(strikes);
        weapon_aside = MEM_BU(0x75, own);
        usual_aside = MEM_BU(0x7C, own);
        MEM_B(0x75, own) = 0;
        MEM_B(0x7C, own) = 0;
        striking = strike_wanted;
        strike_frames = 0;
    }
#endif
}

// func_1506045C at 0x15060738: $t7 is +0x7B, about to be tested for calling func_150642AC; $s1 the character.
extern "C" void conker_mp_melee_call(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    if (strike_wanted != 0 && (uint32_t)ctx->r17 == player_one && MEM_W(0x60, ctx->r29) == 0) {
        ctx->r15 = 1;
    }
#endif
}

// func_150642AC at 0x15064950: $t0 is the animation it's about to play (0 for none), $f16 its speed, 0x64($sp) its
// blending; $s0 the character. The rest is as the function's own strike sets it.
extern "C" void conker_mp_melee_strike(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    if (strike_wanted == 0 || (uint32_t)ctx->r16 != player_one) {
        return;
    }
    ctx->r8 = strike_wanted;
    ctx->f16.fl = strike_speed;
    MEM_W(0x64, ctx->r29) = 0;
    MEM_W(0x7C, ctx->r29) = 0;
    MEM_B(0x83, ctx->r16) = (int8_t)0xFF;
    MEM_B(0x80, ctx->r16) = 1;
    strike_wanted = 0;
#endif
}
