#define WLR_USE_UNSTABLE
#include "config.hpp"
#include "layout.hpp"

#include <src/Compositor.hpp>
#include <src/desktop/view/window/Window.hpp>
#include <src/event/EventBus.hpp>
#include <src/layout/LayoutManager.hpp>
#include <src/layout/algorithm/Algorithm.hpp>
#include <src/layout/algorithm/TiledAlgorithm.hpp>
#include <src/layout/space/Space.hpp>
#include <src/layout/supplementary/WorkspaceAlgoMatcher.hpp>
#include <src/managers/input/InputManager.hpp>
#include <src/output/Monitor.hpp>
#include <src/plugins/PluginAPI.hpp>
#include <src/render/Renderer.hpp>
#include <src/render/pass/RectPassElement.hpp>
#include <src/state/MonitorState.hpp>

#include <algorithm>
#include <string>
#include <vector>

inline HANDLE PHANDLE = nullptr;

namespace {

    enum class eDropKind {
        NONE,
        TILE_ZONE,
        MAXIMIZE,
        FLOAT_TOP_CENTER,
    };

    struct SResolvedDrop {
        eDropKind kind    = eDropKind::NONE;
        int       zoneIdx = 0;
        std::string edgeKey;
    };

    struct SPreviewState {
        bool                active = false;
        SResolvedDrop       drop;
        PHLMONITORREF       monitor;
        CBox                previewLocalBox;
        CBox                floatGlobalBox;
        WP<Layout::ITarget> target;
    } g_state;

    struct SPendingDrop {
        SResolvedDrop       drop;
        WP<Layout::ITarget> target;
        CBox                floatGlobalBox;
    };

    std::vector<CHyprSignalListener> g_listeners;
    SP<IPC::Socket1::SCommand>       g_ipcCmd;

    PHLMONITOR monitorAtCursor(const Vector2D& pos) {
        for (const auto& m : State::monitorState()->monitors()) {
            if (m && m->logicalBox().containsPoint(pos))
                return m;
        }
        return nullptr;
    }

    std::string detectFloatingEdgeKey(const Vector2D& pos, const CBox& wa) {
        const auto&  es       = EdgeTile::config().edges;
        const double thresh   = std::max(4.0, es.threshold_px);
        const double cornerW  = wa.w * std::clamp(es.corner_size_pct, 0.0, 0.45);
        const double cornerH  = wa.h * std::clamp(es.corner_size_pct, 0.0, 0.45);

        const bool nearL = pos.x <= wa.x + thresh;
        const bool nearR = pos.x >= wa.x + wa.w - thresh;
        const bool nearT = pos.y <= wa.y + thresh;
        const bool nearB = pos.y >= wa.y + wa.h - thresh;

        if (!nearL && !nearR && !nearT && !nearB)
            return "";

        // Corners if enabled
        if ((nearL && pos.y <= wa.y + cornerH) || (nearT && pos.x <= wa.x + cornerW)) {
            if (es.floating_drag.top_left.enabled)
                return "top_left";
        }
        if ((nearR && pos.y <= wa.y + cornerH) || (nearT && pos.x >= wa.x + wa.w - cornerW)) {
            if (es.floating_drag.top_right.enabled)
                return "top_right";
        }
        if ((nearL && pos.y >= wa.y + wa.h - cornerH) || (nearB && pos.x <= wa.x + cornerW)) {
            if (es.floating_drag.bottom_left.enabled)
                return "bottom_left";
        }
        if ((nearR && pos.y >= wa.y + wa.h - cornerH) || (nearB && pos.x >= wa.x + wa.w - cornerW)) {
            if (es.floating_drag.bottom_right.enabled)
                return "bottom_right";
        }

        if (nearL)
            return "left";
        if (nearR)
            return "right";
        if (nearT)
            return "top";
        if (nearB)
            return "bottom";
        return "";
    }

    const EdgeTile::SEdgeActionCfg* floatingEdgeCfg(const std::string& key) {
        const auto& fd = EdgeTile::config().edges.floating_drag;
        if (key == "left") return &fd.left;
        if (key == "right") return &fd.right;
        if (key == "top") return &fd.top;
        if (key == "bottom") return &fd.bottom;
        if (key == "top_left") return &fd.top_left;
        if (key == "top_right") return &fd.top_right;
        if (key == "bottom_left") return &fd.bottom_left;
        if (key == "bottom_right") return &fd.bottom_right;
        return nullptr;
    }

