// Multiplayer: Melee (General tab): a strike on a button of its own (Controls: Hotkeys, V by default), in any arena and
// with any weapon in hand, each kind of character with a weapon of its own. From hooks in conker.toml.
//
// The game has the strike. func_1506045C runs a character's weapon each frame (+0x75 of its +0x31C, 0 for none, then
// +0x7C, one to go by when there's none), and with B pressed the strike without one (func_150642AC), which hurts whoever
// it meets. But that's left out with a weapon in hand, and in scenes 0x2B, 0x2D, 0x30 and 0x34 whatever's in hand. Where
// it isn't, it's animation 0x354, or with one of two cheats on (bits 0x400 and 0x800 of D_800E9D00) 0x355 or 0x1DC, the
// story's frying pan. All three work in every scene tried, and hurt there too.
//
// As the button is pressed, the weapon in hand is put aside (both fields set to 0), func_150642AC is called as if for B
// (conker_mp_melee_call) and given the strike's animation (conker_mp_melee_strike). As the animation ends (30 frames),
// or the character dies, the weapon comes back, unless another was picked up meanwhile.
//
// What's struck with is a prop (func_15083568 puts one in a character's hands, by its number; func_150836CC takes it
// away), put there by an event in the animation. In the arenas it was seen for a frame only, so it's put there each
// frame from the strike's start to its end: the game leaves one that's there already alone (func_15030AF4). The frying
// pan is 0x10, which the game itself keeps for animation 0x1DC alone; the others' are learnt from the animation's own
// event the first time (conker_mp_melee_prop).
//
// Player 1's only (a hotkey isn't any one player's), on the ground, and not while aiming or busy. Not on the netplay
// harness, where every machine has to do the same. With CONKER_AIM_LOG set, the log tells of each strike.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <variant>
#include <vector>

#include "recomp.h"

#include "conker.hpp"

#if defined(CONKER_RT64)
#include "recompui/config.h"

extern "C" void func_15083568(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_150836CC(uint8_t* rdram, recomp_context* ctx);

namespace {
    const std::string melee_option = "mp_melee";
    enum class Melee : uint32_t { ByCharacter, Bat, Club, FryingPan, Off };
    constexpr uint16_t bat = 0x354, club = 0x355, frying_pan = 0x1DC;

    const bool logging = std::getenv("CONKER_AIM_LOG") != nullptr;

    constexpr uint32_t player_one = 0x800CC2D0;
    constexpr gpr in_arena = (gpr)(int32_t)0x800BE616;
    // A strike that hasn't ended by itself gives the weapon back after this many frames.
    constexpr int longest_strike = 90;
    constexpr float strike_speed = 1.35f;   // D_800997E4, the game's for these
    // A press the game hasn't taken within this long is forgotten.
    constexpr auto press_lasts = std::chrono::milliseconds(150);

    // When the button was pressed (steady clock ticks, 0 once taken), from the main thread.
    std::atomic<int64_t> pressed_at = 0;

    uint16_t strike_wanted = 0;     // the animation to start this frame
    uint16_t striking = 0;          // the one under way
    int strike_frames = 0;
    uint8_t weapon_aside = 0, usual_aside = 0;

    // Each strike's prop (0 while it isn't known).
    struct Prop { uint16_t strike; uint32_t number; };
    Prop props[] = { { bat, 0 }, { club, 0 }, { frying_pan, 0x10 } };
    bool holding = false;   // our own call of the game's, not an event's

    Prop* prop_of(uint16_t strike) {
        for (Prop& prop : props) {
            if (prop.strike == strike) {
                return &prop;
            }
        }
        return nullptr;
    }

    // Puts the strike's prop in the character's hands, or takes it away. With a context and a stack of its own, below the
    // hooked function's. f_odd points into the context it's of.
    void hold_prop(uint8_t* rdram, recomp_context* ctx, gpr character, bool hold) {
        const Prop* prop = prop_of(striking);
        if (prop == nullptr || prop->number == 0) {
            return;
        }
        recomp_context call = *ctx;
        call.f_odd = (uint32_t*)((uint8_t*)&call + ((uint8_t*)ctx->f_odd - (uint8_t*)ctx));
        call.r29 = ADD32(ctx->r29, -0x80);
        call.r4 = character;
        call.r5 = prop->number;
        call.r6 = (gpr)(int32_t)0x3F800000; // its size, 1
        call.r7 = 0;
        holding = true;
        if (hold) {
            func_15083568(rdram, &call);
        }
        else {
            func_150836CC(rdram, &call);
        }
        holding = false;
    }

    Melee setting() {
        if (conker::netplay_profile::active()) {
            return Melee::Off;
        }
        recomp::config::Config* config = recompui::config::find_option_config(melee_option);
        return config == nullptr ? Melee::Off : static_cast<Melee>(std::get<uint32_t>(config->get_option_value(melee_option)));
    }

    // The character's strike: the squirrels' is Conker's. The others are told apart as their models are found out.
    uint16_t strike_of(uint8_t* rdram, gpr character, Melee melee) {
        switch (melee) {
            case Melee::Bat: return bat;
            case Melee::Club: return club;
            case Melee::FryingPan: return frying_pan;
            default: return conker::mp_tail_spin::is_squirrel(rdram, character) ? frying_pan : bat;
        }
    }

    bool take_press() {
        const int64_t at = pressed_at.exchange(0);
        if (at == 0) {
            return false;
        }
        const auto since = std::chrono::steady_clock::duration(std::chrono::steady_clock::now().time_since_epoch().count() - at);
        return since < press_lasts;
    }

    float height_off_ground(uint8_t* rdram, gpr character) {
        const union { uint32_t word; float value; } height{ (uint32_t)MEM_W(0x28, character) };
        return height.value;
    }

    void end_strike(uint8_t* rdram, recomp_context* ctx, gpr character, gpr own, const char* why) {
        hold_prop(rdram, ctx, character, false);
        if (MEM_BU(0x75, own) == 0) {
            MEM_B(0x75, own) = (int8_t)weapon_aside;
        }
        MEM_B(0x7C, own) = (int8_t)usual_aside;
        if (logging) {
            std::printf("[melee] strike %X over after %d frames: %s; weapon %X back\n", striking, strike_frames, why, weapon_aside);
            std::fflush(stdout);
        }
        striking = 0;
    }
}

void conker::mp_melee::press() {
    pressed_at = std::chrono::steady_clock::now().time_since_epoch().count();
}

void conker::mp_melee::add_options(recomp::config::Config& config) {
    static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
        {Melee::ByCharacter, "ByCharacter", "By Character"},
        {Melee::Bat, "Bat", "Bat"},
        {Melee::Club, "Club", "Club"},
        {Melee::FryingPan, "FryingPan", "Frying Pan"},
        {Melee::Off, "Off", "Off"},
    };
    config.add_enum_option(melee_option, "Multiplayer: Melee",
        "What player 1 strikes with in multiplayer on the Melee button (V by default: Controls, Hotkeys), whatever the "
        "weapon in hand, which comes back after. <recomp-color primary>By Character</recomp-color> gives squirrels "
        "Conker's frying pan and the others a bat. Not in the air, while aiming, or in netplay matches. "
        "<recomp-color primary>Off</recomp-color> matches the original game, which only has a strike in some modes.",
        choices, Melee::ByCharacter);
}
#endif

