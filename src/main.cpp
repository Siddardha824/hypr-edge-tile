#define WLR_USE_UNSTABLE
#include <src/plugins/PluginAPI.hpp>
#include <src/Compositor.hpp>
#include <src/event/EventBus.hpp>
#include <src/layout/LayoutManager.hpp>
#include <src/managers/input/InputManager.hpp>
#include <src/state/MonitorState.hpp>
#include <src/output/Monitor.hpp>
#include <src/render/Renderer.hpp>
#include <src/render/pass/RectPassElement.hpp>

#include <algorithm>
#include <string>
#include <vector>

inline HANDLE PHANDLE = nullptr;

namespace {

    constexpr double EDGE_THRESHOLD_PX  = 24.0;
    constexpr double TOP_CENTER_MIN_PCT = 0.30;
    constexpr double TOP_CENTER_MAX_PCT = 0.70;
    constexpr double PREVIEW_PADDING_PX = 8.0;

    enum class eDropAction {
        NONE,
        TILE_LEFT,
        TILE_RIGHT,
        TILE_TOP,
        TILE_BOTTOM,
        FLOAT_TOP_CENTER,
    };

    struct SPreviewState {
        bool                active = false;
        eDropAction         action = eDropAction::NONE;
        PHLMONITORREF       monitor;
        CBox                previewLocalBox; // monitor-local logical coords
        CBox                floatGlobalBox;  // global logical coords (FLOAT_TOP_CENTER)
        WP<Layout::ITarget> target;
    } g_state;

    struct SPendingDrop {
        eDropAction         action = eDropAction::NONE;
        WP<Layout::ITarget> target;
        CBox                floatGlobalBox;
    };

    std::vector<CHyprSignalListener> g_listeners;

    PHLMONITOR monitorAtCursor(const Vector2D& pos) {
        for (const auto& m : State::monitorState()->monitors()) {
            if (m && m->logicalBox().containsPoint(pos))
                return m;
        }
        return nullptr;
    }

    eDropAction detectFloatingDrop(const Vector2D& pos, const CBox& wa) {
        if (pos.x <= wa.x + EDGE_THRESHOLD_PX)
            return eDropAction::TILE_LEFT;
        if (pos.x >= wa.x + wa.w - EDGE_THRESHOLD_PX)
            return eDropAction::TILE_RIGHT;
        if (pos.y <= wa.y + EDGE_THRESHOLD_PX)
            return eDropAction::TILE_TOP;
        if (pos.y >= wa.y + wa.h - EDGE_THRESHOLD_PX)
            return eDropAction::TILE_BOTTOM;
        return eDropAction::NONE;
    }

    eDropAction detectTiledDrop(const Vector2D& pos, const CBox& wa) {
        // Only trigger in the center horizontal band of the top edge so normal
        // Hyprland tiled drag-swap behavior remains untouched everywhere else.
        const double leftBound  = wa.x + wa.w * TOP_CENTER_MIN_PCT;
        const double rightBound = wa.x + wa.w * TOP_CENTER_MAX_PCT;
        if (pos.y <= wa.y + EDGE_THRESHOLD_PX && pos.x >= leftBound && pos.x <= rightBound)
            return eDropAction::FLOAT_TOP_CENTER;
        return eDropAction::NONE;
    }

    CBox computeFloatBoxGlobal(const PHLMONITOR& mon, const SP<Layout::ITarget>& target) {
        const CBox wa       = mon->logicalBoxMinusReserved();
        Vector2D   lastSize = target->lastFloatingSize();
        double     w        = (lastSize.x > 100.0 && lastSize.x < wa.w * 0.95) ? lastSize.x : wa.w * 0.60;
        double     h        = (lastSize.y > 100.0 && lastSize.y < wa.h * 0.95) ? lastSize.y : wa.h * 0.70;
        w                   = std::clamp(w, 200.0, wa.w - 32.0);
        h                   = std::clamp(h, 150.0, wa.h - 32.0);
        const double x      = wa.x + (wa.w - w) * 0.5;
        const double y      = wa.y + EDGE_THRESHOLD_PX;
        return {x, y, w, h};
    }

    CBox previewBoxLocal(const PHLMONITOR& mon, eDropAction action, const CBox& floatGlobalBox) {
        const CBox   wa  = mon->logicalBoxMinusReserved();
        const double lx  = wa.x - mon->m_position.x;
        const double ly  = wa.y - mon->m_position.y;
        const double pad = PREVIEW_PADDING_PX;

        switch (action) {
            case eDropAction::TILE_LEFT:        return {lx + pad, ly + pad, wa.w * 0.5 - pad * 1.5, wa.h - pad * 2.0};
            case eDropAction::TILE_RIGHT:       return {lx + wa.w * 0.5 + pad * 0.5, ly + pad, wa.w * 0.5 - pad * 1.5, wa.h - pad * 2.0};
            case eDropAction::TILE_TOP:         return {lx + pad, ly + pad, wa.w - pad * 2.0, wa.h * 0.5 - pad * 1.5};
            case eDropAction::TILE_BOTTOM:      return {lx + pad, ly + wa.h * 0.5 + pad * 0.5, wa.w - pad * 2.0, wa.h * 0.5 - pad * 1.5};
            case eDropAction::FLOAT_TOP_CENTER: return {floatGlobalBox.x - mon->m_position.x, floatGlobalBox.y - mon->m_position.y, floatGlobalBox.w, floatGlobalBox.h};
            default:                            return {};
        }
    }

