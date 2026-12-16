// Multiplayer: Tail Spin (General tab): the story's hover in multiplayer, jumping and then A again in the air, when
// Conker spins his tail and falls slowly for a while. From a hook in conker.toml.
//
// func_1505F298 does a character's jump. Its end is the hover: A pressed (D_800CC288) in the air after a jump (+0x31
// of his +0x31C is 1 or 2) starts it, with animation 0xE9 and sound 0x61E, and +0x31 then counts from 3 while it's
// held, up to 0x3E, each frame keeping him from falling faster than 8. All of it is skipped in a multiplayer arena, on
// D_800BE616 loaded into $t4 at 0x15060104. With the setting on it reads as 0 there for the characters people play:
// the first objects, up to the last player's (D_80082FA0). The bots, which press A too, jump as they did.
//
// Squirrels only, unless set to Everyone: a character is known by its model, the one loaded (+0x4) or the first of its
// list (+0x2C4, see model_detail.cpp). The numbers have no names, so the squirrels' are listed as they're found out by
// playing: Conker's own, with the shotgun, and the soldier's.
//
// Not on the netplay harness: it changes how the characters move, which has to be the same on every machine.
//
// Started with CONKER_AIM_LOG set, the log tells of each A pressed there, with what the hover goes by.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <variant>
#include <vector>

#include "recomp.h"

#include "conker.hpp"

#if defined(CONKER_RT64)
#include "recompui/config.h"

namespace {
    const std::string tail_spin_option = "mp_tail_spin_for";
    enum class TailSpin : uint32_t { Squirrels, Everyone, Off };

    constexpr uint8_t squirrels[] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x3B, 0x80 };
    constexpr uint32_t no_model = 0xFFFF;

    constexpr uint32_t game_objects = 0x800CC2D0, object_size = 0x32C;
    constexpr gpr last_player = (gpr)(int32_t)0x80082FA0;
    constexpr gpr pressed_buttons = (gpr)(int32_t)0x800CC288;

    const bool logging = std::getenv("CONKER_AIM_LOG") != nullptr;

    TailSpin setting() {
        if (conker::netplay_profile::active()) {
            return TailSpin::Off;
        }
        recomp::config::Config* config = recompui::config::find_option_config(tail_spin_option);
        return config == nullptr ? TailSpin::Off : static_cast<TailSpin>(std::get<uint32_t>(config->get_option_value(tail_spin_option)));
    }

    // The first model of a character's list, or no_model.
    uint32_t first_model(uint8_t* rdram, gpr character) {
        const uint32_t models = (uint32_t)MEM_W(0x2C4, character);
        return models >= 0x80000000u && models < 0x80800000u ? MEM_BU(0, (gpr)(int32_t)models) : no_model;
    }

}

bool conker::mp_tail_spin::is_squirrel(uint8_t* rdram, gpr character) {
    const uint32_t loaded = MEM_BU(0x4, character), first = first_model(rdram, character);
    return std::any_of(std::begin(squirrels), std::end(squirrels), [=](uint8_t model) { return model == loaded || model == first; });
}

void conker::mp_tail_spin::log_characters(uint8_t* rdram) {
    if (!logging || MEM_BU(0, (gpr)(int32_t)0x800BE616) == 0) {
        return;
    }
    static uint32_t last[4] = { ~0u, ~0u, ~0u, ~0u };
    const int32_t players = MEM_W(0, last_player);
    for (int32_t i = 0; i <= players && i < 4; i++) {
        const gpr character = (gpr)(int32_t)(game_objects + i * object_size);
        if (MEM_W(0, character) == 0) {
            continue;
        }
        const uint32_t loaded = MEM_BU(0x4, character), first = first_model(rdram, character);
        if (last[i] == (loaded | first << 8)) {
            continue;
        }
        last[i] = loaded | first << 8;
        std::printf("[character] player %d: model %02X, first %02X, %s, scene %X\n", i + 1, loaded, first,
            is_squirrel(rdram, character) ? "a squirrel" : "not listed as a squirrel", (uint32_t)MEM_W(0, (gpr)(int32_t)0x800BE9F0));
        std::fflush(stdout);
    }
}

void conker::mp_tail_spin::add_options(recomp::config::Config& config) {
    static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
        {TailSpin::Squirrels, "Squirrels", "Squirrels"},
        {TailSpin::Everyone, "Everyone", "Everyone"},
        {TailSpin::Off, "Off", "Off"},
    };
    config.add_enum_option(tail_spin_option, "Multiplayer: Tail Spin",
        "Lets players hover with the tail in multiplayer as Conker does in the story: press A again in the air, and hold "
        "it. <recomp-color primary>Squirrels</recomp-color> keeps it to them, for their tails; "
        "<recomp-color primary>Everyone</recomp-color> gives it to any character. Bots don't hover, and it's off in "
        "netplay matches. <recomp-color primary>Off</recomp-color> matches the original game, where nobody can.",
        choices, TailSpin::Squirrels);
}
#endif

// func_1505F298 at 0x1506010C: $t4 is whether this is an arena, about to be tested; $s0 the character.
extern "C" void conker_mp_tail_spin(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    if (ctx->r12 == 0) {
        return;
    }
    const uint32_t object = (uint32_t)ctx->r16;
    const int32_t last = MEM_W(0, last_player);
    if (object < game_objects || last < 0 || last > 3 || object > game_objects + (uint32_t)last * object_size) {
        return;
    }
    const TailSpin who = setting();
    if (who == TailSpin::Off || (who == TailSpin::Squirrels && !conker::mp_tail_spin::is_squirrel(rdram, ctx->r16))) {
        return;
    }
    if (logging && (MEM_W(0, pressed_buttons) & 0x8000)) {
        const gpr own = (gpr)(int32_t)MEM_W(0x31C, ctx->r16);
        // It starts with phase 1 or 2, was (the phase as the function began) not 0, weapon 0 and water 0.
        std::printf("[tail] A in the air: player %u phase %u was %u weapon %u water %u state %02X anim %X busy %u\n",
            (object - game_objects) / object_size + 1, (uint32_t)MEM_BU(0x31, own), (uint32_t)MEM_BU(0x77, ctx->r29),
            (uint32_t)MEM_BU(0x4E, own), (uint32_t)MEM_BU(0xAD, ctx->r16), (uint32_t)MEM_BU(0x4, ctx->r16),
            (uint32_t)MEM_HU(0x84, ctx->r16), (uint32_t)MEM_BU(0x13C, ctx->r16));
        std::fflush(stdout);
    }
    ctx->r12 = 0;
#endif
}