// func_1506045C at 0x15060498, before the character's weapon is run: $s1 the character.
extern "C" void conker_mp_melee_frame(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    // 0x60($sp): set when the function calls itself, to put a weapon away.
    if ((uint32_t)ctx->r17 != player_one || MEM_W(0x60, ctx->r29) != 0) {
        return;
    }
    const gpr character = ctx->r17;
    const gpr own = (gpr)(int32_t)MEM_W(0x31C, character);
    const bool press = take_press();
    strike_wanted = 0;
    const bool arena = MEM_BU(0, in_arena) != 0;
    const bool dead = MEM_BU(0x1CA, character) == 0;
    if (striking != 0) {
        strike_frames++;
        if (!arena) {
            striking = 0;   // another level: what was put aside went with the last
        }
        else if (dead) {
            end_strike(rdram, ctx, character, own, "dead");
        }
        else if (strike_frames > 2 && MEM_HU(0x84, character) != striking) {
            end_strike(rdram, ctx, character, own, "ended");
        }
        else if (strike_frames > longest_strike) {
            end_strike(rdram, ctx, character, own, "too long");
        }
        else if (MEM_HU(0x84, character) == striking) {
            hold_prop(rdram, ctx, character, true);
        }
        return;
    }
    if (!press || !arena || dead) {
        return;
    }
    const Melee melee = setting();
    // Aiming, held by something (+0x4E), in the water, stunned, busy with an animation of its own, or off the ground.
    if (melee == Melee::Off || MEM_BU(0x78, own) != 0 || MEM_BU(0x4E, own) != 0 || MEM_BU(0xAD, character) != 0 ||
        MEM_BU(0x104, character) != 0 || MEM_BU(0x13C, character) != 0 || height_off_ground(rdram, character) > 1.0f) {
        if (logging) {
            std::printf("[melee] not now: aiming %X, held %u, water %u, stunned %u, busy %u, height %.1f\n", (uint32_t)MEM_BU(0x78, own),
                (uint32_t)MEM_BU(0x4E, own), (uint32_t)MEM_BU(0xAD, character), (uint32_t)MEM_BU(0x104, character),
                (uint32_t)MEM_BU(0x13C, character), height_off_ground(rdram, character));
            std::fflush(stdout);
        }
        return;
    }
    weapon_aside = MEM_BU(0x75, own);
    usual_aside = MEM_BU(0x7C, own);
    MEM_B(0x75, own) = 0;
    MEM_B(0x7C, own) = 0;
    strike_wanted = striking = strike_of(rdram, character, melee);
    strike_frames = 0;
    if (logging) {
        std::printf("[melee] strike %X, model %02X, weapon %X (%X) aside\n", striking, (uint32_t)MEM_BU(0x4, character), weapon_aside, usual_aside);
        std::fflush(stdout);
    }
#endif
}

// func_15083568 at 0x1508356C: $a0 the character (or object) given a prop, $a1 its number.
extern "C" void conker_mp_melee_prop(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    if (striking == 0 || holding || (uint32_t)ctx->r4 != player_one) {
        return;
    }
    const uint32_t number = (uint32_t)ctx->r5;
    if (logging) {
        std::printf("[melee] prop %X given at frame %d of strike %X, from %08X\n", number, strike_frames, striking, (uint32_t)ctx->r31);
        std::fflush(stdout);
    }
    Prop* prop = prop_of(striking);
    if (prop != nullptr && prop->number == 0 && MEM_HU(0x84, ctx->r4) == striking) {
        prop->number = number;
    }
#endif
}

// func_150836CC at 0x150836D0: the same, for one taken away.
extern "C" void conker_mp_melee_prop_away(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    if (logging && striking != 0 && !holding && (uint32_t)ctx->r4 == player_one) {
        std::printf("[melee] prop %X taken away at frame %d of strike %X, from %08X\n", (uint32_t)ctx->r5, strike_frames, striking, (uint32_t)ctx->r31);
        std::fflush(stdout);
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
// blending and 0x7C($sp) whether it's kept from playing; $s0 the character. The rest is as its own strike sets it.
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
