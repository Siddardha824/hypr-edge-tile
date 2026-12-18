#pragma once

#include <src/layout/algorithm/TiledAlgorithm.hpp>

#include <optional>
#include <string>
#include <vector>

namespace EdgeTile {

    struct SEdgeTargetEntry {
        WP<Layout::ITarget> target;
        int                 zoneIdx = 0;
        CBox                box;
    };

    class CEdgeTileAlgorithm : public Layout::ITiledAlgorithm {
      public:
        CEdgeTileAlgorithm();
        virtual ~CEdgeTileAlgorithm();

        virtual void                    newTarget(SP<Layout::ITarget> target) override;
        virtual void                    movedTarget(SP<Layout::ITarget> target, std::optional<Vector2D> focalPoint = std::nullopt) override;
        virtual void                    removeTarget(SP<Layout::ITarget> target) override;

        virtual void                    resizeTarget(const Vector2D& delta, SP<Layout::ITarget> target, Layout::eRectCorner corner = Layout::CORNER_NONE) override;
        virtual void                    recalculate(Layout::eRecalculateReason reason = Layout::RECALCULATE_REASON_UNKNOWN) override;

        virtual SP<Layout::ITarget>     getNextCandidate(SP<Layout::ITarget> old) override;

        virtual Config::ErrorResult     layoutMsg(const std::string_view& sv) override;
        virtual std::optional<Vector2D> predictSizeForNewTarget() override;

        virtual void                    swapTargets(SP<Layout::ITarget> a, SP<Layout::ITarget> b) override;
        virtual void                    moveTargetInDirection(SP<Layout::ITarget> t, Math::eDirection dir, bool silent) override;

        virtual std::optional<std::string> layoutName() const override {
            return "edgetile";
        }

      private:
        std::vector<SEdgeTargetEntry> m_entries;

        int                           pickZoneForNewTarget(const SP<Layout::ITarget>& target) const;
        int                           pickZoneForFocalPoint(const Vector2D& pt) const;
        int                           leastOccupiedZone() const;
        CBox                          zoneBoxGlobal(int zoneIdx, const CBox& workArea) const;
        int                           findEntryIndex(const SP<Layout::ITarget>& t) const;
        void                          pruneExpired();
    };

    void                    requestZoneForTarget(const SP<Layout::ITarget>& target, int zoneIdx);
    void                    recalculateAllEdgeTileAlgos();
    CBox                    computeZoneBoxForWorkArea(int zoneIdx, const CBox& workArea, PHLWORKSPACE workspace = nullptr);
    void                    savePreTileFloatSize(const SP<Layout::ITarget>& target, const Vector2D& size);
    std::optional<Vector2D> getPreTileFloatSize(const SP<Layout::ITarget>& target);
    void                    forgetPreTileFloatSize(uint64_t stableID);

} // namespace EdgeTile
