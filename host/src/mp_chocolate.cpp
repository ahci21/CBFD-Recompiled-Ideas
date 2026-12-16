// Multiplayer: Health (General tab): the story's health in multiplayer too, the 3D chocolate bar whose pieces shake
// and fall off as Conker is hurt. The HUD's small flat one shows as it did; as the health changes the bar slides in in
// its place, loses or gains its pieces, and slides out again, as in the story. From hooks in conker.toml.
//
// The story's bar is player 1's health (+0x1CA of object 0, 0x800CC49A). func_1508F0D4 animates it each frame:
// D_800D2456 is the pieces shown, D_800D2457 the health it last saw, D_800D2428 where it is (sliding in from off the
// screen, D_8009DCB4, to D_8009DCBA), D_800D2444 how much longer it stays, D_800D245C the pieces falling.
// func_150900F0 draws it, loading its model (0xB8, kept in D_800D2588) the first time; once it has slid out,
// func_1508FD38 lets the model go (func_1518CA04).
//
// In a multiplayer arena (D_800BE616) the game skips both: func_15019414 doesn't run the HUD's update, and
// func_1508FD38 draws multiplayer's HUD alone (func_150918EC) and returns. So the two are called here, where the game
// would have: the update in func_15019414 (conker_mp_chocolate_update), the drawing after multiplayer's HUD, into the
// same display list (conker_mp_chocolate_draw), before the game checks the list's room. The flat one is drawn by
// func_150918EC from each player's count of pieces, which reads as none for player 1's view while the bar is in sight
// (not where it waits off the screen: conker_mp_chocolate_icon). It isn't asked for when a match's HUD has no health,
// and the bar isn't drawn then either.
//
// The bar is player 1's alone, so only while their view is the whole screen (not split), and with six pieces at most
// (it has no room for more). Not on the netplay harness, where game memory has to be the same on every machine.
//
// Started with CONKER_AIM_LOG set, the log tells each time what's shown changes, and why.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <variant>
#include <vector>

#include "recomp.h"

#include "conker.hpp"

#if defined(CONKER_RT64)
#include "recompui/config.h"

