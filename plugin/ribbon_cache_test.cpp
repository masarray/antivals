#include "ribbon_point_cache.hpp"
#include <iostream>
using namespace antivals::ui;
int main(){
    RibbonPointCache<OrbPoint> cache;
    RibbonMotion motion;
    OrbLevels levels{};
    auto frame=[&](){
        unsigned rebuilds=0;
        for(unsigned age=0;age<trailCount;++age){
            bool rebuilt=false;
            const auto& points=cache.resolve(motion,age,&rebuilt);
            rebuilds+=rebuilt;
            const auto& coarse=cache.resolveCoarse(motion,age);
            for(unsigned i=0;i<coarse.size();++i)
                if(coarse[i].x!=points[i*2].x||coarse[i].y!=points[i*2].y)return -1;
            RingGeometry reference(motion.at(age));
            for(int i=0;i<=ribbonSegments;++i){
                const auto expected=reference.point(i);
                if(points[i].x!=expected.x||points[i].y!=expected.y)return -1;
            }
        }
        return int(rebuilds);
    };
    if(frame()!=int(trailCount)||frame()!=0)return 1;
    for(unsigned i=0;i<240;++i){
        for(unsigned j=0;j<levels.size();++j)levels[j]=float((i+j*3)%15)/15.f;
        motion.advance(levels,float(i%45),.8f,trailStep);
        if(frame()!=1||frame()!=0)return 2;
    }
    motion.advance(levels,20.f,.8f,2.f*trailStep);
    if(frame()!=2)return 3;
    motion={}; // resets must not reuse stale previous geometry
    if(frame()!=int(trailCount))return 4;
    std::cout<<"RIBBON_CACHE_PASS 240 rolling poses, exact geometry, 1 rebuild per frame, exact cached coarse tail\n";
}
