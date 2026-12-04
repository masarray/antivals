#pragma once
#include "parameters.hpp"
#include <array>
#include <cstdint>
namespace antivals {
// Host-session-owned, control-thread-only group authority. No process-global
// singleton, no DSP state, no instance pointers, no RT locking or callbacks.
// Host owns membership and forwards accepted snapshots via its edit queue.
// Group 0 means unlinked; group 1..8 are independent inside this session.
class SessionGroups {
    struct Slot {Config config{};std::uint64_t revision{};};
    std::array<Slot,8> groups_{};
    static constexpr std::array shared{ParameterId::Speed,ParameterId::Amount,
        ParameterId::Sustain,ParameterId::Stabilizer,ParameterId::Reference,
        ParameterId::ManualMask,ParameterId::HardLead};
    static bool valid(unsigned group)noexcept{return group>=1&&group<=8;}
public:
    // Only explicit user edits publish; automation and receiver application
    // must not echo. Source mode, MIDI exactness and bypass remain local.
    std::uint64_t publish(unsigned group,const Config& config)noexcept{
        if(!valid(group))return 0;
        auto& slot=groups_[group-1];bool changed=slot.revision==0;
        for(auto id:shared){changed|=slot.config.get(id)!=config.get(id);slot.config.set(id,config.get(id));}
        if(changed)++slot.revision;
        return slot.revision;
    }
    // Merge only fields changed by the explicit gesture; a stale local
    // snapshot must never overwrite other members' independent edits.
    std::uint64_t publishEdit(unsigned group,const Config& before,const Config& after)noexcept{
        if(!valid(group))return 0;
        auto& slot=groups_[group-1];if(!slot.revision)return publish(group,after);
        bool changed=false;
        for(auto id:shared)if(std::abs(before.get(id)-after.get(id))>1e-9&&std::abs(slot.config.get(id)-after.get(id))>1e-9){
            slot.config.set(id,after.get(id));changed=true;
        }
        if(changed)++slot.revision;
        return slot.revision;
    }
    // Call with revision 0 on joining/rejoining any group. The result is a
    // complete validated snapshot; do not mutate a running EngineCore here.
    bool receive(unsigned group,std::uint64_t& seen,Config& config)const noexcept{
        if(!valid(group))return false;
        const auto& slot=groups_[group-1];
        if(!slot.revision||slot.revision==seen)return false;
        for(auto id:shared)config.set(id,slot.config.get(id));
        seen=slot.revision;return true;
    }
};
}
