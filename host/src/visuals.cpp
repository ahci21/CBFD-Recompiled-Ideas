// The Visuals tab: effects on the finished picture as RT64 shows it (rt64.patch, render/rt64_conker_post.h): a glow
// round what's bright, a star and rays from the lights, colour, sharpness, darker corners and a television's lines, and
// what lands on the screen while playing (screen_effects.cpp). Each has its strength, and Visual
// Style sets them all at once:
// - Original: none. RT64 then shows the picture as it did without any of this.
// - Enhanced: the same game, its lights glowing and its colours a little warmer.
// - Retro TV: as on a television of its time.
// - Custom: what it becomes as a strength is changed by hand.
//
// The menus, the reticle and the other overlays are drawn after, and aren't touched; nor is the game's HUD, drawn after
// the scene the effects go on (widescreen.cpp), but by the television's lines and the darker corners, and in split screen.
//
// The hotkey (F9, Controls: Hotkeys) shows the picture without them and with them again while playing, to compare.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "recompui/config.h"

#include "conker.hpp"

namespace RT64 {
    // Each 0 to 1, but saturation and warmth (-1 to 1).
    void setPostEffectStrengths(float bloom, float contrast, float saturation, float warmth, float sharpen, float vignette, float crt,
        float glare, float rays);
    // 0 to 1.
    void setDepthEffectStrengths(float shade, float reflections);
    void setModelRoundness(float roundness);
}

namespace {
    enum class Style : uint32_t { Original, Enhanced, RetroTV, Custom };
    const std::string style_option = "visual_style";

    // The effects, in setPostEffectStrengths' order, then setDepthEffectStrengths', setModelRoundness's and then screen_effects.cpp's, and each style's strengths, in percent.
    struct Effect {
        std::string id;
        const char* name;
        const char* description;
        double lowest;
        double enhanced, retro;
    };
    const std::array<Effect, 17> effects = {{
        { "visual_glow", "Glow",
            "Fire, lava, lamps and shots glow softly round their edges. Only what's bright does.", 0.0, 50.0, 25.0 },
        { "visual_contrast", "Contrast",
            "Darkens the shadows and brightens the lights a little, without losing either.", 0.0, 8.0, 8.0 },
        { "visual_saturation", "Saturation",
            "How strong the colours are. 0 is the game's own; below it they fade toward grey.", -100.0, 0.0, 5.0 },
        { "visual_warmth", "Warmth",
            "Turns the picture toward an autumn afternoon's light. Below 0, toward a colder one.", -100.0, 8.0, 8.0 },
        { "visual_sharpness", "Sharpness",
            "Brings out the edges and the textures' detail, with no halos.", 0.0, 15.0, 0.0 },
        { "visual_vignette", "Darker Corners",
            "Darkens the picture slightly toward its corners.", 0.0, 0.0, 30.0 },
        { "visual_tv", "TV Screen",
            "The lines and the red, green and blue stripes of a television of the game's time, its colours running "
            "together a little. In a small window the lines fade out, as they need a few pixels each.", 0.0, 0.0, 75.0 },
        { "visual_glare", "Glare",
            "A star of fine rays round the brightest lights, as a camera sees them.", 0.0, 15.0, 0.0 },
        { "visual_rays", "Light Rays",
            "Soft beams out of a strong light in view.", 0.0, 20.0, 0.0 },
        { "visual_shade", "Ambient Occlusion",
            "Soft shade in corners, under things and where the characters stand. While one player has all of the screen.",
            0.0, 60.0, 0.0 },
        { "visual_reflections", "Reflections",
            "Water reflects the banks and whoever's by it, and metal, glass and what else shines reflects what's on the screen.",
            0.0, 60.0, 0.0 },
        { "visual_roundness", "Rounder Characters",
            "Bends the characters' outlines into the curves their shading already shows, with more triangles. The levels keep "
            "their shape.", 0.0, 0.0, 0.0 },
        { "visual_blood", "Screen: Blood",
            "Blood lands on the edges of the screen as you're hurt, runs down and dries off.", 0.0, 80.0, 0.0 },
        { "visual_water", "Screen: Water",
            "The picture sways under water, and drops run down the screen as you come up.", 0.0, 80.0, 0.0 },
        { "visual_dirt", "Screen: Dirt",
            "Explosions and heavy blows close by throw dirt on the screen and shake it a little.", 0.0, 70.0, 0.0 },
        { "visual_low_health", "Screen: Low Health",
            "With one or two chocolates left the colours fade, and the screen's edges beat.", 0.0, 60.0, 0.0 },
        { "visual_enemy_blood", "Screen: Enemy Blood",
            "Whoever you strike down close by leaves their blood on the screen, in its own colour. Blades and saws leave more.",
            0.0, 70.0, 0.0 },
    }};