extern "C" void func_1508F0D4(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_150900F0(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_1518CA04(uint8_t* rdram, recomp_context* ctx);

namespace {
    const std::string health_option = "mp_health_style";
    enum class Health : uint32_t { Icons, Chocolate };

    constexpr gpr in_arena = (gpr)(int32_t)0x800BE616;
    constexpr gpr player_camera = (gpr)(int32_t)0x800DBFF0;
    constexpr gpr health = (gpr)(int32_t)0x800CC49A;
    constexpr gpr bar_model = (gpr)(int32_t)0x800D2588;
    constexpr gpr pieces_shown = (gpr)(int32_t)0x800D2456;
    constexpr gpr bar_place = (gpr)(int32_t)0x800D2428;         // its x, a float
    constexpr gpr bar_waiting_place = (gpr)(int32_t)0x8009DCB4; // where it waits off the screen, an s16
    constexpr uint32_t bar_model_id = 0xB8;
    constexpr int most_pieces = 6;

    // Multiplayer's HUD asked for player 1's health this frame, and it was left to the bar.
    bool asked = false;

    // Why the bar isn't shown, or nothing when it is.
    const char* kept_off(uint8_t* rdram) {
        if (conker::netplay_profile::active()) return "netplay";
        if (MEM_BU(0, in_arena) == 0) return "not an arena";
        if (MEM_BU(0, health) > most_pieces) return "too much health";
        recomp::config::Config* config = recompui::config::find_option_config(health_option);
        if (config == nullptr || static_cast<Health>(std::get<uint32_t>(config->get_option_value(health_option))) != Health::Chocolate) {
            return "the setting";
        }
        const uint32_t camera = (uint32_t)MEM_W(0, player_camera);
        if (camera < 0x80000000u || camera >= 0x80800000u) return "no camera";
        return conker::reticle::whole_screen(rdram, (gpr)(int32_t)camera) ? nullptr : "a split screen";
    }

    bool wanted(uint8_t* rdram) {
        return kept_off(rdram) == nullptr;
    }

    // Whether the bar is on the screen, or on its way in or out: the game's own test for drawing it.
    bool in_sight(uint8_t* rdram) {
        const uint32_t word = (uint32_t)MEM_W(0, bar_place);
        float x;
        std::memcpy(&x, &word, sizeof(x));
        return x != (float)MEM_H(0, bar_waiting_place);
    }

    void log_drawing(uint8_t* rdram, bool draw) {
        static const bool log = std::getenv("CONKER_AIM_LOG") != nullptr;
        if (!log) {
            return;
        }
        const char* reason = kept_off(rdram);
        const char* what = draw ? "the bar" : reason != nullptr ? reason : in_sight(rdram) ? "the HUD shows no health" : "the icon";
        const uint32_t now = MEM_BU(0, health), pieces = MEM_BU(0, pieces_shown);
        static const char* last_what = nullptr;
        static uint32_t last_now = ~0u, last_pieces = ~0u;
        if (what == last_what && now == last_now && pieces == last_pieces) {
            return;
        }
        last_what = what;
        last_now = now;
        last_pieces = pieces;
        std::printf("[chocolate] %s: health %u, pieces %u, model %08X\n", what, now, pieces, (uint32_t)MEM_W(0, bar_model));
        std::fflush(stdout);
    }

    // A context to call the game with, its stack below the hooked function's. f_odd points into the context it's of.
    void prepare_call(recomp_context& call, recomp_context* ctx) {
        call = *ctx;
        call.f_odd = (uint32_t*)((uint8_t*)&call + ((uint8_t*)ctx->f_odd - (uint8_t*)ctx));
        call.r29 = ADD32(ctx->r29, -0x80);
    }
}

void conker::mp_chocolate::add_options(recomp::config::Config& config) {
    static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
        {Health::Icons, "Icons", "Icons"},
        {Health::Chocolate, "Chocolate", "Chocolate Bar"},
    };
    config.add_enum_option(health_option, "Multiplayer: Health",
        "How your health is shown in multiplayer. <recomp-color primary>Chocolate Bar</recomp-color> slides the story's "
        "bar in, in 3D, as your health changes, its pieces falling off as you're hurt, and then back to the icons. Only "
        "while one player has the whole screen, not in split screen or netplay matches. <recomp-color primary>Icons</recomp-color> matches the original game.",
        choices, Health::Chocolate);
}
#endif

// func_15019414 at 0x1501943C, where the story's HUD is updated outside the arenas.
extern "C" void conker_mp_chocolate_update(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    conker::mp_tail_spin::log_characters(rdram);
    if (!wanted(rdram)) {
        return;
    }
    recomp_context call;
    prepare_call(call, ctx);
    func_1508F0D4(rdram, &call);
#endif
}

// func_150918EC at 0x15092470: $v0 is how many pieces it's about to draw, $s7 whose view.
extern "C" void conker_mp_chocolate_icon(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    if ((int32_t)ctx->r23 == 0 && wanted(rdram) && in_sight(rdram)) {
        asked = true;
        ctx->r2 = 0;
    }
#endif
}

// func_1508FD38 at 0x1508FDBC, back from func_150918EC: $v0 is the end of the display list.
extern "C" void conker_mp_chocolate_draw(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    const bool draw = asked;
    asked = false;
    recomp_context call;
    if (draw) {
        prepare_call(call, ctx);
        call.r4 = ctx->r2;
        call.r5 = 0;
        func_150900F0(rdram, &call);
        ctx->r2 = call.r2;
    }
    log_drawing(rdram, draw);
    if (draw) {
        return;
    }
    if (MEM_W(0, bar_model) != 0 && (!in_sight(rdram) || !wanted(rdram))) {
        // It has slid out (or the setting was turned off, or the screen split): the model is let go, as the game does.
        prepare_call(call, ctx);
        call.r4 = bar_model_id;
        func_1518CA04(rdram, &call);
        MEM_W(0, bar_model) = 0;
    }
#endif
}