    void damagePreview() {
        if (auto m = g_state.monitor.lock())
            g_pHyprRenderer->damageMonitor(m);
    }

    void clearPreview() {
        g_state.active = false;
        g_state.action = eDropAction::NONE;
        damagePreview();
        g_state.monitor.reset();
        g_state.target.reset();
    }

    void applyPendingDropIdle(void* data) {
        auto* pending = static_cast<SPendingDrop*>(data);
        auto  target  = pending->target.lock();
        auto  action  = pending->action;
        CBox  fbox    = pending->floatGlobalBox;
        delete pending;

        if (!target)
            return;

        if (action == eDropAction::FLOAT_TOP_CENTER) {
            if (!target->floating())
                g_layoutManager->changeFloatingMode(target);
            if (target->floating())
                g_layoutManager->setTargetGeom(fbox, target);
            return;
        }

        if (target->floating())
            g_layoutManager->changeFloatingMode(target);

        switch (action) {
            case eDropAction::TILE_LEFT:   g_layoutManager->moveInDirection(target, "l"); break;
            case eDropAction::TILE_RIGHT:  g_layoutManager->moveInDirection(target, "r"); break;
            case eDropAction::TILE_TOP:    g_layoutManager->moveInDirection(target, "u"); break;
            case eDropAction::TILE_BOTTOM: g_layoutManager->moveInDirection(target, "d"); break;
            default: break;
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

        const Vector2D pos = g_pInputManager->getMouseCoordsInternal();
        const auto     mon = monitorAtCursor(pos);
        if (!mon)
            return;

        const CBox        wa     = mon->logicalBoxMinusReserved();
        const eDropAction action = dc->draggingTiled() ? detectTiledDrop(pos, wa) : detectFloatingDrop(pos, wa);

        if (action == eDropAction::NONE) {
            if (g_state.active) {
                g_state.active = false;
                g_state.action = eDropAction::NONE;
                damagePreview();
            }
            return;
        }

        const CBox fbox = (action == eDropAction::FLOAT_TOP_CENTER) ? computeFloatBoxGlobal(mon, target) : CBox{};
        const CBox pbox = previewBoxLocal(mon, action, fbox);

        if (!g_state.active || g_state.action != action || g_state.monitor.lock() != mon) {
            damagePreview();
            g_state.active          = true;
            g_state.action          = action;
            g_state.monitor         = mon;
            g_state.previewLocalBox = pbox;
            g_state.floatGlobalBox  = fbox;
            damagePreview();
        }
    }

    void onDragEnded() {
        const bool        hasAction = g_state.active && g_state.action != eDropAction::NONE;
        const eDropAction action    = g_state.action;
        const CBox        fbox      = g_state.floatGlobalBox;
        auto              target    = g_state.target;

        clearPreview();

        if (!hasAction || target.expired() || !g_pCompositor || !g_pCompositor->m_wlEventLoop)
            return;

        // Defer until after CDragStateController::dragEnd() completes its own cleanup/re-tile.
        auto* pending = new SPendingDrop{action, target, fbox};
        wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, applyPendingDropIdle, pending);
    }

    void onRenderStage(const Event::SRenderStageEvent& ev) {
        if (!g_state.active || ev.stage != RENDER_POST_WINDOWS || !ev.context.has_value())
            return;
        if (ev.monitor != g_state.monitor.lock())
            return;

        CRectPassElement::SRectData data;
        data.box   = g_state.previewLocalBox;
        data.color = (g_state.action == eDropAction::FLOAT_TOP_CENTER)
                         ? CHyprColor(0.95, 0.70, 0.25, 0.26)
                         : CHyprColor(0.35, 0.65, 1.00, 0.28);
        data.round = Math::SCornerRadii(10.0F);
        Render::IHyprRenderer::addPassElement(*ev.context, makeUnique<CRectPassElement>(data));
    }

} // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;

    const auto& dc = g_layoutManager->dragController();
    g_listeners.push_back(dc->m_events.motion.listen([]() { onDragMotion(); }));
    g_listeners.push_back(dc->m_events.ended.listen([]() { onDragEnded(); }));
    g_listeners.push_back(Event::bus()->m_events.render.stage.listen([](const Event::SRenderStageEvent& ev) { onRenderStage(ev); }));

    return {"edge-tile", "Drag floating windows to edges to tile, or tiled windows to top-center to float", "bsr", "0.2.0"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    clearPreview();
    g_listeners.clear();
}
