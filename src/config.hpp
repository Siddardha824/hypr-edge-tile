#pragma once

#include <src/helpers/Color.hpp>
#include <glaze/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace EdgeTile {

    struct SZoneDef {
        int         id = 0;
        std::string name;
        double      x = 0.0;
        double      y = 0.0;
        double      w = 0.5;
        double      h = 1.0;
    };

    struct SLayoutPreset {
        int                   gap             = 8;
        std::string           stack_direction = "vertical"; // "vertical" or "horizontal"
        std::vector<SZoneDef> zones;
    };

    struct SEdgeActionCfg {
        bool        enabled = true;
        std::string mode    = "tile_zone"; // "tile_zone" | "maximize" | "none"
        int         zone    = 0;
    };

    struct SFloatingDragEdges {
        SEdgeActionCfg left         = {true, "tile_zone", 0};
        SEdgeActionCfg right        = {true, "tile_zone", 1};
        SEdgeActionCfg top          = {true, "tile_zone", 0};
        SEdgeActionCfg bottom       = {true, "tile_zone", 1};
        SEdgeActionCfg top_left     = {false, "tile_zone", 0};
        SEdgeActionCfg top_right    = {false, "tile_zone", 1};
        SEdgeActionCfg bottom_left  = {false, "tile_zone", 0};
        SEdgeActionCfg bottom_right = {false, "tile_zone", 1};
    };

    struct STopCenterFloatCfg {
        bool   enabled     = true;
        double float_w_pct = 0.60;
        double float_h_pct = 0.70;
    };

    struct STiledDragEdges {
        STopCenterFloatCfg top_center_float;
    };

    struct SEdgeSettings {
        double             threshold_px         = 24.0;
        double             corner_size_pct      = 0.18;
        double             top_center_start_pct = 0.30;
        double             top_center_end_pct   = 0.70;
        SFloatingDragEdges floating_drag;
        STiledDragEdges    tiled_drag;
    };

    struct SPreviewSettings {
        std::string tile_color  = "#59a6ff47"; // RRGGBBAA
        std::string float_color = "#f2b34042"; // RRGGBBAA
        float       rounding    = 10.0F;
    };

    struct SAppRule {
        bool                       enabled                = true;
        std::string                name                   = "Rule";
        std::string                match_class            = "";
        std::string                match_title            = "";
        int                        default_zone           = -1; // -1 = auto
        bool                       start_floating         = false;
        bool                       allow_edge_tile        = true;
        bool                       allow_top_center_float = true;
        std::map<std::string, int> edge_zone_overrides; // edge_key -> zone (-2 disables that edge for this app)
    };

    struct SPluginConfig {
        bool                                 auto_activate_layout = true;
        bool                                 use_hyprland_gaps    = true;
        std::string                          active_layout        = "2-Column Split";
        std::map<std::string, SLayoutPreset> layouts;
        SEdgeSettings                        edges;
        SPreviewSettings                     preview;
        std::vector<SAppRule>                app_rules;
    };

    inline std::filesystem::path configFilePath() {
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
            return std::filesystem::path(xdg) / "hypr" / "edge-tile.json";
        if (const char* home = std::getenv("HOME"); home && *home)
            return std::filesystem::path(home) / ".config" / "hypr" / "edge-tile.json";
        return "/tmp/edge-tile.json";
    }

    inline SPluginConfig makeDefaultConfig() {
        SPluginConfig cfg;
        cfg.active_layout = "2-Column Split";

        cfg.layouts["2-Column Split"] = SLayoutPreset{
            .gap             = 8,
            .stack_direction = "vertical",
            .zones           = {
                {0, "Left", 0.0, 0.0, 0.5, 1.0},
                {1, "Right", 0.5, 0.0, 0.5, 1.0},
            },
        };

        cfg.layouts["Ultrawide 3-Column"] = SLayoutPreset{
            .gap             = 8,
            .stack_direction = "vertical",
            .zones           = {
                {0, "Left", 0.0, 0.0, 0.25, 1.0},
                {1, "Center", 0.25, 0.0, 0.50, 1.0},
                {2, "Right", 0.75, 0.0, 0.25, 1.0},
            },
        };

        cfg.layouts["Main + 2 Stack"] = SLayoutPreset{
            .gap             = 8,
            .stack_direction = "vertical",
            .zones           = {
                {0, "Main", 0.0, 0.0, 0.60, 1.0},
                {1, "Top Right", 0.60, 0.0, 0.40, 0.50},
                {2, "Bottom Right", 0.60, 0.50, 0.40, 0.50},
            },
        };

        cfg.layouts["2x2 Grid"] = SLayoutPreset{
            .gap             = 8,
            .stack_direction = "vertical",
            .zones           = {
                {0, "Top Left", 0.0, 0.0, 0.5, 0.5},
                {1, "Top Right", 0.5, 0.0, 0.5, 0.5},
                {2, "Bottom Left", 0.0, 0.5, 0.5, 0.5},
                {3, "Bottom Right", 0.5, 0.5, 0.5, 0.5},
            },
        };

        return cfg;
    }

    inline SPluginConfig& config() {
        static SPluginConfig g_cfg = makeDefaultConfig();
        return g_cfg;
    }

    inline const SLayoutPreset& activePreset() {
        auto& cfg = config();
        auto  it  = cfg.layouts.find(cfg.active_layout);
        if (it != cfg.layouts.end() && !it->second.zones.empty())
            return it->second;
        for (const auto& [name, preset] : cfg.layouts) {
            if (!preset.zones.empty())
                return preset;
        }
        static const SLayoutPreset fallback = makeDefaultConfig().layouts.at("2-Column Split");
        return fallback;
    }

    inline bool saveDefaultConfigIfMissing(const std::filesystem::path& path) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec))
            return true;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::string out;
        auto        err = glz::write<glz::opts{.prettify = true}>(config(), out);
        if (err)
            return false;
        std::ofstream ofs(path);
        if (!ofs)
            return false;
        ofs << out << '\n';
        return true;
    }

    inline bool loadConfig() {
        const auto path = configFilePath();
        saveDefaultConfigIfMissing(path);

        std::ifstream ifs(path);
        if (!ifs)
            return false;

        std::stringstream buf;
        buf << ifs.rdbuf();
        const std::string raw = buf.str();
        if (raw.empty())
            return false;

        SPluginConfig parsed = makeDefaultConfig();
        auto          err    = glz::read<glz::opts{.error_on_unknown_keys = false}>(parsed, raw);
        if (err)
            return false;

        if (parsed.layouts.empty())
            parsed.layouts = makeDefaultConfig().layouts;

        config() = std::move(parsed);
        return true;
    }

    inline bool containsCaseInsensitive(const std::string& haystack, const std::string& needle) {
        if (needle.empty())
            return true;
        auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        return it != haystack.end();
    }

    inline std::optional<SAppRule> matchAppRule(const std::string& appID, const std::string& title) {
        for (const auto& rule : config().app_rules) {
            if (!rule.enabled)
                continue;
            if (rule.match_class.empty() && rule.match_title.empty())
                continue;
            if (!containsCaseInsensitive(appID, rule.match_class))
                continue;
            if (!containsCaseInsensitive(title, rule.match_title))
                continue;
            return rule;
        }
        return std::nullopt;
    }

    inline CHyprColor parseHexColor(const std::string& hex, const CHyprColor& fallback) {
        std::string s = hex;
        if (!s.empty() && s.front() == '#')
            s.erase(s.begin());
        if (s.size() != 6 && s.size() != 8)
            return fallback;
        try {
            const uint32_t r = std::stoul(s.substr(0, 2), nullptr, 16);
            const uint32_t g = std::stoul(s.substr(2, 2), nullptr, 16);
            const uint32_t b = std::stoul(s.substr(4, 2), nullptr, 16);
            const uint32_t a = (s.size() == 8) ? std::stoul(s.substr(6, 2), nullptr, 16) : 255U;
            return CHyprColor(r / 255.0, g / 255.0, b / 255.0, a / 255.0);
        } catch (...) {
            return fallback;
        }
    }

} // namespace EdgeTile