    // A style is being set: the strengths changing with it aren't changed by hand.
    bool setting_style = false;
    std::atomic<bool> shown_original = false;

    recomp::config::Config* visuals_config() {
        return recompui::config::find_option_config(style_option);
    }

    Style current_style(recomp::config::Config& config) {
        return static_cast<Style>(std::get<uint32_t>(config.get_option_value(style_option)));
    }

    void apply_style(Style style) {
        recomp::config::Config* config = visuals_config();
        if (config == nullptr || style == Style::Custom) {
            return;
        }
        setting_style = true;
        for (const Effect& effect : effects) {
            const double strength = style == Style::Enhanced ? effect.enhanced : style == Style::RetroTV ? effect.retro : 0.0;
            config->update_option_value(effect.id, strength);
        }
        setting_style = false;
    }
}

void conker::visuals::add_options(recomp::config::Config& config) {
    static const std::vector<recomp::config::ConfigOptionEnumOption> styles = {
        {Style::Original, "Original", "Original"},
        {Style::Enhanced, "Enhanced", "Enhanced"},
        {Style::RetroTV, "RetroTV", "Retro TV"},
        {Style::Custom, "Custom", "Custom"},
    };
    config.add_enum_option(style_option, "Visual Style",
        "How the picture is shown. The game's models, textures and drawing stay its own. "
        "<recomp-color primary>Original</recomp-color>: as it is. "
        "<recomp-color primary>Enhanced</recomp-color>: lights that glow, slightly warmer colours, and blood, water and "
        "dirt on the screen (while one player has all of it). "
        "<recomp-color primary>Retro TV</recomp-color>: as on a television of its time. "
        "<recomp-color primary>Custom</recomp-color>: the strengths below as you set them. While playing, F9 compares it "
        "with the original. For cleaner edges and skies, see also Graphics: Anti-Aliasing and High Precision Framebuffers.",
        styles, Style::Original);
    for (const Effect& effect : effects) {
        config.add_number_option(effect.id, effect.name, effect.description, effect.lowest, 100.0, 5.0, 0, true, 0.0);
    }

    using recomp::config::ConfigValueVariant;
    using recomp::config::OptionChangeContext;
    config.add_option_change_callback(style_option, [](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context != OptionChangeContext::Load) {
            shown_original = false;
            apply_style(static_cast<Style>(std::get<uint32_t>(value)));
        }
    });
    for (const Effect& effect : effects) {
        config.add_option_change_callback(effect.id, [](ConfigValueVariant, ConfigValueVariant, OptionChangeContext context) {
            recomp::config::Config* own = visuals_config();
            if (context == OptionChangeContext::Load || setting_style || own == nullptr) {
                return;
            }
            shown_original = false;
            if (current_style(*own) != Style::Custom) {
                own->update_option_value(style_option, static_cast<uint32_t>(Style::Custom));
            }
        });
    }
}

void conker::visuals::update() {
    recomp::config::Config* config = visuals_config();
    if (config == nullptr) {
        return;
    }
    std::array<float, effects.size()> strengths{};
    if (!shown_original) {
        for (size_t i = 0; i < effects.size(); i++) {
            strengths[i] = std::clamp((float)(std::get<double>(config->get_option_value(effects[i].id)) / 100.0), -1.0f, 1.0f);
        }
    }
    RT64::setPostEffectStrengths(strengths[0], strengths[1], strengths[2], strengths[3], strengths[4], strengths[5], strengths[6],
        strengths[7], strengths[8]);
    RT64::setDepthEffectStrengths(strengths[9], strengths[10]);
    RT64::setModelRoundness(strengths[11]);
    conker::screen_effects::update({ strengths[12], strengths[13], strengths[14], strengths[15], strengths[16] });
}

void conker::visuals::toggle_original() {
    recomp::config::Config* config = visuals_config();
    if (config == nullptr) {
        return;
    }
    if (current_style(*config) == Style::Original) {
        conker::notices::show("Visuals: Original (pick a style in Settings, Visuals)", true);
        return;
    }
    const bool original = !shown_original;
    shown_original = original;
    conker::notices::show(original ? "Visuals: Original" : "Visuals: your style", true);
}
