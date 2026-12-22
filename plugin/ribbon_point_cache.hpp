#pragma once
#include "../model/vocal_orb.hpp"

namespace antivals::ui {
// Message-thread only: preserve exact native polar geometry, but compute a
// time-delayed pose once instead of recomputing it for every trail on repaint.
template<class Point> class RibbonPointCache {
public:
    using Points=std::array<Point,ribbonSegments+1>;
    const Points& resolve(const RibbonMotion& motion,unsigned age,bool* rebuilt=nullptr)noexcept{
        const auto slot=(motion.head+trailCount-age)%trailCount;
        const auto& pose=motion.at(age);
        auto& entry=entries_[slot];
        const bool update=!entry.valid||!(entry.pose==pose);
        if(update){
            const RingGeometry geometry(pose);
            for(int i=0;i<=ribbonSegments;++i){
                const auto p=geometry.point(i);entry.points[i]=Point{p.x,p.y};
            }
            entry.pose=pose;entry.valid=true;
        }
        if(rebuilt)*rebuilt=update;
        return entry.points;
    }
private:
    struct Entry {RibbonPose pose{};Points points{};bool valid{};};
    std::array<Entry,trailCount> entries_{};
};
}
