#include "layout.hpp"
#include "config.hpp"

#include <src/Compositor.hpp>
#include <src/config/ConfigManager.hpp>
#include <src/config/shared/complex/ComplexDataTypes.hpp>
#include <src/config/shared/workspace/WorkspaceRuleManager.hpp>
#include <src/desktop/state/FocusState.hpp>
#include <src/desktop/view/window/Window.hpp>
#include <src/layout/algorithm/Algorithm.hpp>
#include <src/layout/space/Space.hpp>
#include <src/layout/target/Target.hpp>
#include <src/output/Monitor.hpp>
#include <src/state/MonitorState.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace EdgeTile {

    namespace {
        std::vector<CEdgeTileAlgorithm*>                g_activeAlgos;
        std::unordered_map<const Layout::ITarget*, int> g_requestedZones;
        std::unordered_map<uint64_t, Vector2D>          g_savedFloatSizes;

        struct SDeferredFloat {
            WP<Layout::ITarget> target;
        };

        void deferFloatIdle(void* data) {
            auto* req = static_cast<SDeferredFloat*>(data);
            auto  t   = req->target.lock();
            delete req;
            if (t && !t->floating())
                g_layoutManager->changeFloatingMode(t);
        }

        int clampZoneIndex(int idx, int zoneCount) {
            if (zoneCount <= 0)
                return 0;
            return std::clamp(idx, 0, zoneCount - 1);
        }

        std::optional<uint64_t> stableIdForTarget(const SP<Layout::ITarget>& target) {
            if (!target)
                return std::nullopt;
            if (auto win = target->window())
                return win->metadata().stableID();
            return std::nullopt;
        }

        struct SGapPair {
            Config::CCssGapData gapsIn;
            Config::CCssGapData gapsOut;
        };

        Config::CCssGapData readHyprGapOption(const std::string& name) {
            if (!Config::mgr())
                return Config::CCssGapData(0.0);

            const auto reply = Config::mgr()->getConfigValue(name);
            if (!reply.dataptr || !*reply.dataptr)
                return Config::CCssGapData(0.0);

            const auto* complex = *reinterpret_cast<Config::IComplexConfigValue* const*>(reply.dataptr);
            if (const auto* gap = dynamic_cast<const Config::CCssGapData*>(complex))
                return *gap;

            return Config::CCssGapData(0.0);
        }

        SGapPair resolveEffectiveGaps(const PHLWORKSPACE& ws) {
            const auto& preset = activePreset();
            if (!config().use_hyprland_gaps) {
                const double g = static_cast<double>(std::max(0, preset.gap));
                return {Config::CCssGapData(g * 0.5), Config::CCssGapData(g)};
            }

            SGapPair out{
                readHyprGapOption("general:gaps_in"),
                readHyprGapOption("general:gaps_out"),
            };

            if (ws && Config::workspaceRuleMgr()) {
                if (auto rule = Config::workspaceRuleMgr()->getWorkspaceRuleFor(ws)) {
                    if (rule->m_gapsIn.has_value())
                        out.gapsIn = *rule->m_gapsIn;
                    if (rule->m_gapsOut.has_value())
                        out.gapsOut = *rule->m_gapsOut;
                }
            }

            return out;
        }
    } // namespace

    void savePreTileFloatSize(const SP<Layout::ITarget>& target, const Vector2D& size) {
        if (size.x < 80.0 || size.y < 80.0)
            return;
        if (auto id = stableIdForTarget(target))
            g_savedFloatSizes[*id] = size;
    }

    std::optional<Vector2D> getPreTileFloatSize(const SP<Layout::ITarget>& target) {
        if (auto id = stableIdForTarget(target)) {
            auto it = g_savedFloatSizes.find(*id);
            if (it != g_savedFloatSizes.end())
                return it->second;
        }
        return std::nullopt;
    }

    void forgetPreTileFloatSize(uint64_t stableID) {
        g_savedFloatSizes.erase(stableID);
    }

    void requestZoneForTarget(const SP<Layout::ITarget>& target, int zoneIdx) {
        if (!target)
            return;
        g_requestedZones[target.get()] = zoneIdx;
    }

    void recalculateAllEdgeTileAlgos() {
        for (auto* algo : g_activeAlgos) {
            if (algo)
                algo->recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
        }
    }

    CBox computeZoneBoxForWorkArea(int zoneIdx, const CBox& workArea, PHLWORKSPACE workspace) {
        const auto& preset = activePreset();
        const int   n      = static_cast<int>(preset.zones.size());
        if (n == 0)
            return workArea;

        const auto& z    = preset.zones[clampZoneIndex(zoneIdx, n)];
        const auto  gaps = resolveEffectiveGaps(workspace);
        const double x   = workArea.x + z.x * workArea.w;
        const double y   = workArea.y + z.y * workArea.h;
        const double w   = z.w * workArea.w;
        const double h   = z.h * workArea.h;

        const double insetL = std::max(0.0, (z.x <= 0.001) ? gaps.gapsOut.m_left : gaps.gapsIn.m_left);
        const double insetT = std::max(0.0, (z.y <= 0.001) ? gaps.gapsOut.m_top : gaps.gapsIn.m_top);
        const double insetR = std::max(0.0, (z.x + z.w >= 0.999) ? gaps.gapsOut.m_right : gaps.gapsIn.m_right);
        const double insetB = std::max(0.0, (z.y + z.h >= 0.999) ? gaps.gapsOut.m_bottom : gaps.gapsIn.m_bottom);

        return {
            x + insetL,
            y + insetT,
            std::max(40.0, w - insetL - insetR),
            std::max(40.0, h - insetT - insetB),
        };
    }

    CEdgeTileAlgorithm::CEdgeTileAlgorithm() {
        g_activeAlgos.push_back(this);
    }

    CEdgeTileAlgorithm::~CEdgeTileAlgorithm() {
        std::erase(g_activeAlgos, this);
    }

    void CEdgeTileAlgorithm::pruneExpired() {
        std::erase_if(m_entries, [](const SEdgeTargetEntry& e) { return e.target.expired(); });
    }

    int CEdgeTileAlgorithm::findEntryIndex(const SP<Layout::ITarget>& t) const {
        for (size_t i = 0; i < m_entries.size(); ++i) {
            if (m_entries[i].target.lock() == t)
                return static_cast<int>(i);
        }
        return -1;
    }

    int CEdgeTileAlgorithm::leastOccupiedZone() const {
        const auto& preset = activePreset();
        const int   n      = static_cast<int>(preset.zones.size());
        if (n <= 0)
            return 0;

        std::vector<int> counts(n, 0);
        for (const auto& e : m_entries) {
            if (!e.target.expired())
                counts[clampZoneIndex(e.zoneIdx, n)]++;
        }

        int bestIdx = 0;
        for (int i = 1; i < n; ++i) {
            if (counts[i] < counts[bestIdx])
                bestIdx = i;
        }
        return bestIdx;
    }

    int CEdgeTileAlgorithm::pickZoneForNewTarget(const SP<Layout::ITarget>& target) const {
        const int n = static_cast<int>(activePreset().zones.size());
        if (n <= 0)
            return 0;

        if (auto win = target ? target->window() : nullptr) {
            if (auto rule = matchAppRule(win->metadata().appID(), win->metadata().title())) {
                if (rule->default_zone >= 0)
                    return clampZoneIndex(rule->default_zone, n);
            }
        }
        return leastOccupiedZone();
    }

    int CEdgeTileAlgorithm::pickZoneForFocalPoint(const Vector2D& pt) const {
        const auto parent = m_parent.lock();
        const auto space  = parent ? parent->space() : nullptr;
        if (!space)
            return leastOccupiedZone();

        const CBox& wa = space->workArea();
        const int   n  = static_cast<int>(activePreset().zones.size());
        if (n <= 0)
            return 0;

        for (int i = 0; i < n; ++i) {
            if (zoneBoxGlobal(i, wa).containsPoint(pt))
                return i;
        }

        int    bestIdx  = 0;
        double bestDist = std::numeric_limits<double>::max();
        for (int i = 0; i < n; ++i) {
            const Vector2D c    = zoneBoxGlobal(i, wa).middle();
            const double   dist = (c.x - pt.x) * (c.x - pt.x) + (c.y - pt.y) * (c.y - pt.y);
            if (dist < bestDist) {
                bestDist = dist;
                bestIdx  = i;
            }
        }
        return bestIdx;
    }

    CBox CEdgeTileAlgorithm::zoneBoxGlobal(int zoneIdx, const CBox& workArea) const {
        const auto parent = m_parent.lock();
        const auto space  = parent ? parent->space() : nullptr;
        return computeZoneBoxForWorkArea(zoneIdx, workArea, space ? space->workspace() : nullptr);
    }

    void CEdgeTileAlgorithm::newTarget(SP<Layout::ITarget> target) {
        if (!target)
            return;

        pruneExpired();
        if (findEntryIndex(target) >= 0)
            return;

        bool shouldFloat = false;
        if (auto win = target->window()) {
            if (auto rule = matchAppRule(win->metadata().appID(), win->metadata().title()))
                shouldFloat = rule->start_floating;
        }

        const int zoneIdx = pickZoneForNewTarget(target);
        m_entries.push_back(SEdgeTargetEntry{target, zoneIdx, {}});
        recalculate(Layout::RECALCULATE_REASON_UNKNOWN);

        if (shouldFloat && g_pCompositor && g_pCompositor->m_wlEventLoop) {
            auto* req = new SDeferredFloat{target};
            wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, deferFloatIdle, req);
        }
    }

    void CEdgeTileAlgorithm::movedTarget(SP<Layout::ITarget> target, std::optional<Vector2D> focalPoint) {
        if (!target)
            return;

        pruneExpired();

        // If a floating window was toggled to tiled (not via draggingTiled), preserve its pre-tiling float size
        const auto& dc = g_layoutManager->dragController();
        if (!dc || !dc->draggingTiled()) {
            if (!getPreTileFloatSize(target).has_value()) {
                const Vector2D last = target->lastFloatingSize();
                if (last.x > 80.0 && last.y > 80.0)
                    savePreTileFloatSize(target, last);
            }
        }

        int  zoneIdx = -1;
        auto reqIt   = g_requestedZones.find(target.get());
        if (reqIt != g_requestedZones.end()) {
            zoneIdx = clampZoneIndex(reqIt->second, static_cast<int>(activePreset().zones.size()));
            g_requestedZones.erase(reqIt);
        } else if (focalPoint.has_value()) {
            zoneIdx = pickZoneForFocalPoint(*focalPoint);
        } else {
            zoneIdx = pickZoneForNewTarget(target);
        }

        const int existing = findEntryIndex(target);
        if (existing >= 0)
            m_entries[existing].zoneIdx = zoneIdx;
        else
            m_entries.push_back(SEdgeTargetEntry{target, zoneIdx, {}});

        recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
    }

    void CEdgeTileAlgorithm::removeTarget(SP<Layout::ITarget> target) {
        g_requestedZones.erase(target.get());
        std::erase_if(m_entries, [&target](const SEdgeTargetEntry& e) {
            const auto locked = e.target.lock();
            return !locked || locked == target;
        });
        recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
    }

    void CEdgeTileAlgorithm::resizeTarget(const Vector2D& delta, SP<Layout::ITarget> target, Layout::eRectCorner /*corner*/) {
        const auto parent = m_parent.lock();
        const auto space  = parent ? parent->space() : nullptr;
        if (!space || !target)
            return;

        const int idx = findEntryIndex(target);
        if (idx < 0)
            return;

        auto& cfg = config();
        auto  it  = cfg.layouts.find(cfg.active_layout);
        if (it == cfg.layouts.end() || it->second.zones.empty())
            return;

        auto&      zones = it->second.zones;
        const int  n     = static_cast<int>(zones.size());
        const int  zIdx  = clampZoneIndex(m_entries[idx].zoneIdx, n);
        const CBox wa    = space->workArea();
        if (wa.w <= 1.0 || wa.h <= 1.0)
            return;

        const double dx = delta.x / wa.w;
        const double dy = delta.y / wa.h;
        auto&        z  = zones[zIdx];

        const double oldRight  = z.x + z.w;
        const double oldBottom = z.y + z.h;

        z.w = std::clamp(z.w + dx, 0.10, 1.0 - z.x);
        z.h = std::clamp(z.h + dy, 0.10, 1.0 - z.y);

        const double newRight  = z.x + z.w;
        const double newBottom = z.y + z.h;

        // Keep horizontally/vertically adjacent zones aligned when sharing the moved edge
        for (int i = 0; i < n; ++i) {
            if (i == zIdx)
                continue;
            auto& other = zones[i];
            if (std::abs(other.x - oldRight) < 0.02) {
                const double rightEdge = other.x + other.w;
                other.x                = newRight;
                other.w                = std::max(0.10, rightEdge - other.x);
            }
            if (std::abs(other.y - oldBottom) < 0.02) {
                const double bottomEdge = other.y + other.h;
                other.y                 = newBottom;
                other.h                 = std::max(0.10, bottomEdge - other.y);
            }
        }

        recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
    }

    void CEdgeTileAlgorithm::recalculate(Layout::eRecalculateReason /*reason*/) {
        pruneExpired();

        const auto parent = m_parent.lock();
        const auto space  = parent ? parent->space() : nullptr;
        if (!space)
            return;

        const CBox& wa     = space->workArea();
        const auto& preset = activePreset();
        const int   n      = static_cast<int>(preset.zones.size());
        if (n <= 0 || m_entries.empty())
            return;

        std::vector<std::vector<size_t>> byZone(n);
        for (size_t i = 0; i < m_entries.size(); ++i) {
            m_entries[i].zoneIdx = clampZoneIndex(m_entries[i].zoneIdx, n);
            byZone[m_entries[i].zoneIdx].push_back(i);
        }

        const auto   gaps       = resolveEffectiveGaps(space->workspace());
        const double stackGapH  = std::max(0.0, gaps.gapsIn.m_left + gaps.gapsIn.m_right);
        const double stackGapV  = std::max(0.0, gaps.gapsIn.m_top + gaps.gapsIn.m_bottom);
        const bool   horizontal = (preset.stack_direction == "horizontal");

        for (int z = 0; z < n; ++z) {
            const auto& indices = byZone[z];
            if (indices.empty())
                continue;

            const CBox   zbox  = zoneBoxGlobal(z, wa);
            const size_t count = indices.size();

            for (size_t k = 0; k < count; ++k) {
                auto target = m_entries[indices[k]].target.lock();
                if (!target)
                    continue;

                CBox box = zbox;
                if (count > 1) {
                    if (horizontal) {
                        const double cellW = (zbox.w - stackGapH * static_cast<double>(count - 1)) / static_cast<double>(count);
                        box.x              = zbox.x + static_cast<double>(k) * (cellW + stackGapH);
                        box.w              = std::max(40.0, cellW);
                    } else {
                        const double cellH = (zbox.h - stackGapV * static_cast<double>(count - 1)) / static_cast<double>(count);
                        box.y              = zbox.y + static_cast<double>(k) * (cellH + stackGapV);
                        box.h              = std::max(40.0, cellH);
                    }
                }

                m_entries[indices[k]].box = box;
                target->setPositionGlobal(box);
            }
        }
    }

    SP<Layout::ITarget> CEdgeTileAlgorithm::getNextCandidate(SP<Layout::ITarget> old) {
        pruneExpired();
        if (m_entries.empty())
            return nullptr;

        const int idx = findEntryIndex(old);
        if (idx >= 0) {
            const int next = (idx + 1) % static_cast<int>(m_entries.size());
            if (auto cand = m_entries[next].target.lock(); cand && cand != old)
                return cand;
        }
        for (const auto& e : m_entries) {
            if (auto cand = e.target.lock(); cand && cand != old)
                return cand;
        }
        return nullptr;
    }

    Config::ErrorResult CEdgeTileAlgorithm::layoutMsg(const std::string_view& sv) {
        if (sv == "reload") {
            loadConfig();
            recalculateAllEdgeTileAlgos();
            return {};
        }

        if (sv.starts_with("setzone ")) {
            const int zoneIdx = std::atoi(std::string(sv.substr(8)).c_str());
            const auto win    = Desktop::focusState()->window();
            if (!win)
                return std::unexpected(Config::SConfigError{"No active window"});

            for (auto& e : m_entries) {
                auto t = e.target.lock();
                if (t && t->window() == win) {
                    e.zoneIdx = clampZoneIndex(zoneIdx, static_cast<int>(activePreset().zones.size()));
                    recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
                    return {};
                }
            }
            return std::unexpected(Config::SConfigError{"Active window not in edgetile layout"});
        }

        return std::unexpected(Config::SConfigError{"Unknown edgetile layoutmsg"});
    }

    std::optional<Vector2D> CEdgeTileAlgorithm::predictSizeForNewTarget() {
        const auto parent = m_parent.lock();
        const auto space  = parent ? parent->space() : nullptr;
        if (!space)
            return std::nullopt;

        const CBox b = zoneBoxGlobal(leastOccupiedZone(), space->workArea());
        return Vector2D{b.w, b.h};
    }

    void CEdgeTileAlgorithm::swapTargets(SP<Layout::ITarget> a, SP<Layout::ITarget> b) {
        const int ia = findEntryIndex(a);
        const int ib = findEntryIndex(b);
        if (ia < 0 || ib < 0 || ia == ib)
            return;

        std::swap(m_entries[ia].zoneIdx, m_entries[ib].zoneIdx);
        std::swap(m_entries[ia], m_entries[ib]);
        recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
    }

    void CEdgeTileAlgorithm::moveTargetInDirection(SP<Layout::ITarget> t, Math::eDirection dir, bool /*silent*/) {
        const auto parent = m_parent.lock();
        const auto space  = parent ? parent->space() : nullptr;
        if (!space || !t)
            return;

        const int idx = findEntryIndex(t);
        if (idx < 0)
            return;

        const int      curZone = m_entries[idx].zoneIdx;
        const CBox&    wa      = space->workArea();
        const Vector2D curMid  = zoneBoxGlobal(curZone, wa).middle();
        const int      n       = static_cast<int>(activePreset().zones.size());

        int    bestZone  = -1;
        double bestScore = std::numeric_limits<double>::max();

        for (int z = 0; z < n; ++z) {
            if (z == curZone)
                continue;
            const Vector2D candMid = zoneBoxGlobal(z, wa).middle();
            const double   dx      = candMid.x - curMid.x;
            const double   dy      = candMid.y - curMid.y;

            bool matches = false;
            switch (dir) {
                case Math::DIRECTION_LEFT:  matches = dx < -10.0; break;
                case Math::DIRECTION_RIGHT: matches = dx > 10.0; break;
                case Math::DIRECTION_UP:    matches = dy < -10.0; break;
                case Math::DIRECTION_DOWN:  matches = dy > 10.0; break;
                default: break;
            }
            if (!matches)
                continue;

            const double score = dx * dx + dy * dy;
            if (score < bestScore) {
                bestScore = score;
                bestZone  = z;
            }
        }

        if (bestZone >= 0) {
            m_entries[idx].zoneIdx = bestZone;
            recalculate(Layout::RECALCULATE_REASON_UNKNOWN);
        }
    }

} // namespace EdgeTile
