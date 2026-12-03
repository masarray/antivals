#pragma once
#include "../model/session_groups.hpp"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
namespace antivals::host {
// Explicit link code: unguessable-by-default session namespace. No implicit
// matching group numbers, automatic DAW-project join, or RT access.
// Registry owns weak references only; no controller pointer or callback.
class InstanceLink {
    struct Shared {std::mutex mutex;SessionGroups groups;};
    struct Registry {
        std::mutex mutex;std::map<std::wstring,std::weak_ptr<Shared>> groups;
    };
    static Registry& registry(){static Registry value;return value;}
    std::shared_ptr<Shared> shared_;
    std::wstring code_;
    std::uint64_t seen_{};
public:
    bool linked()const noexcept{return bool(shared_);}
    const std::wstring& code()const noexcept{return code_;}
    void leave()noexcept{shared_.reset();code_.clear();seen_=0;}
    bool create(const Config& initial){
        GUID id{};wchar_t text[40]{};
        if(CoCreateGuid(&id)!=S_OK||StringFromGUID2(id,text,40)!=39)return false;
        std::wstring code(text);
        auto shared=std::make_shared<Shared>();
        const auto revision=shared->groups.publish(1,initial);
        {
            auto& r=registry();std::scoped_lock lock(r.mutex);
            for(auto it=r.groups.begin();it!=r.groups.end();)if(it->second.expired())it=r.groups.erase(it);else ++it;
            if(r.groups.size()>=64||!r.groups.emplace(code,shared).second)return false;
        }
        shared_=std::move(shared);code_=std::move(code);seen_=revision;return true;
    }
    bool join(const std::wstring& code){
        if(code.size()!=38)return false;
        std::shared_ptr<Shared> shared;
        {auto& r=registry();std::scoped_lock lock(r.mutex);
         const auto it=r.groups.find(code);if(it==r.groups.end())return false;shared=it->second.lock();}
        if(!shared)return false;
        code_=code;shared_=std::move(shared);seen_=0;return true;
    }
    void publish(const Config& before,const Config& current){
        if(!shared_)return;
        std::scoped_lock lock(shared_->mutex);shared_->groups.publishEdit(1,before,current);
    }
    bool receive(Config& current){
        if(!shared_)return false;
        std::scoped_lock lock(shared_->mutex);return shared_->groups.receive(1,seen_,current);
    }
};
}