    SResolvedDrop resolveDropAction(const SP<Layout::ITarget>& target, bool draggingTiled, const Vector2D& pos, const CBox& wa) {
        const auto&                  cfg = EdgeTile::config();
        std::optional<EdgeTile::SAppRule> rule;
        if (auto win = target ? target->window() : nullptr)
            rule = EdgeTile::matchAppRule(win->metadata().appID(), win->metadata().title());

        if (draggingTiled) {
            if (!cfg.edges.tiled_drag.top_center_float.enabled)
                return {};
            if (rule && !rule->allow_top_center_float)
                return {};

            const double leftBound  = wa.x + wa.w * std::clamp(cfg.edges.top_center_start_pct, 0.0, 0.9);
            const double rightBound = wa.x + wa.w * std::clamp(cfg.edges.top_center_end_pct, 0.1, 1.0);
            if (pos.y <= wa.y + cfg.edges.threshold_px && pos.x >= leftBound && pos.x <= rightBound)
                return {eDropKind::FLOAT_TOP_CENTER, 0, "top_center"};
            return {};
        }

        if (rule && !rule->allow_edge_tile)
            return {};

        const std::string key = detectFloatingEdgeKey(pos, wa);
        if (key.empty())
            return {};

        const auto* ecfg = floatingEdgeCfg(key);
        if (!ecfg || !ecfg->enabled || ecfg->mode == "none")
            return {};

        if (rule) {
            auto ov = rule->edge_zone_overrides.find(key);
            if (ov != rule->edge_zone_overrides.end()) {
                if (ov->second <= -2)
                    return {}; // disabled for this app
                if (ov->second >= 0)
                    return {eDropKind::TILE_ZONE, ov->second, key};
            }
        }

        if (ecfg->mode == "maximize")
            return {eDropKind::MAXIMIZE, 0, key};

        return {eDropKind::TILE_ZONE, ecfg->zone, key};
    }

    CBox computeFloatBoxGlobal(const PHLMONITOR& mon, const SP<Layout::ITarget>& target) {
        const CBox   wa   = mon->logicalBoxMinusReserved();
        const auto&  tc   = EdgeTile::config().edges.tiled_drag.top_center_float;
        const double defW = wa.w * std::clamp(tc.float_w_pct, 0.20, 0.95);
        const double defH = wa.h * std::clamp(tc.float_h_pct, 0.20, 0.95);

        double w = defW;
        double h = defH;
        if (auto saved = EdgeTile::getPreTileFloatSize(target)) {
            w = saved->x;
            h = saved->y;
        }

        w              = std::clamp(w, 200.0, wa.w - 32.0);
        h              = std::clamp(h, 150.0, wa.h - 32.0);
        const double x = wa.x + (wa.w - w) * 0.5;
        const double y = wa.y + std::max(8.0, EdgeTile::config().edges.threshold_px);
        return {x, y, w, h};
    }

    void activateEdgeTileLayoutNow() {
        static bool s_activating = false;
        if (s_activating)
            return;
        s_activating = true;

        if (EdgeTile::config().auto_activate_layout)
            HyprlandAPI::invokeHyprctlCommand("keyword", "general:layout edgetile");

        if (const auto& am = Layout::Supplementary::algoMatcher())
            am->updateWorkspaceLayouts();

        EdgeTile::recalculateAllEdgeTileAlgos();
        for (const auto& m : State::monitorState()->monitors()) {
            if (m)
                g_layoutManager->recalculateMonitor(m);
        }
        s_activating = false;
    }

    void activateEdgeTileLayoutIdle(void* /*data*/) {
        activateEdgeTileLayoutNow();
    }

