// Aiming Camera (Camera tab, look_aim.cpp has the settings): an over-the-shoulder camera while aiming a gun in the
// look mode (func_15120158), in place of the one right behind Conker. From hooks in conker.toml.
//
// The game has all it takes. func_151216F8 sets, by what's aimed (the camera's +0x23E), how far the eye is from the
// look-at point (+0x784: 75 for most guns) and how much both are raised (+0x190: 5 for most). And as each frame's view
// is built, func_1512C490 moves the eye and the look-at point together, so the view slides without turning: up by
// +0x18C (eased toward +0x190) and sideways by +0x194 (eased toward +0x198, which is 0 but in one mode). It works the
// aim's line out from the moved ones (+0x130 to +0x150 of Conker's +0x31C: direction, eye, look-at point), which the
// weapons' code reads, so the line stays the middle of the view.
//
// So the distance and height are changed as func_151216F8 returns (conker_aim_camera_place), and the sideways shift is
// set just before the view is built (conker_aim_camera_side). The look mode eases the shift itself too, before that,
// toward the 0 it sets: left so, the two pulled against each other and it stayed at 12 of 30 (logged). So it's given
// the last frame's shift as func_151216F8 returns.
//
// Its field of view is field_of_view.cpp's to set, as the normal camera's is (in_use).
//
// Walls: the game's camera collision (func_1512BB10) has run by then, on the eye without the shift. It's run again from
// there toward the shifted eye, on the camera as it is, which is then put back (all of it: the collision keeps springs
// and flags there): the shift is as much of the way as it got. It shrinks at once and grows back a little a frame.
//
// Not the sniper scope, the magnum or plain R-Look, nor the slingshot and the throwing knives (the game shifts those
// itself), nor in split screen or on the netplay harness.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "recomp.h"

#include "conker.hpp"
#include "game_trig.hpp"

#if defined(CONKER_RT64)
extern "C" void func_1512BB10(uint8_t* rdram, recomp_context* ctx);

namespace {
    constexpr int32_t camera_size = 0x9A0;      // the follow cameras' (struct108)
    constexpr int32_t look_at = 0x2BC, eye = 0x2F8, last_eye = 0x304;
    constexpr int32_t view_yaw = 0x3A0;         // radians
    constexpr int32_t rise_wanted = 0x190, side = 0x194, side_wanted = 0x198, side_velocity = 0x7D0, distance = 0x784;
    // What func_1512C490 takes off the yaw for the shift's x (a sine) and z (a cosine).
    constexpr gpr side_x_turn = (gpr)(int32_t)0x800A36A8, side_z_turn = (gpr)(int32_t)0x800A36AC;
    // The share of the way back the room for the shift grows each frame.
    constexpr float room_grow = 0.3f;

    bool placed = false;    // this frame's look mode was given the camera
    bool shifted = false;   // the shift was set last frame
    float shift = 0.0f;     // what +0x198 was set to
    float room = 0.0f;      // how much of the shift there's room for, in units

    float read_float(uint8_t* rdram, gpr base, int32_t offset) {
        uint32_t word = (uint32_t)MEM_W(offset, base);
        float value;
        std::memcpy(&value, &word, sizeof(value));
        return value;
    }

    void write_float(uint8_t* rdram, gpr base, int32_t offset, float value) {
        uint32_t word;
        std::memcpy(&word, &value, sizeof(word));
        MEM_W(offset, base) = (int32_t)word;
    }

