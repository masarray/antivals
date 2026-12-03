#pragma once
#include "parameters.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
namespace antivals::ui {
inline bool equalConfig(const Config& a,const Config& b)noexcept{
    for(const auto& p:parameterSchema)if(std::abs(a.get(p.id)-b.get(p.id))>1e-9)return false;
    return true;
}
// UI-thread only. Bounded edit history; external host edits invalidate local
// history rather than silently restoring stale automation values.
class Workflow {
    struct Edit {Config before,after;};
    std::array<Edit,32> entries_{};
    std::array<Config,2> slots_{};
    unsigned size_{},cursor_{},active_{};
    Config observed_{};
    bool initialized_{};
public:
    void observe(const Config& c)noexcept{
        if(!initialized_){slots_[0]=slots_[1]=c;initialized_=true;}
        else if(!equalConfig(observed_,c))size_=cursor_=0;
        observed_=c;slots_[active_]=c;
    }
    void commit(const Config& before,const Config& after)noexcept{
        observe(before);
        if(equalConfig(before,after))return;
        size_=cursor_;
        if(size_==entries_.size()){std::move(entries_.begin()+1,entries_.end(),entries_.begin());--size_;--cursor_;}
        entries_[size_++]={before,after};cursor_=size_;
        observed_=after;slots_[active_]=after;
    }
    // Persist only A/B user intent, not transient undo history or observations.
    struct Saved {std::array<Config,2> slots{};unsigned active{};};
    Saved save(const Config& current)const noexcept{
        Saved s{slots_,active_};
        if(!initialized_)s.slots[0]=s.slots[1]=current;
        s.slots[s.active]=current;return s;
    }
    bool restore(const Saved& s)noexcept{
        if(s.active>1)return false;
        slots_=s.slots;active_=s.active;observed_=slots_[active_];
        initialized_=true;size_=cursor_=0;return true;
    }
    bool canUndo()const noexcept{return cursor_>0;}
    bool canRedo()const noexcept{return cursor_<size_;}
    unsigned active()const noexcept{return active_;}
    bool undo(const Config& current,Config& out)noexcept{
        observe(current);if(!canUndo())return false;
        out=entries_[--cursor_].before;observed_=out;slots_[active_]=out;return true;
    }
    bool redo(const Config& current,Config& out)noexcept{
        observe(current);if(!canRedo())return false;
        out=entries_[cursor_++].after;observed_=out;slots_[active_]=out;return true;
    }
    Config select(unsigned index,const Config& current)noexcept{
        observe(current);if(index>1||index==active_)return current;
        active_=index;observed_=slots_[active_];size_=cursor_=0;return observed_;
    }
    void copyToOther(const Config& current)noexcept{observe(current);slots_[1-active_]=current;}
};
inline bool parseNumber(std::string_view s,ParameterId id,double& out)noexcept{
    const unsigned index=static_cast<unsigned>(id);
    if(index<1||index>parameterSchema.size()||s.empty()||s.size()>32)return false;
    if(s.front()=='+')s.remove_prefix(1);
    if(s.empty())return false;
    double v{};const auto r=std::from_chars(s.data(),s.data()+s.size(),v,std::chars_format::general);
    if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())return false;
    Config tmp;if(!tmp.set(id,v))return false;out=v;return true;
}
// Portable, versioned preset file. All values validated before any host edit.
// No I/O or dynamic allocation in EngineCore; only UI file commands call these.
inline std::string encodePreset(const Config& c){
    std::ostringstream s;s.imbue(std::locale::classic());s<<"AntiValsPreset 2\n"<<std::setprecision(std::numeric_limits<double>::max_digits10);
    for(const auto& p:parameterSchema)s<<static_cast<unsigned>(p.id)<<' '<<c.get(p.id)<<'\n';
    return s.str();
}
inline bool decodePreset(std::string_view bytes,Config& out){
    if(bytes.size()>4096)return false;
    std::istringstream s{std::string(bytes)};s.imbue(std::locale::classic());
    std::string magic;unsigned version{};if(!(s>>magic>>version)||magic!="AntiValsPreset"||(version!=1&&version!=2))return false;
    Config tmp;
    const auto count=version==1?legacyParameterCount:parameterSchema.size();
    for(std::size_t i=0;i<count;++i){const auto& p=parameterSchema[i];
        unsigned id{};std::string value;double v{};
        if(!(s>>id>>value)||id!=static_cast<unsigned>(p.id)||!parseNumber(value,p.id,v)||!tmp.set(p.id,v))return false;
    }
    std::string extra;if(s>>extra)return false;out=tmp;return true;
}
}