    void scheduleActivateEdgeTileLayout() {
        if (g_pCompositor && g_pCompositor->m_wlEventLoop)
            wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, activateEdgeTileLayoutIdle, nullptr);
    }

    CBox previewBoxLocal(const PHLMONITOR& mon, const SResolvedDrop& drop, const CBox& floatGlobalBox) {
        const CBox   wa  = mon->logicalBoxMinusReserved();
        const double lx  = wa.x - mon->m_position.x;
        const double ly  = wa.y - mon->m_position.y;
        const double pad = 8.0;

        if (drop.kind == eDropKind::FLOAT_TOP_CENTER) {
            return {
                floatGlobalBox.x - mon->m_position.x,
                floatGlobalBox.y - mon->m_position.y,
                floatGlobalBox.w,
                floatGlobalBox.h,
            };
        }

        if (drop.kind == eDropKind::MAXIMIZE)
            return {lx + pad, ly + pad, std::max(40.0, wa.w - pad * 2.0), std::max(40.0, wa.h - pad * 2.0)};

        const CBox zGlobal = EdgeTile::computeZoneBoxForWorkArea(drop.zoneIdx, wa, mon->m_activeWorkspace);
        return {zGlobal.x - mon->m_position.x, zGlobal.y - mon->m_position.y, zGlobal.w, zGlobal.h};
    }

    void damagePreview() {
        if (auto m = g_state.monitor.lock())
            g_pHyprRenderer->damageMonitor(m);
    }

    void clearPreview() {
        g_state.active = false;
        g_state.drop   = {};
        damagePreview();
        g_state.monitor.reset();
        g_state.target.reset();
    }

    std::string fallbackDirForEdge(const std::string& edgeKey) {
        if (edgeKey == "left" || edgeKey == "top_left" || edgeKey == "bottom_left")
            return "l";
        if (edgeKey == "right" || edgeKey == "top_right" || edgeKey == "bottom_right")
            return "r";
        if (edgeKey == "top")
            return "u";
        return "d";
    }

    void applyPendingDropIdle(void* data) {
        auto* pending = static_cast<SPendingDrop*>(data);
        auto  target  = pending->target.lock();
        auto  drop    = pending->drop;
        CBox  fbox    = pending->floatGlobalBox;
        delete pending;

        if (!target)
            return;

        if (drop.kind == eDropKind::FLOAT_TOP_CENTER) {
            if (!target->floating())
                g_layoutManager->changeFloatingMode(target);
            if (target->floating()) {
                target->rememberFloatingSize(fbox.size());
                g_layoutManager->setTargetGeom(fbox, target);
                EdgeTile::savePreTileFloatSize(target, fbox.size());
            }
            return;
        }

        if (drop.kind == eDropKind::MAXIMIZE) {
            if (target->floating())
                g_layoutManager->changeFloatingMode(target);
            HyprlandAPI::invokeHyprctlCommand("dispatch", "fullscreen 1");
            return;
        }

        // Check if target's workspace uses our matching edgetile layout
        bool usesEdgeTile = false;
        if (auto space = target->space()) {
            if (auto algo = space->algorithm(); algo && algo->tiledAlgo())
                usesEdgeTile = (algo->tiledAlgo()->layoutName() == "edgetile");
        }

        if (usesEdgeTile) {
            EdgeTile::requestZoneForTarget(target, drop.zoneIdx);
            if (target->floating())
                g_layoutManager->changeFloatingMode(target);
        } else {
            if (target->floating())
                g_layoutManager->changeFloatingMode(target);
            g_layoutManager->moveInDirection(target, fallbackDirForEdge(drop.edgeKey));
        }
    }

    void onDragMotion() {
        const auto& dc = g_layoutManager->dragController();
        if (!dc || dc->mode() != MBIND_MOVE || !dc->dragThresholdReached())
            return;

        auto target = dc->target();
        if (!target)
            return;

        g_state.target = target;

        if (!dc->draggingTiled() && target->floating())
            EdgeTile::savePreTileFloatSize(target, target->position().size());

        const Vector2D pos = g_pInputManager->getMouseCoordsInternal();
        const auto     mon = monitorAtCursor(pos);
        if (!mon)
            return;

        const CBox          wa   = mon->logicalBoxMinusReserved();
        const SResolvedDrop drop = resolveDropAction(target, dc->draggingTiled(), pos, wa);

        if (drop.kind == eDropKind::NONE) {
            if (g_state.active) {
                g_state.active = false;
                g_state.drop   = {};
                damagePreview();
            }
            return;
        }

        const CBox fbox = (drop.kind == eDropKind::FLOAT_TOP_CENTER) ? computeFloatBoxGlobal(mon, target) : CBox{};
        const CBox pbox = previewBoxLocal(mon, drop, fbox);

        if (!g_state.active || g_state.drop.kind != drop.kind || g_state.drop.zoneIdx != drop.zoneIdx ||
            g_state.drop.edgeKey != drop.edgeKey || g_state.monitor.lock() != mon) {
            damagePreview();
            g_state.active          = true;
            g_state.drop            = drop;
            g_state.monitor         = mon;
            g_state.previewLocalBox = pbox;
            g_state.floatGlobalBox  = fbox;
            damagePreview();
        }
    }

    void onDragEnded() {
        const bool          hasDrop = g_state.active && g_state.drop.kind != eDropKind::NONE;
        const SResolvedDrop drop    = g_state.drop;
        const CBox          fbox    = g_state.floatGlobalBox;
        auto                target  = g_state.target;

        clearPreview();

        if (!hasDrop || target.expired() || !g_pCompositor || !g_pCompositor->m_wlEventLoop)
            return;

        auto* pending = new SPendingDrop{drop, target, fbox};
        wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, applyPendingDropIdle, pending);
    }

    void onRenderStage(const Event::SRenderStageEvent& ev) {
        if (!g_state.active || ev.stage != RENDER_POST_WINDOWS || !ev.context.has_value())
            return;
        if (ev.monitor != g_state.monitor.lock())
            return;

        const auto& prev = EdgeTile::config().preview;

        CRectPassElement::SRectData data;
        data.box   = g_state.previewLocalBox;
        data.color = (g_state.drop.kind == eDropKind::FLOAT_TOP_CENTER)
                         ? EdgeTile::parseHexColor(prev.float_color, CHyprColor(0.95, 0.70, 0.25, 0.26))
                         : EdgeTile::parseHexColor(prev.tile_color, CHyprColor(0.35, 0.65, 1.00, 0.28));
        data.round = Math::SCornerRadii(prev.rounding);
        Render::IHyprRenderer::addPassElement(*ev.context, makeUnique<CRectPassElement>(data));
    }

    IPC::Socket1::SResponse handleIpcCommand(const IPC::Socket1::SRequest& req) {
        if (req.command.find("reload") != std::string::npos) {
            const bool ok = EdgeTile::loadConfig();
            activateEdgeTileLayoutNow();
            return ok ? "ok" : "error: failed to load config";
        }
        if (req.command.find("activate") != std::string::npos) {
            EdgeTile::config().auto_activate_layout = true;
            activateEdgeTileLayoutNow();
            return "ok";
        }
        if (req.command.find("status") != std::string::npos)
            return "active_layout=" + EdgeTile::config().active_layout + " auto_activate=" + (EdgeTile::config().auto_activate_layout ? "true" : "false") +
                   " config=" + EdgeTile::configFilePath().string();

        return "usage: hyprctl edgetile [reload|activate|status]";
    }

} // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;

    EdgeTile::loadConfig();

    HyprlandAPI::addTiledAlgo(PHANDLE, "edgetile", &typeid(EdgeTile::CEdgeTileAlgorithm), []() -> UP<Layout::ITiledAlgorithm> {
        return makeUnique<EdgeTile::CEdgeTileAlgorithm>();
    });

    const auto& dc = g_layoutManager->dragController();
    g_listeners.push_back(dc->m_events.motion.listen([]() { onDragMotion(); }));
    g_listeners.push_back(dc->m_events.ended.listen([]() { onDragEnded(); }));
    g_listeners.push_back(Event::bus()->m_events.render.stage.listen([](const Event::SRenderStageEvent& ev) { onRenderStage(ev); }));
    g_listeners.push_back(Event::bus()->m_events.window.destroy.listen([](PHLWINDOWREF winRef) {
        if (auto w = winRef.lock())
            EdgeTile::forgetPreTileFloatSize(w->metadata().stableID());
    }));
    g_listeners.push_back(Event::bus()->m_events.config.reloaded.listen([]() {
        if (EdgeTile::config().auto_activate_layout)
            scheduleActivateEdgeTileLayout();
        else
            EdgeTile::recalculateAllEdgeTileAlgos();
    }));
    g_listeners.push_back(Event::bus()->m_events.config.props_refreshed.listen([](const bool) {
        EdgeTile::recalculateAllEdgeTileAlgos();
    }));

    g_ipcCmd = HyprlandAPI::registerHyprCtlCommand(PHANDLE, IPC::Socket1::SCommand{
                                                                .name    = "edgetile",
                                                                .match   = IPC::Socket1::COMMAND_MATCH_PREFIX,
                                                                .handler = handleIpcCommand,
                                                            });

    scheduleActivateEdgeTileLayout();

    return {"edge-tile", "Zone-aware edgetile layout + edge drag-to-tile & top-center float", "bsr", "0.3.1"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    clearPreview();
    g_listeners.clear();
    if (g_ipcCmd) {
        HyprlandAPI::unregisterHyprCtlCommand(PHANDLE, g_ipcCmd);
        g_ipcCmd.reset();
    }
    HyprlandAPI::removeAlgo(PHANDLE, "edgetile");
}