    // How far along (x, z), a unit direction, the game's collision lets the eye go, up to `wanted`.
    float room_toward(uint8_t* rdram, recomp_context* ctx, gpr camera, float x, float z, float wanted) {
        static int32_t kept[camera_size / 4];
        for (int32_t i = 0; i < camera_size; i += 4) {
            kept[i / 4] = MEM_W(i, camera);
        }
        const float ex = read_float(rdram, camera, eye), ey = read_float(rdram, camera, eye + 4), ez = read_float(rdram, camera, eye + 8);
        write_float(rdram, camera, last_eye, ex);
        write_float(rdram, camera, last_eye + 4, ey);
        write_float(rdram, camera, last_eye + 8, ez);
        write_float(rdram, camera, eye, ex + x * wanted);
        write_float(rdram, camera, eye + 8, ez + z * wanted);
        // With a context and a stack of its own, below the hooked function's. f_odd points into the context it's of.
        recomp_context call = *ctx;
        call.f_odd = (uint32_t*)((uint8_t*)&call + ((uint8_t*)ctx->f_odd - (uint8_t*)ctx));
        call.r29 = ADD32(ctx->r29, -0x80);
        call.r4 = camera;
        func_1512BB10(rdram, &call);
        const float got = (read_float(rdram, camera, eye) - ex) * x + (read_float(rdram, camera, eye + 8) - ez) * z;
        for (int32_t i = 0; i < camera_size; i += 4) {
            MEM_W(i, camera) = kept[i / 4];
        }
        return std::isfinite(got) ? std::clamp(got, 0.0f, wanted) : 0.0f;
    }
}
#endif

bool conker::aim_camera::in_use() {
#if defined(CONKER_RT64)
    return shifted;
#else
    return false;
#endif
}

// func_15120158 at 0x15120374: func_151216F8 has just set the camera's distance and height; $s0 is the camera.
extern "C" void conker_aim_camera_place(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    const gpr camera = ctx->r16;
    const conker::look_aim::AimCamera settings = conker::look_aim::aim_camera();
    if (!settings.on || !conker::reticle::is_gun(MEM_BU(0x23E, camera)) || !conker::reticle::whole_screen(rdram, camera)) {
        return;
    }
    placed = true;
    write_float(rdram, camera, distance, read_float(rdram, camera, distance) * settings.distance);
    write_float(rdram, camera, rise_wanted, read_float(rdram, camera, rise_wanted) + settings.height);
    if (shifted) {
        write_float(rdram, camera, side_wanted, shift);
    }
#endif
}

// func_151284C4 at 0x151284C8, about to build the view: $a0 is the camera.
extern "C" void conker_aim_camera_side(uint8_t* rdram, recomp_context* ctx) {
#if defined(CONKER_RT64)
    const gpr camera = ctx->r4;
    if (MEM_BU(0x23D, camera) != 0) {
        return;
    }
    const bool now = placed;
    placed = false;
    if (!now) {
        // The aim let go: the game eases the shift back to none.
        if (shifted) {
            write_float(rdram, camera, side_wanted, 0.0f);
            shifted = false;
        }
        room = 0.0f;
        shift = 0.0f;
        return;
    }
    shifted = true;
    const conker::look_aim::AimCamera settings = conker::look_aim::aim_camera();
    const float wanted = std::fabs(settings.side);
    // The view's right across the ground (its forward's z negated, and x).
    const float fx = read_float(rdram, camera, look_at) - read_float(rdram, camera, eye);
    const float fz = read_float(rdram, camera, look_at + 8) - read_float(rdram, camera, eye + 8);
    const float length = std::sqrt(fx * fx + fz * fz);
    if (wanted < 0.5f || length < 1.0f) {
        shift = 0.0f;
        write_float(rdram, camera, side_wanted, shift);
        return;
    }
    const float right_x = -fz / length, right_z = fx / length;
    const float way = settings.side < 0.0f ? -1.0f : 1.0f;
    const float open = room_toward(rdram, ctx, camera, right_x * way, right_z * way, wanted);
    room = open < room ? open : room + (open - room) * room_grow;
    // Which way a positive +0x194 moves the view, by the game's own sum.
    const float yaw = read_float(rdram, camera, view_yaw);
    const float along = conker::game_trig::sin(yaw - read_float(rdram, side_x_turn, 0)) * right_x
        + conker::game_trig::cos(yaw - read_float(rdram, side_z_turn, 0)) * right_z;
    const float sign = (along < 0.0f ? -1.0f : 1.0f) * way;
    shift = room * sign;
    write_float(rdram, camera, side_wanted, shift);
    // A wall closer than the shift eased to so far: brought in at once.
    if (std::fabs(read_float(rdram, camera, side)) > open) {
        write_float(rdram, camera, side, open * sign);
        write_float(rdram, camera, side_velocity, 0.0f);
    }
#endif
}
