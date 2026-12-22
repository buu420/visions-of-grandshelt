#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include "resonance/UnrealReader.hpp"
#include "resonance/DualSenseHaptics.hpp"
#include "resonance/NavigationInput.hpp"
#include "resonance/StoryInput.hpp"
#include "resonance/AreaInput.hpp"
#include "TravelCatalog.hpp"
#include "QuestApproaches.hpp"
#include "resonance/ActivationGoal.hpp"
#include "CrystalTowerSpiral.hpp"
#include "resonance/NarrationInput.hpp"
#include "resonance/ProjectedMovie.hpp"
#include "resonance/TutorialInput.hpp"
#include "resonance/NativeBoundary.hpp"
#include "resonance/NativeMetadata.hpp"
#include "resonance/DirectNavigation.hpp"
#include "resonance/NativeWalking.hpp"
#include "resonance/ControllerInput.hpp"
#include "resonance/ControllerBindings.hpp"
#include "resonance/EquipmentInput.hpp"
#include "resonance/EquipmentSpeech.hpp"
#include "resonance/Localization.hpp"
#include "resonance/DialogueSource.hpp"
#include "resonance/WorldPlaceNames.hpp"
#include "NativeUiPresentation.hpp"
#include "BuildProfile.hpp"
#include "ChapterThreeBoats.hpp"
#include "ChapterThreeWaterShrine.hpp"
#include "ChapterFourStory.hpp"
#include "ChapterFiveLibrary.hpp"
#include "ChapterFiveStory.hpp"
#include "ChapterSixRoads.hpp"
#include "WalkingLane.hpp"
#include "ChapterSixLab.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <chrono>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <deque>
#include <queue>
#include <map>
#include <set>
#include <mutex>
#include <cctype>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <unordered_map>

namespace resonance {
// The Shipyard decks and Sian streets can require thousands of collision samples.
// Keep the probes on the game thread, and reuse matching legs when the
// browse search resumes on the next frame or checks a neighbouring target.
class AreaRouteProbes {
public:
    using Clock=std::chrono::steady_clock;
    using LiftPoses=std::map<std::wstring,std::array<double,3>>;

    bool refresh(LiftPoses poses) {
        const auto now=Clock::now();
        const bool changed=now>=expires_||poses!=lift_poses_;
        if(changed) {
            lift_poses_=std::move(poses);
            lanes_.clear();
            floors_.clear();
            sweeps_.clear();
        }
        // A long pass may still be proving targets when the player cycles
        // to the next one. Expire idle proofs so that pass can finish.
        expires_=now+std::chrono::seconds(8);
        return changed;
    }

    void begin_slice() {
        deadline_={};
        deferred_=false;
    }

    bool permit_probe() {
        const auto now=Clock::now();
        if(deadline_==Clock::time_point{})deadline_=now+std::chrono::milliseconds(3);
        if(now>=deadline_)deferred_=true;
        return !deferred_;
    }

    template<class Query>
    std::optional<Vec3> lane(const ActivationBox& bounds,Vec3 from,Vec3 to,double scale,Query query) {
        auto& entry=lanes_[{from.x,from.y,from.z,to.x,to.y,scale,bounds.center.x,bounds.center.y,bounds.center.z,
            bounds.half_extent.x,bounds.half_extent.y,bounds.half_extent.z,bounds.yaw_degrees}];
        if(!entry.complete) {
            entry.end=query(entry.progress);
            entry.complete=!deferred_;
        }
        return entry.end;
    }

    GroundProbe bound(GroundProbe live,bool steps) {
        auto project=std::move(live.project);
        auto blocked=std::move(live.blocked);
        live.project=[this,project=std::move(project),steps](Vec3 point) {
            return sample(floors_,{point.x,point.y,point.z,static_cast<double>(steps)},[&]{return project(point);});
        };
        live.blocked=[this,blocked=std::move(blocked),steps](Vec3 from,Vec3 to) {
            return sample(sweeps_,{from.x,from.y,from.z,to.x,to.y,to.z,static_cast<double>(steps)},
                [&]{return blocked(from,to);});
        };
        return live;
    }

    bool deferred() const {return deferred_;}

private:
    template<class Cache,class Query>
    typename Cache::mapped_type sample(Cache& cache,const typename Cache::key_type& key,Query query) {
        if(const auto known=cache.find(key);known!=cache.end())return known->second;
        if(!permit_probe())return {};
        return cache.emplace(key,query()).first->second;
    }

    struct Lane { WalkingLegProgress progress; std::optional<Vec3> end; bool complete{}; };
    LiftPoses lift_poses_;
    Clock::time_point deadline_,expires_;
    std::map<std::array<double,13>,Lane> lanes_;
    std::map<std::array<double,4>,std::optional<Vec3>> floors_;
    std::map<std::array<double,7>,std::optional<bool>> sweeps_;
    bool deferred_{};
};

namespace { thread_local std::string stage; }
const std::string& reader_stage() { return stage; }
namespace {
using namespace resonance::unreal;
std::string utf8(const std::wstring& text) {
    if(text.empty()) return {};
    int size=WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,'\0');
    WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),result.data(),size,nullptr,nullptr);
    return result;
}
std::wstring path(UObject* o) {return o?o->GetPathName():std::wstring{};}
bool valid(UObject* o) {
    return o && UObjectGlobals::IsValidObjectForFindXOf(o) &&
        (static_cast<std::uint32_t>(o->GetObjectFlags()) & (0x10u|0x20u|0x8000u|0x10000u))==0;
}
std::vector<UObject*> find(const wchar_t* type,bool defaults=false) {
    std::vector<UObject*> all; UObjectGlobals::FindAllOf(type,all);
    std::erase_if(all,[&](auto* o){return !o || (!defaults&&!valid(o));}); return all;
}
UObject* first(const wchar_t* type) { auto a=find(type); return a.empty()?nullptr:a.front(); }
bool is(UObject* o,const wchar_t* type) {
    if(!o) return false;
    for(auto* c=static_cast<UStruct*>(o->GetClassPrivate());c;c=c->GetSuperStruct()) if(type_path(c)==type) return true;
    return false;
}
// Indexed by field name: few types share one, so finding the owner is a short scan.
struct OwnedField { std::wstring_view owner; const profile::Property* property; };
const std::vector<OwnedField>* fields_named(std::wstring_view name) {
    static const auto index=[] {
        std::unordered_map<std::wstring_view,std::vector<OwnedField>> result;
        for(const auto& p:profile::properties) result[p.name].push_back({p.owner,&p});
        return result;
    }();
    const auto item=index.find(name);return item==index.end()?nullptr:&item->second;
}
const profile::Property* field_of(const std::vector<OwnedField>& fields,std::wstring_view owner) {
    for(const auto& field:fields) if(owner==field.owner) return field.property;
    return nullptr;
}
const profile::Property* field_descriptor(std::wstring_view owner,const wchar_t* name) {
    const auto* fields=fields_named(name);return fields?field_of(*fields,owner):nullptr;
}
const profile::Property* descriptor(UObject* o,const wchar_t* name) {
    if(!o) return nullptr;
    const auto* fields=fields_named(name);if(!fields) return nullptr;
    for(auto* c=static_cast<UStruct*>(o->GetClassPrivate());c;c=c->GetSuperStruct()) if(auto* p=field_of(*fields,type_path(c))) return p;
    return nullptr;
}
void* property(UObject* o,const wchar_t* name,const wchar_t* type,int size=0) {
    if(!valid(o)) return nullptr;
    const auto* d=descriptor(o,name);
    if(!d || (type && std::wstring_view(d->type)!=type) || (size && d->size!=size)) return nullptr;
    auto* p=o->GetPropertyByNameInChain(name);
    if(!p || p->GetOffset_Internal()!=d->offset || p->GetSize()!=d->size) return nullptr;
    return o->GetValuePtr(p);
}
template<class T> std::optional<T> read(UObject* o,const wchar_t* name,const wchar_t* type=nullptr) {
    auto* p=property(o,name,type,sizeof(T)); if(!p) return {};
    T value; std::memcpy(&value,p,sizeof(T)); return value;
}
UObject* object(UObject* o,const wchar_t* name) {
    const auto result=read<UObject*>(o,name,L"ObjectProperty");
    return result && valid(*result)?*result:nullptr;
}
bool boolean(UObject* o,const wchar_t* name,bool fallback=false) {
    auto* p=property(o,name,L"BoolProperty",1); const auto* d=o?descriptor(o,name):nullptr;
    return p&&d?(*static_cast<unsigned char*>(p)&d->mask)!=0:fallback;
}
template<class T> struct Array { T* data; int num; int max; };
template<class T> std::vector<T> array(UObject* o,const wchar_t* name) {
    const auto a=read<Array<T>>(o,name,L"ArrayProperty");
    if(!a || a->num<0 || a->num>4096 || a->max<a->num || (a->num&&!a->data)) return {};
    return a->num?std::vector<T>(a->data,a->data+a->num):std::vector<T>{};
}
std::wstring text(UObject* o,const wchar_t* name) {
    auto* p=property(o,name,L"TextProperty",16);
    return p?static_cast<FText*>(p)->ToString():std::wstring{};
}
void* struct_field(UObject* o,const wchar_t* parent,const wchar_t* member,const wchar_t* type,int bytes) {
    const auto* container=descriptor(o,parent);if(!container||std::wstring_view(container->type)!=L"StructProperty") return nullptr;
    const auto* child=field_descriptor(container->struct_type,member);
    if(!child||std::wstring_view(child->type)!=type||child->size!=bytes||child->offset<0||child->offset+bytes>container->size) return nullptr;
    auto* data=property(o,parent,L"StructProperty",container->size);
    return data?static_cast<char*>(data)+child->offset:nullptr;
}
std::wstring struct_text(UObject* o,const wchar_t* parent,const wchar_t* member) {
    auto* p=struct_field(o,parent,member,L"TextProperty",16);return p?static_cast<FText*>(p)->ToString():std::wstring{};
}
std::vector<std::wstring> text_array(UObject* o,const wchar_t* name) {
    const auto* d=descriptor(o,name);
    if(!d||std::wstring_view(d->inner_type)!=L"TextProperty"||d->inner_size!=16) return {};
    auto a=read<Array<std::byte>>(o,name,L"ArrayProperty");
    if(!a||a->num<0||a->num>4096||a->max<a->num||(a->num&&!a->data)) return {};
    std::vector<std::wstring> result;
    for(int i=0;i<a->num;++i) result.push_back(reinterpret_cast<FText*>(a->data+i*16)->ToString());
    return result;
}
std::wstring string_value(UObject* o,const wchar_t* name) {
    auto a=read<Array<wchar_t>>(o,name,L"StrProperty");
    if(!a||a->num<=0||a->num>8192||a->max<a->num||!a->data) return {};
    return std::wstring(a->data,a->data+a->num-(a->data[a->num-1]==L'\0'?1:0));
}
class Call {
    UFunction* fn_{};
    FProperty* result_property_{};
    FProperty* output_property_{};
    int result_offset_{};
    int output_offset_{};
    std::string path_;
    std::vector<std::max_align_t> storage_;
public:
    Call(UObject* object,const wchar_t* name,int size,int result,int void_extent=0,bool static_library=false) {
        (stage="prepare getter ")+=utf8(name);
        if(static_library) {
            if(!object||!(static_cast<std::uint32_t>(object->GetObjectFlags())&0x10u))return;
        } else if(!valid(object))return;
        auto* fn=object->GetFunctionByNameInChain(name);
        if(!fn||(static_library&&!fn->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x2000))))return;
        auto* returned=fn->GetReturnProperty();
        if((result>=0&&(!returned||returned->GetOffset_Internal()!=result||
           !returned->HasAnyPropertyFlags(0x80)||!returned->HasAnyPropertyFlags(0x400)))||
           (result<0&&returned))return;
        const int consumed=result>=0?result+returned->GetSize():(void_extent?void_extent:size);
        if(!getter_call_extent(fn->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x400)),fn->GetParmsSize(),fn->GetPropertiesSize(),size,
            fn->GetReturnValueOffset(),result,consumed,4096))return;
        const auto bytes=std::max<int>(size,fn->GetPropertiesSize());
        if(bytes<0||bytes>4096) return;
        storage_.resize((bytes+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t)+1);
        // UFunction parameter blocks are not script-struct instances. Only the
        // return property needs construction here; all supported input/out args are POD.
        fn_=fn; path_=utf8(type_path(fn)); result_property_=fn->GetReturnProperty();
        if(result_property_) {
            result_offset_=result_property_->GetOffset_Internal();
            if(result_offset_<0||result_offset_+result_property_->GetSize()>bytes) {fn_=nullptr;result_property_=nullptr;return;}
            (stage="initialize return ")+=path_;
            result_property_->InitializeValue(reinterpret_cast<char*>(storage_.data())+result_offset_);
        }
    }
    ~Call() {
        if(output_property_) output_property_->DestroyValue(reinterpret_cast<char*>(storage_.data())+output_offset_);
        if(result_property_) {(stage="destroy return ")+=path_;result_property_->DestroyValue(reinterpret_cast<char*>(storage_.data())+result_offset_);}
    }
    Call(const Call&)=delete;
    Call& operator=(const Call&)=delete;
    explicit operator bool() const { return fn_!=nullptr; }
    bool initialize_struct_output(const wchar_t* name,const wchar_t* type,int offset,int size) {
        if(!fn_||output_property_||offset<0||size<=0||offset>fn_->GetParmsSize()-size)return false;
        auto* field=fn_->FindProperty(FName(name,FNAME_Find));
        if(!field||!field->field_class()||field->field_class()->GetName()!=L"StructProperty"||
           field->GetOffset_Internal()!=offset||field->GetSize()!=size||
           !field->HasAnyPropertyFlags(0x100))return false;
        auto* shape=static_cast<FStructProperty*>(field)->GetStruct().pointer;
        if(!shape||path(shape)!=type||shape->GetPropertiesSize()!=size)return false;
        field->InitializeValue(reinterpret_cast<char*>(storage_.data())+offset);
        output_property_=field;
        output_offset_=offset;
        return true;
    }
    template<class T> void put(size_t offset,T value) { std::memcpy(reinterpret_cast<char*>(storage_.data())+offset,&value,sizeof(T)); }
    template<class T> T get(size_t offset) const { T result{}; std::memcpy(&result,reinterpret_cast<const char*>(storage_.data())+offset,sizeof(T)); return result; }
    void invoke(UObject* o) { (stage="ProcessEvent ")+=path_;o->ProcessEvent(fn_,storage_.data()); }
    const FText& get_native_text(size_t offset) const {
        return *reinterpret_cast<const FText*>(reinterpret_cast<const char*>(storage_.data())+offset);
    }
    std::wstring get_text(size_t offset) const { return get_native_text(offset).ToString(); }
};
template<class T> std::optional<T> getter(UObject* o,const wchar_t* name,int size=sizeof(T)) {
    Call c(o,name,size,0); if(!c) return {}; c.invoke(o); return c.get<T>(0);
}
UObject* get_object(UObject* o,const wchar_t* name) { auto p=getter<UObject*>(o,name); return p&&valid(*p)?*p:nullptr; }
bool get_bool(UObject* o,const wchar_t* name,bool fallback=false) { return getter<bool>(o,name).value_or(fallback); }
// ---- TheBlindOni: controller feedback (oni15 rumble, oni16 every cue, oni17 PS5 fine haptics) ----
// Two outputs, never both at once (rumble takes a DualSense's motors away from its sound path):
// - PS5 DualSense on USB with "PS5 fine haptics" on: short felt tones on its motor channels
//   (DualSenseHaptics). Each cue has its own pitch and rhythm, from the research in
//   Downloads\Rumble Music Haptics: touch is keenest near 250 Hz and tells apart only a few pitches,
//   so cues differ by pitch band (80 rough / 150 / 250 / 300), count of taps, and left/right.
// - Otherwise: the game's own rumble path, PlayerController.PlayDynamicForceFeedback.
// Every cue follows the menu: Controller vibration, Vibration strength, and its own on/off.
namespace haptics {
enum class Kind { Beacon, Nearby, Wall, Landing, Battle, General };
struct State { std::optional<RouteBeaconCue> cue; NavigationMode mode{NavigationMode::Off}; ULONGLONG next{};
               int uuid{0x4E530000}; UObject* controller{}; bool failed{}, logged{}, fine_logged{};
               ULONGLONG second_tap{}; bool second_left{true},second_right{true}; float second_strength{.3f};
               std::set<std::string> close_by; std::array<bool,4> wall{}; bool can_land{}; int actor{-1};
               AudioSettings settings; };
State& state() {static State value;return value;}
void configure(const AudioSettings& settings) {
    state().settings=settings;
    if(settings.haptics_enabled&&settings.haptic_fine)DualSenseHaptics::instance().start();
    DualSenseHaptics::instance().set_strength(static_cast<float>(settings.haptic_strength)/100.f);
}
bool allowed(Kind kind) {
    const auto& s=state().settings;
    if(!s.haptics_enabled||s.haptic_strength<=0)return false;
    switch(kind) {
    case Kind::Beacon:return s.haptic_beacon;
    case Kind::Nearby:return s.haptic_nearby;
    case Kind::Wall:return s.haptic_walls;
    case Kind::Landing:return s.haptic_landing;
    case Kind::Battle:return s.haptic_battle;
    default:return true;
    }
}
bool fine() {
    const auto& s=state().settings;
    if(!s.haptic_fine)return false;
    const bool ready=DualSenseHaptics::instance().available();
    if(ready&&!state().fine_logged){state().fine_logged=true;log("HAPTIC using PS5 fine haptics on "+DualSenseHaptics::instance().device_name());}
    return ready;
}
UObject* controller() {
    auto& st=state();
    if(valid(st.controller))return st.controller;
    st.controller=nullptr;
    for(auto* candidate:find(L"PlayerController"))
        if(valid(candidate)&&get_bool(candidate,L"IsLocalPlayerController")){st.controller=candidate;break;}
    return st.controller;
}
void rumble(float intensity,float seconds,bool left,bool right) {
    auto& st=state();
    if(st.failed||(!left&&!right))return;
    auto* pc=controller();
    if(!pc)return;
    Call call(pc,L"PlayDynamicForceFeedback",40,-1);
    if(!call){st.failed=true;log("HAPTIC PlayDynamicForceFeedback unavailable");return;}
    const float scaled=std::clamp(intensity*static_cast<float>(st.settings.haptic_strength)/70.f,0.f,1.f);
    call.put<float>(0,scaled);call.put<float>(4,seconds);
    call.put<bool>(8,left);call.put<bool>(9,left);call.put<bool>(10,right);call.put<bool>(11,right);
    call.put<std::uint8_t>(12,0);                        // EDynamicForceFeedbackAction::Start
    call.put<int>(16,-1);call.put<int>(20,++st.uuid);     // LatentActionInfo: Linkage, UUID
    call.put<std::uint64_t>(24,0);call.put<UObject*>(32,pc); // ExecutionFunction None, CallbackTarget
    call.invoke(pc);
    if(!st.logged){st.logged=true;log("HAPTIC first rumble pulse sent");}
}
// One cue: the fine version when a DualSense is ready, else the rumble version (with an optional second tap).
void cue(Kind kind,const std::vector<HapticNote>& notes,float intensity,float seconds,bool left,bool right,
         int second_tap_ms=0,float second_strength=0) {
    if(!allowed(kind))return;
    if(fine()){DualSenseHaptics::instance().play(notes);return;}
    rumble(intensity,seconds,left,right);
    if(second_tap_ms>0) {
        auto& st=state();
        st.second_tap=GetTickCount64()+second_tap_ms;
        st.second_left=left;st.second_right=right;st.second_strength=second_strength>0?second_strength:intensity;
    }
}
// Left and right motor levels for a direction (0 ahead, positive right). oni32: equal-power balance
// (Haptic Vision: cosine left, sine right, so nothing dips in the middle), lifted so ahead is near full.
void pan(double az,float& left,float& right) {
    const double s=std::clamp(std::sin(az*3.141592653589793/180.),-1.,1.);
    const double theta=(s+1.)*3.141592653589793/4.;
    left=static_cast<float>(std::min(1.,std::cos(theta)*1.35));right=static_cast<float>(std::min(1.,std::sin(theta)*1.35));
}
void side(double az,bool& left,bool& right) {
    left=az<=-20.||std::abs(az)>=135.;
    right=az>=20.||std::abs(az)>=135.;
    if(!left&&!right)left=right=true;
}
using Shape=HapticShape;
HapticNote note(double at,double hz,double seconds,float l,float r,Shape shape,double glide=0,double rough=0) {
    return {at,hz,seconds,l,r,rough,shape,glide};
}
// A few gravel grains (Haptic Vision ground recipe: 80-300 Hz, 8-25 ms), in one or both hands.
void add_grains(std::vector<HapticNote>& notes,int count,double at,double spread,float l,float r,unsigned seed) {
    for(int i=0;i<count;++i) {
        seed=seed*1103515245u+12345u;const double u=(seed>>8&0xffff)/65535.;
        seed=seed*1103515245u+12345u;const double v=(seed>>8&0xffff)/65535.;
        const float g=static_cast<float>(.45+.55*v);
        notes.push_back(note(at+spread*i/std::max(1,count),80.+220.*u,.008+.017*v,l*g,r*g,Shape::Grain));
    }
}
void beacon(const NavigationUpdate& update,bool muted) {
    auto& st=state();
    const bool was_on=st.mode!=NavigationMode::Off;
    st.mode=muted?NavigationMode::Off:update.mode;
    st.cue=muted?std::nullopt:update.beacon;
    if(muted)return;
    if(update.reached_target)                         // arrived: a low double beat in both hands, then a bright tick
        cue(Kind::Beacon,{note(0,80,.09,1,1,Shape::Knock),note(.16,80,.09,1,1,Shape::Knock),note(.34,300,.05,.8f,.8f,Shape::Grain)},
            .8f,.25f,true,true);
    else if(was_on&&update.mode==NavigationMode::Off) // stopped early: one tap that sags, like letting go
        cue(Kind::Beacon,{note(0,160,.22,.7f,.7f,Shape::Knock,70)},.25f,.05f,true,true,140,.25f);
}
// What a nearby thing feels like, from its class (the proximity id is the actor's path).
std::vector<HapticNote> thing_feel(const std::string& id,float l,float r) {
    if(id.find("FieldItem_Medal")!=std::string::npos)      // a Tablet Shard: a little metal coin that shimmers
        return {note(0,310,.32,l,r,Shape::Ring)};
    if(id.find("TreasureBox")!=std::string::npos)          // a chest: two wooden knocks, heel then toe
        return {note(0,125,.09,l,r,Shape::Knock),note(0,230,.03,l*.6f,r*.6f,Shape::Knock),note(.1,125,.06,l*.5f,r*.5f,Shape::Knock)};
    if(id.find("SavePoint")!=std::string::npos)            // a save point: a soft glow that swells and fades
        return {note(0,82,.45,l*.8f,r*.8f,Shape::Swell)};
    if(id.find("Ladder")!=std::string::npos)               // a ladder: four rungs stepping upward
        return {note(0,150,.03,l,r,Shape::Knock),note(.07,190,.03,l,r,Shape::Knock),note(.14,240,.03,l,r,Shape::Knock),note(.21,300,.03,l,r,Shape::Knock)};
    if(id.find("Door")!=std::string::npos)                 // a door: knock knock
        return {note(0,110,.07,l,r,Shape::Knock),note(.15,110,.07,l,r,Shape::Knock)};
    if(id.find("MagicPot")!=std::string::npos)             // a Magic Pot: a jelly wobble
        return {note(0,90,.3,l*.8f,r*.8f,Shape::Swell,60,.6)};
    if(id.find("FieldItem")!=std::string::npos)            // an item on the ground: a rising sparkle
        return {note(0,280,.03,l,r,Shape::Grain),note(.06,330,.03,l,r,Shape::Grain),note(.12,390,.03,l,r,Shape::Grain)};
    return {note(0,300,.04,l*.8f,r*.8f,Shape::Grain),note(.09,300,.04,l*.8f,r*.8f,Shape::Grain)}; // anything else to use: two bright ticks
}
void proximity(const FieldAudioFrame& frame) {
    auto& st=state();
    std::set<std::string> close;
    for(std::size_t kind=0;kind<frame.entities.size();++kind)
        for(const auto& item:frame.entities[kind]) {
            const bool npc=item.kind==FieldCueKind::Npc;
            if(item.distance_metres>(npc?1.4:1.6))continue;
            const auto key=(npc?"n:":"i:")+item.id;
            close.insert(key);
            if(st.close_by.contains(key))continue;
            bool left,right;side(item.azimuth_degrees,left,right);
            float l,r;pan(item.azimuth_degrees,l,r);
            if(npc)cue(Kind::Nearby,{note(0,90,.06,l*.7f,r*.7f,Shape::Knock),note(.17,70,.06,l*.5f,r*.5f,Shape::Knock)},.2f,.04f,left,right); // a person: a calm heartbeat
            else cue(Kind::Nearby,thing_feel(item.id,l,r),.35f,.05f,left,right,110);
        }
    st.close_by=std::move(close);
    for(std::size_t i=0;i<frame.walls.size();++i) {
        const auto& wall=frame.walls[i];
        const bool touching=wall&&wall->distance_metres<=.6;
        const bool clear=!wall||wall->distance_metres>=.9;
        if(touching&&!st.wall[i]) {
            st.wall[i]=true;
            bool left,right;side(wall->azimuth_degrees,left,right);
            float l,r;pan(wall->azimuth_degrees,l,r);
            std::vector<HapticNote> bump{note(0,65,.12,l,r,Shape::Knock)};   // a wall: a hard low thud with grit
            add_grains(bump,5,.01,.06,l*.7f,r*.7f,static_cast<unsigned>(i*7919+GetTickCount64()));
            cue(Kind::Wall,bump,.45f,.09f,left,right);
        } else if(clear)st.wall[i]=false;
    }
}
void landing(std::optional<bool> can) {
    auto& st=state();
    const bool now=can==true;
    // the airship can land: a swoosh of air sinking from high to low, then the settle
    if(now&&!st.can_land)cue(Kind::Landing,{note(0,320,.45,1,1,Shape::Air,90),note(.45,70,.14,1,1,Shape::Knock)},.7f,.12f,true,true,200,.7f);
    st.can_land=now;
}
void battle_turn(const BattleFrame& battle) {
    auto& st=state();
    if(!battle.active){st.actor=-1;return;}
    if(battle.actor==st.actor)return;
    st.actor=battle.actor;
    for(const auto& unit:battle.units)
        if(unit.id==battle.actor&&unit.side==BattleSide::Ally)
            cue(Kind::Battle,{note(0,220,.06,1,1,Shape::Knock),note(.1,300,.07,1,1,Shape::Knock)},.4f,.06f,true,true,120); // your turn: a step up
}
void grind(bool entering) {
    if(entering)cue(Kind::General,{note(0,150,.07,1,1,Shape::Knock),note(.09,200,.07,1,1,Shape::Knock),note(.18,260,.1,1,1,Shape::Knock)},.6f,.2f,true,true);
    else cue(Kind::General,{note(0,200,.05,.5f,.5f,Shape::Knock)},.2f,.05f,true,true);
}
// oni32: a Tablet Shard picked up: the coin's shimmer with a rising sparkle over it.
void shard_collected() {
    cue(Kind::General,{note(0,310,.4,1,1,Shape::Ring),note(.05,300,.03,.6f,.6f,Shape::Grain),note(.12,350,.03,.6f,.6f,Shape::Grain),
        note(.19,400,.03,.6f,.6f,Shape::Grain)},.6f,.15f,true,true,150,.4f);
}
// oni32: "You obtained" (a chest, a reward): a quick sparkle from the left hand to the right.
void obtained() {
    cue(Kind::General,{note(0,250,.035,1,.2f,Shape::Grain),note(.06,300,.035,.6f,.6f,Shape::Grain),note(.12,360,.04,.2f,1,Shape::Grain)},
        .45f,.08f,true,true,90,.35f);
}
// oni32: the "Feel each vibration" row plays one glossary entry (samples in AccessibilityMenuModel.hpp).
void sample(int which) {
    float l=0,r=0;
    switch(which) {
    case 0:cue(Kind::General,{note(0,290,.07,1,1,Shape::Knock)},.6f,.06f,true,true);break;
    case 1:pan(-90,l,r);cue(Kind::General,{note(0,120,.07,l*.6f,r*.6f,Shape::Knock)},.35f,.07f,true,false);break;
    case 2:cue(Kind::General,{note(0,90,.16,.7f,.7f,Shape::Knock)},.45f,.14f,true,true);break;
    case 3:cue(Kind::General,{note(0,80,.09,1,1,Shape::Knock),note(.16,80,.09,1,1,Shape::Knock),note(.34,300,.05,.8f,.8f,Shape::Grain)},.8f,.25f,true,true);break;
    case 4:cue(Kind::General,{note(0,160,.22,.7f,.7f,Shape::Knock,70)},.25f,.05f,true,true,140,.25f);break;
    case 5:{std::vector<HapticNote> g;add_grains(g,7,0,.15,0,1,4242u);cue(Kind::General,g,.25f,.07f,false,true);break;}
    case 6:cue(Kind::General,{note(0,90,.06,.7f,.7f,Shape::Knock),note(.17,70,.06,.5f,.5f,Shape::Knock)},.2f,.04f,true,true);break;
    case 7:cue(Kind::General,thing_feel("BP_MapGimmick_FieldItem_Medal_C_1",1,1),.35f,.05f,true,true,110);break;
    case 8:cue(Kind::General,thing_feel("BP_MapGimmick_TreasureBox_C_1",1,1),.35f,.05f,true,true,110);break;
    case 9:cue(Kind::General,thing_feel("BP_MapGimmick_FieldItem_C_1",1,1),.35f,.05f,true,true,110);break;
    case 10:cue(Kind::General,thing_feel("BP_MapGimmick_SavePoint_C_1",1,1),.35f,.05f,true,true,110);break;
    case 11:cue(Kind::General,thing_feel("BP_MapGimmick_Object_Ladderwood_C_1",1,1),.35f,.05f,true,true,110);break;
    case 12:cue(Kind::General,thing_feel("BP_MapGimmick_Object_Door_C_1",1,1),.35f,.05f,true,true,110);break;
    case 13:cue(Kind::General,thing_feel("BP_MapGimmick_BlockingBase_Child_MagicPot_C_1",1,1),.35f,.05f,true,true,110);break;
    case 14:cue(Kind::General,thing_feel("BP_MapGimmick_InteractEventTrigger_C_1",1,1),.35f,.05f,true,true,110);break;
    case 15:{pan(90,l,r);std::vector<HapticNote> b{note(0,65,.12,l,r,Shape::Knock)};add_grains(b,5,.01,.06,l*.7f,r*.7f,99u);
             cue(Kind::General,b,.45f,.09f,false,true);break;}
    case 16:cue(Kind::General,{note(0,320,.45,1,1,Shape::Air,90),note(.45,70,.14,1,1,Shape::Knock)},.7f,.12f,true,true,200,.7f);break;
    case 17:cue(Kind::General,{note(0,220,.06,1,1,Shape::Knock),note(.1,300,.07,1,1,Shape::Knock)},.4f,.06f,true,true,120);break;
    case 18:grind(true);break;
    case 19:grind(false);break;
    case 20:shard_collected();break;
    default:obtained();break;
    }
}
// Haptic Vision "rail" (idea 11): nothing while you walk toward the guide's next point; drift off it and
// the hand on the side you are drifting to gets gravel, once a step. Only while walking.
struct Rail { std::optional<Vec3> last; ULONGLONG at{}; unsigned seed{12345}; };
Rail& rail_state() {static Rail value;return value;}
void rail(std::optional<Vec3> feet,double scale,ULONGLONG now) {
    auto& st=state();auto& r=rail_state();
    if(!feet||scale<=0){r.last.reset();return;}
    if(r.last&&now-r.at<350)return;
    const auto prev=r.last;const auto prev_at=r.at;
    r.last=feet;r.at=now;
    if(!prev||st.mode==NavigationMode::Off||!st.cue)return;
    const double dx=feet->x-prev->x,dy=feet->y-prev->y;
    const double speed=std::sqrt(dx*dx+dy*dy)/scale/std::max(.05,(now-prev_at)/1000.);
    const double az=st.cue->azimuth_degrees;
    if(speed<.8||std::abs(az)<30.||std::abs(az)>=135.)return;
    const bool drift_left=az>0;  // the point is to the right, so you are going left of it
    const float level=static_cast<float>(std::clamp((std::abs(az)-30.)/60.,.35,1.));
    std::vector<HapticNote> grains;
    for(int i=0;i<7;++i) {
        r.seed=r.seed*1103515245u+12345u;const double u=(r.seed>>8&0xffff)/65535.;
        r.seed=r.seed*1103515245u+12345u;const double v=(r.seed>>8&0xffff)/65535.;
        const float g=level*static_cast<float>(.4+.6*v);
        grains.push_back(note(i*.022,80.+220.*u,.008+.017*v,drift_left?g:0.f,drift_left?0.f:g,Shape::Grain));
    }
    cue(Kind::Beacon,grains,.25f*level,.07f,drift_left,!drift_left);
}
void tick(std::optional<Vec3> feet={},double scale=100.) {
    auto& st=state();
    const auto now=GetTickCount64();
    rail(feet,scale,now);
    if(st.second_tap&&now>=st.second_tap) {
        st.second_tap=0;
        rumble(st.second_strength,.05f,st.second_left,st.second_right);
        st.second_left=st.second_right=true;st.second_strength=.3f;
    }
    if(st.mode==NavigationMode::Off||!st.cue)return;
    if(now<st.next)return;
    const double metres=std::isfinite(st.cue->remaining_metres)?std::max(0.,st.cue->remaining_metres):30.;
    st.next=now+route_beacon_interval_ms(metres);
    const double az=st.cue->azimuth_degrees;
    const float close=static_cast<float>(1.-std::min(1.,metres/30.));
    const float strength=.3f+.4f*close;
    bool left,right;side(az,left,right);
    float l,r;pan(az,l,r);
    const float level=.55f+.45f*close;
    // oni32 (Haptic Vision "circle"): far is low and soft, near is high and strong, 110 to 300 Hz.
    const double hz=110.+190.*close;
    if(std::abs(az)>=135.)cue(Kind::Beacon,{note(0,90,.16,level*.8f,level*.8f,Shape::Knock)},strength*.8f,.14f,true,true); // behind: a longer, lower thud in both hands
    else cue(Kind::Beacon,{note(0,hz,.07,l*level,r*level,Shape::Knock)},strength,std::abs(az)<20.?.06f:.07f,left,right);  // otherwise: toward the target
}
}
std::optional<int> saved_description_slot(UObject* manager,std::int64_t stamp) {
    const auto count=getter<int>(manager,L"GetSaveSlotNum");
    if(!count||*count<=0||*count>128||stamp<=0)return {};
    const auto* summary_date=field_descriptor(L"/Script/mucha.MuchaGameSaveDataSummary",L"DateTime");
    if(!summary_date||summary_date->size!=8||summary_date->offset!=8)return {};
    std::optional<int> match;
    for(int slot=0;slot<*count;++slot) {
        Call summary(manager,L"FindGameSaveDataSummary",72,64);
        if(!summary.initialize_struct_output(L"OutSummary",L"/Script/mucha.MuchaGameSaveDataSummary",8,56))
            return {};
        summary.put(0,slot);
        summary.invoke(manager);
        if(!summary.get<bool>(64)||!(summary.get<unsigned char>(8)&1)||summary.get<std::int64_t>(16)!=stamp)
            continue;
        if(match)return {};
        match=slot;
    }
    return match;
}
std::wstring get_text(UObject* o,const wchar_t* name=L"GetText") { Call c(o,name,16,0); if(!c) return {}; c.invoke(o); return c.get_text(0); }
std::optional<Vec3> controlled_agent_position(UObject* pawn) {
    auto* root=object(pawn,L"RootComponent");
    auto* movement=object(pawn,L"CharacterMovement");
    auto* updated=object(movement,L"UpdatedComponent");
    // Native Pawn dispatch uses CharacterMovement; field/walking flags do not
    // prove that its UpdatedComponent is attached during a transition.
    if(!root||!is(root,L"/Script/Engine.SceneComponent")||
       !movement||!is(movement,L"/Script/Engine.CharacterMovementComponent")||
       !updated||updated!=root||get_object(movement,L"GetOwner")!=pawn)return {};
    return getter<Vec3>(pawn,L"GetNavAgentLocation");
}
bool visible(UObject* widget) {
    if(!valid(widget)) return false;
    auto v=read<unsigned char>(widget,L"Visibility");
    if(!v || *v==1||*v==2) return false;
    const auto opacity=read<float>(widget,L"RenderOpacity");
    return !opacity || *opacity>.01f;
}
std::vector<UObject*> children(UObject* widget) {
    std::vector<UObject*> result;
    if(auto* tree=object(widget,L"WidgetTree")) if(auto* root=object(tree,L"RootWidget")) result.push_back(root);
    const auto slots=array<UObject*>(widget,L"Slots");
    const bool switcher=is(widget,L"/Script/UMG.WidgetSwitcher");
    const int selected=switcher?read<int>(widget,L"ActiveWidgetIndex",L"IntProperty").value_or(-1):-1;
    for(auto index:presented_children(static_cast<int>(slots.size()),switcher,selected)) {
        if(auto* content=object(slots[index],L"Content")) result.push_back(content);
    }
    // CommonUI keeps its current entry outside UPanelWidget::Slots. Inspect
    // that entry, rather than cached inactive widgets in its pool.
    if(is(widget,L"/Script/CommonUI.CommonActivatableWidgetContainerBase")) {
        if(auto* active=get_object(widget,L"GetActiveWidget");
           active&&std::find(result.begin(),result.end(),active)==result.end()) result.push_back(active);
    }
    // Virtualized list rows are Slate-generated widgets, outside WidgetTree/Slots.
    // Query the list's native displayed entries so its focused row's popup is in scope.
    if(is(widget,L"/Script/UMG.ListViewBase")) {
        Call entries(widget,L"GetDisplayedEntryWidgets",16,0);
        if(entries) {
            entries.invoke(widget);auto live=entries.get<Array<UObject*>>(0);
            if(live.num>=0&&live.num<=4096&&live.max>=live.num&&(!live.num||live.data)) for(int i=0;i<live.num;++i) {
                if(valid(live.data[i])&&std::find(result.begin(),result.end(),live.data[i])==result.end()) result.push_back(live.data[i]);
            }
        }
    }
    return result;
}
void walk(UObject* root,const std::function<void(UObject*)>& action,int depth=0) {
    if(depth>32||!visible(root)) return;
    action(root); for(auto* child:children(root)) walk(child,action,depth+1);
}
std::string clean(std::wstring input) {
    std::wstring output; bool tag=false,space=false;
    for(auto c:input) {
        if(c==L'<') {tag=true;continue;} if(c==L'>'&&tag) {tag=false;continue;} if(tag) continue;
        if(iswspace(c)) {if(!output.empty()) space=true;continue;}
        if(space) {output+=L' ';space=false;} output+=c;
    }
    return utf8(output);
}
bool battle_result_layout(UObject* top) {
    return is(top,L"/Game/UI/Battle/Result/Widget/WBP_Btl_ResultLayout.WBP_Btl_ResultLayout_C");
}
bool timer_layout(UObject* widget) {
    return is(widget,L"/Game/UI/System/Timer/Widget/WBP_TimerLayout.WBP_TimerLayout_C");
}
constexpr auto shop_layout=L"/Game/UI/Shop/widget/WBP_SHOP_Layout.WBP_SHOP_Layout_C";
constexpr auto option_list=L"/Game/UI/Option/Widget/WBP_OptionList.WBP_OptionList_C";
constexpr auto shop_item_row=L"/Game/UI/Shop/Entry/WBP_SHOP_ItemData.WBP_SHOP_ItemData_C";
constexpr auto shop_option_item_row=L"/Game/UI/Shop/Entry/WBP_OP_ItemData.WBP_OP_ItemData_C";
constexpr auto shop_trade_content=L"/Game/UI/Shop/widget/Dialog/custom/WBP_DialogCustomContet_ShopBuy.WBP_DialogCustomContet_ShopBuy_C";
constexpr auto money_class=L"/Game/UI/Common/Player/Money/Widget/WBP_Money.WBP_Money_C";
UObject* blueprint_object(UObject* widget,const wchar_t* owner,const wchar_t* name);

bool gil_reward_amount(UObject* amount) {
    if(amount->GetNamePrivate().ToString()!=L"Text_Value")return false;
    auto* money_tree=amount->GetOuterPrivate();
    if(!is(money_tree,L"/Script/UMG.WidgetTree"))return false;
    auto* money=money_tree->GetOuterPrivate();
    if(!valid(money)||money->GetNamePrivate().ToString()!=L"WBP_Money")return false;
    auto* reward_tree=money->GetOuterPrivate();
    if(!is(reward_tree,L"/Script/UMG.WidgetTree"))return false;
    auto* reward=reward_tree->GetOuterPrivate();
    return valid(reward)&&reward->GetNamePrivate().ToString()==L"WBP_DialogCustomContent_Money";
}

UObject* shop_quantity_widget(UObject* trade) {
    auto* counter=blueprint_object(trade,shop_trade_content,L"WBP_Counter");
    if(!is(counter,L"/Script/mucha.CPP_WBP_Counter"))return nullptr;
    UObject* result=nullptr;
    walk(counter,[&](auto* widget) {
        if(is(widget,L"/Script/UMG.TextBlock")&&widget->GetNamePrivate().ToString()==L"CountText")
            result=widget;
    });
    return result;
}

std::vector<std::string> widget_lines(UObject* root,bool omit_menus,bool omit_dialogue,bool omit_timer,UObject* skip=nullptr) {
    const bool results=battle_result_layout(root);
    const bool dialog=is(root,L"/Script/mucha.CPP_WBP_DialogLayout");
    std::vector<std::string> pieces,wallet;
    std::set<UObject*> visited,combined;
    std::map<UObject*,std::string_view> labelled_amounts;
    std::set<UObject*> stat_titles;
    const auto label_amount=[&](UObject* widget,std::string_view format) {
        if(widget)labelled_amounts.emplace(widget,format);
    };
    const auto label_gil=[&](UObject* money) {
        if(is(money,money_class))label_amount(object(money,L"Text_Value"),"{0} gil");
    };
    std::function<void(UObject*,int,UObject*)> collect=[&](UObject* child,int depth,UObject* wallet_value) {
        if(child==skip||depth>(results?64:32)||!visible(child)||(omit_timer&&timer_layout(child))||
           (omit_menus&&is(child,L"/Script/EnhancedUI.CPP_WBP_MenuBase"))||
           (omit_dialogue&&(is(child,L"/Script/mucha.CPP_WBP_Talk")||is(child,L"/Script/mucha.CPP_WBP_TextWindow")))) return;
        if(results&&(visited.size()>=4096||!visited.insert(child).second))return;
        const auto type=path(child->GetClassPrivate());
        if(results&&type==money_class)
            wallet_value=object(child,L"Text_Value");
        if(type==shop_item_row) {
            label_gil(object(child,L"WBP_Money"));
            label_amount(object(child,L"InventryNum_1"),"Owned {0}");
        } else if(type==shop_option_item_row) {
            label_amount(object(child,L"PriceText"),"Price {0}");
            label_amount(object(child,L"InventryNum"),"Owned {0}");
        } else if(type==shop_trade_content) {
            label_gil(blueprint_object(child,shop_trade_content,L"WBP_Money_Price"));
            label_gil(blueprint_object(child,shop_trade_content,L"WBP_Money_TotalValue"));
            if(auto* quantity=shop_quantity_widget(child)) {
                // The focused confirmation choice supplies its quantity during
                // the opening announcement. Screen review still reads it here.
                if(omit_menus)combined.insert(quantity);
                else label_amount(quantity,"Quantity {0}");
            }
        }
        if(type==L"/Game/UI/Common/Info/Unit/SystemStatus/Detail/WBP_UnitParam_DetailEntry.WBP_UnitParam_DetailEntry_C") {
            if(auto* title=object(object(child,L"WBP_DetailStateEntry"),L"CommonTextBlock_Title"))
                stat_titles.insert(title);
        }
        if(results&&is(child,L"/Game/UI/Battle/Result/Widget/Parts/WBP_Btl_Result_Text.WBP_Btl_Result_Text_C")) {
            UObject* label_widget=nullptr;
            UObject* number_widget=nullptr;
            walk(child,[&](auto* widget) {
                const auto name=widget->GetNamePrivate().ToString();
                if(name==L"CommonTextBlock_288")label_widget=widget;
                else if(name==L"Text_Value")number_widget=widget;
            });
            if(label_widget&&number_widget) {
                auto label=clean(text(label_widget,L"Text"));
                auto number=clean(text(number_widget,L"Text"));
                if(!label.empty()&&!number.empty()) {
                    pieces.push_back(std::move(label)+" "+number);
                    combined.insert(label_widget);combined.insert(number_widget);
                }
            }
        }
        const bool gradual=is(child,L"/Script/mucha.CPP_GradualTextBlock");
        auto value=presented_text({clean(text(child,L"Text")),true,gradual,!gradual||get_bool(child,L"IsTextFinished")});
        if(value&&!combined.contains(child)) {
            const auto amount=labelled_amounts.find(child);
            const auto format=amount!=labelled_amounts.end()?amount->second:
                dialog&&gil_reward_amount(child)?std::string_view{"{0} gil"}:std::string_view{};
            if(!format.empty()) {
                if(const auto shown=displayed_number(*value);shown&&*shown>=0)
                    pieces.push_back(trf(format,{*value}));
            } else {
                if(stat_titles.contains(child))*value=equipment_stat_label(*value);
                if(child==wallet_value)wallet.push_back(trf("Gil on hand {0}",{*value}));
                else if(results||std::find(pieces.begin(),pieces.end(),*value)==pieces.end())
                    pieces.push_back(std::move(*value));
            }
        }
        for(auto* next:children(child)) collect(next,depth+1,wallet_value);
    };
    collect(root,0,nullptr);
    pieces.insert(pieces.end(),std::make_move_iterator(wallet.begin()),std::make_move_iterator(wallet.end()));
    return pieces;
}
std::string widget_text(UObject* root,bool omit_menus=false,bool omit_dialogue=false,bool omit_timer=false,UObject* skip=nullptr) {
    std::string result;
    for(const auto& s:widget_lines(root,omit_menus,omit_dialogue,omit_timer,skip)) {
        if(result.size()+s.size()>8192) break;
        if(!result.empty()) {const char c=result.back();result+=(c=='.'||c=='?'||c=='!'?" ":". ");}
        result+=s;
    }
    return result;
}
std::string displayed_timer() {
    UObject* viewport=nullptr;
    for(auto* subsystem:find(L"CPP_EU_GameLayoutSubsystem")) {
        auto* root=object(subsystem,L"PrimaryGameLayout");
        if(!visible(root)||!get_bool(root,L"IsInViewport"))continue;
        if(viewport&&viewport!=root)return {};
        viewport=root;
    }
    std::set<std::string> labels;
    walk(viewport,[&](UObject* widget) {
        if(!timer_layout(widget))return;
        auto value=widget_text(widget);
        const auto colon=value.find(':');
        if(colon>=1&&colon<=3&&value.size()==colon+3&&value[colon+1]>='0'&&value[colon+1]<='5'&&
           std::all_of(value.begin(),value.begin()+colon,[](char c){return c>='0'&&c<='9';})&&
           value.back()>='0'&&value.back()<='9')labels.insert(std::move(value));
    });
    return labels.size()==1?trf("Time remaining. {0}",{*labels.begin()}):std::string{};
}
UObject* top_widget() {
    for(auto* subsystem:find(L"CPP_EU_GameLayoutSubsystem")) {
        auto* layout=object(subsystem,L"PrimaryGameLayout");
        if(!get_bool(layout,L"IsInViewport")) continue;
        auto* layer=object(layout,L"CurrentInputTargetLayer");
        if(!layer) layer=get_object(layout,L"GetTopLayer");
        if(auto* active=get_object(layer,L"GetActiveWidget")) return active;
        return layout;
    }
    // Startup system dialogs can be added straight to the viewport before the
    // EnhancedUI layout exists. Native viewport membership excludes asset templates.
    UObject* result=nullptr;int highest=-2147483647;
    for(auto* widget:find(L"UserWidget")) {
        if(!visible(widget)||!get_bool(widget,L"IsInViewport")) continue;
        const auto order=getter<int>(widget,L"GetZOrderInViewport").value_or(0);
        if(!result||order>=highest) {result=widget;highest=order;}
    }
    return result;
}
bool executable(void* pointer) {
    MEMORY_BASIC_INFORMATION memory{};
    if(!VirtualQuery(pointer,&memory,sizeof(memory))) return false;
    return memory.AllocationBase==GetModuleHandleW(nullptr) && (memory.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
// The three indices are verified in Ghidra from this exact executable's interface thunks.
template<class R,class... Args> std::optional<R> interface_call(UObject* o,int offset,int slot,Args... args) {
    if(!is(o,L"/Script/EnhancedUI.CPP_WBP_MenuBase")) return {};
    // Validate the native base layout before touching its interface subobject.
    if(!property(o,L"FirstFocusItemIndex",L"IntProperty",4) || !property(o,L"SelectedItemList",L"ArrayProperty",16)) return {};
    auto* address=reinterpret_cast<char*>(o)+offset;
    auto** table=*reinterpret_cast<void***>(address);
    if(!table || !executable(table[slot])) return {};
    return reinterpret_cast<R(*)(void*,Args...)>(table[slot])(address,args...);
}
struct Selection { UObject* entry{}; int index{-1},count{}; };
Selection selection(UObject* menu,UObject* list=nullptr) {
    // Native CPP_BI_MenuBase is at +1048, input state interface at +1072.
    stage="menu CanReceiveInput "+utf8(path(menu));
    if(!interface_call<bool>(menu,1072,2).value_or(false)) return {};
    stage="menu focused widget "+utf8(path(menu));
    auto entry=interface_call<UObject*,unsigned char>(menu,1048,7,0);
    if(!entry||!valid(*entry)||!visible(*entry)) return {};
    stage="menu focused index "+utf8(path(menu));
    auto index=interface_call<int,unsigned char>(menu,1048,6,0);
    if(!index||*index<0) return {};
    stage="menu count "+utf8(path(menu));
    // The shop's option wrapper reports the number of recycled row widgets.
    // Its focus index is absolute, so it must be checked against the underlying list.
    auto count=list?getter<int>(list,L"GetNumItems"):interface_call<int>(menu,1048,2);
    if(!entry||!valid(*entry)||!index||!count||*index<0||*index>=*count) return {};
    return {*entry,*index,*count};
}
std::vector<UObject*> menu_items(UObject* menu) {
    if(!is(menu,L"/Script/EnhancedUI.CPP_WBP_MenuBase")||!property(menu,L"FirstFocusItemIndex",L"IntProperty",4)) return {};
    auto* address=reinterpret_cast<char*>(menu)+1048;
    auto** table=*reinterpret_cast<void***>(address);
    if(!table||!executable(table[3])) return {};
    // Exact-build Ghidra execGetItemList calls interface slot 3 with a caller-owned TArray return buffer.
    Array<UObject*> list{};
    reinterpret_cast<void*(*)(void*,void*)>(table[3])(address,&list);
    std::vector<UObject*> result;
    if(list.num>=0&&list.num<=4096&&list.max>=list.num&&(!list.num||list.data)) {
        if(list.num) result.assign(list.data,list.data+list.num);
    }
    if(list.data) FMemory::Free(list.data);
    return result;
}
bool list_widget_matches_selection(UObject* menu,const Selection& selected) {
    auto* list=object(menu,L"ListView");
    if(!is(list,L"/Script/UMG.ListView")) return false;
    Call item(list,L"GetItemAt",16,8);
    if(!item) return false;
    item.put(0,selected.index);
    item.invoke(list);
    auto* expected=item.get<UObject*>(8);
    if(!valid(expected)) return false;

    // ListView can report the new index while the selected Slate entry still
    // displays its previous object. Resolve the binding of that rendered entry.
    auto* library=UObjectGlobals::StaticFindObject(L"/Script/UMG.Default__UserObjectListEntryLibrary");
    if(!is(library,L"/Script/UMG.UserObjectListEntryLibrary")||
       !(static_cast<std::uint32_t>(library->GetObjectFlags())&0x10u)) return false;
    auto* fn=library->GetFunctionByNameInChain(L"GetListItemObject");
    if(!fn||path(fn)!=L"/Script/UMG.UserObjectListEntryLibrary:GetListItemObject"||
       !fn->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x400))||fn->GetParmsSize()!=24||
       fn->GetPropertiesSize()!=24||fn->GetReturnValueOffset()!=16) return false;
    auto* arg=fn->FindProperty(FName(L"UserObjectListEntry",FNAME_Find));
    auto* result=fn->GetReturnProperty();
    if(!arg||!arg->HasAnyPropertyFlags(0x80)||arg->GetOffset_Internal()!=0||arg->GetSize()!=16||
       !arg->field_class()||arg->field_class()->GetName()!=L"InterfaceProperty"||
       !result||result->GetOffset_Internal()!=16||result->GetSize()!=8||
       !result->field_class()||result->field_class()->GetName()!=L"ObjectProperty") return false;
    // The shipped getter uses the UObject from FScriptInterface. Some rows
    // implement this interface in Blueprint and have no native interface pointer.
    struct Parameters { UObject* entry; void* interface_address; UObject* item; };
    static_assert(sizeof(Parameters)==24 && offsetof(Parameters,item)==16);
    Parameters params{selected.entry,nullptr,nullptr};
    stage="resolve focused ListView entry binding";
    library->ProcessEvent(fn,&params);
    return params.item==expected;
}
bool menu_widget_matches_selection(UObject* menu,const Selection& selected) {
    if(is(menu,L"/Script/mucha.CPP_WBP_ListViewMenuBase"))
        return list_widget_matches_selection(menu,selected);
    if(is(menu,L"/Script/EnhancedUI.CPP_EU_WBP_DirectionGridMenu")||
       is(menu,L"/Script/EnhancedUI.CPP_EU_WBP_PanelMenu")) {
        const auto items=menu_items(menu);
        if(items.size()==static_cast<std::size_t>(selected.count))
            return items[selected.index]==selected.entry;
    }
    return true;
}
std::optional<MenuSnapshot> option_snapshot(UObject* entry,const Selection& selection,UObject* menu,const std::set<UObject*>& active) {
    if(!is(entry,L"/Script/mucha.CPP_OP_WBP_BaseMenu_EntryBase")) return {};
    OptionObservation option;
    const wchar_t* info=L"EntryInfo";
    for(const auto* candidate:{L"In Info",L"m_EntryInfo",L"EntryInfo",L"Entry"}) {
        auto label=clean(struct_text(entry,candidate,L"DisplayText"));
        if(!label.empty()) {option.label=std::move(label);info=candidate;break;}
    }
    if(option.label.empty()) return MenuSnapshot{utf8(path(menu)),tr("Option text unavailable"),"",selection.index,selection.count,true,true,false};
    if(is(menu,L"/Script/mucha.CPP_OP_List")) {
        const auto data=array<UObject*>(menu,L"NavigateObjects");
        option.binding_matches=false;
        if(selection.index>=0&&selection.index<static_cast<int>(data.size())) {
            auto* actual_tag=struct_field(entry,info,L"EntryTag",L"StructProperty",8);
            auto* expected_tag=struct_field(data[selection.index],L"Items",L"EntryTag",L"StructProperty",8);
            const auto expected_label=clean(struct_text(data[selection.index],L"Items",L"DisplayText"));
            option.binding_matches=actual_tag&&expected_tag&&std::memcmp(actual_tag,expected_tag,8)==0&&expected_label==option.label;
        }
        if(!option.binding_matches) return option_menu(option,utf8(path(menu)),selection.index,selection.count);
    }
    option.enabled=get_bool(entry,L"GetIsEnabled",true);
    auto* info_enabled=struct_field(entry,info,L"Enabled",L"BoolProperty",1);
    if(info_enabled) option.enabled=option.enabled&&*static_cast<bool*>(info_enabled);
    if(is(entry,L"/Script/mucha.CPP_OP_RadioButton")) {
        auto* group=object(entry,L"WBP_OP_RaduiButtonList");
        option.selected=getter<int>(group,L"GetSelectIndex").value_or(-1);
        auto* buttons=object(group,L"WBP_DirectionLayoutMenu");
        for(auto* button:menu_items(buttons)) option.alternatives.push_back(widget_text(button));
    } else if(is(entry,L"/Script/mucha.CPP_CommonMenu_ComboBox")) {
        option.selected=getter<int>(entry,L"GetSelectItem").value_or(-1);
        for(const auto& value:text_array(entry,L"m_ComboBoxItemList")) option.alternatives.push_back(clean(value));
        auto* popup=object(entry,L"WBP_OP_ComboboxList");
        option.popup_open=popup&&active.contains(popup);
        auto* discrete=object(entry,L"Text_DiscreteEntry");
        if(discrete&&active.contains(discrete)) option.presented_value=clean(text(discrete,L"Text"));
        const auto override=clean(string_value(entry,L"m_OverrideSelectText"));
        if(!override.empty()) walk(entry,[&](auto* w){if(clean(text(w,L"Text"))==override) option.presented_value=override;});
        if(option.alternatives.empty()) {
            Call names(entry,L"GetComboBoxItemList",16,0);
            if(names) {
                names.invoke(entry);auto values=names.get<Array<std::byte>>(0);
                if(values.num>=0&&values.num<=4096&&values.max>=values.num&&(!values.num||values.data)) for(int i=0;i<values.num;++i) option.alternatives.push_back(clean(reinterpret_cast<FText*>(values.data+i*16)->ToString()));
            }
        }
    } else if(is(entry,L"/Script/mucha.CPP_WBP_OP_Slider")) {
        option.presented_value=clean(text(object(entry,L"Slider_ValueText"),L"Text"));
    } else if(descriptor(entry,L"currentScroll")&&descriptor(entry,L"Display Text")) {
        option.selected=read<int>(entry,L"currentScroll",L"IntProperty").value_or(-1);
        for(const auto& value:text_array(entry,L"Display Text")) option.alternatives.push_back(clean(value));
    } else if(auto* check=object(entry,L"CheckBox_49")) {
        auto state=getter<unsigned char>(check,L"GetCheckedState");
        if(state&&*state<=2) option.presented_value=tr(*state==0?"Not checked":(*state==1?"Checked":"Mixed"));
    } else {
        option.selection_expected=false;
    }
    auto snapshot=option_menu(option,utf8(path(menu)),selection.index,selection.count);
    stage="option "+option.label+" selected="+std::to_string(option.selected)+" choices="+std::to_string(option.alternatives.size());
    static std::unordered_map<std::string,std::string> diagnostics;
    const auto identity=utf8(path(entry));
    const auto details=stage+" value="+snapshot.value+" popup="+std::to_string(option.popup_open)+" enabled="+std::to_string(option.enabled)+" combo_enabled="+std::to_string(boolean(entry,L"m_EnableComboBox",true));
    if(diagnostics[identity]!=details) {if(diagnostics.size()>128) diagnostics.clear();diagnostics[identity]=details;log("OPTION "+details);}
    return snapshot;
}
bool battle_layout(UObject* top) {
    return is(top,L"/Game/UI/Battle/Widget/WBP_BattleLayout.WBP_BattleLayout_C");
}
bool presented_within(UObject* widget,UObject* root) {
    if(!widget)return false;
    bool found=false;
    walk(root,[&](auto* child){found|=child==widget;});
    return found;
}
template<class T> std::optional<T> blueprint_member(UObject* widget,const wchar_t* owner,
    const wchar_t* name,const wchar_t* kind) {
    if(!valid(widget)||!is(widget,owner))return {};
    auto* prop=widget->GetPropertyByNameInChain(name);
    const auto offset=prop?prop->GetOffset_Internal():-1;
    if(!prop||!prop->field_class()||prop->field_class()->GetName()!=kind||
       prop->GetSize()!=sizeof(T)||offset<0||offset>widget->GetClassPrivate()->GetPropertiesSize()-static_cast<int>(sizeof(T)))return {};
    T result{};
    std::memcpy(&result,reinterpret_cast<const std::byte*>(widget)+offset,sizeof result);
    return result;
}
UObject* blueprint_object(UObject* widget,const wchar_t* owner,const wchar_t* name) {
    const auto member=blueprint_member<UObject*>(widget,owner,name,L"ObjectProperty");
    return member&&valid(*member)?*member:nullptr;
}
void append_menu_text(std::string& result,const std::string& next) {
    if(next.empty())return;
    if(!result.empty()) {
        const char last=result.back();
        result+=last=='.'||last=='?'||last=='!'||result.ends_with("。")||
            result.ends_with("？")||result.ends_with("！")?" ":". ";
    }
    result+=next;
}
constexpr auto main_menu_class=L"/Game/UI/MainMenu/Widget/WBP_MainMenuLayout.WBP_MainMenuLayout_C";
constexpr auto main_menu_root_class=L"/Game/UI/MainMenu/Root/Widget/WBP_MainMenuRootLayout.WBP_MainMenuRootLayout_C";
constexpr auto party_selector_class=L"/Game/UI/MainMenu/Party/Widget/WBP_PartySelecter.WBP_PartySelecter_C";
constexpr auto journal_class=L"/Game/UI/MainMenu/Journal/Widget/WBP_JournalLayout.WBP_JournalLayout_C";
constexpr auto journal_row=L"/Game/UI/MainMenu/Journal/Widget/WBP_JournalEntry.WBP_JournalEntry_C";
constexpr auto journal_info=L"/Game/UI/MainMenu/Journal/Widget/WBP_Journal_QuestInfo.WBP_Journal_QuestInfo_C";
constexpr auto scroll_class=L"/Game/UI/Common/Scroll/Widget/WBP_CommonScrollBox.WBP_CommonScrollBox_C";
using PaintGeometry=std::array<std::byte,56>;
struct PaintPoint {double x{},y{};};
struct TextClip {double top{},bottom{};};
bool copy_layout_memory(const void* source,void* destination,std::size_t size) {
    SIZE_T copied{};
    return source&&ReadProcessMemory(GetCurrentProcess(),source,destination,size,&copied)&&copied==size;
}
template<class T> std::optional<T> layout_field(const void* base,std::size_t offset) {
    if(!base)return {};
    T value{};
    if(!copy_layout_memory(reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(base)+offset),&value,sizeof value))return {};
    return value;
}
template<class T> std::vector<T> layout_array(const void* base,std::size_t offset,int limit) {
    const auto values=layout_field<Array<T>>(base,offset);
    if(!values||values->num<=0||values->num>limit||values->max<values->num||values->max>limit*4)return {};
    std::vector<T> copy(values->num);
    if(!copy_layout_memory(values->data,copy.data(),copy.size()*sizeof(T)))return {};
    return copy;
}
std::optional<TextClip> journal_clip(UObject* summary,UObject* scroll) {
    auto* slate=UObjectGlobals::StaticFindObject(L"/Script/UMG.Default__SlateBlueprintLibrary");
    auto geometry=getter<PaintGeometry>(summary,L"GetPaintSpaceGeometry");
    auto viewport=getter<PaintGeometry>(scroll,L"GetPaintSpaceGeometry");
    if(!slate||!geometry||!viewport)return {};
    Call size(slate,L"GetLocalSize",72,56,0,true);
    Call to_absolute(slate,L"LocalToAbsolute",88,72,0,true);
    Call to_text(slate,L"AbsoluteToLocal",88,72,0,true);
    if(!size||!to_absolute||!to_text)return {};
    size.put(0,*viewport);
    size.invoke(slate);
    const auto extent=size.get<PaintPoint>(56);
    if(!std::isfinite(extent.x)||!std::isfinite(extent.y)||extent.x<=1||extent.y<=1)return {};
    to_absolute.put(0,*viewport);
    to_text.put(0,*geometry);
    const auto point=[&](double y) {
        to_absolute.put(56,PaintPoint{0,y});
        to_absolute.invoke(slate);
        to_text.put(56,to_absolute.get<PaintPoint>(72));
        to_text.invoke(slate);
        return to_text.get<PaintPoint>(72);
    };
    const auto top=point(0),bottom=point(extent.y);
    if(!std::isfinite(top.y)||!std::isfinite(bottom.y)||bottom.y-top.y<=1||
       !std::isfinite(top.x)||!std::isfinite(bottom.x)||std::abs(bottom.x-top.x)>1)return {};
    return TextClip{top.y,bottom.y};
}
struct SlateTextLine {
    std::byte blocks_and_highlights[0x30];
    double x,y,width,height;
    float text_height,justification_width;
    int begin,end;
    unsigned char direction;
    int model;
};
struct SlateTextModel {
    const void* string;
    std::byte layout_data[0x68];
};
static_assert(sizeof(SlateTextLine)==0x68&&offsetof(SlateTextLine,model)==0x64);
static_assert(sizeof(SlateTextModel)==0x70&&sizeof(wchar_t)==2);

std::string journal_visible_passage(UObject* summary,UObject* scroll) {
    // RefreshTextLayout follows MyRichTextBlock and its TextLayoutCache.
    // FSlateTextLayout provides the model and wrapped line arrays.
    if(!property(summary,L"Text",L"TextProperty",16)||summary->GetClassPrivate()->GetPropertiesSize()<0x7b0)return {};
    const auto rich_vtable=unreal::native_game_address(&unreal::NativeGameBuild::rich_text_vtable);
    const auto rich=layout_field<const void*>(summary,0x7a0).value_or(nullptr);
    if(!rich_vtable||layout_field<std::uintptr_t>(rich,0)!=rich_vtable)return {};
    const auto cache=layout_field<const void*>(rich,0x208).value_or(nullptr);
    const auto layout=layout_field<const void*>(cache,0).value_or(nullptr);
    if(layout_field<std::uintptr_t>(layout,0)!=unreal::native_game_address(&unreal::NativeGameBuild::text_layout_vtable)||
       (layout_field<unsigned char>(layout,0x90).value_or(1)&1))return {};
    const auto layout_scale=layout_field<float>(layout,0x94).value_or(0);
    const auto render_scale=layout_field<float>(rich,0x600).value_or(0);
    if(!std::isfinite(layout_scale)||layout_scale<=0||!std::isfinite(render_scale)||render_scale<=0)return {};
    const auto clip=journal_clip(summary,scroll);
    if(!clip)return {};
    const auto models=layout_array<SlateTextModel>(layout,0x20,512);
    const auto lines=layout_array<SlateTextLine>(layout,0x30,2048);
    if(models.empty()||lines.empty())return {};

    // Verify Slate has painted the currently bound text. The UMG property
    // can already hold a different quest while Slate still has the old lines.
    std::wstring document;
    std::vector<std::wstring> strings;
    for(const auto& model:models) {
        auto chars=layout_array<wchar_t>(model.string,0,32768);
        if(!chars.empty()&&chars.back()==L'\0')chars.pop_back();
        if(document.size()+chars.size()>32768)return {};
        strings.emplace_back(chars.begin(),chars.end());
        if(!document.empty())document+=L'\n';
        document+=strings.back();
    }
    if(document.empty()||clean(document)!=clean(text(summary,L"Text")))return {};

    std::wstring page;
    int previous=-1,previous_model=-1,previous_end=0;
    const double to_local=static_cast<double>(render_scale)/layout_scale;
    for(std::size_t i=0;i<lines.size();++i) {
        const auto& line=lines[i];
        if(line.model<0||static_cast<std::size_t>(line.model)>=strings.size())return {};
        const auto& source=strings[line.model];
        if(line.begin<0||line.end<line.begin||static_cast<std::size_t>(line.end)>source.size()||
           !std::isfinite(line.y)||!std::isfinite(line.text_height)||line.text_height<0)return {};
        const double baseline=(line.y+line.text_height*.5)*to_local;
        if(baseline<clip->top||baseline>=clip->bottom||line.begin==line.end)continue;
        int begin=line.begin;
        if(previous+1==static_cast<int>(i)&&previous_model==line.model&&previous_end<=begin)
            begin=previous_end;
        else if(!page.empty())page+=L'\n';
        page.append(source,begin,line.end-begin);
        previous=static_cast<int>(i);previous_model=line.model;previous_end=line.end;
    }
    return clean(std::move(page));
}
std::string journal_tab(UObject* journal,UObject* model) {
    constexpr auto tab_class=L"/Game/UI/MainMenu/Journal/Tab/WBP_JournalTabEntry.WBP_JournalTabEntry_C";
    const auto category=read<unsigned char>(model,L"DisplayQuestCategory",L"EnumProperty");
    if(!category)return {};
    std::string label;
    walk(blueprint_object(journal,journal_class,L"WBP_JournalTab"),[&](auto* widget){
        if(blueprint_member<unsigned char>(widget,tab_class,L"QuestCategory",L"EnumProperty")!=category)return;
        auto* name=blueprint_object(widget,tab_class,L"Text_Category");
        if(presented_within(name,widget))label=clean(text(name,L"Text"));
    });
    return label;
}
void journal_presentation(UObject* journal,UObject* model,UObject* row,const JournalScrollInput& input,MenuSnapshot& snapshot) {
    if(!is(row,journal_row))return;
    auto* row_model=blueprint_object(row,journal_row,L"VM_QuestData");
    const auto quest=read<int>(row_model,L"QuestId",L"IntProperty");
    if(!quest||*quest<=0||quest!=read<int>(model,L"FocusQuestId",L"IntProperty"))return;
    if(is(row_model,L"/Script/mucha.CPP_VM_QuestData")&&boolean(row_model,L"bIsPreferred",false))
        append_menu_text(snapshot.label,tr("Tracked"));
    auto* info=blueprint_object(journal,journal_class,L"WBP_Journal_QuestInfo");
    if(!presented_within(info,journal)||
       quest!=read<int>(blueprint_object(info,journal_info,L"VM_QuestData"),L"QuestId",L"IntProperty"))return;
    auto* summary=blueprint_object(info,journal_info,L"Text_Summary");
    if(auto detail=widget_text(info,false,false,false,summary);!detail.empty())snapshot.details=std::move(detail);
    auto* owner=blueprint_object(info,journal_info,L"WBP_CommonScrollBox");
    auto* scroll=blueprint_object(owner,scroll_class,L"CPP_MuchaScrollBox");
    if(!is(scroll,L"/Script/UMG.ScrollBox")||!presented_within(scroll,info)||
       !is(summary,L"/Script/UMG.RichTextBlock")||!presented_within(summary,scroll))return;
    const auto offset=getter<float>(scroll,L"GetScrollOffset");
    if(!offset||!std::isfinite(*offset))return;
    auto& page=*snapshot.journal;
    page.offset=*offset;
    if(journal==input.layout&&*quest==input.quest)page.scroll_input=input.at;
    page.text=journal_visible_passage(summary,scroll);
}
std::wstring main_menu_scene(UObject* top) {
    if(!is(top,main_menu_class))return {};
    auto* stack=blueprint_object(top,main_menu_class,L"CPP_EU_ActivatableWidgetStack_51");
    auto* active=get_object(stack,L"GetActiveWidget");
    constexpr auto item=L"/Game/UI/MainMenu/Inventory/Widget/WBP_ItemLayout.WBP_ItemLayout_C";
    constexpr auto heal=L"/Game/UI/MainMenu/Party/Heal/Widget/WBP_HealLayout.WBP_HealLayout_C";
    const auto page=[](UObject* widget)->const wchar_t* {
        if(is(widget,main_menu_root_class))return L"UI.MainMenu.Scene.Root";
        if(is(widget,item))return L"UI.MainMenu.Scene.Item";
        if(is(widget,heal))return L"UI.MainMenu.Scene.Heal";
        return nullptr;
    };
    if(presented_within(active,top)) {
        if(const auto* scene=page(active))return scene;
    } else {
        // CommonUI puts the visible page in the live tree even while the
        // stack's active widget is rebinding during a scene transition.
        const wchar_t* scene=nullptr;
        walk(top,[&](auto* widget) {if(!scene)scene=page(widget);});
        if(scene)return scene;
    }
    const auto scene=getter<FName>(top,L"GetCurrentScene");
    return scene?scene->ToString():std::wstring{};
}
std::string presented_text(UObject* widget,UObject* root) {
    return presented_within(widget,root)?clean(text(widget,L"Text")):std::string{};
}
std::string menu_gil(UObject* top,bool include_title=false) {
    constexpr auto header_class=L"/Game/UI/Common/Header/Menu/Widget/WBP_MenuHeader.WBP_MenuHeader_C";
    constexpr auto current_money_class=L"/Game/UI/Common/Player/Money/Widget/WBP_CurrentMoney.WBP_CurrentMoney_C";
    auto* header=blueprint_object(top,is(top,shop_layout)?shop_layout:main_menu_class,L"WBP_MenuHeader");
    auto* wallet=blueprint_object(header,header_class,L"WBP_CurrentMoney");
    auto* money=blueprint_object(wallet,current_money_class,L"WBP_Money_29");
    const auto gil=presented_text(blueprint_object(money,money_class,L"Text_Value"),top);
    auto result=include_title?widget_text(header,false,false,true,wallet):std::string{};
    if(!gil.empty())append_menu_text(result,trf("Gil on hand {0}",{gil}));
    return result;
}
std::string menu_unit_name(UObject* model) {
    if(!is(model,L"/Script/mucha.CPP_VM_UnitParam"))return {};
    auto* unit=object(model,L"UnitParam");
    return is(unit,L"/Script/mucha.CPP_UnitParameter")?clean(text(unit,L"UnitName")):std::string{};
}
std::string menu_vital(UObject* root,UObject* model,bool hp) {
    constexpr auto bar_class=L"/Game/UI/Common/UnitList/Widget/Entry/Parts/Gauge/WBP_UnitHPMPBar_Param.WBP_UnitHPMPBar_Param_C";
    constexpr auto card_bar_class=L"/Game/UI/Common/Unit/Status/WBP_FriendlyUnit_HPMPGauge.WBP_FriendlyUnit_HPMPGauge_C";
    constexpr auto gauge_class=L"/Game/UI/Common/Info/Unit/SystemStatus/WBP_SystemUnitStatus_PointGauge.WBP_SystemUnitStatus_PointGauge_C";
    constexpr auto value_class=L"/Game/UI/Common/Info/Unit/SystemStatus/WBP_StatusCurrentMax.WBP_StatusCurrentMax_C";
    std::string result;
    bool ambiguous=false;
    walk(root,[&](auto* widget) {
        const auto cls=is(widget,bar_class)?bar_class:is(widget,card_bar_class)?card_bar_class:nullptr;
        if(!cls||!model||blueprint_object(widget,cls,L"CPP_VM_UnitParam")!=model)return;
        auto* gauge=blueprint_object(widget,cls,hp?L"WBP_Gauge_HP":L"WBP_Gauge_MP");
        auto* values=blueprint_object(gauge,gauge_class,L"WBP_StatusCurrentMax");
        if(!presented_within(values,widget))return;
        const auto current=presented_text(blueprint_object(values,value_class,L"Text_CurValue"),values);
        if(current.empty())return;
        const auto maximum=presented_text(blueprint_object(values,value_class,L"Text_MaxValue"),values);
        auto speech=maximum.empty()?trf(hp?"HP {0}":"MP {0}",{current}):
            trf(hp?"HP {0} of {1}":"MP {0} of {1}",{current,maximum});
        if(!result.empty()&&result!=speech)ambiguous=true;
        result=std::move(speech);
    });
    return ambiguous?std::string{}:result;
}
std::string recovery_recipient(UObject* selector,UObject* row) {
    constexpr auto unit_row=L"/Game/UI/Common/UnitList/Widget/Entry/WBP_UnitDataEntry.WBP_UnitDataEntry_C";
    constexpr auto hpmp_row=L"/Game/UI/Common/UnitList/Widget/Entry/WBP_UnitHPMPBar.WBP_UnitHPMPBar_C";
    constexpr auto unit_icon=L"/Game/UI/Common/UnitList/Widget/Entry/Parts/Icon/WBP_UnitList_UnitIcon.WBP_UnitList_UnitIcon_C";
    std::optional<int> selected;
    if(selector) {
        if(!presented_within(row,selector))return {};
        if(blueprint_member<unsigned char>(selector,party_selector_class,L"bAllSelect",L"BoolProperty").value_or(0))
            return tr("All allies");
        selected=blueprint_member<int>(selector,party_selector_class,L"FocusUnitId",L"IntProperty");
    }
    std::string label;
    walk(row,[&](auto* widget){
        // Items and Recovery can also mount a recipient list directly in
        // the action popup. The selected HP/MP entry identifies its own unit.
        if(!selector&&!is(widget,hpmp_row))return;
        const auto id=blueprint_member<int>(widget,unit_row,L"m_UnitID",L"IntProperty");
        if(!id||*id<=0||(selected&&*selected>0&&id!=selected))return;
        auto* portrait=blueprint_object(widget,unit_row,L"WBP_UnitList_UnitIcon");
        auto* model=blueprint_object(widget,unit_row,L"CPP_VM_UnitParam");
        if(blueprint_member<int>(portrait,unit_icon,L"UnitId",L"IntProperty")!=id||
           read<int>(model,L"UnitId",L"IntProperty")!=id||!presented_within(portrait,widget))return;
        label=menu_unit_name(model);
        if(!label.empty())append_menu_text(label,menu_vital(row,model,true));
    });
    return label;
}
std::string main_menu_member_review(UObject* top,int& selected,unsigned commands) {
    constexpr auto card_class=L"/Game/UI/Unit/Info/WBP_UnitMainInfo.WBP_UnitMainInfo_C";
    constexpr auto status_class=L"/Game/UI/Common/Info/Unit/SystemStatus/WBP_UnitStatus_Point.WBP_UnitStatus_Point_C";
    struct Member {int id;UObject* card;UObject* model;std::string name;};
    std::vector<Member> members;
    walk(top,[&](auto* root) {
        auto* list=blueprint_object(root,main_menu_root_class,L"WBP_PartyList");
        if(!list)return;
        walk(list,[&](auto* card) {
            auto* model=blueprint_object(card,card_class,L"CPP_VM_UnitParam");
            const auto id=read<int>(model,L"UnitId",L"IntProperty");
            if(!id||*id<=0||std::any_of(members.begin(),members.end(),[&](const auto& m){return m.id==*id;}))return;
            auto name=menu_unit_name(model);
            if(!name.empty())members.push_back({*id,card,model,std::move(name)});
        });
    });
    if(members.empty())return tr("Party status is unavailable.");
    auto member=std::find_if(members.begin(),members.end(),[&](const auto& m){return m.id==selected;});
    if(member==members.end())member=members.begin();
    if((commands&NextCategory)&&++member==members.end())member=members.begin();
    if(commands&PreviousCategory) {
        if(member==members.begin())member=members.end();
        --member;
    }
    selected=member->id;
    auto speech=member->name;
    if(commands&MenuMemberReview) {
        auto* status=blueprint_object(member->card,card_class,L"WBP_UnitStatus_Point");
        auto* name=blueprint_object(status,status_class,L"WBP_UnitStatus_NameExp");
        if(presented_within(name,member->card)) {
            if(auto heading=widget_text(name);!heading.empty())speech=std::move(heading);
        }
        append_menu_text(speech,menu_vital(member->card,member->model,true));
        append_menu_text(speech,menu_vital(member->card,member->model,false));
        auto* vision=blueprint_object(member->card,card_class,L"WBP_MainMenuVisionStatus");
        if(presented_within(vision,member->card))append_menu_text(speech,widget_text(vision));
    } else if(commands&(BattleBuffs|BattleDebuffs)) {
        const bool hp=(commands&BattleBuffs)!=0;
        auto vital=menu_vital(member->card,member->model,hp);
        append_menu_text(speech,vital.empty()?tr(hp?"HP unavailable":"MP unavailable"):vital);
    }
    return speech;
}
std::string equipment_parameter_name(UObject* brush) {
    constexpr std::wstring_view prefix=L"UI.Common.Unit.Status.Icon.";
    const auto tag=read<FName>(brush,L"BrushTag",L"StructProperty");
    if(!tag)return {};
    const auto name=tag->ToString();
    if(!name.starts_with(prefix))return {};
    const auto suffix=std::wstring_view(name).substr(prefix.size());
    if(suffix==L"AP")return "AP";
    // DA_UI_UnitParamType maps the paint brush on each rendered row to
    // the game's localized stat name in ST_UI_Unit.
    constexpr std::wstring_view known[]={L"Attack",L"Defence",L"Intelligence",L"Mind",L"Agility",
        L"PhysicalAttack",L"PhysicalDefense",L"MagicalAttack",L"MagicalDefense",L"Divine"};
    if(std::find(std::begin(known),std::end(known),suffix)==std::end(known))return {};
    auto key=L"UI_UnitParameter"+std::wstring(suffix);
    auto* library=UObjectGlobals::StaticFindObject(L"/Script/Engine.Default__KismetTextLibrary");
    auto* fn=library?library->GetFunctionByNameInChain(L"TextFromStringTable"):nullptr;
    if(path(fn)!=L"/Script/Engine.KismetTextLibrary:TextFromStringTable")return {};
    const FName table(L"/Game/Datatable/Strings/UI/UI_Common/ST_UI_Unit.ST_UI_Unit",FNAME_Find);
    if(!table.ComparisonIndex)return {};
    const auto parameter=[&](const wchar_t* field,const wchar_t* kind,int offset,int size) {
        auto* p=fn->FindProperty(FName(field,FNAME_Find));
        return p&&p->field_class()&&p->field_class()->GetName()==kind&&
            p->HasAnyPropertyFlags(0x80)&&!p->HasAnyPropertyFlags(0x100)&&
            p->GetOffset_Internal()==offset&&p->GetSize()==size;
    };
    if(!parameter(L"TableId",L"NameProperty",0,8)||!parameter(L"Key",L"StrProperty",8,16))return {};
    Call lookup(library,L"TextFromStringTable",40,24,0,true);
    if(!lookup)return {};
    const auto length=static_cast<int>(key.size())+1;
    lookup.put(0,table);
    lookup.put(8,Array<wchar_t>{key.data(),length,length});
    lookup.invoke(library);
    const auto label=clean(lookup.get_text(24));
    return label.starts_with("MISSING STRING TABLE ENTRY")||label.starts_with("<MISSING")
        ?std::string{}:equipment_stat_label(label);
}
std::optional<std::string> selected_tooltip(UObject* instance,UObject* entry,std::string* item_stats=nullptr) {
    if(!instance)return {};
    constexpr auto layout_class=L"/Game/UI/Common/Info/Tooltip/Widget/WBP_TooltipLayout.WBP_TooltipLayout_C";
    constexpr auto tip_class=L"/Game/UI/Common/Info/Tooltip/Widget/WBP_Tooltip.WBP_Tooltip_C";
    constexpr auto action_entry=L"/Game/UI/Common/Action/Widget/WBP_ActionEntryBase.WBP_ActionEntryBase_C";
    auto* layer=active_layout_layer(instance,L"UI.Layer.Tooltip");
    auto* vm=blueprint_object(layer,layout_class,L"VM_Tooltip");
    if(!is(vm,L"/Script/mucha.CPP_VM_Tooltip"))return {};
    if(!boolean(vm,L"IsDisplayTooltip",true))return std::string{};
    if(!boolean(vm,L"bDisplay"))return {};
    auto* anchor=get_object(vm,L"GetTargetWidget");
    if(!presented_within(anchor,entry))return {};
    if(is(anchor,action_entry)) {
        const auto id=[](UObject* owner){return static_cast<const int*>(struct_field(owner,L"ActionKey",L"ID",L"IntProperty",4));};
        const auto category=[](UObject* owner){return static_cast<const unsigned char*>(struct_field(owner,L"ActionKey",L"Category",L"EnumProperty",1));};
        const auto* expected_id=id(anchor);
        const auto* actual_id=id(vm);
        const auto* expected_category=category(anchor);
        const auto* actual_category=category(vm);
        if(!expected_id||!actual_id||!expected_category||!actual_category||
           *expected_id!=*actual_id||*expected_category!=*actual_category)return {};
    }
    auto* tip=blueprint_object(layer,layout_class,L"WBP_Tooltip");
    if(!is(tip,tip_class)||!presented_within(tip,layer))return {};
    auto* slot=blueprint_object(tip,tip_class,L"CPP_CommonContentSlot_81");
    if(!presented_within(slot,tip))return {};

    constexpr auto gear_row=L"/Game/UI/Common/Info/Item/Equipment/WBP_EquipParamEntry.WBP_EquipParamEntry_C";
    std::string description,stats;
    walk(slot,[&](auto* widget){
        if(is(widget,gear_row)) {
            auto* icon=object(widget,L"WBP_UnitParamIcon");
            auto* brush=object(icon,L"CPP_WBP_GameplayTagBrush_89");
            auto* number=object(widget,L"CommonNumericTextBlock_53");
            if(!presented_within(brush,widget)||!presented_within(number,widget))return;
            const auto label=equipment_parameter_name(brush);
            const auto value=clean(get_text(number));
            if(!label.empty()&&!value.empty())append_menu_text(stats,label+" "+value);
        } else {
            auto* label=object(widget,L"Text_Description");
            if(presented_within(label,widget))append_menu_text(description,clean(text(label,L"Text")));
        }
    });
    if(item_stats&&!stats.empty()) {
        *item_stats=std::move(stats);
        return description;
    }
    append_menu_text(description,stats);
    return description.empty()?std::nullopt:std::optional<std::string>{std::move(description)};
}
std::string menu_guides(UObject* top,UObject* instance,bool quick_heal_only) {
    constexpr auto key_guide=L"/Game/UI/MainMenu/Common/Key/KeyGuide/WBP_KeyGuide.WBP_KeyGuide_C";
    auto* layer=instance?active_layout_layer(instance,L"UI.Layer.ActionGuide"):nullptr;
    UObject* owner=nullptr;
    if(visible(layer))for(auto* subsystem:find(L"CPP_ActionGuideSubsystem")) {
        if(subsystem->GetOuterPrivate()!=instance)continue;
        auto* weak=static_cast<const FWeakObjectPtr*>(property(subsystem,L"GuideOwner",L"WeakObjectProperty",8));
        auto* model=object(subsystem,L"ActionGuideVM");
        if(weak&&boolean(model,L"bDisplay"))owner=weak->Get();
        break;
    }
    std::vector<std::string> hints;
    const auto collect=[&](UObject* root){
        walk(root,[&](auto* widget){
            if(!is(widget,key_guide)||!get_bool(widget,L"GetIsEnabled"))return;
            if(quick_heal_only) {
                const auto* input=static_cast<UObject* const*>(struct_field(widget,L"GuideData",L"InputAction",L"ObjectProperty",8));
                if(!input||path(*input)!=L"/Game/Input/UI/PartyHeal/InputAction/IA_UI_PartyHeal_OmakaseCure.IA_UI_PartyHeal_OmakaseCure")return;
            }
            auto* text_widget=object(widget,L"Text_Name");
            if(!presented_within(text_widget,widget))return;
            auto label=clean(text(text_widget,L"Text"));
            if(label.empty())return;
            std::string bindings;
            walk(widget,[&](auto* glyph){
                if(!is(glyph,L"/Script/EnhancedUI.CPP_EU_WBP_CurrentDeviceKeyIcon")&&
                   !is(glyph,L"/Script/EnhancedUI.CPP_EU_WBP_KeyMappingIcon"))return;
                std::string chord;
                for(const auto& key:displayed_key_labels(glyph))
                    chord=chord.empty()?key:trf("{0} plus {1}",{chord,key});
                if(!chord.empty())bindings=bindings.empty()?chord:trf("{0} or {1}",{bindings,chord});
            });
            if(bindings.empty())return;
            label+=", "+bindings;
            if(std::find(hints.begin(),hints.end(),label)==hints.end())hints.push_back(std::move(label));
        });
    };
    collect(top);
    if(presented_within(owner,top))collect(layer);
    std::string result;
    for(const auto& hint:hints)append_menu_text(result,hint);
    return result;
}
void include_reward_dialog(UObject* menu,const std::set<UObject*>& active,MenuSnapshot& selection) {
    for(int depth=0;valid(menu)&&depth<24;++depth,menu=menu->GetOuterPrivate()) {
        if(!is(menu,L"/Script/mucha.CPP_WBP_DialogLayout"))continue;
        if(!active.contains(menu)||boolean(menu,L"IsOpeningProcess")||boolean(menu,L"IsClosingProcess"))return;
        bool reward_list=false;
        walk(menu,[&](auto* widget) {
            reward_list|=widget->GetClassPrivate()->GetNamePrivate().ToString()==L"WBP_DialogCustomContent_ItemList_C";
        });
        if(!reward_list)return;

        // A reward modal can live inside a talk scene whose introduction
        // has already played. Bind the visible reward to the modal's focus.
        auto reward=widget_text(menu,true,false,true);
        if(reward.empty()) {
            selection.ready=false;
            return;
        }
        append_menu_text(reward,selection.label);
        selection.id=utf8(path(menu));
        selection.label=std::move(reward);
        selection.includes_screen_introduction=true;
        return;
    }
}
std::optional<MenuSnapshot> menu_snapshot(UObject* top,UObject* instance,
    const JournalScrollInput& journal_input,std::wstring_view scene,bool read_screen_text=true) {
    // FindAllOf also sees Blueprint WidgetTree templates with no live Slate/list data.
    // Never invoke menu interfaces outside the current viewport's active widget tree.
    if(!top) return {};
    std::set<UObject*> active;bool dialogue_window=false;
    UObject* equipment_scene=nullptr;
    UObject* journal=nullptr;
    UObject* trade_quantity=nullptr;
    std::vector<UObject*> recipients;
    const bool main_menu=is(top,main_menu_class);
    const bool shop=is(top,shop_layout);
    const bool dialog=is(top,L"/Script/mucha.CPP_WBP_DialogLayout");
    const bool heals=scene==L"UI.MainMenu.Scene.Heal"||scene==L"UI.MainMenu.Scene.Item"||
        is(top,L"/Game/UI/MainMenu/Action/Widget/WBP_ActionLayoutBase.WBP_ActionLayoutBase_C")||
        is(top,L"/Game/UI/MainMenu/Party/Heal/Widget/WBP_HealLayout.WBP_HealLayout_C");
    walk(top,[&](auto* w){
        active.insert(w);
        if(is(w,L"/Script/mucha.CPP_WBP_TextWindow")&&visible(object(w,L"m_pTextBlock"))) dialogue_window=true;
        if((main_menu||w==top)&&
           is(w,L"/Game/UI/MainMenu/ActionEquip/WBP_ActionEquipmentLayout.WBP_ActionEquipmentLayout_C")) equipment_scene=w;
        if(main_menu||w==top) {
            if(is(w,journal_class))journal=w;
        }
        if((heals||main_menu)&&is(w,party_selector_class))recipients.push_back(w);
        if(dialog&&!trade_quantity&&is(w,shop_trade_content))trade_quantity=shop_quantity_widget(w);
    });
    auto* journal_model=blueprint_object(journal,journal_class,L"VM_Journal");
    const auto tab=journal_tab(journal,journal_model);
    const bool journal_scene=journal||scene==L"UI.MainMenu.Scene.Journal";
    const auto mark_journal=[journal_scene](MenuSnapshot m) {
        if(journal_scene)m.journal.emplace();
        return m;
    };
    const bool options_context=is(top,L"/Script/mucha.CPP_OP_Layout");
    UObject* target=top;
    for(int n=0;n<12&&target;++n) {
        auto* next=get_object(target,L"BP_GetInputTargetWidget");
        if(!next) next=object(target,L"PathMenu");
        if(!next) next=object(target,L"PathButton");
        if(!next||next==target) break; target=next;
    }
    auto menus=find(L"CPP_WBP_MenuBase");
    std::stable_sort(menus.begin(),menus.end(),[&](auto* a,auto* b){return a==target && b!=target;});
    for(auto* menu:menus) {
        if(!visible(menu) || (!active.contains(menu) && menu!=target)) continue;
        const bool shop_commands=shop&&is(menu,option_list);
        auto* view=shop_commands?blueprint_object(menu,option_list,L"WBP_ListViewBase"):nullptr;
        auto* list=view?object(view,L"ListView"):nullptr;
        if(shop_commands&&(!active.contains(view)||!active.contains(list)||!is(list,L"/Script/UMG.ListView")))continue;
        auto s=selection(menu,list); if(!s.entry || !visible(s.entry)) continue;
        const bool ready=!boolean(top,L"IsOpeningProcess")&&!boolean(top,L"IsClosingProcess");
        if(shop_commands?(!active.contains(s.entry)||!list_widget_matches_selection(view,s)):
                !menu_widget_matches_selection(menu,s))
            return mark_journal({utf8(path(menu)),"","",s.index,s.count,true,false,true});
        if(options_context) {
            UObject* setting=nullptr;
            walk(s.entry,[&](auto* widget){if(!setting&&is(widget,L"/Script/mucha.CPP_OP_WBP_BaseMenu_EntryBase")) setting=widget;});
            if(auto option=option_snapshot(setting,s,menu,active)) {
                option->ready=option->ready&&ready;
                return option;
            }
        }
        auto label=widget_text(s.entry);
        if(equipment_scene) {
            // The adapter borrows the reader's presentation rules for row text
            // and for the status window's generated stat rows.
            const EquipmentReader equipment_reader{
                [](UObject* root,UObject* skip){return widget_text(root,false,false,false,skip);},
                [](UObject* root,const std::function<void(UObject*)>& visit){walk(root,visit);}};
            if(auto equipment=equipment_row_snapshot(equipment_scene,menu,s.entry,s.index,s.count,label,equipment_reader)) {
                equipment->ready=equipment->ready&&ready;
                if(equipment->ready) {
                    auto& review=equipment->equipment_review;
                    if(const auto compare=equipment_comparison(equipment_scene,s.entry,equipment_reader,review)) {
                        append_menu_text(equipment->value,*compare);
                        std::string item_stats;
                        equipment->details=selected_tooltip(instance,s.entry,review?&item_stats:nullptr);
                        if(review&&!item_stats.empty()) {
                            review=review->empty()?std::move(item_stats):
                                trf("Gear. {0}. Character totals. {1}",{item_stats,*review});
                        }
                    } else {
                        equipment->ready=false;
                    }
                }
                return equipment;
            }
        }
        const auto selector=std::find_if(recipients.begin(),recipients.end(),[&](auto* row) {
            return presented_within(s.entry,row);
        });
        if(heals||main_menu) {
            if(auto recipient=recovery_recipient(selector==recipients.end()?nullptr:*selector,s.entry);!recipient.empty())
                label=std::move(recipient);
        }
        if(label.empty()) continue;
        auto snapshot=mark_journal({utf8(path(menu)),label,"",s.index,s.count,true,ready,get_bool(s.entry,L"GetIsEnabled",true)});
        if(shop_commands)walk(s.entry,[&](auto* w){
            if(is(w,shop_item_row)||is(w,shop_option_item_row))snapshot.shop_row=true;
        });
        if(ready)include_reward_dialog(menu,active,snapshot);
        if(trade_quantity&&active.contains(trade_quantity)) {
            const auto shown=clean(text(trade_quantity,L"Text"));
            const auto count=displayed_number(shown);
            snapshot.ready=ready&&count&&*count>0;
            if(snapshot.ready)snapshot.value=trf("Quantity {0}",{shown});
            snapshot.speak_value_only_on_change=true;
        }
        if(ready&&journal) {
            if(!tab.empty()&&is(s.entry,journal_row))snapshot.label=tab+". "+snapshot.label;
            journal_presentation(journal,journal_model,s.entry,journal_input,snapshot);
        } else if(ready)snapshot.details=selected_tooltip(instance,s.entry);
        return snapshot;
    }
    if(options_context) return MenuSnapshot{utf8(path(top)),"","",-1,0,true,false,true};
    if(journal_scene) {
        const auto quests=read<Array<std::byte>>(journal_model,L"DisplayQuestDataList",L"ArrayProperty");
        const bool empty=quests&&quests->num==0&&quests->max>=0&&!boolean(journal_model,L"bIsInitializing",true);
        return mark_journal({utf8(path(journal)),tab,"",-1,0,true,
            empty&&!tab.empty()&&!boolean(top,L"IsOpeningProcess")&&!boolean(top,L"IsClosingProcess"),true});
    }
    // Keep the background panel (especially the shop wallet) out of focus
    // speech while the next visible row is being bound.
    if(equipment_scene||shop||scene==L"UI.MainMenu.Scene.Root")return MenuSnapshot{utf8(path(top)),"","",-1,0,true,false,true};
    // Battle HUD, timeline, skill banner and target panel have separate roles.
    // Their combined tree text is not a menu selection.
    if(read_screen_text&&!battle_layout(top)&&!dialogue_window && visible(top) && !boolean(top,L"IsOpeningProcess") && !boolean(top,L"IsClosingProcess")) {
        auto screen=widget_text(top,false,false,true);
        auto snapshot=screen_text_menu({utf8(path(top)),std::move(screen),true,true,
            is(top,L"/Game/UI/Field/Widget/WBP_FieldLayout.WBP_FieldLayout_C"),false});
        if(snapshot)apply_tutorial_controls(*snapshot,capture_tutorial_controls(top));
        return snapshot;
    }
    return {};
}
struct NativeFieldShape {const wchar_t* name;int offset,size;};
bool native_struct_shape(UStruct* type,std::initializer_list<NativeFieldShape> fields) {
    if(!type)return false;
    for(const auto& expected:fields) {
        FName name(expected.name,FNAME_Find);
        if(!name.ComparisonIndex&&!name.Number)return false;
        auto* found=type->FindProperty(name);
        if(!found||found->GetOffset_Internal()!=expected.offset||found->GetSize()!=expected.size)return false;
    }
    return true;
}
UStruct* native_class(UObject* object,const wchar_t* expected,int size) {
    if(!valid(object))return nullptr;
    int depth=0;
    for(auto* type=static_cast<UStruct*>(object->GetClassPrivate());type&&depth++<64;type=type->GetSuperStruct())
        if(type_path(type)==expected)return type->GetPropertiesSize()==size?type:nullptr;
    return nullptr;
}
DialogueVoice dialogue_voice(UObject* talk,UObject* data) {
    // Exact-build VOICE-MAPPING.md: native reflect145217280 calls PlayVoice,
    // then sets AutoProceed+0x30. A successful TalkVoice ID survives natural
    // finish, and SetCurrentTalkData resets it before the next line. No global
    // "voice busy" test, metadata guess or mutating native call is used here.
    if(!native_class(talk,L"/Script/mucha.CPP_WBP_Talk",1616)||
       !native_class(data,L"/Script/mucha.CPP_TalkData",120)||object(talk,L"m_pCurrentTalkData")!=data)
        return DialogueVoice::Unknown;
    auto* voice=object(talk,L"m_pVoice");auto* advance=object(talk,L"m_pAutoProceed");
    if(!native_class(voice,L"/Script/mucha.CPP_TalkVoice",48)||
       !native_class(advance,L"/Script/mucha.CPP_TalkAutoProceed",120))return DialogueVoice::Unknown;
    auto* found=UObjectGlobals::StaticFindObject(L"/Script/mucha.TalkData");
    if(!native_metadata(found,NativeMetadataKind::ScriptStruct)||path(found)!=L"/Script/mucha.TalkData")return DialogueVoice::Unknown;
    auto* shape=static_cast<UScriptStruct*>(found);
    if(shape->GetPropertiesSize()!=80||!native_struct_shape(shape,{{L"Voice",32,40},{L"IsVoiceValid",73,1}}))
        return DialogueVoice::Unknown;
    unsigned char active{},aborted{},reflected{},voice_valid{};int id=-1;
    std::memcpy(&active,reinterpret_cast<std::byte*>(talk)+0x5d8,1);
    std::memcpy(&aborted,reinterpret_cast<std::byte*>(talk)+0x5d9,1);
    std::memcpy(&reflected,reinterpret_cast<std::byte*>(advance)+0x30,1);
    std::memcpy(&voice_valid,reinterpret_cast<std::byte*>(data)+0x71,1);
    std::memcpy(&id,reinterpret_cast<std::byte*>(voice)+0x28,sizeof id);
    if(active>1||aborted>1||reflected>1||voice_valid>1)return DialogueVoice::Unknown;
    // IsVoiceValid is only a conservative designer-unvoiced veto; it never
    // establishes voice presence. Unknown/pre-reflect/inactive state keeps
    // already-readable text accessible rather than adding a speech wait.
    return assigned_dialogue_voice({true,active==1&&aborted==0,reflected==1,voice_valid==1,id});
}
std::optional<DialogueSnapshot> dialogue_snapshot(UObject* top,const std::unordered_map<std::string,std::string>& speakers,
        const std::unordered_map<std::string,unsigned long long>& lines,bool read_subtitles) {
    if(!top) return {};
    std::vector<UObject*> talks;
    walk(top,[&](auto* widget){if(is(widget,L"/Script/mucha.CPP_WBP_Talk")) talks.push_back(widget);});
    for(auto* talk:talks) {
        if(!visible(talk) || boolean(talk,L"IsClosingProcess") || boolean(talk,L"IsOpeningProcess")) continue;
        auto* data=object(talk,L"m_pCurrentTalkData");
        auto* manager=object(talk,L"WindowManager");
        auto* window=object(manager,L"m_pWindow");
        auto* block=object(window,L"m_pTextBlock");
        if(!visible(window)||!visible(block)||!data) continue;
        // The gradual block stores full unrevealed text. Wait for its native finish state.
        if(!get_bool(block,L"IsTextFinished")) continue;
        auto rendered=clean(text(block,L"Text"));
        Call caption(data,L"GetText",16,0);
        if(!caption) continue;
        caption.invoke(data);
        auto line=clean(caption.get_text(0));
        if(line.empty() || rendered.empty() || line!=rendered) continue;
        const auto id=utf8(path(window));
        std::string speaker;
        if(auto it=speakers.find(id);it!=speakers.end()) {
            // Native speaker IDs can identify unrevealed people. Only accept the
            // localized name if an actually visible text node also contains it.
            walk(window,[&](auto* widget){if(clean(text(widget,L"Text"))==it->second) speaker=it->second;});
        }
        const auto sequence=lines.find(id);
        const auto identity=utf8(path(data))+":"+std::to_string(sequence==lines.end()?0:sequence->second);
        const auto voice=dialogue_voice(talk,data);
        std::string source_reason;
        auto source_event=!read_subtitles?std::string{}:
            capture_dialogue_source_event(caption.get_native_text(0),&source_reason);
        static std::unordered_map<std::string,DialogueVoice> diagnostics;
        if(auto prior=diagnostics.find(identity);prior==diagnostics.end()||prior->second!=voice) {
            if(diagnostics.size()>128)diagnostics.clear();
            diagnostics[identity]=voice;
            log("DIALOGUE_VOICE "+identity+" assignment="+(voice==DialogueVoice::Voiced?"voiced":voice==DialogueVoice::Unvoiced?"unvoiced":"unknown")+
                (!source_event.empty()?" source="+source_event:
                    source_reason.empty()?std::string{}:" source_unavailable="+source_reason));
        }
        return DialogueSnapshot{identity,speaker,line,true,true,voice,std::move(source_event),read_subtitles};
    }
    return {};
}
UObject* player() {
    UObject* result=nullptr;
    for(auto* controller:find(L"PlayerController")) {
        if(!get_bool(controller,L"IsLocalPlayerController"))continue;
        auto* pawn=get_object(controller,L"K2_GetPawn");
        if(!is(pawn,L"/Script/mucha.CPP_MapUnit_Playable")||object(pawn,L"Controller")!=controller||
           !get_bool(pawn,L"IsPlayerControlled")||!get_bool(pawn,L"IsLocallyControlled"))continue;
        if(result)return nullptr; // Multiple local pawns are ambiguous for this mod.
        result=pawn;
    }
    return result;
}
UObject* actor_world(UObject* actor);
std::optional<WalkingAxes> walking_input_axes(UObject* pawn,std::string* reason=nullptr) {
    stage="capture native walking input axes";
    if(reason)reason->clear();
    const auto report=[](const std::string& diagnostic) {
        static std::string previous;
        if(diagnostic!=previous){previous=diagnostic;log("NAV basis "+diagnostic);}
    };
    const auto fail=[&](const char* message)->std::optional<WalkingAxes> {
        if(reason)*reason=message;
        report(std::string("unavailable=")+message);return {};
    };
    // Two native non-UPROPERTY flags are used by the real movement methods.
    // Validate their declaring base layouts before reading either byte. The
    // caller is admitted only after the exact executable/loader hash check.
    bool playable_layout=false,unit_layout=false;
    if(!valid(pawn))return fail("The current walking character is unavailable.");
    for(auto* c=static_cast<UStruct*>(pawn->GetClassPrivate());c;c=c->GetSuperStruct()) {
        const auto& type=type_path(c);
        if(type==L"/Script/mucha.CPP_MapUnit_Playable")
            playable_layout=native_metadata(c,NativeMetadataKind::Class)&&c->GetPropertiesSize()==3072;
        if(type==L"/Script/mucha.CPP_MapUnit")
            unit_layout=native_metadata(c,NativeMetadataKind::Class)&&c->GetPropertiesSize()==2432;
    }
    if(!playable_layout||!unit_layout)return fail("The native walking-character layout could not be verified.");
    const auto flag=[&](const wchar_t* name)->std::optional<bool> {
        const auto value=read<unsigned char>(pawn,name,L"BoolProperty");
        const auto* d=descriptor(pawn,name);
        if(!value||!d)return {};
        return (*value&d->mask)!=0;
    };
    unsigned char force_internal{},vertical{};
    std::memcpy(&force_internal,reinterpret_cast<const std::byte*>(pawn)+0xbb8,1);
    std::memcpy(&vertical,reinterpret_cast<const std::byte*>(pawn)+0x8b8,1);
    const WalkingBasisFlags flags{flag(L"m_MapCameraInternalRotation"),flag(L"m_MapCameraExternalRotaion"),
        force_internal!=0,vertical!=0};
    const auto source=walking_yaw_source(flags);
    if(!source)return fail(vertical?"Ordinary walking directions are unavailable during vertical travel.":
        "The native walking-camera flags could not be read.");
    auto* controller=object(pawn,L"Controller");
    if(!is(controller,L"/Script/Engine.PlayerController")||!get_bool(controller,L"IsLocalPlayerController")||
       get_object(controller,L"K2_GetPawn")!=pawn)return fail("The local walking controller could not be verified.");
    std::optional<Vec3> rotation;
    std::string name;
    if(*source==WalkingYawSource::UnitCamera) {
        auto* unit_camera=object(pawn,L"m_pCamera");
        if(!is(unit_camera,L"/Script/CinematicCamera.CineCameraComponent")||
           get_object(unit_camera,L"GetOwner")!=pawn)return fail("The character's walking camera could not be verified.");
        rotation=getter<Vec3>(unit_camera,L"K2_GetComponentRotation");name="unit_camera";
    } else if(*source==WalkingYawSource::ViewTarget) {
        const auto view=getter<UObject*>(controller,L"GetViewTarget");
        if(!view)return fail("The native walking view target could not be read."); // Distinct from native null fallback.
        if(*view&&!valid(*view))return fail("The non-null walking view target could not be verified.");
        const bool garbage=*view&&(static_cast<std::uint32_t>((*view)->GetObjectFlags())&0x40000000u)!=0;
        if(!*view||garbage) {
            rotation=getter<Vec3>(controller,L"GetControlRotation");
            name=garbage?"control_garbage_view_target":"control_no_view_target";
        } else {
            if(!is(*view,L"/Script/Engine.Actor")||actor_world(*view)!=actor_world(pawn))
                return fail("The walking view target is outside the current area.");
            const auto root=read<UObject*>(*view,L"RootComponent",L"ObjectProperty");
            if(!root)return fail("The walking view target's root could not be read.");
            if(!*root) {rotation=Vec3{};name="view_target_no_root";} // Native ZeroRotator branch.
            else {
                if(!valid(*root)||!is(*root,L"/Script/Engine.SceneComponent")||get_object(*root,L"GetOwner")!=*view)
                    return fail("The walking view target's root could not be verified.");
                rotation=getter<Vec3>(*root,L"K2_GetComponentRotation");name="view_target";
            }
        }
    } else {rotation=getter<Vec3>(controller,L"GetControlRotation");name="control";}
    if(!rotation||!std::isfinite(rotation->x)||!std::isfinite(rotation->y)||!std::isfinite(rotation->z))
        return fail("The native walking-control rotation could not be read.");
    const auto axes=walking_axes(rotation->y);
    const auto diagnostic="source="+name+" yaw="+std::to_string(rotation->y)+
        " internal="+std::to_string(*flags.internal)+" external="+std::to_string(*flags.external)+
        " force_internal="+std::to_string(force_internal)+" vertical="+std::to_string(vertical);
    report(diagnostic);
    return axes;
}
constexpr std::size_t exits_category=3;
constexpr std::size_t story_category=5;
constexpr std::size_t destination_category=6;
constexpr std::size_t markers_category=7;
constexpr std::size_t side_quests_category=8;
// Buu's Tablet Shards (0.2.116) and Regions keep 9 and 10.
constexpr std::size_t shards_category=9;
constexpr std::size_t regions_category=10;
// Quest givers (TheBlindOni): the minimap entries that start a Sub quest not taken yet (oni19). It is a
// area category like People, placed after Buu's so the marker categories keep their numbers.
constexpr std::size_t quest_givers_category=11;
// Airship lists (TheBlindOni): EXP, MRP and gil grind spots, Espers, Ancient arms, Visions.
constexpr std::size_t exp_spots_category=12,mrp_spots_category=13,gil_spots_category=14,espers_category=15,ancient_arms_category=16,vision_quests_category=17;
constexpr bool airship_list_category(std::size_t category) {return category>=exp_spots_category&&category<=vision_quests_category;}
// The airship lists also work on foot on the world map (oni7), through the marker code.
constexpr bool marker_category(std::size_t category) {
    return category==markers_category||category==side_quests_category||category==quest_givers_category||airship_list_category(category);
}
bool ground_marker_matches(const NativeMapMarker& marker,std::size_t category) {
    if(airship_list_category(category))return marker.hidden&&marker.hidden_kind==static_cast<int>(category-exp_spots_category+1);
    if(marker.hidden)return false;
    // oni19: Quest givers are the minimap's sub-quest offers (the game has no overhead quest icon).
    if(category==quest_givers_category)return marker.offer;
    if(category==side_quests_category)return marker.side_quest;
    return !marker.side_quest;
}
constexpr std::array<const char*,18> target_categories={
    "All","People","Objects","Exits, doors and ladders","Save points","Story","Destinations","Map Markers","Side Quests",
    "Tablet Shards","Regions","Quest givers","EXP spots","MRP spots","Gil spots","Espers","Ancient arms","Visions and Gilgamesh"};
// Buu's Landing Spots (0.2.108) comes after every target category.
constexpr auto landing_category=target_categories.size();
constexpr std::array flight_categories{story_category,destination_category,markers_category,side_quests_category,
    exp_spots_category,mrp_spots_category,gil_spots_category,espers_category,ancient_arms_category,vision_quests_category,
    landing_category,regions_category};
std::string flight_category_label(std::size_t category) {
    return category==landing_category?tr("Landing Spots"):tr(target_categories[category]);
}
struct Target { TargetSnapshot snapshot; UObject* actor; double distance;std::size_t category;std::wstring type;std::optional<Vec3> position;bool story{};std::string story_detail; };
std::optional<StorySpatialContext> story_spatial_context(UObject* pawn) {
    auto* world=actor_world(pawn);
    const auto origin=tracked_actor_position(pawn);
    const auto axes=walking_input_axes(pawn);
    if(!world||!origin||!axes)return {};
    std::optional<float> scale;
    for(auto* setting:find(L"WorldSettings"))if(actor_world(setting)==world) {
        const auto value=read<float>(setting,L"WorldToMeters");
        if(!value||!std::isfinite(*value)||*value<=0||(scale&&std::abs(*scale-*value)>.001f))return {};
        scale=value;
    }
    if(!scale)return {};
    return StorySpatialContext{*origin,axes->right,axes->up,*scale};
}
std::string story_target_id(const StorySnapshot& snapshot,const StoryDestination& destination) {
    return "story:"+std::to_string(snapshot.objective_id.size())+":"+snapshot.objective_id+":"+destination.id;
}
bool story_target(const std::string& id) { return id.starts_with("story:"); }
std::vector<Target> collect_story_targets(UObject* pawn,const StorySnapshot& snapshot) {
    if(!valid(pawn)||snapshot.world!=utf8(path(actor_world(pawn)))||snapshot.player!=utf8(path(pawn)))return {};
    const auto origin=getter<Vec3>(pawn,L"K2_GetActorLocation");
    const auto spatial=story_spatial_context(pawn);
    std::vector<Target> result;
    for(const auto& destination:story_destinations(snapshot)) {
        const bool routeable=story_route_available(snapshot,destination);
        const double distance=origin&&routeable?std::hypot(destination.position->x-origin->x,destination.position->y-origin->y):0.;
        auto description=describe_story_destination(story_target_id(snapshot,destination),snapshot,destination,spatial);
        result.push_back({std::move(description.target),nullptr,distance,story_category,destination.actor_type,
            routeable?destination.position:std::nullopt,true,std::move(description.detail)});
    }
    return result;
}
bool finite(Vec3 value) {return std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z);}
std::string coordinates(Vec3 point) {
    return std::to_string(point.x)+","+std::to_string(point.y)+","+std::to_string(point.z);
}
UObject* actor_world(UObject* actor) {
    if(!valid(actor))return nullptr;
    auto* level=actor->GetOuterPrivate();
    if(!valid(level)||!is(level,L"/Script/Engine.Level"))return nullptr;
    auto* world=object(level,L"OwningWorld");
    return valid(world)&&is(world,L"/Script/Engine.World")?world:nullptr;
}
constexpr auto field_layout_class=L"/Game/UI/Field/Widget/WBP_FieldLayout.WBP_FieldLayout_C";
constexpr auto overall_layout_class=L"/Game/UI/WBP_OverAllLayout.WBP_OverAllLayout_C";
bool navigation_field_surface(UObject* top) {
    if(is(top,field_layout_class)||is(top,overall_layout_class))return true;
    // The sequencer can remain mounted after field input returns.
    return is(top,L"/Game/UI/Battle/Widget/WBP_BattleSequencerLay.WBP_BattleSequencerLay_C")&&
        is(top,L"/Script/mucha.CPP_WBP_BattleSequencer")&&!boolean(top,L"bCanReceiveInput",true);
}
std::vector<NativeMapMarker> presented_map_markers(UObject* pawn,std::string_view only_id,std::string_view selected_esper,bool flying) {
    auto* world=actor_world(pawn);
    auto* instance=object(world,L"OwningGameInstance");
    auto* controller=object(pawn,L"Controller");
    if(!world||!instance||!is(controller,L"/Script/Engine.PlayerController")||!get_bool(controller,L"IsLocalPlayerController")||
       get_object(controller,L"K2_GetPawn")!=pawn)return {};
    auto* top=top_widget();
    if(!navigation_field_surface(top))return {};
    auto* field=top;
    if(!is(field,field_layout_class)) {
        // The field HUD remains active in the game layer beneath a passive sequencer.
        field=active_layout_layer(instance,L"UI.Layer.Game");
    }
    if(!is(field,field_layout_class))return {};
    constexpr auto minimap_widget=L"/Game/UI/Field/MiniMap/Widget/WBP_MiniMap.WBP_MiniMap_C";
    UObject* model=nullptr;
    for(auto* widget:find(L"WBP_MiniMap_C")) {
        if(!is(widget,minimap_widget)||get_object(widget,L"GetOwningPlayer")!=controller)continue;
        // The live instance belongs to the active HUD through its nested widget trees.
        auto* owner=widget;
        for(int depth=0;owner!=field&&valid(owner)&&depth<8;++depth) {
            if(is(owner,L"/Script/UMG.UserWidget")&&!visible(owner))break;
            owner=owner->GetOuterPrivate();
        }
        if(owner!=field||!visible(field))continue;
        auto* vm=blueprint_object(widget,minimap_widget,L"VM_MiniMap");
        if(!is(vm,L"/Script/mucha.CPP_VM_MiniMap"))continue;
        if(model&&model!=vm)return {};
        model=vm;
    }
    // oni21: without a minimap (the world map) the tracked side quest is still routed.
    // A hidden minimap suppresses ordinary icons. Tracked objectives
    // and known flight destinations have their own disclosure checks.
    return capture_map_markers(pawn,instance,model,only_id,selected_esper,flying);
}
UObject* nav_library(UObject* pawn) {
    auto* world=actor_world(pawn);if(!world)return nullptr;
    if(auto* current=object(world,L"NavigationSystem");
       current&&current->GetOuterPrivate()==world&&is(current,L"/Script/NavigationSystem.NavigationSystemV1"))
        return current;
    UObject* result=nullptr;
    for(auto* system:find(L"NavigationSystemV1"))if(system->GetOuterPrivate()==world) {
        if(result)return nullptr;result=system;
    }
    return result;
}
bool capsule_trace_library(UObject* object) {
    if(!object||path(object)!=L"/Script/Engine.Default__KismetSystemLibrary"||
       path(object->GetClassPrivate())!=L"/Script/Engine.KismetSystemLibrary")return false;
    const auto flags=static_cast<std::uint32_t>(object->GetObjectFlags());
    return (flags&0x10u)!=0&&(flags&(0x8000u|0x10000u|0x40000000u))==0;
}
UFunction* navigation_function(UObject* library,const wchar_t* name,int result,int buffer_size) {
    const bool capsule_trace=std::wstring_view(name)==L"CapsuleTraceSingleByProfile";
    if(capsule_trace?!capsule_trace_library(library):!valid(library))return nullptr;
    auto* function=library->GetFunctionByNameInChain(name);
    if(!function)return nullptr;
    if(capsule_trace&&(path(function)!=L"/Script/Engine.KismetSystemLibrary:CapsuleTraceSingleByProfile"||
       !function->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x400))||
       !function->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x2000))))return nullptr;
    auto* returned=function->GetReturnProperty();
    if(!returned||returned->GetOffset_Internal()!=result||!returned->HasAnyPropertyFlags(0x80)||
       !returned->HasAnyPropertyFlags(0x400)||
       !native_call_extent(function->GetParmsSize(),function->GetPropertiesSize(),buffer_size,
           function->GetReturnValueOffset(),result,result+returned->GetSize(),buffer_size))return nullptr;
    return function;
}
template<class T,std::size_t N> void nav_put(std::array<std::byte,N>& params,std::size_t offset,const T& value) {
    std::memcpy(params.data()+offset,&value,sizeof(T));
}
template<class T,std::size_t N> T nav_get(const std::array<std::byte,N>& params,std::size_t offset) {
    T value{};std::memcpy(&value,params.data()+offset,sizeof(T));return value;
}
struct NavigationProjection {
    bool on_mesh{};
    Vec3 position;
};
using ProjectionParams=std::array<std::byte,104>;
UFunction* projection_function(UObject* system) {
    return navigation_function(system,L"K2_ProjectPointToNavigation",96,static_cast<int>(sizeof(ProjectionParams)));
}
// For many projections in one synchronous check: function comes from
// projection_function(system) at the start of that check. The system is still
// checked on every call; only the function lookup is shared.
std::optional<NavigationProjection> project_navigation_with(UFunction* function,UObject* pawn,UObject* system,
        UObject* mesh,Vec3 point,Vec3 extent={}) {
    if(!function||!valid(system))return {};
    alignas(16) ProjectionParams params{};
    nav_put(params,0,pawn);
    nav_put(params,8,point);
    nav_put(params,56,mesh);
    nav_put(params,72,extent);
    stage="native navigation K2_ProjectPointToNavigation";
    system->ProcessEvent(function,params.data());
    if(!nav_get<bool>(params,96))return NavigationProjection{};
    const auto surface=nav_get<Vec3>(params,32);
    if(!finite(surface))return {};
    return NavigationProjection{true,surface};
}
std::optional<NavigationProjection> project_navigation(UObject* pawn,UObject* system,UObject* mesh,
        Vec3 point,Vec3 extent={}) {
    return project_navigation_with(projection_function(system),pawn,system,mesh,point,extent);
}
direct_nav::Api direct_navigation_api() {
    return direct_nav::exact_build_api([](const void* weak)->void* {
        return static_cast<const FWeakObjectPtr*>(weak)->Get();
    });
}
bool current_walking_mesh(UObject* pawn,UObject* system,UObject* mesh) {
    auto* world=actor_world(pawn);
    if(!world||!valid(mesh)||!is(mesh,L"/Script/NavigationSystem.RecastNavMesh")||actor_world(mesh)!=world)return false;
    const auto registered=array<UObject*>(system,L"NavDataSet");
    return std::count(registered.begin(),registered.end(),mesh)==1&&nav_library(pawn)==system;
}
UObject* registered_default_surface(UObject* pawn,UObject* system) {
    UObject* alternate=nullptr;
    for(auto* mesh:array<UObject*>(system,L"NavDataSet")) {
        if(!current_walking_mesh(pawn,system,mesh)||
           !path(mesh).ends_with(L".RecastNavMesh-Default"))continue;
        if(alternate)return nullptr;
        alternate=mesh;
    }
    return alternate;
}
UObject* default_walking_surface(UObject* pawn,UObject* system,UObject* preferred,Vec3 start) {
    const auto primary=project_navigation(pawn,system,preferred,start);
    if(!primary||primary->on_mesh)return nullptr;
    auto* alternate=registered_default_surface(pawn,system);
    if(!alternate||alternate==preferred)return nullptr;
    const auto projected=project_navigation(pawn,system,alternate,start);
    return projected&&projected->on_mesh?alternate:nullptr;
}
bool world_map(UObject* world) {
    return path(world)==L"/Game/Map/Wld/Wld_PL.Wld_PL";
}
bool dragons_maw(UObject* world) {
    return path(world)==L"/Game/Map/Dng/01Gra/01Gra_41/Dng_01Gra_41_PL.Dng_01Gra_41_PL";
}
bool wind_shrine_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/04Dir/04Dir_42/Dng_04Dir_42_PL.Dng_04Dir_42_PL";
}
std::optional<NativeGroundTravel> ground_travel(UObject* pawn) {
    const auto travel=read<unsigned char>(pawn,L"m_MapMovementMethod");
    const auto movement=read<unsigned char>(object(pawn,L"CharacterMovement"),L"MovementMode",L"ByteProperty");
    if(!travel||!movement)return {};
    const bool chocobo=is(pawn,L"/Script/mucha.CPP_MapUnit_Chocobo");
    if(chocobo&&!world_map(actor_world(pawn)))return {};
    if(*travel==1&&*movement==5&&!chocobo) {
        const auto feet=controlled_agent_position(pawn);
        const bool ice=feet&&sunioo_ice_surface(path(actor_world(pawn)),is(pawn,L"/Script/mucha.CPP_MapUnit_Player"),feet->z);
        return native_ground_travel(*travel,*movement,chocobo,ice);
    }
    return native_ground_travel(*travel,*movement,chocobo);
}
// Diagnostic for unrecognized travel modes (e.g. the deluxe Magitek Armor
// chocobo appearance): logs the pawn's class chain and the raw values
// ground_travel() checks, once per distinct combination.
void log_unsupported_travel(UObject* pawn) {
    static std::string previous;
    if(!valid(pawn))return;
    std::string classes;
    for(auto* c=static_cast<UStruct*>(pawn->GetClassPrivate());c;c=c->GetSuperStruct()) {
        if(!classes.empty())classes+=" < ";
        classes+=utf8(type_path(c));
    }
    const auto travel=read<unsigned char>(pawn,L"m_MapMovementMethod");
    const auto movement=read<unsigned char>(object(pawn,L"CharacterMovement"),L"MovementMode",L"ByteProperty");
    const auto value=[](const std::optional<unsigned char>& v){return v?std::to_string(*v):std::string("unreadable");};
    const std::string diagnostic="method="+value(travel)+" movement_mode="+value(movement)+
        " world_map="+(world_map(actor_world(pawn))?"1":"0")+" classes="+classes;
    if(diagnostic==previous)return;
    previous=diagnostic;
    log("NAV unsupported travel "+diagnostic);
}
bool earth_shrine_exterior(UObject* world) {
    return path(world)==L"/Game/Map/Dng/01Gra/01Gra_43/Dng_01Gra_43_PL.Dng_01Gra_43_PL";
}
bool earth_shrine_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Dng/01Gra/01Gra_43/GD/Dng_01Gra_43_GD.Dng_01Gra_43_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_0"&&read<int>(target,L"m_UniqueId")==0;
}
bool crystal_tower_spiral(UObject* world) {
    return path(world)==L"/Game/Map/Dng/10Cry/10Cry_41/Dng_10Cry_41_PL.Dng_10Cry_41_PL";
}
bool tower_chamber_return(UObject* target) {
    return is(target,L"/Script/mucha.CPP_MapTransitionTrigger")&&read<int>(target,L"m_UniqueId")==7&&
        path(target)==L"/Game/Map/Dng/10Cry/10Cry_40/GD/Dng_10Cry_40_01_GD.Dng_10Cry_40_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_13";
}
enum class TowerSpiralExit { None, Summit, RestStop };
TowerSpiralExit tower_spiral_exit(UObject* actor) {
    if(!is(actor,L"/Script/mucha.CPP_MapTransitionTrigger")||!crystal_tower_spiral(actor_world(actor)))
        return TowerSpiralExit::None;
    constexpr std::wstring_view prefix=L"/Game/Map/Dng/10Cry/10Cry_41/GD/Dng_10Cry_41_01_GD."
        L"Dng_10Cry_41_01_GD:PersistentLevel.BP_MapTransitionTrigger_C_";
    const auto identity=path(actor);
    if(!identity.starts_with(prefix))return TowerSpiralExit::None;
    const auto suffix=std::wstring_view(identity).substr(prefix.size());
    const auto id=read<int>(actor,L"m_UniqueId");
    if(id==1&&suffix==L"1")return TowerSpiralExit::Summit;
    if(id==3&&suffix==L"3")return TowerSpiralExit::RestStop;
    return TowerSpiralExit::None;
}
bool swept_default_mesh(UObject* world,std::wstring_view mesh) {
    // At the Earth Shrine the Default bake has a connected path around the
    // merchant. A straight capsule graph can miss that turn from the talk box.
    return mesh.ends_with(L".RecastNavMesh-Default")&&
        (world_map(world)||crystal_tower_spiral(world)||earth_shrine_exterior(world)||wind_shrine_world(world)||dragons_maw(world));
}
bool olderion_south_exit(UObject* target) {
    return path(target)==L"/Game/Map/Town/05Old/05Old_01/GD/Town_05Old_01_01_GD.Town_05Old_01_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_1";
}
bool wandering_crystal_gate(UObject* target) {
    return path(target)==L"/Game/Map/Dng/09Pha/09Pha_43/GD/Dng_09Pha_43_01_GD.Dng_09Pha_43_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_1"&&read<int>(target,L"m_UniqueId")==3;
}
bool dilmagia_shipyard_gate(UObject* target) {
    return path(target)==L"/Game/Map/Town/04Dir/04Dir_01/GD/Town_04Dir_01_01_GD.Town_04Dir_01_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_1";
}
bool waterfall_first_passage(UObject* target) {
    return path(target)==L"/Game/Map/Dng/05Old/05Old_43/GD/Dng_05Old_43_01_GD.Dng_05Old_43_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_5";
}
bool waterfall_world(UObject* pawn) {
    return path(actor_world(pawn))==L"/Game/Map/Dng/05Old/05Old_43/Dng_05Old_43_PL.Dng_05Old_43_PL";
}
std::optional<int> waterfall_ladder_id(UObject* target) {
    if(!is(target,L"/Script/mucha.CPP_MapGimmickLadder")||!waterfall_world(target))return {};
    return read<int>(target,L"m_UniqueId");
}
std::string_view cardinal_motion(Vec3 motion,const std::optional<WalkingAxes>& axes) {
    const auto length=std::hypot(motion.x,motion.y);
    if(!axes||!(length>0.))return {};
    const auto right=(axes->right.x*motion.x+axes->right.y*motion.y)/length;
    const auto up=(axes->up.x*motion.x+axes->up.y*motion.y)/length;
    if(up>.9)return "Up";
    if(up<-.9)return "Down";
    if(right>.9)return "Right";
    if(right<-.9)return "Left";
    return {};
}
std::string ladder_instruction(bool down,Vec3 mount,const std::optional<WalkingAxes>& axes) {
    const auto hold=tr(down?"hold Down to climb down.":"hold Up to climb.");
    const auto direction=cardinal_motion(mount,axes);
    if(direction==(down?"Down":"Up"))return tr(down?"Hold Down to climb down.":"Hold Up to climb.");
    if(!direction.empty())return trf("Move {0} onto the ladder, then {1}",{tr(direction),hold});
    return trf("Move toward the ladder, then {0}",{hold});
}
std::optional<Vec3> ladder_component_position(UObject* ladder,const wchar_t* field) {
    auto* component=object(ladder,field);
    if(!is(component,L"/Script/Engine.SceneComponent")||get_object(component,L"GetOwner")!=ladder)return {};
    const auto point=getter<Vec3>(component,L"K2_GetComponentLocation");
    return point&&finite(*point)?point:std::nullopt;
}
std::optional<std::string> live_ladder_instruction(UObject* ladder,Vec3 goal,const std::optional<WalkingAxes>& axes) {
    const auto landing=ladder_component_position(ladder,L"m_TopLandingPoint");
    const auto top=ladder_component_position(ladder,L"m_pTopBoxComponent");
    const auto bottom=ladder_component_position(ladder,L"m_pBottomBoxComponent");
    if(!landing||!top||!bottom)return {};
    const auto matches=[&](Vec3 point){return std::hypot(point.x-goal.x,point.y-goal.y,point.z-goal.z)<5.;};
    if(matches(*landing)||((is_town_ladder(ladder)||is_thunderclap_ladder(ladder)||is_wind_shrine_ladder(ladder))&&matches(*top))) {
        const Vec3 mount{top->x-landing->x,top->y-landing->y,0};
        if(is_town_ladder(ladder)&&path(ladder).starts_with(L"/Game/Map/Town/01Gra/01Gra_22/GD/")) {
            const auto direction=cardinal_motion(mount,axes);
            return direction.empty()?tr("Move toward the ladder. Use the game's interaction control, then hold Down to climb down."):
                trf("Move {0} onto the ladder. Use the game's interaction control, then hold Down to climb down.",{tr(direction)});
        }
        auto instruction=ladder_instruction(true,mount,axes);
        if(is_wind_shrine_ladder(ladder)) {
            // The native dismount leaves the party in contact with the ladder.
            // A manual step along the ledge clears it before starting a route.
            const auto clear=cardinal_motion({0.,-1.,0.},axes);
            if(!clear.empty())instruction+=" "+trf("At the bottom, move {0} one step to clear the ladder.",{tr(clear)});
        }
        return instruction;
    }
    if(matches(*bottom))return ladder_instruction(false,{landing->x-top->x,landing->y-top->y,0},axes);
    return {};
}
bool arcane_library_world(UObject* pawn) {
    return path(actor_world(pawn))==chapter_five::library::library_world;
}
struct CapsuleSweep {
    static constexpr float floor_clearance=2.15f;
    static constexpr int trace_buffer_size=0x198;
    static constexpr int trace_result=0x190;

    UObject* pawn;
    UObject* library;
    UFunction* trace_function;
    FName profile;
    float radius;
    float half_height;
    bool complex;
    float step_height;
    float floor_z;
    UObject* landing_bumper{};

    struct Hit { bool blocking; bool penetrating; Vec3 location; Vec3 normal; };
    struct Obstacle {Vec3 point,normal;float fraction;UObject* component;};
    std::optional<Hit> trace(Vec3 from,Vec3 to,Obstacle* obstacle=nullptr) const {
        // The game disembarks into the edge of its raft-only bumper. The
        // ordinary pawn can move away from it. Exclude that one actor from the
        // egress probe while still checking all other collision and floor.
        auto* ignored=from.x>=2298.&&from.x<=2321.&&to.x+.001>=from.x&&
            std::abs(from.y-11501.4)<=18.&&std::abs(to.y-11501.4)<=18.?landing_bumper:nullptr;
        from.z+=half_height;
        to.z+=half_height;
        alignas(16) std::array<std::byte,trace_buffer_size> params{};
        nav_put(params,0,pawn);
        nav_put(params,0x8,from);
        nav_put(params,0x20,to);
        nav_put(params,0x38,radius);
        nav_put(params,0x3c,half_height);
        nav_put(params,0x40,profile);
        nav_put(params,0x48,complex);
        if(ignored) {
            if(!native_struct_shape(trace_function,{{L"ActorsToIgnore",0x50,16}}))return {};
            nav_put(params,0x50,Array<UObject*>{&ignored,1,1});
        }
        nav_put(params,0x168,true); // Ignore only the controlled pawn.
        nav_put(params,0x6c,-1.f); // FHitResult::Time sentinel.
        stage="native navigation CapsuleTraceSingleByProfile";
        library->ProcessEvent(trace_function,params.data());
        const auto close=[](Vec3 a,Vec3 b){return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z)<.001;};
        if(!close(nav_get<Vec3>(params,0xd8),from)||!close(nav_get<Vec3>(params,0xf0),to))return {};
        const auto time=nav_get<float>(params,0x6c);
        const auto flags=nav_get<unsigned char>(params,0x115);
        const bool blocked=nav_get<bool>(params,trace_result);
        if(!blocked) {
            // A false return without a written no-hit result is not clearance.
            if(time!=1.f||(flags&3))return {};
            return Hit{false,false,{},{}};
        }
        const auto location=nav_get<Vec3>(params,0x78),normal=nav_get<Vec3>(params,0xc0);
        if(!(flags&1)||!std::isfinite(time)||time<0||time>1||!finite(location)||!finite(normal))return {};
        if(obstacle) {
            constexpr std::size_t hit=0x68;
            *obstacle={nav_get<Vec3>(params,hit+40),nav_get<Vec3>(params,hit+88),time,
                reinterpret_cast<const FWeakObjectPtr*>(params.data()+hit+216)->Get()};
        }
        return Hit{true,(flags&2)!=0,location,normal};
    }
    std::optional<Vec3> movement_floor(Vec3 point) const {
        auto* movement=object(pawn,L"CharacterMovement");
        if(!movement||path(movement->GetClassPrivate())!=L"/Script/Engine.CharacterMovementComponent"||
           object(movement,L"UpdatedComponent")!=object(pawn,L"CapsuleComponent"))return {};
        if(chapter_five::library::at_north_gallery_bend(point)&&arcane_library_world(pawn)) {
            // FindFloor can use the native perch test at the crest, where
            // ComputeFloorDist reports the wall as penetrating the capsule.
            auto* find_floor=movement->GetFunctionByNameInChain(L"K2_FindFloor");
            constexpr std::size_t result=0x18,hit=result+0x10;
            alignas(16) std::array<std::byte,0x128> params{};
            if(!find_floor||path(find_floor)!=L"/Script/Engine.CharacterMovementComponent:K2_FindFloor"||
               !find_floor->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x400))||find_floor->GetReturnProperty()||
               find_floor->GetParmsSize()!=params.size()||find_floor->GetPropertiesSize()!=params.size()||
               !native_struct_shape(find_floor,{{L"CapsuleLocation",0,24},{L"FloorResult",result,0x110}}))return {};
            const auto center=Vec3{point.x,point.y,point.z+half_height+2.15};
            nav_put(params,0,center);
            stage="library north gallery movement floor";
            movement->ProcessEvent(find_floor,params.data());
            const auto flags=nav_get<unsigned char>(params,result);
            const auto hit_flags=nav_get<unsigned char>(params,hit+0xad);
            const auto distance=nav_get<float>(params,result+((flags&4)?8:4));
            if((flags&3)!=3||!(hit_flags&1)||(!(flags&4)&&(hit_flags&2))||
               !std::isfinite(distance)||distance<0||distance>step_height)return {};
            return Vec3{point.x,point.y,center.z-half_height-distance+2.15};
        }
        auto* function=movement->GetFunctionByNameInChain(L"K2_ComputeFloorDist");
        constexpr std::size_t result=0x28,hit=result+0x10;
        alignas(16) std::array<std::byte,0x138> params{};
        if(!function||path(function)!=L"/Script/Engine.CharacterMovementComponent:K2_ComputeFloorDist"||
           !function->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x400))||
           function->GetParmsSize()!=params.size()||function->GetPropertiesSize()>params.size()||
           !native_struct_shape(function,{{L"CapsuleLocation",0,24},{L"LineDistance",0x18,4},
               {L"SweepDistance",0x1c,4},{L"SweepRadius",0x20,4},{L"FloorResult",result,0x110}}))return {};
        const auto center=Vec3{point.x,point.y,point.z+half_height+step_height};
        // The trace hits the floor before the capsule settles at its usual
        // clearance. Measure the full step from the settled feet.
        const auto depth=2*step_height+floor_clearance;
        nav_put(params,0,center);
        nav_put(params,0x18,depth);
        nav_put(params,0x1c,depth);
        nav_put(params,0x20,radius);
        stage="native movement floor query";
        movement->ProcessEvent(function,params.data());
        const auto flags=nav_get<unsigned char>(params,result);
        const auto hit_flags=nav_get<unsigned char>(params,hit+0xad);
        const auto distance=nav_get<float>(params,result+((flags&4)?8:4));
        if((flags&3)!=3||(hit_flags&3)!=1||!std::isfinite(distance)||distance<0||distance>depth)return {};
        const auto z=center.z-half_height-distance+floor_clearance;
        if(!std::isfinite(z)||std::abs(z-point.z)>step_height)return {};
        return Vec3{point.x,point.y,z};
    }
    struct Contact {Vec3 from,to,normal;bool penetrating;};
    GroundProbe ground_probe(std::optional<Contact>* contact=nullptr) const {
        return {
            [this,contact](Vec3 from,Vec3 to)->std::optional<bool> {
                const auto hit=trace(from,to);
                if(!hit)return {};
                if(!hit->blocking)return false;
                if(contact) {
                    // A native step can cross a crease that a straight sweep
                    // between two supported poses touches. Check all three
                    // parts of the step with the full live capsule.
                    const auto height=std::min(from.z,to.z)+step_height;
                    auto raised_from=from,raised_to=to;
                    raised_from.z=raised_to.z=height;
                    const auto clear=[&](Vec3 a,Vec3 b) {
                        const auto leg=trace(a,b);
                        return leg&&!leg->blocking;
                    };
                    if(height>std::max(from.z,to.z)&&clear(from,raised_from)&&
                       clear(raised_from,raised_to)&&clear(raised_to,to))return false;
                    *contact=Contact{from,to,hit->normal,hit->penetrating};
                }
                return true;
            },
            [this,contact](Vec3 point)->std::optional<Vec3> {
                if(contact&&arcane_library_world(pawn)&&chapter_five::library::at_north_gallery_bend(point))
                    return movement_floor(point);
                const auto hit=trace({point.x,point.y,point.z+step_height},
                    {point.x,point.y,point.z-step_height-floor_clearance});
                if(hit&&hit->blocking&&!hit->penetrating&&hit->normal.z>=floor_z) {
                    auto feet=hit->location;
                    feet.z+=floor_clearance-half_height;
                    if(std::abs(feet.z-point.z)<=step_height)return feet;
                }
                return contact?movement_floor(point):std::nullopt;
            }
        };
    }
};
UObject* cave_disembark_bumper(UObject* pawn) {
    if(path(actor_world(pawn))!=L"/Game/Map/Dng/05Old/05Old_40/Dng_05Old_40_PL.Dng_05Old_40_PL")return nullptr;
    const auto pose=getter<Vec3>(pawn,L"K2_GetActorLocation");
    if(!pose||pose->x<2298.||pose->x>2321.||std::abs(pose->y-11501.4)>18.||std::abs(pose->z-102.15)>10.)
        return nullptr;
    constexpr auto id=L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:"
        L"PersistentLevel.BP_MapGimmick_BlockingBox_Raft_C_4";
    auto* actor=UObjectGlobals::StaticFindObject(id);
    if(!valid(actor)||path(actor)!=id||actor_world(actor)!=actor_world(pawn)||read<int>(actor,L"m_UniqueId")!=26)return nullptr;
    auto* root=object(actor,L"RootComponent");
    if(!is(root,L"/Script/Engine.BoxComponent")||get_object(root,L"GetOwner")!=actor)return nullptr;
    const auto center=getter<Vec3>(root,L"K2_GetComponentLocation"),half=getter<Vec3>(root,L"GetScaledBoxExtent");
    if(!center||!half||std::hypot(center->x-2254.,center->y-11491.)>.1||
       std::abs(half->x-10.)>.1||std::abs(half->y-120.)>.1)return nullptr;
    return actor;
}
std::optional<CapsuleSweep> capture_capsule_sweep(UObject* pawn,bool rowing=false) {
    auto* capsule=object(pawn,L"CapsuleComponent");
    if(!capsule||capsule!=object(pawn,L"RootComponent")||get_object(capsule,L"GetOwner")!=pawn||
       !is(capsule,L"/Script/Engine.CapsuleComponent")||!property(capsule,L"bTraceComplexOnMove",L"BoolProperty",1))return {};
    const auto radius=getter<float>(capsule,L"GetScaledCapsuleRadius");
    const auto half=getter<float>(capsule,L"GetScaledCapsuleHalfHeight");
    const auto rotation=getter<Vec3>(capsule,L"K2_GetComponentRotation");
    const auto enabled=getter<unsigned char>(capsule,L"GetCollisionEnabled");
    const auto object_type=getter<unsigned char>(capsule,L"GetCollisionObjectType");
    auto profile=getter<FName>(capsule,L"GetCollisionProfileName");
    if(!radius||!half||!std::isfinite(*radius)||!std::isfinite(*half)||*radius<=0||*half<*radius||
       !rotation||!finite(*rotation)||std::abs(rotation->x)>.1||std::abs(rotation->z)>.1||
       !enabled||(*enabled!=1&&*enabled!=3&&*enabled!=5)||!object_type||!profile)return {};
    Call get_response(capsule,L"GetCollisionResponseToChannel",2,1);
    if(!get_response)return {};
    std::array<unsigned char,32> live_responses{};
    for(std::size_t i=0;i<live_responses.size();++i) {
        get_response.put(0,static_cast<unsigned char>(i));
        get_response.invoke(capsule);
        live_responses[i]=get_response.get<unsigned char>(1);
        if(live_responses[i]>2)return {};
    }
    // SweepSingleByProfile needs a registered name. The save-point interaction
    // can leave the capsule labelled Custom with the exact Pawn filter.
    // Check the actual channel and every live response before using either name.
    using Resolve=bool (__fastcall*)(std::uint64_t,std::uint32_t*,unsigned char*);
    const auto resolve=reinterpret_cast<Resolve>(unreal::native_game_address(&unreal::NativeGameBuild::collision_profile));
    if(!resolve)return {};
    const auto matches_capsule=[&](FName candidate) {
        static_assert(sizeof(FName)==8);
        std::uint64_t name{};
        std::memcpy(&name,&candidate,sizeof(name));
        std::uint32_t channel=~0u;
        std::array<unsigned char,32> responses{};
        return name&&resolve(name,&channel,responses.data())&&channel==*object_type&&responses==live_responses;
    };
    if(!matches_capsule(*profile)) {
        const FName pawn_profile(L"Pawn",FNAME_Find);
        if(!matches_capsule(pawn_profile))return {};
        profile=pawn_profile;
    }
    auto* library=UObjectGlobals::StaticFindObject(L"/Script/Engine.Default__KismetSystemLibrary");
    // The sweep and its callbacks run synchronously on the game thread.
    // Validate the reflected binding once for all samples in this sweep.
    auto* trace=navigation_function(library,L"CapsuleTraceSingleByProfile",CapsuleSweep::trace_result,
        CapsuleSweep::trace_buffer_size);
    if(!trace)return {};
    auto* movement=object(pawn,L"CharacterMovement");
    const auto step=read<float>(movement,L"MaxStepHeight",L"FloatProperty");
    const auto floor_z=read<float>(movement,L"WalkableFloorZ",L"FloatProperty");
    if(!step||!std::isfinite(*step)||(rowing?*step!=0:*step<=0)||
       !floor_z||!std::isfinite(*floor_z)||*floor_z<=0||*floor_z>1)return {};
    return CapsuleSweep{pawn,library,trace,*profile,*radius,*half,boolean(capsule,L"bTraceComplexOnMove"),*step,*floor_z,
        rowing?nullptr:cave_disembark_bumper(pawn)};
}
std::optional<Vec3> capsule_lane(const CapsuleSweep& sweep,UObject* system,UObject* mesh,Vec3 from,Vec3 to,double scale) {
    const auto extent=Vec3{scale*.02,scale*.02,3.*sweep.step_height};
    const auto on_surface=[&](Vec3 feet)->std::optional<Vec3> {
        const auto sample=project_navigation(sweep.pawn,system,mesh,feet,extent);
        if(!sample||!sample->on_mesh||
           std::hypot(sample->position.x-feet.x,sample->position.y-feet.y)>scale*.02)return {};
        return sample->position;
    };
    const auto start=on_surface(from),end=on_surface(to);
    if(!start||!end)return {};
    if(std::hypot(end->x-start->x,end->y-start->y)>scale*.001) {
        const auto blocked=direct_nav::raycast(mesh,*start,*end);
        if(!blocked||*blocked)return {};
    }
    const auto feet=checked_walking_leg(from,to,scale,sweep.floor_z,sweep.ground_probe());
    const auto actual_end=feet?on_surface(*feet):std::nullopt;
    if(!actual_end||std::abs(actual_end->z-end->z)>sweep.step_height)return {};
    return feet;
}
bool capsule_floor_on_mesh(const CapsuleSweep& sweep,UObject* system,UObject* mesh,Vec3 floor,double scale,
        double horizontal_tolerance_metres=.02,double extra_vertical_tolerance_metres=0.) {
    const auto horizontal=scale*horizontal_tolerance_metres;
    const Vec3 extent{horizontal,horizontal,sweep.step_height+scale*extra_vertical_tolerance_metres};
    const auto projected=project_navigation(sweep.pawn,system,mesh,floor,extent);
    return projected&&projected->on_mesh&&std::abs(projected->position.z-floor.z)<=extent.z&&
        std::hypot(projected->position.x-floor.x,projected->position.y-floor.y)<=extent.x;
}
std::optional<direct_nav::Path> route_around_start_contact(UObject* pawn,UObject* system,UObject* mesh,
        Vec3 feet,const direct_nav::Path& native,double scale,std::size_t& rejoin) {
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep||native.points.size()<2)return {};
    const auto clear_first_metres=[&](Vec3 from,const direct_nav::Path& route,
            std::optional<CapsuleSweep::Contact>* contact=nullptr) {
        const auto probe=sweep->ground_probe(contact);
        auto remaining=2.*sweep->radius;
        for(std::size_t i=1;i<route.points.size()&&remaining>0.;++i) {
            const auto next=route.points[i];
            const auto length=std::hypot(next.x-from.x,next.y-from.y);
            if(length<scale*.01)continue;
            const auto fraction=std::min(1.,remaining/length);
            const Vec3 end{from.x+(next.x-from.x)*fraction,from.y+(next.y-from.y)*fraction,from.z};
            const auto floor=checked_walking_leg(from,end,scale,sweep->floor_z,probe);
            if(!floor)return false;
            from=*floor;
            remaining-=length;
        }
        return true;
    };
    std::optional<CapsuleSweep::Contact> contact;
    if(clear_first_metres(feet,native,&contact)||!contact||contact->penetrating||std::abs(contact->normal.z)>.1)
        return {};
    const auto normal=std::hypot(contact->normal.x,contact->normal.y);
    if(normal<.9)return {};
    const Vec3 away{contact->normal.x/normal,contact->normal.y/normal,0};
    // When a speaker's capsule obstructs the first baked turn, find a clear
    // standing point beside it and ask the game again from that position.
    const std::array headings{away,Vec3{away.x-away.y,away.y+away.x,0},
        Vec3{away.x+away.y,away.y-away.x,0},Vec3{-1,0,0},Vec3{1,0,0},Vec3{0,-1,0},Vec3{0,1,0}};
    const auto goal=native.points.back();
    const auto probe=sweep->ground_probe();
    const auto join=[&](std::span<const Vec3> prefix)->std::optional<direct_nav::Path> {
        const auto landing=prefix.back();
        if(!capsule_floor_on_mesh(*sweep,system,mesh,landing,scale))return {};
        auto onward=direct_nav::find_path(direct_navigation_api(),pawn,system,mesh,landing,goal);
        if(!onward.valid||onward.points.size()<2||
           std::hypot(onward.points.front().x-landing.x,onward.points.front().y-landing.y)>scale*.05||
           std::hypot(onward.points.back().x-goal.x,onward.points.back().y-goal.y)>scale*.05||
           std::abs(onward.points.back().z-goal.z)>sweep->step_height)return {};
        onward.points.back()=goal;
        if(!clear_first_metres(landing,onward))return {};
        onward.points.front()=landing;
        onward.points.insert(onward.points.begin(),prefix.begin(),prefix.end()-1);
        rejoin=prefix.size()-1;
        return onward;
    };
    if(feet.x>=-5250.&&feet.x<=-4780.&&std::abs(feet.y)<=600.&&std::abs(feet.z+298.)<45.) {
        // The Shrine merchants stand on either side of the entrance lane.
        // Back away and cross behind them before connecting to the middle.
        const Vec3 retreat{-5360.,feet.y,feet.z},aisle{-5360.,0.,feet.z};
        const auto turn=checked_walking_leg(feet,retreat,scale,sweep->floor_z,probe);
        const auto middle=turn?checked_walking_leg(*turn,aisle,scale,sweep->floor_z,probe):std::nullopt;
        if(middle&&std::hypot(middle->x-turn->x,middle->y-turn->y)>scale*.01)
            if(auto route=join(std::array{feet,*turn,*middle}))return route;
    }
    for(const auto radius:{1.5,3.,5.,6.5})for(const auto heading:headings) {
        const auto step=radius*sweep->radius/std::hypot(heading.x,heading.y);
        const Vec3 point{feet.x+step*heading.x,feet.y+step*heading.y,feet.z};
        const auto landing=checked_walking_leg(feet,point,scale,sweep->floor_z,probe);
        if(landing)if(auto route=join(std::array{feet,*landing}))return route;
    }
    return {};
}
std::optional<Vec3> swept_capsule_lane(const CapsuleSweep& sweep,UObject* system,UObject* mesh,Vec3 from,Vec3 to,double scale) {
    if(!current_walking_mesh(sweep.pawn,system,mesh)||!swept_default_mesh(actor_world(sweep.pawn),path(mesh)))return {};
    const auto mesh_slope=read<float>(mesh,L"AgentMaxSlope",L"FloatProperty");
    if(!mesh_slope||!std::isfinite(*mesh_slope)||*mesh_slope<0||*mesh_slope>=90)return {};
    const auto floor_z=std::max<double>(sweep.floor_z,std::cos(*mesh_slope*3.14159265358979323846/180.));
    std::optional<CapsuleSweep::Contact> contact;
    const auto live=sweep.ground_probe(&contact);
    const GroundProbe probe{live.blocked,live.project,sweep.step_height/scale};
    const auto start=probe.project(from);
    if(!start||std::abs(start->z-from.z)>sweep.step_height)return {};
    const auto approach=probe.blocked(from,*start);
    if(!approach||*approach)return {};
    return checked_walking_leg(*start,to,scale,floor_z,probe);
}
bool inside_box(const ActivationBox& box,Vec3 point) {
    const auto nearest=closest_activation_point(box,point);
    return nearest&&nearest->x==point.x&&nearest->y==point.y&&nearest->z==point.z;
}
constexpr ActivationBox mitra_weapon_stair{{1910,4150,394},{620,210,180},0};
constexpr ActivationBox castle_west_stair{{-30014.,-8883.,410.},{975.,135.,415.},0};
constexpr ActivationBox castle_north_chest_floor{{-30500.,7960.,22.15},{500.,480.,90.},0};
constexpr ActivationBox siren_entrance_stairs{{-4930.,0.,160.},{1760.,470.,240.},0};
constexpr ActivationBox siren_upper_ramp{{1850.,-1540.,4350.},{450.,400.,215.},0};
constexpr ActivationBox siren_bridge_stairs{{4830.,-105.,4620.},{1770.,350.,285.},0};
constexpr ActivationBox siren_outer_stairs{{10600.,1120.,5000.},{780.,310.,300.},0};
constexpr std::array siren_stairs{siren_entrance_stairs,siren_upper_ramp,siren_bridge_stairs,siren_outer_stairs};
constexpr ActivationBox siren_side_landing{{9600.,2470.,5374.},{190.,145.,75.},0.};
constexpr ActivationBox siren_west_upper_landing{{-1990.,277.5,4423.},{180.,140.,75.},0.};
constexpr ActivationBox siren_west_lower_landing{{-1990.,277.5,3224.},{180.,140.,75.},0.};
constexpr std::array siren_lift_landings{siren_side_landing,siren_west_upper_landing,siren_west_lower_landing};
bool siren_tower_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/02Lan/02Lan_40/Dng_02Lan_40_PL.Dng_02Lan_40_PL";
}
bool siren_stair_step(Vec3 from,Vec3 to) {
    return std::any_of(siren_stairs.begin(),siren_stairs.end(),[&](const auto& stair) {
        return inside_box(stair,from)&&inside_box(stair,to);
    });
}
bool siren_dock_step(Vec3 from,Vec3 to) {
    return std::any_of(siren_lift_landings.begin(),siren_lift_landings.end(),[&](const auto& dock) {
        return inside_box(dock,from)&&inside_box(dock,to);
    });
}
bool siren_tower_passage(UObject* target) {
    return path(target)==L"/Game/Map/Dng/02Lan/02Lan_40/GD/Dng_02Lan_40_01_GD.Dng_02Lan_40_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_1"&&read<int>(target,L"m_UniqueId")==0;
}
bool burning_castle_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/01Gra/01Gra_42/Dng_01Gra_42_PL.Dng_01Gra_42_PL";
}
bool kolobos_ruins_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/03Kol/03Kol_40/Dng_03Kol_40_PL.Dng_03Kol_40_PL";
}
bool kolobos_narrow_ramp_floor(Vec3 feet) {
    const auto height=2.15+std::max(0.,(-feet.y-1330.913)/3.);
    return std::abs(feet.x-7464.)<=5.&&feet.y>=-1640.&&feet.y<=-1170.&&std::abs(feet.z-height)<=5.;
}
bool kol_village_world(UObject* world) {
    return path(world)==L"/Game/Map/Town/02Lan/02Lan_20/Town_02Lan_20_PL.Town_02Lan_20_PL";
}
bool oblivion_palace_world(UObject* world) {
    return path(world)==L"/Game/Map/Town/02Lan/02Lan_22/Town_02Lan_22_PL.Town_02Lan_22_PL";
}
constexpr std::array grandport_stairs{
    ActivationBox{{534.,-2460.,440.},{165.,335.,90.},0.}, // Harbor entrance
    ActivationBox{{1280.,-3515.,502.},{430.,160.,135.},0.}, // Lower terrace
    ActivationBox{{3090.,-3310.,702.},{385.,155.,135.},0.}, // Upper terrace
};
bool grandport_world(UObject* world) {
    return path(world)==L"/Game/Map/Town/02Lan/02Lan_21/Town_02Lan_21_PL.Town_02Lan_21_PL";
}
bool grandport_stair_step(Vec3 from,Vec3 to) {
    return std::any_of(grandport_stairs.begin(),grandport_stairs.end(),[&](const auto& stair) {
        return inside_box(stair,from)&&inside_box(stair,to);
    });
}
bool olderion_plaza_floor(UObject* world,Vec3 feet) {
    constexpr ActivationBox plaza{{540,-1690,122},{590,590,55},0};
    return path(world)==L"/Game/Map/Town/05Old/05Old_01/Town_05Old_01_PL.Town_05Old_01_PL"&&
        inside_box(plaza,feet);
}
bool zoldaad_swept_walkway(UObject* world) {
    const auto name=path(world);
    return name==L"/Game/Map/Dng/06Zol/06Zol_41/Dng_06Zol_41_PL.Dng_06Zol_41_PL"||
        name==L"/Game/Map/Dng/06Zol/06Zol_42/Dng_06Zol_42_PL.Dng_06Zol_42_PL"||
        name==L"/Game/Map/Dng/06Zol/06Zol_44/Dng_06Zol_44_PL.Dng_06Zol_44_PL";
}
bool olderion_tree_local(UObject* target) {
    return path(actor_world(target))==L"/Game/Map/Town/05Old/05Old_01/Town_05Old_01_PL.Town_05Old_01_PL"&&
        is(target,L"/Script/mucha.CPP_MapUnit_NPC")&&read<int>(target,L"m_UniqueId")==18;
}
bool olderion_bridge_soldier(UObject* target) {
    return path(target)==L"/Game/Map/Town/05Old/05Old_01/EV/Town_05Old_01_01_EV.Town_05Old_01_01_EV:"
        L"PersistentLevel.BP_MapUnit_NPC_C_4"&&read<int>(target,L"m_UniqueId")==21;
}
bool olderion_arsha_trigger(UObject* target) {
    return path(target)==L"/Game/Map/Town/05Old/05Old_01/EV/Town_05Old_01_01_EV.Town_05Old_01_01_EV:"
        L"PersistentLevel.CPP_MapGimmick_EventTrigger_1"&&read<int>(target,L"m_UniqueId")==0;
}
bool olderion_harbor_check(UObject* target) {
    return path(target)==L"/Game/Map/Wld/05Old/EV/Wld_05Old_EV.Wld_05Old_EV:"
        L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_1"&&read<int>(target,L"m_UniqueId")==191;
}
bool wardens_cape_trigger(UObject* target) {
    return path(target)==L"/Game/Map/Wld/05Old/EV/Wld_05Old_EV.Wld_05Old_EV:"
        L"PersistentLevel.CPP_MapGimmick_EventTrigger_1"&&read<int>(target,L"m_UniqueId")==20;
}
std::optional<int> old_town_story_trigger(UObject* target) {
    constexpr std::wstring_view level=
        L"/Game/Map/Dng/05Old/05Old_41/EV/Dng_05Old_41_01_EV.Dng_05Old_41_01_EV:PersistentLevel.";
    const auto name=path(target);
    if(!name.starts_with(level))return {};
    const auto id=read<int>(target,L"m_UniqueId");
    const auto actor=std::wstring_view(name).substr(level.size());
    if((id==2&&actor==L"BP_MapGimmick_EventTrigger_C_2")||
       (id==3&&actor==L"BP_MapGimmick_EventTrigger_C_3")||
       (id==4&&actor==L"BP_MapGimmick_EventTrigger_C_4"))return id;
    return {};
}
bool water_shrine_bridge_exit(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_28"&&
        read<int>(target,L"m_UniqueId")==26;
}
bool amore_north_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_26"&&
        read<int>(target,L"m_UniqueId")==25;
}
bool amore_south_exit(UObject* target) {
    return path(target)==L"/Game/Map/Town/05Old/05Old_21/GD/Town_05Old_21_01_GD.Town_05Old_21_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_0"&&read<int>(target,L"m_UniqueId")==15;
}
bool olderion_world_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_21"&&
        read<int>(target,L"m_UniqueId")==19;
}
bool mozul_world_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_35"&&
        read<int>(target,L"m_UniqueId")==31;
}
bool kolobos_world_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_18"&&
        read<int>(target,L"m_UniqueId")==16;
}
bool wind_shrine_world_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_20"&&
        read<int>(target,L"m_UniqueId")==18;
}
bool dwarven_forge_south_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_7"&&
        read<int>(target,L"m_UniqueId")==10;
}
constexpr auto thunderclap_high_gate=
    L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_10";
bool thunderclap_high_entrance(UObject* target) {
    return path(target)==thunderclap_high_gate&&read<int>(target,L"m_UniqueId")==7;
}
bool thunderclap_lower_exit(UObject* target) {
    return path(target)==L"/Game/Map/Dng/04Dir/04Dir_40/GD/Dng_04Dir_40_01_GD.Dng_04Dir_40_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_3"&&read<int>(target,L"m_UniqueId")==2;
}
std::optional<Vec3> thunderclap_collectible_approach(UObject* target) {
    constexpr std::wstring_view level=L"/Game/Map/Dng/04Dir/04Dir_40/GD/"
        L"Dng_04Dir_40_01_GD.Dng_04Dir_40_01_GD:PersistentLevel.";
    const auto name=path(target);
    if(!name.starts_with(level))return {};
    const auto actor=std::wstring_view(name).substr(level.size());
    const auto id=read<int>(target,L"m_UniqueId");
    if(id==22&&actor==L"BP_MapGimmick_FieldItem_Medal_C_10")return Vec3{5736.,6582.,407.054};
    if(id==17&&actor==L"BP_MapGimmick_TreasureBox_C_1")return Vec3{3160.,-3800.,1209.753};
    return {};
}
std::optional<Vec3> zoldaad_world_approach(UObject* target) {
    constexpr std::wstring_view prefix=L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_";
    const auto name=path(target);
    if(!name.starts_with(prefix))return {};
    const auto suffix=std::wstring_view(name).substr(prefix.size());
    const auto id=read<int>(target,L"m_UniqueId");
    if(id==32&&suffix==L"36")return Vec3{-6693,7525,66.4};
    if(id==33&&suffix==L"38")return Vec3{-8872,13344,43.3};
    if(id==34&&suffix==L"37")return Vec3{-10182,18423,769.74};
    return {};
}
bool zoldaad_tunnel_exit(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_42/GD/Dng_06Zol_42_01_GD.Dng_06Zol_42_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_3"&&read<int>(target,L"m_UniqueId")==2;
}
bool zoldaad_factory_hall_gate(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_41/GD/Dng_06Zol_41_01_GD.Dng_06Zol_41_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_8"&&read<int>(target,L"m_UniqueId")==5;
}
bool zoldaad_factory_pedestal_conveyor(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_41/GD/Dng_06Zol_41_01_GD.Dng_06Zol_41_01_GD:"
        L"PersistentLevel.BP_MapGimmickJumpPoint_Walk_001_C_36"&&read<int>(target,L"m_UniqueId")==13;
}
bool zoldaad_factory_gimmick(UObject* target,int id,const wchar_t* type) {
    return is(target,type)&&read<int>(target,L"m_UniqueId")==id&&
        path(actor_world(target))==L"/Game/Map/Dng/06Zol/06Zol_41/Dng_06Zol_41_PL.Dng_06Zol_41_PL";
}
bool zoldaad_factory_maze_pedestal(UObject* target) {
    return zoldaad_factory_gimmick(target,54,L"/Script/mucha.CPP_MapGimmick_Switch");
}
bool zoldaad_factory_upper_ladder(UObject* target,Vec3 goal) {
    return goal.z>2000.&&zoldaad_factory_gimmick(target,30,L"/Script/mucha.CPP_MapGimmickLadder");
}
bool zoldaad_factory_west_ladder(UObject* target,Vec3 goal) {
    return goal.z>600.&&zoldaad_factory_gimmick(target,31,L"/Script/mucha.CPP_MapGimmickLadder");
}
bool zoldaad_factory_west_pedestal(UObject* target,int id) {
    return zoldaad_factory_gimmick(target,id,L"/Script/mucha.CPP_MapGimmick_Switch");
}
bool zoldaad_factory_generator(UObject* target) {
    return zoldaad_factory_gimmick(target,28,L"/Script/mucha.CPP_MapGimmick_EventTrigger");
}
bool zoldaad_factory_bridge_return(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_41/GD/Dng_06Zol_41_01_GD.Dng_06Zol_41_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_10"&&read<int>(target,L"m_UniqueId")==0;
}
bool zoldaad_dungeon_castle_exit(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_43/GD/Dng_06Zol_43_01_GD.Dng_06Zol_43_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_23"&&read<int>(target,L"m_UniqueId")==13;
}
bool zoldaad_throne_approach(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_44/EV/Dng_06Zol_44_01_EV.Dng_06Zol_44_01_EV:"
        L"PersistentLevel.BP_MapGimmick_EventTrigger_C_2"&&read<int>(target,L"m_UniqueId")==9;
}
bool zoldaad_roof_exit(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_44/GD/Dng_06Zol_44_01_GD.Dng_06Zol_44_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_5"&&read<int>(target,L"m_UniqueId")==5;
}
bool zoldaad_captain_approach(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_44/EV/Dng_06Zol_44_01_EV.Dng_06Zol_44_01_EV:"
        L"PersistentLevel.CPP_MapGimmick_EventTrigger_1"&&read<int>(target,L"m_UniqueId")==6;
}
bool zoldaad_captain_exit(UObject* target) {
    return path(target)==L"/Game/Map/Dng/06Zol/06Zol_44/GD/Dng_06Zol_44_01_GD.Dng_06Zol_44_01_GD:"
        L"PersistentLevel.BP_MapGimmick_TriggerDoor003_C_3"&&read<int>(target,L"m_UniqueId")==19;
}
struct SlidingDoorApproach {
    Vec3 approach,entry;
    ActivationBox corridor;
    const char* failure;
};
std::optional<SlidingDoorApproach> sliding_door_approach(UObject* target) {
    if(dilmagia_shipyard_gate(target))return SlidingDoorApproach{{11170,0,2.15},{11273,0,2.15},
        {{11050,0,2.15},{440,210,100},0},"The Shipyard gate approach could not be measured."};
    if(zoldaad_factory_hall_gate(target))return SlidingDoorApproach{{3255,1900,2.15},{3680,1900,2.15},
        {{3480,1900,2.15},{290,245,100},0},"The factory door approach could not be measured."};
    if(zoldaad_captain_approach(target))return SlidingDoorApproach{chapter_four::captain_hall_landing,{30334,5587,1182.15},
        {{29870,5600,1182.15},{630,265,140},0},"The captain's door approach could not be measured."};
    return {};
}
bool waterfall_south_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_22"&&
        read<int>(target,L"m_UniqueId")==20;
}
constexpr Vec3 waterfall_south_road{2020,-418.15,-24.85};
bool cave_world_south_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_25"&&
        read<int>(target,L"m_UniqueId")==22;
}
bool cave_world_north_entrance(UObject* target) {
    return path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_27"&&
        read<int>(target,L"m_UniqueId")==23;
}
bool water_shrine_world(UObject* actor) {
    return path(actor_world(actor))==L"/Game/Map/Dng/05Old/05Old_44/Dng_05Old_44_PL.Dng_05Old_44_PL";
}
bool shrine_or_cave_chest(UObject* pawn,UObject* target) {
    auto* world=actor_world(pawn);
    return actor_world(target)==world&&is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox")&&
        (wind_shrine_world(world)||water_shrine_world(pawn)||
            path(world)==L"/Game/Map/Dng/05Old/05Old_40/Dng_05Old_40_PL.Dng_05Old_40_PL");
}
bool cave_of_waters_shard(UObject* target) {
    return is(target,L"/Script/mucha.CPP_MapGimmick_FieldItem")&&read<int>(target,L"m_UniqueId")==38&&
        path(target)==L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:"
                      L"PersistentLevel.BP_MapGimmick_FieldItem_Medal_C_1";
}
std::optional<int> water_shrine_dry_passage(UObject* target) {
    if(!is(target,L"/Script/mucha.CPP_MapTransitionTrigger")||!water_shrine_world(target))return {};
    const auto id=read<int>(target,L"m_UniqueId");
    return id&&(*id==4||*id==10||*id==11||*id==15||*id==16||*id==17)?id:std::nullopt;
}
bool shrine_crate_push_goal(UObject* target,Vec3 goal) {
    if(!is(target,L"/Script/mucha.CPP_MapGimmick_PushObject")||read<int>(target,L"m_UniqueId")!=45||
       !water_shrine_world(target)||read<unsigned char>(target,L"m_IsInterctToMove")!=0)return false;
    const auto crate=tracked_actor_position(target);
    const auto push=crate?chapter_three::shrine_crate_push_side(*crate):std::nullopt;
    return push&&std::hypot(push->x-goal.x,push->y-goal.y,push->z-goal.z)<=5.;
}
bool shrine_water_switch(UObject* target,int id) {
    return is(target,L"/Script/mucha.CPP_MapGimmick_Switch")&&read<int>(target,L"m_UniqueId")==id&&
        water_shrine_world(target);
}
bool shrine_basin_boat(UObject* target) {
    return is(target,L"/Script/mucha.CPP_MapGimmick_Object_Raft")&&read<int>(target,L"m_UniqueId")==70&&
        water_shrine_world(target);
}
bool shrine_lower_save_point(UObject* target) {
    return is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint")&&read<int>(target,L"m_UniqueId")==9&&
        water_shrine_world(target);
}
bool shrine_tower_ladder_base(UObject* target,Vec3 destination) {
    return is(target,L"/Script/mucha.CPP_MapGimmickLadder")&&read<int>(target,L"m_UniqueId")==76&&
        water_shrine_world(target)&&std::hypot(destination.x+740.,destination.y-12260.,destination.z-145.)<=5.;
}
bool shrine_lower_ladder_top(UObject* target,Vec3 destination) {
    return is(target,L"/Script/mucha.CPP_MapGimmickLadder")&&read<int>(target,L"m_UniqueId")==1&&
        water_shrine_world(target)&&std::hypot(destination.x+475.,destination.y-31050.,destination.z+2600.)<=5.;
}
bool zoldaad_capital_street(UObject* actor) {
    return path(actor_world(actor))==L"/Game/Map/Town/06Zol/06Zol_01/Town_06Zol_01_PL.Town_06Zol_01_PL";
}
bool zoldaad_slums_timetable(UObject* actor) {
    return path(actor)==L"/Game/Map/Town/06Zol/06Zol_05/EV/Town_06Zol_05_01_EV.Town_06Zol_05_01_EV:"
        L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_1"&&read<int>(actor,L"m_UniqueId")==0;
}
bool felicitas_world(UObject* world) {
    return path(world)==L"/Game/Map/Town/03Kol/03Kol_20/Town_03Kol_20_PL.Town_03Kol_20_PL";
}
bool town_world(UObject* world) {return path(world).starts_with(L"/Game/Map/Town/");}
constexpr ActivationBox kol_street{{8110.,6650.,-50.},{2280.,2950.,250.},0.};
constexpr ActivationBox felicitas_street{{-3290.,-900.,120.},{2440.,3000.,245.},0.};
std::optional<ActivationBox> felicitas_floor(Vec3 feet) {
    // The shops and houses share the persistent level at separate heights.
    // Keep each collision search on the player's current street or room.
    constexpr std::array floors{
        felicitas_street,
        ActivationBox{{-3350.,155.,850.},{1450.,1300.,220.},0.},
        ActivationBox{{-2850.,-3400.,850.},{575.,1500.,220.},0.},
        ActivationBox{{-1115.,3945.,3030.},{1280.,1280.,165.},0.},
        ActivationBox{{-1115.,3945.,5030.},{1280.,1280.,165.},0.},
        ActivationBox{{-1115.,3945.,7030.},{1280.,1280.,165.},0.},
        ActivationBox{{-1115.,8024.,3030.},{1280.,1280.,165.},0.},
        ActivationBox{{-1115.,8004.,5030.},{1280.,1280.,165.},0.},
    };
    for(const auto& floor:floors)if(inside_box(floor,feet))return floor;
    return {};
}
std::optional<ActivationBox> nearby_town_floor(Vec3 start,Vec3 target,double scale) {
    const Vec3 span{std::abs(target.x-start.x),std::abs(target.y-start.y),std::abs(target.z-start.z)};
    if(std::hypot(span.x,span.y)>scale*48.||span.z>scale*4.)return {};
    // Native routes still handle longer trips and separated town floors. Keep
    // the capsule search around this pair of positions and check support live.
    return ActivationBox{{(start.x+target.x)*.5,(start.y+target.y)*.5,(start.z+target.z)*.5},
        {span.x*.5+scale*5.,span.y*.5+scale*5.,span.z*.5+scale*2.},0.};
}
std::optional<ActivationBox> story_walkway(UObject* target,Vec3 feet) {
    // These approaches have walkable collision beyond the registered mesh.
    // Scope the live sweep to the traversed parts of each map.
    const auto target_path=path(target);
    if(target_path==L"/Game/Map/Wld/11Adr/EV/Wld_11Adr_EV.Wld_11Adr_EV:"
        L"PersistentLevel.BP_MapUnit_NPC_Field_C_1"&&read<int>(target,L"m_UniqueId")==8) {
        const ActivationBox crater_floor{{-21525,20345,-185},{420,390,140},0};
        if(inside_box(crater_floor,feet))return crater_floor;
    }
    if(waterfall_first_passage(target)) {
        const ActivationBox walkway{{950,5950,15},{1700,1250,160},0};
        if(inside_box(walkway,feet))return walkway;
    }
    if(target_path==L"/Game/Map/Dng/05Old/05Old_41/EV/Dng_05Old_41_01_EV.Dng_05Old_41_01_EV:"
        L"PersistentLevel.BP_MapGimmick_EventTrigger_C_1") {
        const ActivationBox stairs{{0,-2100,-300},{650,2600,430},0};
        if(inside_box(stairs,feet))return stairs;
    }
    if(zoldaad_capital_street(target)) {
        // The only baked polygons in this map belong to the inn interior.
        const ActivationBox street{{1740,-1050,30},{2570,2150,240},0};
        if(inside_box(street,feet))return street;
    }
    if(zoldaad_slums_timetable(target)) {
        const ActivationBox platform{{360.,-420.,60.},{650.,720.,160.},0.};
        if(inside_box(platform,feet))return platform;
    }
    if(is_town_ladder(target)&&target_path.starts_with(L"/Game/Map/Town/01Gra/01Gra_22/GD/")) {
        constexpr ActivationBox landing{{-11190.,5800.,1185.},{440.,230.,115.},0.};
        if(inside_box(landing,feet))return landing;
    }
    if(is(target,L"/Script/mucha.CPP_MapTransitionTrigger")&&
       path(actor_world(target))==L"/Game/Map/Dng/06Zol/06Zol_45/Dng_06Zol_45_PL.Dng_06Zol_45_PL") {
        const ActivationBox gate_road{{950,0,160},{2300,490,330},0};
        if(inside_box(gate_road,feet))return gate_road;
    }
    return {};
}
enum class PassageMap {Other,Mitra,Shrine};
PassageMap passage_map(UObject* pawn) {
    const auto world=path(actor_world(pawn));
    if(world==L"/Game/Map/Town/01Gra/01Gra_20/Town_01Gra_20_PL.Town_01Gra_20_PL")return PassageMap::Mitra;
    if(world==L"/Game/Map/Dng/01Gra/01Gra_40/Dng_01Gra_40_PL.Dng_01Gra_40_PL")return PassageMap::Shrine;
    return PassageMap::Other;
}
bool separate_walking_room(PassageMap map,int from,int to) {
    if(from==to)return false;
    if(map==PassageMap::Shrine)return from==4||to==4;
    const auto indoor=[](int id){return id>=2&&id<=9;};
    return map==PassageMap::Mitra&&(indoor(from)||indoor(to));
}
std::optional<ActivationBox> inn_floor(UObject* pawn) {
    if(passage_map(pawn)!=PassageMap::Mitra)return {};
    const auto section=capture_walking_section(pawn,false);
    // The shipped inn ground floor has no Recast polygons on either mesh.
    return section&&section->id==2?std::optional{section->bounds}:std::nullopt;
}
bool mobliz_world(UObject* pawn) {
    return path(actor_world(pawn))==L"/Game/Map/Dng/04Dir/04Dir_41/Dng_04Dir_41_PL.Dng_04Dir_41_PL";
}
bool sian_world(UObject* world) {
    return path(world)==L"/Game/Map/Town/09Pha/09Pha_01/Town_09Pha_01_PL.Town_09Pha_01_PL";
}
constexpr ActivationBox sian_streets{{-150.,0.,220.},{2620.,2840.,330.},0.};
AreaRouteProbes::LiftPoses mobliz_lift_poses(UObject* pawn) {
    AreaRouteProbes::LiftPoses poses;
    if(!mobliz_world(pawn))return poses;
    auto* world=actor_world(pawn);
    for(auto* lift:find(L"CPP_MapGimmick_Elevator_Interact")) {
        if(actor_world(lift)!=world)continue;
        auto* platform=object(lift,L"m_pStaticMeshComponent");
        const auto point=getter<Vec3>(platform,L"K2_GetComponentLocation");
        if(point&&finite(*point))poses.emplace(path(lift),std::array{point->x,point->y,point->z});
    }
    return poses;
}
bool mobliz_service_lift_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/04Dir/04Dir_44/Dng_04Dir_44_PL.Dng_04Dir_44_PL";
}
std::optional<ActivationBox> wind_walkable_floor(UObject* pawn,UObject* target,Vec3 feet) {
    auto* world=actor_world(pawn);
    if(!wind_shrine_world(world)||actor_world(target)!=world)return {};
    const auto id=read<int>(target,L"m_UniqueId");
    if(!id)return {};
    constexpr ActivationBox high_landing{{13600.,37700.,5210.},{620.,1350.,170.},0.};
    if(*id==58&&is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox")&&inside_box(high_landing,feet))
        return high_landing;
    constexpr ActivationBox ring{{10400.,40000.,1210.},{870.,640.,130.},0.};
    if(*id==61&&is(target,L"/Script/mucha.CPP_MapGimmick_FieldItem")&&inside_box(ring,feet))
        return ring;
    if(!is(target,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact"))return {};
    const auto dock=getter<Vec3>(target,L"K2_GetActorLocation");
    if(!dock||!finite(*dock))return {};
    ActivationBox corridor;
    Vec3 expected;
    switch(*id) {
    case 68:
        expected={8000,41330,1992};
        corridor={{10450,41900,2150},{3950,2300,760},0};
        break;
    case 70:
        expected={11630,38600,1592};
        corridor={{12050,37750,1480},{2250,1500,405},0};
        break;
    case 72:
        expected={13600,37000,5201};
        corridor=high_landing;
        break;
    case 73:
        expected={10400,40200,1203};
        corridor={{10020,40200,1250},{1400,1050,280},0};
        break;
    case 74:
        expected={14024,43404,dock->z>4000?4802.:2804.};
        corridor={{14024,42890,expected.z+8},{760,1220,260},0};
        break;
    case 41:
        expected={17585,40201,5602};
        corridor={{13900,41500,5220},{4100,2450,620},0};
        break;
    default:return {};
    }
    if(std::hypot(dock->x-expected.x,dock->y-expected.y)>80||std::abs(dock->z-expected.z)>45)return {};
    // The walkway and the docked platform can be separate Recast islands.
    // Keep the physical boarding corridor on the surveyed deck only.
    return inside_box(corridor,feet)?std::optional{corridor}:std::nullopt;
}
std::optional<ActivationBox> mobliz_walkable_floor(UObject* pawn,UObject* target,Vec3 feet) {
    if(!target||!mobliz_world(pawn)||actor_world(target)!=actor_world(pawn))return {};
    const auto id=read<int>(target,L"m_UniqueId");
    if(!id)return {};
    const bool event=is(target,L"/Script/mucha.CPP_MapGimmick_EventTrigger");
    const bool lift=is(target,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact");
    const bool pedestal=is(target,L"/Script/mucha.CPP_MapGimmick_CallSwitch");
    const bool lever=is(target,L"/Script/mucha.CPP_MapGimmick_Switch");
    const bool gate=is(target,L"/Script/mucha.CPP_MapTransitionTrigger");
    const bool memo=*id==8&&requires_checked_interaction_box(target);
    const bool item=is(target,L"/Script/mucha.CPP_MapGimmick_FieldItem");
    const bool chest=is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox");
    const bool save=is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint");
    const bool pot=*id==85&&requires_checked_interaction_box(target);
    // The middle and upper walkways meet at ordinary stairs and can be
    // missing from the navmesh. The factory and treasure pit require lifts.
    // Coordinates bound the candidate search, not whether an edge is safe.
    if((event&&(*id==46||*id==48||*id==84))||(lift&&(*id==61||*id==73||*id==81||*id==82||*id==83))||
       (pedestal&&(*id==14||*id==19||*id==21||*id==22))||(lever&&(*id==52||*id==54||(*id>=63&&*id<=67)))||
       memo||item||chest||save||pot||is_mobliz_ladder(target)) {
        const ActivationBox decks{{3150,12400,1250},{5000,4950,560},0};
        if(inside_box(decks,feet))return decks;
    }
    if((gate&&(*id==4||*id==9))||(event&&*id==47)||(lift&&(*id==72||*id==73||*id==81||*id==82))||
       (pedestal&&(*id==9||*id==11||*id==13||*id==20))) {
        const ActivationBox factory{{-550,10950,0},{3100,3600,400},0};
        if(inside_box(factory,feet))return factory;
    }
    if((gate&&(*id==0||*id==5))||(event&&*id==49)||item||save) {
        const ActivationBox entrance{{1290,-2590,0},{2900,3650,400},0};
        if(inside_box(entrance,feet))return entrance;
    }
    if(chest||(lift&&*id==61)||(pedestal&&*id==10)) {
        const ActivationBox pit{{4750,15200,300},{900,490,400},0};
        if(inside_box(pit,feet))return pit;
    }
    return {};
}
constexpr ActivationBox laboratory_west_passage{{670.,-6540.,17.},{280.,270.,90.},0};
constexpr ActivationBox sandworm_hunt_corner{{-14620.,16425.,640.},{260.,170.,75.},0.};

bool leaves_wall_contact(const CapsuleSweep& sweep,const CapsuleSweep::Contact& contact) {
    if(!contact.penetrating||std::abs(contact.normal.z)>.1)return false;
    auto* world=actor_world(sweep.pawn);
    const bool lab=inside_box(laboratory_west_passage,contact.from)&&
        path(world)==L"/Game/Map/Dng/08Gro/08Gro_40/Dng_08Gro_40_PL.Dng_08Gro_40_PL";
    if(!lab&&!(world_map(world)&&inside_box(sandworm_hunt_corner,contact.from))&&
       !(sian_world(world)&&inside_box(sian_streets,contact.from)))return false;
    const auto feet=controlled_agent_position(sweep.pawn);
    if(!feet||std::hypot(feet->x-contact.from.x,feet->y-contact.from.y,feet->z-contact.from.z)>.01)return false;
    const auto dx=contact.to.x-contact.from.x,dy=contact.to.y-contact.from.y;
    const auto distance=std::hypot(dx,dy);
    if(distance<=0||distance>sweep.radius||dx*contact.normal.x+dy*contact.normal.y<distance*.6)return false;
    const auto standing=sweep.trace(contact.to,contact.to);
    if(!standing||standing->blocking)return false;
    // The original rounded pose can overlap the wall by a few centimetres.
    // The same capsule must be clear from the new pose back to that contact.
    CapsuleSweep::Obstacle leaving{},returning{};
    const auto forward=sweep.trace(contact.from,contact.to,&leaving);
    if(!forward||!forward->penetrating||!leaving.component)return false;
    const auto reverse=sweep.trace(contact.to,contact.from,&returning);
    return reverse&&!reverse->penetrating&&(!reverse->blocking||
        (returning.component==leaving.component&&distance*(1.-returning.fraction)<=sweep.radius*.125));
}

bool water_shrine_stair_step(Vec3 from,Vec3 to) {
    // The two stair runs double back between the basin floor and the east pedestal.
    constexpr ActivationBox lower{{1700,15320,202},{180,470,115},0};
    constexpr ActivationBox upper{{2050,14815,402},{165,930,115},0};
    return (inside_box(lower,from)&&inside_box(lower,to))||
        (inside_box(upper,from)&&inside_box(upper,to));
}

std::optional<Vec3> room_lane(const CapsuleSweep& sweep,const ActivationBox& bounds,Vec3 from,Vec3 to,double scale,
        std::size_t* remaining_probes=nullptr,std::string* diagnostic=nullptr,std::vector<Vec3>* lane_turns=nullptr,
        AreaRouteProbes* browse_probes=nullptr,WalkingLegProgress* progress=nullptr) {
    if(!inside_box(bounds,from)||!inside_box(bounds,{to.x,to.y,from.z}))return {};
    if(remaining_probes&&2.*std::ceil(std::hypot(to.x-from.x,to.y-from.y)/(.2*scale))>*remaining_probes)return {};
    std::optional<CapsuleSweep::Contact> contact;
    auto live=sweep.ground_probe(&contact);
    if(browse_probes&&!progress)live=browse_probes->bound(std::move(live),true);
    const bool siren=siren_tower_world(actor_world(sweep.pawn));
    const bool water_shrine=water_shrine_world(sweep.pawn);
    const bool library=arcane_library_world(sweep.pawn);
    const auto permit=[&] {
        if(progress&&!browse_probes->permit_probe())return false;
        if(!remaining_probes)return true;
        if(!*remaining_probes)return false;
        --*remaining_probes;
        return true;
    };
    const GroundProbe local{
        [&](Vec3 a,Vec3 b)->std::optional<bool>{
            auto blocked=permit()?live.blocked(a,b):std::nullopt;
            if(blocked==true&&contact&&leaves_wall_contact(sweep,*contact))blocked=false;
            if(diagnostic&&(!blocked||*blocked))
                *diagnostic="sweep "+coordinates(a)+" to "+coordinates(b)+
                    (contact?" normal="+coordinates(contact->normal)+" penetrating="+std::to_string(contact->penetrating):"");
            return blocked;
        },
        [&](Vec3 point)->std::optional<Vec3>{
            const auto floor=permit()?live.project(point):std::nullopt;
            if(diagnostic)*diagnostic="floor "+coordinates(point)+" result="+(floor?coordinates(*floor):"unavailable");
            return floor&&inside_box(bounds,*floor)?floor:std::nullopt;
        },(water_shrine||library)?std::optional<double>{sweep.step_height/scale}:live.swept_floor_tolerance,
        [&](Vec3 a,Vec3 b){return (siren&&siren_stair_step(a,b))||(water_shrine&&water_shrine_stair_step(a,b))||
            (library&&chapter_five::library::at_ramp_step(a,b));}};
    const auto direct=checked_walking_leg(from,to,scale,sweep.floor_z,local,progress);
    if(direct||!lane_turns||!contact||contact->penetrating||std::abs(contact->normal.z)>.1)return direct;
    // All earlier samples passed. Search from the last verified feet so
    // the local corridor only has to go around the obstruction.
    const auto start=contact->from;
    const auto length=std::hypot(to.x-start.x,to.y-start.y)/scale;
    if(length<=.01)return {};
    PathSnapshot leg{{start,to},{},{},scale,true,false};
    const auto normal=contact->normal;
    auto bypass=checked_walking_corridor(leg,{1,0.},start,normal,sweep.radius,sweep.floor_z,
        local,length,length-.01);
    if(!bypass||bypass->rejoin+1!=bypass->path.points.size())return {};
    const auto floor=local.project(to);
    if(!floor)return {};
    const auto& points=bypass->path.points;
    if(std::hypot(start.x-from.x,start.y-from.y)>scale*.01)lane_turns->push_back(start);
    lane_turns->insert(lane_turns->end(),points.begin()+1,points.end()-1);
    return floor;
}
UObject* capsule_route_mesh(UObject* pawn,UObject* system,std::wstring_view mesh_name) {
    auto* mesh=registered_default_surface(pawn,system);
    return mesh&&path(mesh)==mesh_name?mesh:nullptr;
}
bool renew_capsule_lane(UObject* pawn,std::wstring_view mesh_name,Vec3 feet,
        std::pair<Vec3,Vec3> leg,double scale,const std::optional<ActivationBox>& room,bool manual) {
    const auto& [a,b]=leg;
    const auto length=std::hypot(b.x-a.x,b.y-a.y);
    if(length<=0)return false;
    const auto tx=(b.x-a.x)/length,ty=(b.y-a.y)/length;
    const auto offset=std::abs((feet.x-a.x)*ty-(feet.y-a.y)*tx);
    const auto left=std::hypot(b.x-feet.x,b.y-feet.y);
    if(offset>scale*.35) {
        // Manual steering often steps off the centre line on the wide
        // decks. Reuse the next bend only after sweeping all the way to it
        // from the new feet, including its floor. A blocked turn replans.
        if(!manual||!room||offset>scale*4.||left>scale*30.||!mobliz_world(pawn))return false;
        const auto sweep=capture_capsule_sweep(pawn);
        const auto end=sweep?room_lane(*sweep,*room,feet,b,scale):std::nullopt;
        return end&&std::abs(end->z-b.z)<scale*.1;
    }
    if(left<=scale*.01)return true;
    const auto part=std::min(left,scale*1.2)/left;
    const Vec3 ahead{feet.x+(b.x-feet.x)*part,feet.y+(b.y-feet.y)*part,feet.z+(b.z-feet.z)*part};
    if(room) {
        const auto sweep=capture_capsule_sweep(pawn);
        return sweep&&room_lane(*sweep,*room,feet,ahead,scale).has_value();
    }
    auto* system=nav_library(pawn);
    auto* mesh=capsule_route_mesh(pawn,system,mesh_name);
    const auto sweep=mesh?capture_capsule_sweep(pawn):std::nullopt;
    return sweep&&capsule_lane(*sweep,system,mesh,feet,ahead,scale).has_value();
}
std::optional<double> walking_tick_bound(UObject* pawn) {
    auto* world=actor_world(pawn);
    auto* level=object(world,L"PersistentLevel");
    auto* settings=object(level,L"WorldSettings");
    if(!is(settings,L"/Script/Engine.WorldSettings")||settings->GetOuterPrivate()!=level||actor_world(settings)!=world)
        return {};
    const auto time=read<float>(settings,L"TimeDilation",L"FloatProperty");
    const auto cinematic=read<float>(settings,L"CinematicTimeDilation",L"FloatProperty");
    const auto demo=read<float>(settings,L"DemoPlayTimeDilation",L"FloatProperty");
    const auto actor=read<float>(pawn,L"CustomTimeDilation",L"FloatProperty");
    if(time!=1.f||cinematic!=1.f||demo!=1.f||actor!=1.f) {
        log("NAV capsule frame clock world="+std::to_string(time.value_or(-1))+
            " cinematic="+std::to_string(cinematic.value_or(-1))+" demo="+std::to_string(demo.value_or(-1))+
            " actor="+std::to_string(actor.value_or(-1)));
        return {};
    }
    // FixupDeltaSeconds in the supported executable (0x14441ad00)
    // clamps world time to the effective-dilation-scaled frame interval.
    const auto bound=read<float>(settings,L"MaxUndilatedFrameTime",L"FloatProperty");
    const auto minimum=read<float>(settings,L"MinUndilatedFrameTime",L"FloatProperty");
    if(!bound||!std::isfinite(*bound)||*bound<=0||!minimum||!std::isfinite(*minimum)||
       *minimum<0||*minimum>*bound)return {};
    return *bound;
}
UObject* walking_mesh(UObject* pawn,UObject* system,Vec3 start);
UObject* swept_default_mesh(UObject* pawn,UObject* system,Vec3 feet,std::wstring_view route_mesh) {
    if(swept_default_mesh(actor_world(pawn),route_mesh)) {
        // A local capsule-checked lane can run beside the baked world edge.
        // Keep the exact registered mesh which supplied its native rejoin.
        auto* alternate=registered_default_surface(pawn,system);
        return alternate&&path(alternate)==route_mesh?alternate:nullptr;
    }
    auto* preferred=walking_mesh(pawn,system,feet);
    return preferred&&path(preferred)==route_mesh?preferred:nullptr;
}
std::optional<NativeWalkingPulse> prepare_walking_pulse(UObject* pawn,std::wstring_view mesh_name,Vec3 feet,Vec3 direction,
        Vec3 waypoint,double scale,std::optional<double> checked_metres,std::wstring_view detour_mesh,
        const std::optional<ActivationBox>& room,bool room_pivot) {
    const auto travel=ground_travel(pawn);
    auto* movement=object(pawn,L"CharacterMovement");
    auto* movement_slot=property(pawn,L"CharacterMovement",L"ObjectProperty",sizeof(UObject*));
    auto* input_slot=property(pawn,L"m_InputActionValue",L"StructProperty",2*sizeof(double));
    const auto* speed_property=travel==NativeGroundTravel::SuniooIce?L"MaxFlySpeed":L"MaxWalkSpeed";
    auto* max_speed=property(movement,speed_property,L"FloatProperty",sizeof(float));
    auto* velocity_slot=property(movement,L"Velocity",L"StructProperty",sizeof(Vec3));
    auto* movement_mode=property(movement,L"MovementMode",nullptr,sizeof(unsigned char));
    auto* accumulated_input=property(pawn,L"ControlInputVector",L"StructProperty",sizeof(Vec3));
    auto* root_slot=property(pawn,L"RootComponent",L"ObjectProperty",sizeof(UObject*));
    auto* root=object(pawn,L"RootComponent");
    const auto position=is(root,L"/Script/Engine.SceneComponent")?getter<Vec3>(root,L"K2_GetComponentLocation"):std::nullopt;
    const auto threshold=read<float>(pawn,L"m_MovementInputThreshold",L"FloatProperty");
    const auto axes=walking_input_axes(pawn);
    const auto stick=axes?walking_stick(direction,*axes):std::nullopt;
    const auto interval=getter<float>(movement,L"GetComponentTickInterval");
    const auto impulse=read<Vec3>(movement,L"PendingImpulseToApply",L"StructProperty");
    const auto force=read<Vec3>(movement,L"PendingForceToApply",L"StructProperty");
    const auto launch=read<Vec3>(movement,L"PendingLaunchVelocity",L"StructProperty");
    const auto input=getter<Vec3>(pawn,L"GetPendingMovementInputVector");
    const auto gravity=getter<Vec3>(movement,L"GetGravityDirection");
    const auto zero=[](const std::optional<Vec3>& v){return v&&v->x==0&&v->y==0&&v->z==0;};
    const auto fail=[](const std::string& reason)->std::optional<NativeWalkingPulse> {
        log("NAV native walking: "+reason);return {};
    };
    if(!travel||!movement_slot||!input_slot||!max_speed||!velocity_slot||!movement_mode||!accumulated_input||!root_slot||!position||
       !finite(*position)||std::hypot(position->x-feet.x,position->y-feet.y)>scale*.001||
       !stick||!threshold||!std::isfinite(*threshold)||*threshold<0||*threshold>=1.f)
        return fail("native movement input layout unavailable");
    // Playable Movement reads the root transform's translation at +0x200.
    // Match that layout to the live reflected position before retaining it.
    const auto* position_slot=reinterpret_cast<const std::byte*>(root)+0x200;
    Vec3 root_position;
    std::memcpy(&root_position,position_slot,sizeof(root_position));
    if(!finite(root_position)||std::hypot(root_position.x-position->x,root_position.y-position->y,
       root_position.z-position->z)>scale*.001)return fail("native root translation unavailable");
    if(!interval||*interval!=0||!get_bool(movement,L"IsComponentTickEnabled"))return fail("movement tick unavailable");
    if(get_bool(pawn,L"HasAnyRootMotion",true))return fail("root motion unavailable or active");
    if(boolean(movement,L"bForceMaxAccel",true)||boolean(movement,L"bHasRequestedVelocity",true)||
       boolean(movement,L"bUseRVOAvoidance",true))return fail("native acceleration override");
    if(!zero(impulse)||!zero(force)||!zero(launch))return fail("pending native force unavailable or active");
    if(!gravity||gravity->x!=0||gravity->y!=0||gravity->z!=-1)return fail("gravity direction unavailable or changed");
    if(!input||!finite(*input))return fail("pending input unavailable");
    if(!zero(input)&&!owns_native_walking_input(pawn,*input))return NativeWalkingPulse{};
    const auto velocity=read<Vec3>(movement,L"Velocity",L"StructProperty");
    const auto acceleration=getter<float>(movement,L"GetMaxAcceleration");
    const auto braking=getter<float>(movement,L"GetMaxBrakingDeceleration");
    const auto tick=walking_tick_bound(pawn);
    const auto positive=[](const auto& v){return v&&std::isfinite(*v)&&*v>0;};
    if(!velocity||!finite(*velocity)||!positive(acceleration)||!positive(braking)||!positive(tick))
        return fail("kinematics velocity="+std::to_string(velocity.has_value())+
            " acceleration="+std::to_string(acceleration.value_or(-1))+" braking="+std::to_string(braking.value_or(-1))+
            " tick="+std::to_string(tick.value_or(-1)));
    const auto speed=std::hypot(velocity->x,velocity->y);
    const auto side_speed=std::abs(velocity->x*direction.y-velocity->y*direction.x);
    // Let the previous leg's velocity settle before proving a new heading.
    // A probe for the new leg during this coast can cut across the corner.
    if(speed>scale*.001&&((velocity->x*direction.x+velocity->y*direction.y)<=0||
       side_speed>scale*.001))return NativeWalkingPulse{};
    const auto left=std::hypot(waypoint.x-feet.x,waypoint.y-feet.y);
    if(!std::isfinite(left))return NativeWalkingPulse{};
    const auto verified=checked_metres?std::min(left,*checked_metres*scale):left;
    auto lane=verified;
    // A held detour turn can otherwise stop short forever: braking reserves a
    // fraction of the remaining approach, then the input dead zone takes over.
    // Find a little runway through the pivot using the live feet and capsule.
    // The route follower still independently verifies the new heading.
    if((room_pivot||!detour_mesh.empty())&&left>scale*.0001&&left<=scale*.04&&speed<=scale*.001) {
        auto* system=room_pivot?nullptr:nav_library(pawn);
        auto* mesh=system?swept_default_mesh(pawn,system,feet,detour_mesh):nullptr;
        const auto sweep=mesh||room_pivot?capture_capsule_sweep(pawn):std::nullopt;
        const auto check=swept_default_mesh(actor_world(pawn),detour_mesh)?swept_capsule_lane:capsule_lane;
        if(sweep)for(const double extension:{.05,.03,.015}) {
            const auto distance=left+scale*extension;
            const Vec3 beyond{feet.x+direction.x*distance,feet.y+direction.y*distance,waypoint.z};
            if(distance-std::min(scale*.04,distance*.2)>left+scale*.001&&
               (room_pivot?room_lane(*sweep,*room,feet,beyond,scale):check(*sweep,system,mesh,feet,beyond,scale))) {
                lane=distance;
                log("NAV detour pivot runway from="+coordinates(feet)+" pivot="+coordinates(waypoint)+
                    " clearance_cm="+std::to_string(distance));
                break;
            }
        }
    }
    if(left<=scale*.01&&lane<=verified)return NativeWalkingPulse{};
    if(!mesh_name.empty()||room) {
        auto* system=room?nullptr:nav_library(pawn);
        auto* mesh=room?nullptr:capsule_route_mesh(pawn,system,mesh_name);
        const auto sweep=mesh||room?capture_capsule_sweep(pawn):std::nullopt;
        if(!sweep)return fail("current mesh or capsule profile unavailable");
        const auto jogging=boolean(pawn,L"m_IsDash");
        const auto authored=read<float>(pawn,jogging?L"m_MaxJogSpeed":L"m_MaxRunningSpeed",L"FloatProperty");
        const auto retained=read<float>(movement,speed_property,L"FloatProperty");
        if(!positive(retained))return fail("native maximum speed unavailable");
        const double preferred=std::max(*retained,positive(authored)?*authored:0.f)*(jogging?1.:.8);
        const auto stopping_distance=[&](double velocity) {
            return velocity*(*tick+velocity/(2.* *braking));
        };
        const auto runway=lane;
        const auto short_lane=std::min(runway,scale*2.);
        // The previously queued step can consume part of this lane before
        // the native walking call. Its actual distance is subtracted there.
        const auto previous_step=(speed>scale*.001||!zero(input))?std::max(speed,preferred)* *tick:0.;
        const auto desired_lane=previous_step+stopping_distance(preferred)+scale*.05;
        lane=std::min(runway,std::clamp(desired_lane,scale*2.,scale*12.));
        // The world route already used the selected mesh's live capsule
        // proof. Sweep its steering chord with the same support and step rules.
        const bool world_lane=swept_default_mesh(actor_world(pawn),mesh_name);
        const auto check=world_lane?swept_capsule_lane:capsule_lane;
        const auto clear=[&](double distance) {
            const auto z=feet.z+(waypoint.z-feet.z)*std::min(1.,distance/left);
            const Vec3 ahead{feet.x+direction.x*distance,feet.y+direction.y*distance,z};
            return room?room_lane(*sweep,*room,feet,ahead,scale).has_value():
                check(*sweep,system,mesh,feet,ahead,scale).has_value();
        };
        if(!clear(lane)) {
            if(lane<=short_lane||!clear(short_lane)) {
                // Let a world pawn settle before the follower proves the
                // turn again or replans from its new standing position.
                if(world_lane||(room&&(mobliz_world(pawn)||waterfall_world(pawn))))return NativeWalkingPulse{};
                if(room&&arcane_library_world(pawn)&&chapter_five::library::at_north_gallery_crest(feet)) {
                    // A full braking probe can span the crease at the ramp
                    // crest. Cap movement at a shorter, freshly swept run.
                    for(const double metres:{.75,.45,.25}) {
                        if(metres*scale>=short_lane||!clear(metres*scale))continue;
                        lane=metres*scale;
                        break;
                    }
                    if(lane>=short_lane&&speed>scale*.001)return NativeWalkingPulse{};
                }
                if(lane>=short_lane)
                    return fail("the steering lane is blocked from="+coordinates(feet)+" toward="+coordinates(waypoint));
            } else {
                lane=short_lane;
            }
        }
        if(stopping_distance(speed)>lane)return NativeWalkingPulse{};
    }
    std::optional<double> min_analog_speed;
    if(path(movement->GetClassPrivate())==L"/Script/Engine.CharacterMovementComponent") {
        const auto minimum=getter<float>(movement,L"GetMinAnalogSpeed");
        if(minimum&&std::isfinite(*minimum)&&*minimum>=0)min_analog_speed=*minimum;
    }
    const bool shore=*travel==NativeGroundTravel::Walking&&sunioo_ice_height(feet.z)&&
        sunioo_ice_surface(path(actor_world(pawn)),is(pawn,L"/Script/mucha.CPP_MapUnit_Player"),feet.z);
    return NativeWalkingPulse{pawn,input_slot,movement_slot,movement,max_speed,velocity_slot,movement_mode,accumulated_input,
        root_slot,root,position_slot,root_position,direction,*stick,lane-std::min(scale*.04,lane*.2),
        scale*.01,*acceleration,*braking,*tick,min_analog_speed,*travel,shore};
}
UObject* walking_mesh(UObject* pawn,UObject* system,Vec3 start) {
    if(!valid(system)||path(system->GetClassPrivate())!=L"/Script/NavigationSystem.NavigationSystemV1")return nullptr;
    auto* movement=object(pawn,L"CharacterMovement");
    auto* props=property(movement,L"NavAgentProps",L"StructProperty",56);
    auto* props_field=movement?movement->GetPropertyByNameInChain(L"NavAgentProps"):nullptr;
    if(!props||!props_field)return nullptr;
    auto& props_handle=static_cast<FStructProperty*>(props_field)->GetStruct();UScriptStruct* props_type{};
    std::memcpy(&props_type,std::addressof(props_handle),sizeof props_type);
    if(!native_metadata(props_type,NativeMetadataKind::ScriptStruct)||path(props_type)!=L"/Script/Engine.NavAgentProperties"||
       props_type->GetPropertiesSize()!=56)return nullptr;
    const auto api=direct_navigation_api();
    const auto project=unreal::native_game_address(&unreal::NativeGameBuild::navigation_project);
    const auto table=*reinterpret_cast<void***>(system);
    if(!api.select||!project||table[0x350/8]!=reinterpret_cast<void*>(api.select)||
       table[0x358/8]!=reinterpret_cast<void*>(project))return nullptr;
    stage="native navigation agent mesh selection";
    auto* mesh=static_cast<UObject*>(direct_nav::select_mesh(api,system,props,start));
    float agent_radius{},agent_height{};
    std::memcpy(&agent_radius,static_cast<std::byte*>(props)+4,4);
    std::memcpy(&agent_height,static_cast<std::byte*>(props)+8,4);
    static std::string last_selection;
    const auto selection="world="+utf8(path(actor_world(pawn)))+" selected="+(valid(mesh)?utf8(path(mesh)):"unavailable")+
        " agent_radius="+std::to_string(agent_radius)+" agent_height="+std::to_string(agent_height)+
        " main="+(object(system,L"MainNavData")?"present":"unset");
    if(selection!=last_selection){last_selection=selection;log("NAV selection "+selection);}
    if(!current_walking_mesh(pawn,system,mesh))return nullptr;
    auto* capsule=object(pawn,L"CapsuleComponent");
    if(!capsule||!is(capsule,L"/Script/Engine.CapsuleComponent")||get_object(capsule,L"GetOwner")!=pawn)return nullptr;
    const auto radius=getter<float>(capsule,L"GetScaledCapsuleRadius"),half=getter<float>(capsule,L"GetScaledCapsuleHalfHeight");
    const auto mesh_radius=read<float>(mesh,L"AgentRadius",L"FloatProperty"),mesh_height=read<float>(mesh,L"AgentHeight",L"FloatProperty");
    auto* config=property(mesh,L"NavDataConfig",L"StructProperty",136);
    auto* field=mesh->GetPropertyByNameInChain(L"NavDataConfig");
    if(!radius||!half||!mesh_radius||!mesh_height||!config||!field)return nullptr;
    auto& handle=static_cast<FStructProperty*>(field)->GetStruct();UScriptStruct* type{};
    std::memcpy(&type,std::addressof(handle),sizeof type);
    if(!native_metadata(type,NativeMetadataKind::ScriptStruct)||type_path(type)!=L"/Script/Engine.NavDataConfig"||type->GetPropertiesSize()!=136)return nullptr;
    const auto member=[&](const wchar_t* name,int offset) {
        for(auto* current=static_cast<UStruct*>(type);current;current=current->GetSuperStruct()) {
            auto* child=current->FindProperty(FName(name,FNAME_Find));
            if(child)return child->GetOffset_Internal()==offset&&child->GetSize()==4;
        }
        return false;
    };
    if(!member(L"AgentRadius",4)||!member(L"AgentHeight",8))return nullptr;
    float config_radius{},config_height{};
    std::memcpy(&config_radius,static_cast<std::byte*>(config)+4,4);std::memcpy(&config_height,static_cast<std::byte*>(config)+8,4);
    const bool fits=navmesh_supports_capsule(config_radius,config_height,*mesh_radius,*mesh_height,*radius,*half);
    static std::string previous;
    const auto diagnostic="selected="+utf8(path(mesh))+" main="+(object(system,L"MainNavData")?"present":"unset")+
        " radius="+std::to_string(*mesh_radius)+" height="+std::to_string(*mesh_height)+
        " capsule_radius="+std::to_string(*radius)+" capsule_half_height="+std::to_string(*half)+" compatible="+std::to_string(fits);
    if(diagnostic!=previous){previous=diagnostic;log("NAV mesh "+diagnostic);}
    return fits?mesh:nullptr;
}
std::optional<WalkingGroundPolicy> capture_ground_policy(UObject* pawn,double scale) {
    auto* movement=object(pawn,L"CharacterMovement");
    // On the ice the walking properties still describe the shore. Plan
    // with the same live speed and braking limits as the movement component.
    const bool ice=ground_travel(pawn)==NativeGroundTravel::SuniooIce;
    const auto speed=read<float>(movement,ice?L"MaxFlySpeed":L"MaxWalkSpeed",L"FloatProperty");
    const auto velocity=read<Vec3>(movement,L"Velocity",L"StructProperty");
    const auto braking=ice?getter<float>(movement,L"GetMaxBrakingDeceleration"):
        read<float>(movement,L"BrakingDecelerationWalking",L"FloatProperty");
    const auto friction=read<float>(movement,L"GroundFriction",L"FloatProperty");
    const auto braking_friction=read<float>(movement,L"BrakingFriction",L"FloatProperty");
    const auto factor=read<float>(movement,L"BrakingFrictionFactor",L"FloatProperty");
    if(!speed||!velocity||!finite(*velocity)||!braking||!friction||!braking_friction||!factor||
       !std::isfinite(*friction)||*friction<0||!std::isfinite(*braking_friction)||*braking_friction<0||
       !std::isfinite(*factor)||*factor<0)return {};
    return walking_ground_policy(*speed,std::hypot(velocity->x,velocity->y,velocity->z),*braking,scale);
}
constexpr ActivationBox gaberada_elder_ramp{{1370.,-990.,27.},{1120.,795.,220.},0};
constexpr ActivationBox gaberada_upper_ramp{{4780.,-3635.,289.},{730.,275.,248.},0};
constexpr ActivationBox gronoa_lower_stair_turn{{-2505.,-878.,-4190.},{155.,183.,100.},0};
enum class GroundProof { MeshFirst, CapsuleSweep, SweptTurn, CapsulePrefix };
std::optional<GroundCoverage> ordinary_ground_path(UObject* pawn,UObject* library,UObject* mesh,
        PathSnapshot& path,std::uint64_t path_id,const GroundBudget& budget,std::string& reason,std::size_t& bypass_rejoin,
        GroundProof proof=GroundProof::MeshFirst,std::size_t prefix_legs=0) {
    const auto started=std::chrono::steady_clock::now();
    const auto since=[](std::chrono::steady_clock::time_point from) {
        return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-from).count();
    };
    // Phase costs, logged only when a check holds the game thread this long.
    constexpr double slow_us=250000;
    double mesh_us{},capsule_us{},detour_us{},surface_us{};
    const auto phases=[&](double elapsed) {
        return elapsed<slow_us?std::string{}:" mesh_us="+std::to_string(mesh_us)+" capsule_us="+std::to_string(capsule_us)+
            " detour_us="+std::to_string(detour_us)+" surface_us="+std::to_string(surface_us);
    };
    const auto scale=path.world_to_metres;
    reason.clear();
    const auto fail=[&](const char* message)->std::optional<GroundCoverage>{
        reason=message;
        if(const auto elapsed=since(started);elapsed>=slow_us)
            log("NAV ground failed cost_us="+std::to_string(elapsed)+phases(elapsed)+" reason="+message);
        return {};
    };
    if(!std::isfinite(scale)||scale<=0||!path_id)return fail("The walking-ground inspection could not be prepared.");
    auto* world=actor_world(pawn);
    if(!world||!current_walking_mesh(pawn,library,mesh))return fail("The walking area changed before its ground check.");
    const bool gronoa=resonance::path(world)==L"/Game/Map/Dng/08Gro/08Gro_42/Dng_08Gro_42_PL.Dng_08Gro_42_PL";
    const auto character_slope=read<float>(object(pawn,L"CharacterMovement"),L"WalkableFloorAngle",L"FloatProperty");
    const auto floor_z=read<float>(object(pawn,L"CharacterMovement"),L"WalkableFloorZ",L"FloatProperty");
    const auto mesh_slope=read<float>(mesh,L"AgentMaxSlope",L"FloatProperty");
    const auto slope_known=[](const auto& value){return value&&std::isfinite(*value)&&*value>=0&&*value<90;};
    if(!slope_known(character_slope)||!slope_known(mesh_slope)||!floor_z||!std::isfinite(*floor_z)||
       *floor_z<0||*floor_z>1||std::abs(std::cos(*character_slope*3.14159265358979323846/180)-*floor_z)>.001)
        return fail("The character and walking mesh slope limits could not be verified.");
    auto native_budget=budget;
    native_budget.walkable_slope_degrees=std::min(*character_slope,*mesh_slope);
    static std::string previous_slopes;
    const auto slopes="character="+std::to_string(*character_slope)+" mesh="+std::to_string(*mesh_slope)+
        " effective="+std::to_string(*native_budget.walkable_slope_degrees);
    if(slopes!=previous_slopes){previous_slopes=slopes;log("NAV slopes "+slopes);}
    const Vec3 extent{scale*.02,scale*.02,scale*.10};
    GroundProbe probe;
    std::optional<std::array<Vec3,3>> obstruction;
    constexpr std::size_t max_corner_rechecks=8;
    direct_nav::SurfaceRayRetry corner_retry{scale*.025,0};
    std::size_t verified_corners=0;
    // All mesh rays of this check share one pointer validation.
    direct_nav::RaySession rays(mesh);
    bool fine_proof=false;
    probe.blocked=[&](Vec3 a,Vec3 b)->std::optional<bool> {
        if(!valid(mesh))return {};
        stage="native selected-mesh ground ray";
        Vec3 hit;
        const auto retries=corner_retry.remaining;
        const auto blocked=rays.raycast(a,b,&hit,&corner_retry);
        if(retries!=corner_retry.remaining&&blocked&&!*blocked)++verified_corners;
        if(blocked&&*blocked)obstruction=std::array{a,b,hit};
        return blocked;
    };
    // One function lookup serves every projection of this synchronous check.
    auto* const projection=projection_function(library);
    std::size_t projections=0;
    double project_us=0;
    probe.project=[&](Vec3 point)->std::optional<Vec3> {
        stage="native selected-mesh ground projection";
        const auto projection_started=std::chrono::steady_clock::now();
        const auto surface=project_navigation_with(projection,pawn,library,mesh,point,extent);
        ++projections;
        project_us+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-projection_started).count();
        return surface&&surface->on_mesh?std::optional<Vec3>{surface->position}:std::nullopt;
    };
    const auto local_budget=ground_window_budget(path,native_budget);
    if(!local_budget)return fail("The ground ahead could not be inspected.");
    const bool rechecking_bypass=bypass_rejoin!=0;
    const bool capsule_only=proof!=GroundProof::MeshFirst;
    const bool world_capsule=swept_default_mesh(world,resonance::path(mesh));
    const bool castle=capsule_only&&burning_castle_world(world);
    // The burning castle's baked route has holes in continuous, standable
    // floors. Keep the complete native route and prove each upcoming step
    // against the actual floor and character capsule.
    const bool library_capsule=capsule_only&&arcane_library_world(pawn);
    const bool corridor_capsule=world_capsule||castle||library_capsule||(capsule_only&&zoldaad_swept_walkway(world));
    const bool siren=capsule_only&&siren_tower_world(world);
    const bool grandport=grandport_world(world);
    const bool kolobos=kolobos_ruins_world(world);
    const bool mitra=resonance::path(world)==L"/Game/Map/Town/01Gra/01Gra_20/Town_01Gra_20_PL.Town_01Gra_20_PL";
    const bool gaberada=capsule_only&&
        resonance::path(world)==L"/Game/Map/Town/08Gro/08Gro_01/Town_08Gro_01_PL.Town_08Gro_01_PL";
    const bool crystal_tower=resonance::path(world)==
        L"/Game/Map/Dng/10Cry/10Cry_40/Dng_10Cry_40_PL.Dng_10Cry_40_PL";
    // Use the native capsule and floor traces where the Crystal Tower bake
    // misses a ramp surface or cuts the inside edge of the return passage.
    constexpr ActivationBox lower_chamber_ramp{{-270.,-90860.,1000.},{370.,175.,175.},0.};
    constexpr ActivationBox lower_chamber_return_ramp{{-1625.,-90857.,950.},{240.,220.,130.},0.};
    constexpr ActivationBox middle_reach_stairs{{1080.,-297660.,2880.},{905.,330.,435.},0.};
    constexpr ActivationBox middle_reach_lower_turn{{-3250.,-297045.,975.},{260.,200.,145.},0.};
    const auto middle_reach_turn_floor=[&](Vec3 feet) {
        return crystal_tower&&inside_box(middle_reach_lower_turn,feet);
    };
    const auto tower_ramp_floor=[&](Vec3 feet) {
        return middle_reach_turn_floor(feet)||(crystal_tower&&(inside_box(lower_chamber_ramp,feet)||
            inside_box(lower_chamber_return_ramp,feet)||inside_box(middle_reach_stairs,feet)));
    };
    const auto gaberada_floor=[&](Vec3 feet) {
        return gaberada&&(inside_box(gaberada_elder_ramp,feet)||inside_box(gaberada_upper_ramp,feet));
    };
    const auto on_swept_prefix=[&](Vec3 p) {
        if(proof!=GroundProof::CapsulePrefix||prefix_legs==0||prefix_legs>4||path.points.size()<=prefix_legs+1)return false;
        double total=0.;bool covered=false;
        for(std::size_t i=1;i<=prefix_legs;++i) {
            const auto a=path.points[i-1],b=path.points[i];
            const auto x=b.x-a.x,y=b.y-a.y,length=std::hypot(x,y);
            if(length<=0)return false;
            total+=length;
            const auto along=((p.x-a.x)*x+(p.y-a.y)*y)/length;
            const auto across=std::abs((p.x-a.x)*y-(p.y-a.y)*x)/length;
            covered|=along>=-scale*.02&&along<=length&&across<=scale*.02;
        }
        return covered&&total<=scale*12.;
    };
    const auto mesh_started=std::chrono::steady_clock::now();
    auto coverage=rechecking_bypass||capsule_only?std::nullopt:plan_ground_coverage(path,path_id,*local_budget,probe);
    mesh_us=since(mesh_started);
    const auto covers_rejoin=[](const GroundCoverage& ground,std::size_t rejoin) {
        return ground.end.segment>rejoin||(ground.end.segment==rejoin&&ground.end.fraction==1.);
    };
    std::size_t initial_calls=0;
    bool used_capsule=false;
    bool bypassed=false;
    std::string capsule_failure;
    const auto report_capsule_failure=[&] {
        static std::string previous;
        if(!capsule_failure.empty()&&capsule_failure!=previous) {
            previous=capsule_failure;
            log("NAV capsule surface limit "+capsule_failure);
        }
    };
    if(rechecking_bypass||capsule_only||(coverage&&(coverage->requires_surface||coverage->limit==GroundLimit::Surface||
        coverage->limit==GroundLimit::Projection||coverage->limit==GroundLimit::Obstruction))) {
        // A native string-pulled chord need not contain terrain breakpoints.
        // A ray starting on a mesh edge can also refuse a continuous floor.
        // Keep the native route and test actual support and capsule clearance
        // along its XY trace. Each supported step must still be on this mesh.
        initial_calls=coverage?coverage->native_calls:0;
        std::optional<GroundCoverage> physical;
        const auto sweep=capture_capsule_sweep(pawn);
        const auto feet=controlled_agent_position(pawn);
        auto origin=path.points.front();
        std::optional<CapsuleSweep::Contact> contact;
        const bool local_ramp=feet&&((mitra&&inside_box(mitra_weapon_stair,*feet))||tower_ramp_floor(*feet)||
            (kolobos&&kolobos_narrow_ramp_floor(*feet))||
            (grandport&&grandport_stair_step(*feet,*feet))||
            (siren&&siren_stair_step(*feet,*feet)));
        if((corridor_capsule||local_ramp)&&sweep&&feet&&
           std::hypot(feet->x-origin.x,feet->y-origin.y)<=scale*(local_ramp?.25:.05)) {
            // The baked path can differ from the road or ramp at the same
            // XY. Anchor each replan to the live floor under the character.
            const auto floor=sweep->ground_probe(&contact).project(*feet);
            if(floor&&std::abs(floor->z-feet->z)<=sweep->step_height) {
                origin=*floor;
                path.points.front()=*floor;
            }
        }
        if(sweep&&feet&&std::hypot(feet->x-origin.x,feet->y-origin.y)<=scale*2&&std::abs(feet->z-origin.z)<=sweep->step_height) {
            const auto live=sweep->ground_probe(&contact);
            const auto approach=checked_walking_leg(*feet,origin,scale,sweep->floor_z,live);
            if(approach&&std::abs(approach->z-origin.z)<=sweep->step_height) {
                std::size_t mesh_projections=0;
                auto last_supported=*approach;
                GroundProbe floor{[&](Vec3 a,Vec3 b)->std::optional<bool> {
                    const auto blocked=live.blocked(a,b);
                    if(blocked&&!*blocked)last_supported=b;
                    return blocked;
                },[&](Vec3 point)->std::optional<Vec3> {
                    const auto support=live.project(point);
                    if(!support) {capsule_failure="floor support missing at "+coordinates(point);return {};}
                    // Sweep the actual surface when the bake differs from
                    // the road or stairs. The route and rejoin are native.
                    if(corridor_capsule||on_swept_prefix(point)||gaberada_floor(*support)||
                       olderion_plaza_floor(world,*support)||tower_ramp_floor(*support)||
                       (siren&&(siren_stair_step(last_supported,*support)||siren_dock_step(last_supported,*support)))||
                       (grandport&&grandport_stair_step(last_supported,*support))||
                       (mitra&&inside_box(mitra_weapon_stair,*support))||
                       (gronoa&&inside_box(gronoa_lower_stair_turn,last_supported)&&
                           inside_box(gronoa_lower_stair_turn,*support)))return support;
                    ++mesh_projections;
                    // This ramp's baked edge sits above the live floor, and
                    // the player can walk a few centimetres beside that edge.
                    // Require the exact live floor profile and a nearby native polygon.
                    const bool kolobos_floor=kolobos&&kolobos_narrow_ramp_floor(*support);
                    if(!capsule_floor_on_mesh(*sweep,library,mesh,*support,scale,
                            kolobos_floor?.06:.02,kolobos_floor?.15:0.)) {
                        capsule_failure="supported floor outside native mesh at "+coordinates(*support);return {};
                    }
                    return support;
                },sweep->step_height/scale,[&](Vec3 a,Vec3 b) {
                    return (gaberada_floor(a)&&gaberada_floor(b))||
                        (middle_reach_turn_floor(a)&&middle_reach_turn_floor(b))||
                        (grandport&&grandport_stair_step(a,b))||
                        (siren&&siren_stair_step(a,b))||
                        (library_capsule&&chapter_five::library::at_ramp_step(a,b))||
                        (castle&&inside_box(castle_west_stair,a)&&inside_box(castle_west_stair,b));
                }};
                auto physical_budget=native_budget;physical_budget.follow_surface=true;
                const auto verify=[&](const PathSnapshot& candidate)->std::optional<GroundCoverage> {
                    const auto funded=surface_window_budget(candidate,physical_budget);
                    if(!funded)return {};
                    last_supported=*approach;
                    contact.reset();
                    capsule_failure.clear();
                    auto checked=plan_ground_coverage(candidate,path_id,*funded,floor);
                    if(checked&&checked->limit==GroundLimit::Obstruction&&contact) {
                        capsule_failure="capsule contact at "+coordinates(contact->from)+" to "+coordinates(contact->to)+
                            " normal="+coordinates(contact->normal)+" penetrating="+std::to_string(contact->penetrating);
                        checked->penetrating_contact=contact->penetrating;
                    }
                    return checked;
                };
                const auto capsule_started=std::chrono::steady_clock::now();
                physical=verify(path);
                capsule_us=since(capsule_started);
                const bool plaza_corner=contact&&!contact->penetrating&&olderion_plaza_floor(world,contact->from);
                const bool extend=(proof==GroundProof::CapsuleSweep&&world_capsule)||library_capsule||plaza_corner;
                const unsigned repairs=extend?3:rechecking_bypass||proof==GroundProof::SweptTurn||proof==GroundProof::CapsulePrefix?0:1;
                // Bound speculative collision checks on the game thread.
                // The accepted path still gets the full ground verification.
                std::size_t repair_probes=512,corridor_probes=1024;
                const auto budgeted_floor=[&floor](std::size_t& probes) {
                    const auto spend=[left=&probes]() {
                        if(!*left)return false;
                        --*left;
                        return true;
                    };
                    return GroundProbe{
                        [&floor,spend](Vec3 a,Vec3 b){return spend()?floor.blocked(a,b):std::nullopt;},
                        [&floor,spend](Vec3 point){return spend()?floor.project(point):std::nullopt;},
                        floor.swept_floor_tolerance};
                };
                const auto search=budgeted_floor(repair_probes),corridor=budgeted_floor(corridor_probes);
                const auto detour_started=std::chrono::steady_clock::now();
                for(unsigned attempt=0;attempt<repairs&&physical;++attempt) {
                    if(physical->limit!=GroundLimit::Obstruction&&physical->limit!=GroundLimit::Projection)break;
                    if(bypass_rejoin&&!covers_rejoin(*physical,bypass_rejoin))break;
                    // Keep walking the swept prefix while the next obstacle is
                    // distant. Repeated speculative searches behind a retained
                    // detour can stall input for several frames.
                    if(extend&&rechecking_bypass&&physical->metres>3.5)break;
                    // A checked detour may end immediately before another
                    // wall. Extend it only after its old rejoin is still clear.
                    const auto failure=capsule_failure;
                    const auto progress=extend?horizontal_arc_metres(path,physical->end):std::nullopt;
                    const auto lookahead=progress?physical_budget.horizon_metres-*progress-2.*sweep->radius/scale:0.;
                const auto from=last_supported,normal=contact&&!contact->penetrating?contact->normal:Vec3{};
                    const auto obstructed_metres=contact&&!contact->penetrating?
                        std::hypot(contact->to.x-contact->from.x,contact->to.y-contact->from.y)/scale:
                        physical_budget.spacing_metres;
                    auto bypass=!extend||repair_probes?checked_walking_bypass(path,physical->end,from,normal,
                        sweep->radius,sweep->floor_z,extend?search:floor,lookahead):std::nullopt;
                    const auto verify_rejoin=[&]()->std::optional<GroundCoverage> {
                        if(!bypass||bypass->rejoin>=bypass->path.points.size())return {};
                        if((world_capsule||plaza_corner)&&
                           !capsule_floor_on_mesh(*sweep,library,mesh,bypass->path.points[bypass->rejoin],scale))
                            return {};
                        const auto checked=verify(bypass->path);
                        return checked&&covers_rejoin(*checked,bypass->rejoin)?checked:std::nullopt;
                    };
                    auto repaired=verify_rejoin();
                    bool used_corridor=false;
                    std::optional<Vec3> upstream;
                    if(!repaired&&extend&&corridor_probes&&lookahead>0.) {
                        // A corner immediately beyond a retained rejoin may
                        // need an earlier turn. Re-sweep the replacement from
                        // the live feet before accepting a new native rejoin.
                        auto backtrack_world=(rechecking_bypass?8.:1.)*sweep->radius;
                        auto entry=walking_detour_entry(path,physical->end,backtrack_world,
                            rechecking_bypass?0:bypass_rejoin,corridor);
                        if(!entry&&rechecking_bypass) {
                            backtrack_world=sweep->radius;
                            entry=walking_detour_entry(path,physical->end,backtrack_world,bypass_rejoin,corridor);
                        }
                        if(entry) {
                            const auto backtrack=backtrack_world/scale;
                            bypass=checked_walking_corridor(path,entry->location,entry->feet,normal,
                                sweep->radius,sweep->floor_z,corridor,lookahead+backtrack,backtrack+obstructed_metres);
                            repaired=verify_rejoin();
                            if(repaired)upstream=entry->feet;
                        }
                        if(!repaired&&corridor_probes) {
                            bypass=checked_walking_corridor(path,physical->end,from,normal,
                                sweep->radius,sweep->floor_z,corridor,lookahead);
                            repaired=verify_rejoin();
                        }
                        used_corridor=repaired.has_value();
                    }
                    if(!repaired) {
                        capsule_failure=failure;
                        break;
                    }
                    log("NAV capsule detour cleared "+failure+" rejoin="+
                        coordinates(bypass->path.points[bypass->rejoin])+
                        (used_corridor?" corridor=1":"")+
                        (upstream?" entry="+coordinates(*upstream):""));
                    path=std::move(bypass->path);bypass_rejoin=bypass->rejoin;
                    physical=repaired;bypassed=true;
                    if(!extend)capsule_failure.clear();
                }
                detour_us=since(detour_started);
                if(physical)physical->native_calls+=mesh_projections;
            } else capsule_failure="initial capsule clearance or height";
        } else capsule_failure="initial capsule or start height";
        if(physical&&!physical->reaches_end&&physical->limit!=GroundLimit::Horizon)
            capsule_failure=std::to_string(static_cast<int>(physical->limit))+" at "+std::to_string(physical->metres)+"m "+capsule_failure;
        if(rechecking_bypass) {
            if(!physical||!covers_rejoin(*physical,bypass_rejoin))
                return fail("The previous walking detour could not be verified from the current position.");
            coverage=physical;used_capsule=true;
        } else if(capsule_only) {
            if(!physical||!physical->swept_ground) {
                report_capsule_failure();
                return {};
            }
            coverage=physical;used_capsule=true;
        } else if(physical&&(bypassed||physical->reaches_end||physical->limit==GroundLimit::Horizon||
           physical->limit==GroundLimit::Obstruction)) {
            coverage=physical;used_capsule=true;
        } else {
            // Preserve the existing fine mesh proof for ground the native
            // mover can step onto, where a straight capsule sweep stops.
            fine_proof=true;
            const auto surface=surface_following_budget(native_budget);
            const auto funded=surface?surface_window_budget(path,*surface):std::nullopt;
            if(!funded)return fail("The walking surface inspection could not be prepared.");
            corner_retry.remaining=max_corner_rechecks;
            const auto surface_started=std::chrono::steady_clock::now();
            coverage=plan_ground_coverage(path,path_id,*funded,probe);
            surface_us=since(surface_started);
            if(coverage)coverage->native_calls+=max_corner_rechecks-corner_retry.remaining;
            if(physical&&(!coverage||physical->metres>coverage->metres)) {coverage=physical;used_capsule=true;}
            else if(physical&&coverage)coverage->swept_ground=physical->swept_ground;
        }
    }
    if(actor_world(pawn)!=world||!current_walking_mesh(pawn,library,mesh))return fail("The walking area changed during its ground check.");
    if(!coverage)return fail("The ground ahead could not be inspected.");
    report_capsule_failure();
    // After a fine surface proof, log the native ray and projection cost of
    // the whole check and the part of the ray time spent validating pointers.
    if(const auto& cost=rays.stats();fine_proof)
        log("NAV ground rays rays="+std::to_string(cost.rays)+" validations="+std::to_string(cost.validations)+
            " ray_us="+std::to_string(cost.ray_us)+" validate_us="+std::to_string(cost.validate_us)+
            " max_ray_us="+std::to_string(cost.max_ray_us)+" projections="+std::to_string(projections)+
            " project_us="+std::to_string(project_us));
    if(!used_capsule&&coverage->limit==GroundLimit::Obstruction&&obstruction) {
        const auto point=[](Vec3 p){return std::to_string(p.x)+","+std::to_string(p.y)+","+std::to_string(p.z);};
        static std::string previous;
        const auto message="start="+point((*obstruction)[0])+" end="+point((*obstruction)[1])+
            " hit="+point((*obstruction)[2]);
        if(message!=previous){previous=message;log("NAV ground obstruction "+message);}
    }
    const auto elapsed=since(started);
    static unsigned completed{};
    if(++completed==1||completed%20==0||verified_corners||used_capsule||elapsed>=slow_us)log("NAV ground cost_us="+std::to_string(elapsed)+
        " calls="+std::to_string(coverage->native_calls)+" verified_metres="+std::to_string(coverage->metres)+
        " initial_calls="+std::to_string(initial_calls)+" surface="+std::to_string(coverage->follow_surface)+
        " corners_rechecked="+std::to_string(verified_corners)+" capsule_floor="+std::to_string(used_capsule)+
        " bypass="+std::to_string(bypassed)+" retained_bypass="+std::to_string(rechecking_bypass)+
        " reaches_end="+std::to_string(coverage->reaches_end)+" limit="+std::to_string(static_cast<int>(coverage->limit))+
        phases(elapsed));
    return coverage;
}
constexpr const char* hall_door_arrival="At the door to the hall. Walk through the door, then start the next route.";
struct NativeRoute {
    PathSnapshot snapshot;
    std::optional<GroundCoverage> ground;
    std::string ground_reason;
    std::optional<double> activation_arrival_metres;
    bool activation_reached{};
    std::string room_door;
    std::wstring capsule_mesh;
    std::wstring swept_mesh;
    std::size_t bypass_rejoin{};
    std::optional<ActivationBox> capsule_room;
    bool door_approach{};
    bool chase_approach{};
};
std::array<Vec3,12> interaction_side_approaches(const ActivationBox& box,WalkingCapsule capsule,double z,double gap,double spread=.32) {
    const auto angle=box.yaw_degrees*3.14159265358979323846/180.;
    const auto c=std::cos(angle),s=std::sin(angle);
    std::array<Vec3,12> points;
    auto point=points.begin();
    for(const auto side:std::array<Vec3,4>{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}}})
        for(const auto along:{0.,-spread,spread}) {
            const auto x=side.x*(box.half_extent.x+gap*capsule.radius)+std::abs(side.y)*along*box.half_extent.x;
            const auto y=side.y*(box.half_extent.y+gap*capsule.radius)+std::abs(side.x)*along*box.half_extent.y;
            *point++={box.center.x+x*c-y*s,box.center.y+x*s+y*c,z};
        }
    return points;
}
struct InteractionRoute { direct_nav::Path path; double arrival_metres; std::size_t lift_prefix{}; };
std::optional<InteractionRoute> interaction_route_on_mesh(const CapsuleSweep& sweep,UObject* system,UObject* mesh,
        Vec3 from,const ActivationBox& box,double z,double scale,bool chest=false,std::optional<Vec3> preferred={},
        bool swept_landing=false) {
    const auto start=project_navigation(sweep.pawn,system,mesh,from);
    if(!start||!start->on_mesh)return {};
    const WalkingCapsule capsule{sweep.radius,sweep.half_height};
    auto candidates=box_corner_approaches(box,capsule,z);
    for(const auto gap:{.8,.92}) {
        const auto sides=interaction_side_approaches(box,capsule,z,gap);
        candidates.insert(candidates.end(),sides.begin(),sides.end());
    }
    // A nonblocking target can also be approached from inside the trigger.
    candidates.push_back({box.center.x,box.center.y,z});
    const auto distance=[&](Vec3 point){return std::hypot(point.x-from.x,point.y-from.y);};
    std::stable_sort(candidates.begin(),candidates.end(),[&](Vec3 a,Vec3 b){return distance(a)<distance(b);});
    if(chest) {
        // A wall chest can leave only one end of its long interaction box
        // accessible. Try that edge too, with more overlap than a corner.
        for(const auto gap:{.55,.8}) {
            const auto sides=interaction_side_approaches(box,capsule,z,gap,.88);
            candidates.insert(candidates.end(),sides.begin(),sides.end());
        }
    }
    if(preferred)candidates.insert(candidates.begin(),*preferred);
    const auto api=direct_navigation_api();
    std::vector<std::uint64_t> disconnected;
    for(const auto candidate:candidates) {
        const auto native=direct_nav::project_point(mesh,candidate);
        if(native&&(!native->polygon||std::find(disconnected.begin(),disconnected.end(),native->polygon)!=disconnected.end()))continue;
        const auto reflected=native?std::optional<NavigationProjection>{}:
            project_navigation(sweep.pawn,system,mesh,candidate);
        if(!native&&(!reflected||!reflected->on_mesh))continue;
        const auto projected=native?native->position:reflected->position;
        if(!activation_approach(box,capsule,projected,scale))continue;
        auto route=direct_nav::find_path(api,sweep.pawn,system,mesh,from,projected);
        if(route.partial&&native)disconnected.push_back(native->polygon);
        if(!route.valid)continue;
        const auto end=route.points.back(),prior=route.points[route.points.size()-2];
        const auto run=std::hypot(prior.x-end.x,prior.y-end.y);
        if(run<scale*.01)continue;
        // Verify the final metre against the real collision profile,
        // including the target's body.
        const auto t=std::min(1.,scale/run);
        const Vec3 tail{end.x+(prior.x-end.x)*t,end.y+(prior.y-end.y)*t,end.z+(prior.z-end.z)*t};
        auto floor=capsule_lane(sweep,system,mesh,tail,end,scale);
        if(!floor&&swept_landing) {
            // The baked edge can cut across the standing surface. Retain the
            // connected route and check its final metre with the live capsule.
            const ActivationBox landing{end,{scale*1.5,scale*1.5,scale*1.5},0};
            const auto support=sweep.ground_probe().project(tail);
            if(support)floor=room_lane(sweep,landing,*support,end,scale);
        }
        if(!floor)continue;
        const auto approach=activation_approach(box,capsule,*floor,scale);
        if(!approach||!current_walking_mesh(sweep.pawn,system,mesh))continue;
        route.points.back()=approach->point;
        return InteractionRoute{std::move(route),approach->arrival_metres};
    }
    return {};
}
std::optional<InteractionRoute> wind_lift_landing_route(const CapsuleSweep& sweep,UObject* library,UObject* mesh,
        Vec3 start,const ActivationBox& target,double target_z,double scale,bool log_query) {
    auto* pawn=sweep.pawn;
    auto* world=actor_world(pawn);
    if(!wind_shrine_world(world))return {};
    auto* movement=object(pawn,L"CharacterMovement");
    auto* base_getter=movement?movement->GetFunctionByNameInChain(L"GetMovementBase"):nullptr;
    if(!base_getter||path(base_getter)!=L"/Script/Engine.CharacterMovementComponent:GetMovementBase")return {};
    auto* base=get_object(movement,L"GetMovementBase");
    auto* lift=is(base,L"/Script/Engine.PrimitiveComponent")?get_object(base,L"GetOwner"):nullptr;
    if(!lift||actor_world(lift)!=world||!is(lift,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact"))return {};
    const auto id=read<int>(lift,L"m_UniqueId");
    const auto location=getter<Vec3>(lift,L"K2_GetActorLocation");
    if(!id||!location)return {};
    // Surveyed points just off the elevator docks. They are only proposals:
    // require a continuous capsule sweep to the native mesh and a complete
    // route from there. This never connects across a shaft or to another floor.
    Vec3 dock;
    std::array<Vec3,3> proposals;
    switch(*id) {
    case 68:dock={9115,40200,1196};proposals={{{9600,40200,1203},{9730,40200,1203},{9800,40300,1203}}};break;
    case 69:dock={9486,39291,3192};proposals={{{9930,39730,3203},{10048,39856,3203},{9877,39677,3203}}};break;
    case 72:dock={13600,37000,1206};proposals={{{13080,37000,1212},{12810,37000,1220},{12710,37000,1220}}};break;
    case 70:dock={13683,40110,2392};proposals={{{13720,40620,2410},{13720,40900,2430},{13720,41100,2430}}};break;
    case 74:dock={14024,43404,4802};proposals={{{14024,42860,4803},{14024,42650,4803},{14024,42500,4803}}};break;
    default:return {};
    }
    if(std::hypot(dock.x-location->x,dock.y-location->y)>80||std::abs(dock.z-location->z)>45)return {};
    std::string diagnostic;
    for(const auto proposal:proposals) {
        const auto nav=direct_nav::project_point(mesh,proposal);
        if(!nav||!nav->polygon||std::hypot(nav->position.x-proposal.x,nav->position.y-proposal.y)>scale*.65){diagnostic+='M';continue;}
        const auto join=nav->position;
        const auto run=std::hypot(join.x-start.x,join.y-start.y);
        if(run>scale*11.5||run<scale*.1||std::abs(join.z-start.z)>sweep.step_height){diagnostic+='D';continue;}
        const auto ground=sweep.ground_probe();
        auto physical=checked_walking_leg(start,join,scale,sweep.floor_z,ground);
        std::optional<Vec3> pivot;
        if(!physical) {
            // Riders keep their offset when the lift moves. At the lower
            // landing that can put a crystal between them and the opening.
            // Try the dock center first, with a separate sweep for each leg.
            const Vec3 center{dock.x,dock.y,start.z};
            const auto toward_center=std::hypot(center.x-start.x,center.y-start.y);
            if(toward_center>=scale*.1&&toward_center<=scale*5&&
               toward_center+std::hypot(join.x-center.x,join.y-center.y)<=scale*12.) {
                pivot=checked_walking_leg(start,center,scale,sweep.floor_z,ground);
                if(pivot)physical=checked_walking_leg(*pivot,join,scale,sweep.floor_z,ground);
            }
        }
        if(!physical){diagnostic+='C';continue;}
        if(!capsule_floor_on_mesh(sweep,library,mesh,*physical,scale)){diagnostic+='M';continue;}
        auto onward=interaction_route_on_mesh(sweep,library,mesh,*physical,target,target_z,scale,true);
        if(!onward||onward->path.points.size()<2){diagnostic+='P';continue;}
        const auto next=onward->path.points.front();
        if(std::hypot(next.x-physical->x,next.y-physical->y)>scale*.05||std::abs(next.z-physical->z)>sweep.step_height){diagnostic+='R';continue;}
        if(pivot)onward->path.points.insert(onward->path.points.begin(),*pivot);
        onward->path.points.insert(onward->path.points.begin(),start);
        onward->lift_prefix=pivot?2:1;
        return onward;
    }
    if(log_query) {
        static std::string previous;
        auto current="NAV lift landing rejected id="+std::to_string(*id)+" checks="+diagnostic;
        if(current!=previous){previous=current;log(current);}
    }
    return {};
}
std::optional<Vec3> siren_lift_departure_floor(const CapsuleSweep& sweep,UObject* library,UObject* mesh,
        Vec3 start,double scale) {
    constexpr ActivationBox side{{9580.,2470.,5384.},{235.,145.,72.},0.};
    const ActivationBox* dock=nullptr;
    Vec3 landing;
    if(inside_box(side,start)) {
        dock=&side;
        landing={9390.,2444.,5384.};
    } else if(inside_box(siren_west_lower_landing,start)) {
        dock=&siren_west_lower_landing;
        landing={-2140.,300.,3224.};
    } else if(inside_box(siren_west_upper_landing,start)) {
        dock=&siren_west_upper_landing;
        landing={-2140.,300.,4423.};
    }
    if(!dock)return {};
    // The lifts dock level with the walkways beyond the edge of the baked mesh.
    const auto floor=room_lane(sweep,*dock,start,landing,scale);
    return floor&&capsule_floor_on_mesh(sweep,library,mesh,*floor,scale)?floor:std::nullopt;
}
std::optional<InteractionRoute> siren_lift_landing_route(const CapsuleSweep& sweep,UObject* library,UObject* mesh,
        Vec3 start,const ActivationBox& target,double target_z,double scale) {
    const auto floor=siren_lift_departure_floor(sweep,library,mesh,start,scale);
    if(!floor)return {};
    auto route=interaction_route_on_mesh(sweep,library,mesh,*floor,target,target_z,scale,true);
    if(!route||route->path.points.size()<2)return {};
    const auto join=route->path.points.front();
    if(std::hypot(join.x-floor->x,join.y-floor->y)>scale*.05||std::abs(join.z-floor->z)>sweep.step_height)return {};
    route->path.points.front()=*floor;
    route->path.points.insert(route->path.points.begin(),start);
    route->lift_prefix=1;
    return route;
}
constexpr ActivationBox first_memory_camp{{-820.,-14720.,50.},{1250.,2500.,180.},0.};
bool first_memory_camp_event(UObject* target) {
    if(!is(target,L"/Script/mucha.CPP_MapGimmick_EventTrigger"))return false;
    const auto id=read<int>(target,L"m_UniqueId");
    return (id==15||id==16)&&path(actor_world(target))==
        L"/Game/Map/Dng/07Mys/07Mys_45/Dng_07Mys_45_PL.Dng_07Mys_45_PL";
}

std::optional<NativeRoute> capsule_route(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,WalkingAxes axes,double scale,const std::optional<ActivationBox>& activation,
        bool ground_check,std::uint64_t path_id,const std::optional<ActivationBox>& room={},bool direct_only=false,
        AreaRouteProbes* browse_probes=nullptr) {
    const auto interaction=activation?std::nullopt:capture_interaction_box(target,pawn);
    const auto& box=activation?activation:interaction;
    if(room) {
        // A doorway can overlap the edge of this room. Distant actors must
        // never be candidates, even if their sublevels share the same world.
        const auto edge=box?closest_activation_point(*room,box->center):std::nullopt;
        if(!edge||std::hypot(edge->x-box->center.x,edge->y-box->center.y,edge->z-box->center.z)>
            std::max(box->half_extent.x,box->half_extent.y)+scale)return {};
    }
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    auto room_bounds=room;
    if(room_bounds&&activation) {
        // The authored room bounds stop just inside a doorway. Include its
        // threshold in the collision checks, while keeping the same floor.
        room_bounds->half_extent.x+=scale;
        room_bounds->half_extent.y+=scale;
    }
    const bool person=is(target,L"/Script/mucha.CPP_MapUnit_NPC");
    if(!box&&(person||requires_checked_interaction_box(target)))return {};
    const bool felicitas_lane=room&&!direct_only&&felicitas_world(actor_world(pawn))&&inside_box(felicitas_street,start);
    const bool kol_lane=room&&!direct_only&&kol_village_world(actor_world(pawn))&&inside_box(kol_street,start);
    const bool memory_lane=room&&!direct_only&&first_memory_camp_event(target)&&inside_box(first_memory_camp,start);
    const bool sian_lane=room&&!direct_only&&sian_world(actor_world(pawn))&&inside_box(sian_streets,start);
    const bool street_graph=felicitas_lane||kol_lane||memory_lane||sian_lane;
    const bool shipyard=room&&!direct_only&&mobliz_world(pawn);
    struct Junction {
        Vec3 position;
        bool goal{};
        bool visited{};
        double goal_cost{};
        double distance{std::numeric_limits<double>::infinity()};
        std::vector<Vec3> path;
        std::optional<double> arrival;
    };
    std::vector<Junction> graph;
    graph.push_back({.position=start,.distance=0,.path={start}});
    if(sian_lane) {
        // A party beside the stair wall must return to the foot of the
        // stairs before it can climb. Connect both streets to the bridge
        // and both landings. Each edge still requires a live floor and sweep.
        constexpr Vec3 streets[]{
            {-2050,0,2.15},{-1810,-1050,2.15},{-1440,-1647,2.15},{-1000,-1650,2.15},
            {-613,-1660,8.2},{-211,-1667,143.46},{53,-1641,54.53},{228,-1670,2.15},
            {417,-1424,2.15},{325,-1160,2.15},{325,-890,2.15},{325,320,2.15},
            {325,1220,2.15},{835,1700,2.15},{1780,2360,2.15},{-1610,1410,2.15},
            {1290,-1170,2.15},{880,-1170,2.15},{590,-1170,2.15},
            {1125,-1540,2.15},{370,-2100,2.15},{588,-990,2.15},{605,-535,202.15},
            {605,-210,202.15},{690,-55,202.15},{690,0,202.15},{1240,0,402.15},{1615,-30,402.15}};
        for(const auto point:streets)graph.push_back({.position=point});
        if(start.x>250&&start.x<400&&start.y>-1000&&start.y<900&&std::abs(start.z)<10.)
            graph.push_back({.position={325,start.y,start.z}});
    } else if(room&&!direct_only&&zoldaad_capital_street(pawn)) {
        // The street has no baked polygons. Use surveyed junctions around
        // the station clock and behind the hotel, with live capsule proof.
        constexpr Vec3 street[]{{-350,100,2.15},{70,-470,2.15},{496,774,2.15},
            {734,827,2.15},{946,-343,2.15},{2290,-333,2.15},{2333,-51,2.15},
            {2175,-1573,2.15},{2795,-1669,2.15},{3394,-1689,2.15},{3653,-1260,2.15},
            {3039,-2436,2.15},{4121,-2574,2.15}};
        for(const auto point:street)if(inside_box(*room,point))graph.push_back({.position=point});
    } else if(felicitas_lane) {
        // Include the lanes behind the inn and past the retaining walls so
        // the same street graph works from each of the building returns.
        constexpr Vec3 street[]{{-4488.,-1200.,2.15},{-4507.,-801.,2.15},{-4200.,-692.,2.15},
            {-4155.,-410.,2.15},{-4015.,-380.,2.15},{-4006.,311.,2.15},{-4173.,648.,2.15},
            {-4310.,-1350.,2.15},{-4210.,-1650.,2.15},{-4040.,-1840.,2.15},{-3480.,-1840.,2.15},
            {-2470.,-1830.,2.15},{-2350.,-1770.,2.15},{-1670.,-1750.,2.15},{-1430.,-1590.,2.15},
            {-4470.,-230.,2.15},{-3920.,640.,2.15},{-3810.,1000.,2.15},{-3670.,1190.,2.15},
            {-3750.,290.,2.15},{-3510.,245.,2.15},{-2650.,130.,2.15},{-1910.,10.,2.15},
            {-1910.,-390.,2.15},{-1750.,-630.,2.15},{-1670.,-1350.,2.15}};
        for(const auto point:street)graph.push_back({.position=point});
    } else if(kol_lane) {
        // Kol's pond, retaining walls and buildings interrupt both navmeshes.
        // These street and bank junctions only seed the search. Every leg is
        // checked against the live pawn's floor and collision capsule.
        constexpr Vec3 street[]{
            {6615.,9260.,2.},{6680.,8675.,6.},{6680.,7960.,5.},{6875.,7375.,-7.},
            {6875.,7180.,-4.},{7200.,6855.,-74.},{7374.,6675.,-124.},{7374.,6034.,-33.},
            {7980.,6010.,-25.},{8370.,6010.,-28.},{8240.,5880.,-9.},{8695.,5360.,-23.},
            {8955.,6205.,-27.},{8890.,6725.,-100.},{8565.,6400.,-121.},{8045.,6335.,-135.},
            {6810.,8740.,2.},{7200.,8415.,-6.},{7330.,8415.,-6.},{7460.,8545.,-14.},
            {8110.,8805.,-69.},{8825.,8805.,-124.},{9345.,8740.,-142.},{9735.,8610.,-78.},
            {9735.,7895.,-75.},{9345.,7245.,-69.},{9150.,6985.,-43.},
            {7135.,5620.,-3.},{7200.,5490.,5.},{7460.,5100.,7.},
            {7005.,5230.,-32.},{6745.,5100.,-105.},{6485.,4515.,-123.}
        };
        for(const auto point:street)graph.push_back({.position=point});
    } else if(memory_lane) {
        // The baked route cuts through the residents. Test the side streets
        // and the center aisle against their current collision.
        constexpr Vec3 junctions[]{{-1450.,-13550.,2.15},{-1554.,-13850.,2.15},
            {-1554.,-14550.,2.15},{-1554.,-14855.,2.15},{-1230.,-14855.,2.15},{-925.,-14855.,2.15},
            {-660.,-14855.,2.15},{-560.,-14798.,2.15},{-565.,-15035.,2.15},{-525.,-15145.,2.15},
            {-680.,-15350.,2.15},{-650.,-15875.,2.15},{-375.,-16020.,2.15}};
        for(const auto point:junctions)graph.push_back({.position=point});
    } else if(room&&!direct_only&&zoldaad_slums_timetable(target)) {
        // The streetcar arrives at this standing point on the platform.
        graph.push_back({.position={425.,-775.,2.15}});
    } else if(shipyard) {
        // The factory aisle bends before reaching the west elevator. The
        // surveyed points also cover the stairs and rails on the upper decks.
        // Every edge still needs a live capsule and floor check.
        constexpr Vec3 walkways[]{
            {-950,12000,2.4},{-550,11850,2.4},{350,11050,2.15},{350,9350,2.15},
            {430,8950,2.15},{1000,8450,2.15},{1380,8150,10.77},
            {1520,8010,10.78},{2212,8010,3.29},
            {2212,7996,1611.29},{2450,7996,1602.15},{2851,7996,1602.15},
            {3552,8863,1602.15},{3560,9052,1602.15},{3689.62,9117.47,1602.15},
            {3819.62,9117.47,1602.15},{3819.62,9247.47,1602.15},
            {3689.62,9377.47,1602.15},{3559.62,9507.47,1602.15},
            {3364.62,9702.47,1602.15},{3057,9705,1602.15},{2975,9575,1602.15},
            {4737.34,9504.92,1602.15},{4737.36,9262.04,1602.15},{4170.70,9267.58,1602.15},
            {4170.70,8766.14,1602.15},{5356.78,8766.14,1602.15},{5356.78,10096.28,1602.15},{5775,10100,1602.15},
            {5775,10275,1602.15},{5825,10450,1602.15},{6325,10450,1602.15},{7000,10450,1602.15},
            {1387,12020,1611.29},{1200,12020,1611.29},{865,12020,1630},{665,12020,1602.15},
            {470.79,12019.71,1602.15},
            {6150,13000,800},{5600,13050,800},
            {3815,13050,800},{3815,15500,1600},{3815,16200,1600},{2400,16200,1600},
            {3840,15000,1602.15},{4210,15000,1602.15},{4220,14475,1602.15},{4825,14075,1602.15},
            {4550,13450,1602.15},{5250,14500,1602.15},{5250,15200,1602.15},
            {6175,14460,1602.15},{6175,15800,1602.15},{6175,16560,1602.15},
            {1200,16100,1600},{1150,15200,1600},{1000,13900,1600},{540,13650,1600},{550,13200,1600}
        };
        for(const auto point:walkways)
            if(inside_box(*room,point))graph.push_back({.position=point});
        if(start.z>1500&&start.z<1800&&std::min(start.x,goal.x)<650&&std::max(start.y,goal.y)>14900) {
            // The upper fence opening and the aisle between the equipment
            // cabinets. The far levers cannot be approached straight from
            // the memo. Try both sides of the aisle against live collision.
            constexpr Vec3 aisle[]{{630,15868,1600},{195,15868,1600},{-330,16000,1600},
                {-445,15848,1600},{-445,15464,1600},{-1085,15465,1600},
                {-470,15840,1600},{-470,15540,1600},{-470,15410,1600},
                {-800,15410,1600},{-1130,15410,1600},{-1220,15410,1600},
                {-1210,15630,1600},{-1210,15795,1600},{-1270,15890,1600}};
            for(const auto point:aisle)
                if(inside_box(*room,point))graph.push_back({.position=point});
        }
        const auto id=read<int>(target,L"m_UniqueId");
        if(id&&(*id==73||*id==14)&&start.z>1500&&start.z<1800) {
            // After restoring power, the way back crosses the broken fence
            // and follows the crate side of the upper deck to the lift dock.
            constexpr Vec3 landing[]{{985,15865,1600},{985,14290,1600},{480,14240,1600},
                {465,13620,1600},{430,12850,1600},{405,12405,1600},
                {385,12190,1600},{440,12020,1600},{665,12000,1600},{865,12000,1630}};
            for(const auto point:landing)
                if(inside_box(*room,point))graph.push_back({.position=point});
        }
        if(id&&*id==4&&start.z>-120&&start.z<200&&
           is(target,L"/Script/mucha.CPP_MapTransitionTrigger")) {
            // Riders keep their offset on the restored lift. At its lower
            // dock they must line up with the aisle before stepping off.
            constexpr Vec3 landing[]{{1400,12000,12},{1200,12000,12},{940,12000,3},
                {685,12000,2},{365,12000,2},{-450,12000,2},{-990,12000,2},{-1990,12000,2}};
            for(const auto point:landing)
                if(inside_box(*room,point))graph.push_back({.position=point});
        }
    } else if(room&&!direct_only&&wind_shrine_world(actor_world(pawn))) {
        // On the ladder return, the mesh's inside corner clips the
        // crystal. Include the measured turn on the open side.
        for(const auto point:std::array<Vec3,2>{{{10224.9,38419.1,1602.15},{10348.94,38500.33,1602.15}}})
            if(inside_box(*room,point))graph.push_back({.position=point});
        constexpr Vec3 junctions[]{ {13600,37000,1217},{13080,37000,1217},
            {12300,37000,1264},{11120,37140,1600},{10800,37750,1600},{10585,38200,1600},
            {10635,38592,1600},{11000,38592,1600},
            {13600,37000,5211},{13600,37530,5211},{13600,37750,5202},
            {14024,42760,2808},{13894,43070,2814},{13894,43216,2814},{14024,43070,2808},
            {14024,43380,4812},{14024,42860,4803},{14024,41600,4803},{14024,40200,4803},
            {14500,40200,4870},{15750,40200,5240},{17112,40200,5613},{17350,40200,5613},
            {13683,40110,2403},{13720,40620,2400},{13640,41300,2250},{12800,41440,2250},
            {12550,42550,2250},{12200,42980,2250},{11350,43010,2250},{9750,43010,2250},
            {7950,42890,1950},{7950,41820,1992},{8000,41480,1992},
            {9115,40200,1207},{9690,40200,1206},{10090,40200,1206},
            {10627,40200,1214},{10973,40066,1210},{10889,39692,1207},
            {10400,40200,5214},{10400,41380,5100},{11730,41390,5100},{13100,41390,5100},
            {13930,41400,4803},{14024,42760,4803},{14024,43070,4803} };
        for(const auto point:junctions)
            if(inside_box(*room,point))graph.push_back({.position=point});
    } else if(room&&!direct_only&&waterfall_first_passage(target)) {
        // The entry walkway bends around the water before the passage.
        graph.push_back({.position={2340,5480,2.15}});
        graph.push_back({.position={2340,6310,2.15}});
    } else if(room&&!direct_only&&passage_map(pawn)==PassageMap::Mitra) {
        // Junctions around the counter and innkeeper; the live collision
        // query decides which of these are usable from this position.
        for(const auto point:std::array<Vec3,7>{{{-1240,13350,start.z},{-1010,13260,start.z},
            {-995,13520,start.z},{-740,13530,start.z},{-595,13510,start.z},{-615,13360,start.z},{-555,13350,start.z}}})
            graph.push_back({.position=point});
    } else if(!room&&earth_shrine_exterior(actor_world(pawn))) {
        for(const auto point:std::array<Vec3,6>{{{-4480,-20,-198},{-4300,0,-198},{-3925,490,-198},
            {-4000,600,-198},{-3925,805,-198},{-3925,-490,-198}}})
            graph.push_back({.position=point});
    }
    const auto add_goal=[&](Vec3 point,double cost=0.){graph.push_back({.position=point,.goal=true,.goal_cost=cost});};
    if(interaction) {
        // An NPC's capsule can occupy almost the entire width of the talk
        // box. Its corners leave room to overlap without touching the body.
        if(person)for(const auto point:box_corner_approaches(*interaction,capsule,goal.z))add_goal(point);
        for(const auto gap:{.8,.92})
            for(const auto point:interaction_side_approaches(*interaction,capsule,goal.z,gap))
                add_goal(point,gap>.9?scale*.5:0.);
        if(room)for(const auto point:interaction_side_approaches(*interaction,capsule,start.z,.55,.88))
            add_goal(point);
        if(person)add_goal({interaction->center.x,interaction->center.y,goal.z},scale);
        if(room&&is(target,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact"))
            add_goal({interaction->center.x,interaction->center.y,goal.z},scale*.25);
    } else {
        if(activation) {
            // A standing capsule can activate a transition before its
            // centre reaches the box face. A door may block the face itself.
            const auto run=std::hypot(goal.x-start.x,goal.y-start.y);
            if(run>0) {
                const auto back=std::min(.55*capsule.radius,run*.5)/run;
                add_goal({goal.x+(start.x-goal.x)*back,goal.y+(start.y-goal.y)*back,goal.z});
            }
            const auto angle=activation->yaw_degrees*3.14159265358979323846/180.;
            const auto c=std::cos(angle),s=std::sin(angle);
            for(const auto side:std::array<Vec3,4>{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}}}) {
                const auto x=side.x*(activation->half_extent.x+.55*capsule.radius);
                const auto y=side.y*(activation->half_extent.y+.55*capsule.radius);
                add_goal({activation->center.x+x*c-y*s,activation->center.y+x*s+y*c,goal.z});
            }
            if(room)for(const auto gap:{.85,.94})
                for(const auto point:interaction_side_approaches(*activation,capsule,start.z,gap))add_goal(point);
        }
        add_goal(goal);
    }
    // A collision-only fallback may try several nearby faces of a large box.
    // Share a probe budget across those attempts on the game thread.
    std::size_t remaining_probes=640;
    // Replaying a deferred search must not repeat the flat-floor traces
    // outside its budget. Explicit walking always uses fresh collision.
    auto flat_probe=sweep->ground_probe();
    if(browse_probes)flat_probe=browse_probes->bound(std::move(flat_probe),false);
    const auto proof=[&](Vec3 from,Vec3 to)->std::optional<Vec3> {
        const bool level_deck=shipyard&&std::abs(from.z-1602.15)<.2&&std::abs(to.z-from.z)<3.;
        const bool level_street=(felicitas_lane||(sian_lane&&std::abs(to.z-2.15)<.2))&&std::abs(from.z-2.15)<.2;
        if((level_deck||level_street)&&std::hypot(to.x-from.x,to.y-from.y)>3.*scale) {
            // The street's level stretches can reject wall crossings with
            // one sweep. The full floor check still certifies clear legs.
            const auto end=flat_probe.project({to.x,to.y,from.z});
            if(end&&std::abs(end->z-from.z)<.2&&flat_probe.blocked(from,*end)==true)return {};
            if(browse_probes&&browse_probes->deferred())return {};
        }
        if(!room_bounds)return capsule_lane(*sweep,system,mesh,from,to,scale);
        if(browse_probes&&!direct_only)
            return browse_probes->lane(*room_bounds,from,to,scale,[&](WalkingLegProgress& progress) {
                return room_lane(*sweep,*room_bounds,from,to,scale,nullptr,nullptr,nullptr,browse_probes,&progress);
            });
        return room_lane(*sweep,*room_bounds,from,to,scale,direct_only?&remaining_probes:nullptr);
    };
    const auto result=[&](Junction& end)->std::optional<NativeRoute> {
        if(end.path.size()<2||(!room&&!current_walking_mesh(pawn,system,mesh)))return {};
        PathSnapshot route{std::move(end.path),axes.right,axes.up,scale,true,false};
        if(!describe_route(route))return {};
        std::optional<GroundCoverage> ground;
        if(ground_check) {
            const RouteLocation last{route.points.size()-1,1};
            const auto metres=route_arc_metres(route,last);
            if(!metres)return {};
            ground=GroundCoverage{.path_id=path_id,.end=last,.end_point=route.points.back(),
                .metres=*metres,.reaches_end=true,.follow_surface=true};
        }
        return NativeRoute{.snapshot=std::move(route),.ground=ground,.activation_arrival_metres=end.arrival,
            .capsule_mesh=room?std::wstring{}:path(mesh),.capsule_room=room_bounds};
    };
    if(room&&box) {
        // Most room routes have a direct approach. Prove the closest of the
        // overlapping candidates first, without sweeping an entire graph.
        auto first=std::find_if(graph.begin(),graph.end(),[](const Junction& n){return n.goal;});
        std::stable_sort(first,graph.end(),[&](const Junction& a,const Junction& b){
            const auto cost=[&](const Junction& n){return std::hypot(n.position.x-start.x,n.position.y-start.y)+n.goal_cost;};
            return cost(a)<cost(b);
        });
        for(auto it=first;it!=graph.end()&&(!direct_only||remaining_probes);++it) {
            const auto floor=proof(start,it->position);
            if(browse_probes&&browse_probes->deferred())return {};
            const auto approach=floor?activation_approach(*box,capsule,*floor,scale):std::nullopt;
            if(approach&&std::hypot(floor->x-start.x,floor->y-start.y)>=scale*.01) {
                it->path={start,*floor};it->arrival=approach->arrival_metres;
                return result(*it);
            }
        }
        if(direct_only)return {};
    }
    const auto priority=[&](const Junction& point) {
        if((!street_graph&&!shipyard&&!browse_probes)||point.goal)return point.distance;
        double nearest=std::numeric_limits<double>::infinity();
        for(const auto& goal:graph)if(goal.goal)nearest=std::min(nearest,
            std::hypot(goal.position.x-point.position.x,goal.position.y-point.position.y)+goal.goal_cost);
        return point.distance+nearest;
    };
    while(true) {
        auto best=graph.end();
        double lowest=std::numeric_limits<double>::infinity();
        for(auto it=graph.begin();it!=graph.end();++it)
            if(!it->visited&&std::isfinite(it->distance)) {
                const auto cost=priority(*it);
                if(cost<lowest){best=it;lowest=cost;}
            }
        if(best==graph.end())break;
        if(best->goal)return result(*best);
        best->visited=true;
        for(auto& next:graph) {
            if(next.visited)continue;
            const auto from=best->path.back();
            const auto length=std::hypot(next.position.x-from.x,next.position.y-from.y);
            const auto distance=best->distance+length+next.goal_cost;
            if(length<scale*.01||distance>=next.distance)continue;
            if(street_graph&&length>13.*scale)continue;
            if(room&&best==graph.begin()&&next.goal)continue; // Already checked the direct approaches.
            const auto floor=proof(from,next.position);
            if(browse_probes&&browse_probes->deferred())return {};
            if(!floor)continue;
            if(next.goal&&box) {
                const auto approach=activation_approach(*box,capsule,*floor,scale);
                if(!approach)continue;
                next.arrival=approach->arrival_metres;
            }
            next.path=best->path;next.path.push_back(*floor);next.distance=distance;
        }
    }
    if(!room_bounds||!box||direct_only)return {};
    const bool shipyard_lane=mobliz_world(pawn)&&std::abs(start.z-box->center.z)<scale*1.8&&
        std::hypot(start.x-box->center.x,start.y-box->center.y)<scale*24.;
    if(!shipyard_lane&&!town_world(actor_world(pawn)))return {};
    std::vector<Vec3> approaches;
    for(const auto& point:graph)if(point.goal)approaches.push_back(point.position);
    const auto stride=std::clamp(1.5*sweep->radius,.4*scale,.65*scale);
    // Use short sweeps to choose a candidate and check continuous ground
    // only along its legs. A sampled path can still cross a gap.
    auto probe=sweep->ground_probe();
    if(browse_probes)probe=browse_probes->bound(std::move(probe),false);
    std::size_t search_probes=1650;
    const auto walk=[&](Vec3 from,Vec3 to)->std::optional<Vec3> {
        to.z=from.z;
        if(search_probes<2||!inside_box(*room_bounds,to)||(browse_probes&&browse_probes->deferred()))return {};
        --search_probes;
        const auto feet=probe.project(to);
        if(!feet||!inside_box(*room_bounds,*feet))return {};
        --search_probes;
        return probe.blocked(from,*feet)==false?feet:std::nullopt;
    };
    const auto arrive=[&](Vec3 feet){return activation_approach(*box,capsule,feet,scale);};
    auto path=checked_walking_path(start,approaches,stride,260,walk,[&](Vec3 feet){return arrive(feet).has_value();});
    if(!path||(browse_probes&&browse_probes->deferred()))return {};
    std::size_t proof_probes=900;
    for(std::size_t i=1;i<path->size();++i) {
        const auto feet=room_lane(*sweep,*room_bounds,(*path)[i-1],(*path)[i],scale,&proof_probes,
            nullptr,nullptr,browse_probes);
        if(!feet)return {};
        (*path)[i]=*feet;
    }
    const auto approach=arrive(path->back());
    if(!approach)return {};
    Junction end{.path=std::move(*path),.arrival=approach->arrival_metres};
    return result(end);
}
std::optional<NativeRoute> verified_walking_turns(const CapsuleSweep& sweep,const ActivationBox& walkway,
        Vec3 start,std::span<const Vec3> turns,WalkingAxes axes,double scale,bool ground_check,
        std::uint64_t path_id,double arrival,std::size_t probes=1600,std::string_view diagnostic={},bool repair_corner=false,
        double join_metres=8.) {
    if(turns.empty()||!inside_box(walkway,start))return {};
    const auto end=turns.back();
    if(std::hypot(start.x-end.x,start.y-end.y)<=scale*arrival&&std::abs(start.z-end.z)<scale*.15)
        return NativeRoute{.activation_reached=true};
    constexpr std::array offsets{Vec3{1,0,0},Vec3{-1,0,0},Vec3{0,1,0},Vec3{0,-1,0},
        Vec3{.707,.707,0},Vec3{.707,-.707,0},Vec3{-.707,.707,0},Vec3{-.707,-.707,0}};
    for(std::size_t index=turns.size();index>0&&probes;--index) {
        const auto first=index-1;
        if(index>1&&std::hypot(start.x-turns[first].x,start.y-turns[first].y)>scale*join_metres)continue;
        std::vector<Vec3> points{start};
        std::size_t previous_leg_start=0;
        std::size_t i=first;
        for(;i<turns.size();++i) {
            std::string detail;
            std::vector<Vec3> lane_turns;
            auto floor=room_lane(sweep,walkway,points.back(),turns[i],scale,&probes,diagnostic.empty()?nullptr:&detail,repair_corner?&lane_turns:nullptr);
            if(repair_corner&&i>first&&!floor) {
                // The inbound leg can end alongside a wall the next leg
                // crosses. Keep an adjusted pivot only if both sweeps pass.
                const auto pivot=points.back();
                for(const double radius:{.08,.16,.24}) {
                    for(const auto offset:offsets) {
                        const Vec3 candidate{pivot.x+scale*radius*offset.x,pivot.y+scale*radius*offset.y,pivot.z};
                        const auto supported=room_lane(sweep,walkway,points[previous_leg_start],candidate,scale,&probes);
                        if(!supported||std::abs(supported->z-pivot.z)>scale*.12)continue;
                        const auto next=room_lane(sweep,walkway,*supported,turns[i],scale,&probes);
                        if(!next||std::abs(next->z-turns[i].z)>scale*.20)continue;
                        points.resize(previous_leg_start+1);
                        points.push_back(*supported);
                        floor=next;
                        lane_turns.clear();
                        break;
                    }
                    if(floor)break;
                }
            }
            if(repair_corner&&i+1<turns.size()&&(!floor||std::abs(floor->z-turns[i].z)>scale*.20)) {
                // A sampled corner can sit on the edge of a railing. Look
                // for nearby footing with the same height and a clear sweep.
                for(const double radius:{.08,.16,.24}) {
                    for(const auto offset:offsets) {
                        const auto& corner=turns[i];
                        const Vec3 candidate{corner.x+scale*radius*offset.x,corner.y+scale*radius*offset.y,corner.z};
                        const auto supported=room_lane(sweep,walkway,points.back(),candidate,scale,&probes);
                        if(supported&&std::abs(supported->z-corner.z)<=scale*.20) {
                            floor=supported;
                            lane_turns.clear();
                            break;
                        }
                    }
                    if(floor&&std::abs(floor->z-turns[i].z)<=scale*.20)break;
                }
            }
            if(!floor||std::abs(floor->z-turns[i].z)>scale*.20) {
                if(!diagnostic.empty())log("NAV "+std::string(diagnostic)+" rejected lane from="+coordinates(points.back())+
                    " to="+coordinates(turns[i])+" support="+(floor?coordinates(*floor):"unavailable")+" "+detail);
                break;
            }
            previous_leg_start=points.size()-1;
            points.insert(points.end(),lane_turns.begin(),lane_turns.end());
            points.push_back(*floor);
        }
        if(i!=turns.size())continue;
        PathSnapshot route{std::move(points),axes.right,axes.up,scale,true,false};
        std::optional<GroundCoverage> ground;
        if(ground_check) {
            const RouteLocation last{route.points.size()-1,1};
            const auto metres=route_arc_metres(route,last);
            if(!metres)return {};
            ground=GroundCoverage{.path_id=path_id,.end=last,.end_point=route.points.back(),.metres=*metres,
                .reaches_end=true,.follow_surface=true};
        }
        return NativeRoute{.snapshot=std::move(route),.ground=ground,.activation_arrival_metres=arrival,
            .capsule_room=walkway};
    }
    return {};
}
std::optional<NativeRoute> olderion_tree_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox plaza{{6140,-425,400},{2360,845,445},0};
    if(!inside_box(plaza,start))return {};
    constexpr std::array turns{
        Vec3{3900,-850,82.15},Vec3{3900,-1030,122.15},Vec3{4420,-1030,122.15},
        Vec3{4640,-725,122.15},Vec3{4770,-430,122.15},Vec3{4900,0,122.15},
        Vec3{5200,0,122.15},Vec3{5260,-175,122.15},Vec3{6540,-175,722.15},
        Vec3{6650,0,722.15},Vec3{7130,-365,722.15},Vec3{8145,-527,722.15},Vec3{8195,-527,722.15}
    };
    const auto box=capture_interaction_box(target,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const auto approach=activation_approach(*box,{sweep->radius,sweep->half_height},turns.back(),scale);
    if(!approach)return {};
    return verified_walking_turns(*sweep,plaza,start,turns,axes,scale,ground_check,path_id,approach->arrival_metres);
}
std::optional<NativeRoute> verified_trigger_turns(UObject* pawn,UObject* target,Vec3 start,
        const ActivationBox& bounds,std::span<const Vec3> turns,WalkingAxes axes,double scale,
        bool ground_check,std::uint64_t path_id,std::size_t probes=1600,std::string_view diagnostic={},bool repair_corner=false,
        double join_metres=8.) {
    if(!inside_box(bounds,start)||turns.empty())return {};
    const auto box=capture_activation_box(target);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep) {
        if(!diagnostic.empty())log("NAV "+std::string(diagnostic)+" missing activation or player capsule");
        return {};
    }
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    const auto at=activation_clearance(*box,capsule,start);
    if(at&&*at>0)return NativeRoute{.activation_reached=true};
    const auto approach=activation_approach(*box,capsule,turns.back(),scale);
    if(!approach) {
        if(!diagnostic.empty())log("NAV "+std::string(diagnostic)+" endpoint outside activation center="+
            coordinates(box->center)+" extent="+coordinates(box->half_extent)+" goal="+coordinates(turns.back()));
        return {};
    }
    return verified_walking_turns(*sweep,bounds,start,turns,axes,scale,ground_check,path_id,approach->arrival_metres,
        probes,diagnostic,repair_corner,join_metres);
}
std::optional<NativeRoute> grandshelt_world_gate_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(read<int>(target,L"m_UniqueId")!=2||
       path(target)!=L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_2")return {};
    // Skirt the west side of the crest, then step into the live entrance trigger.
    constexpr ActivationBox lane{{12680.,20460.,100.},{250.,490.,125.},0.};
    constexpr std::array turns{Vec3{12619.,20350.,74.56},Vec3{12619.,20707.,132.99},
        Vec3{12659.,20702.,139.98}};
    return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,620);
}
std::optional<NativeRoute> mitra_world_gate_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(read<int>(target,L"m_UniqueId")!=1||
       path(target)!=L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_1")return {};
    // Approach the live gate along either side of the road. The baked shortcut
    // into the hillside can stop the player within metres of the trigger.
    constexpr ActivationBox west_road{{16545.,21922.,-20.},{140.,272.,90.},0.};
    constexpr std::array west_turns{Vec3{16513.,21960.,-44.},Vec3{16513.,21790.,-51.},
        Vec3{16533.,21763.,-53.6}};
    if(auto route=verified_trigger_turns(pawn,target,start,west_road,west_turns,axes,scale,ground_check,path_id,480))
        return route;
    constexpr ActivationBox east_road{{16790.,21512.,-12.},{190.,200.,95.},0.};
    constexpr std::array east_turns{Vec3{16791.,21479.,-28.7},Vec3{16671.,21608.,-52.6}};
    return verified_trigger_turns(pawn,target,start,east_road,east_turns,axes,scale,ground_check,path_id,480);
}

std::optional<NativeRoute> mozul_station_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(!mozul_world_entrance(target))return {};
    // Stop inside the interaction volume on the open side of the entrance.
    // The baked target is farther in against the structure.
    constexpr ActivationBox approach{{-3720,14382,266},{230,120,60},0};
    constexpr std::array turns{Vec3{-3725,14384,265.65},Vec3{-3758.5,14384,265.65}};
    return verified_trigger_turns(pawn,target,start,approach,turns,axes,scale,ground_check,path_id);
}
std::optional<NativeRoute> earth_shrine_door_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    // The bake can lead diagonally into the door's wall. Sweep the centre of
    // the forecourt to a point that overlaps the live trigger before the wall.
    constexpr ActivationBox forecourt{{-3880,0,-200},{650,1240,130},0};
    constexpr std::array turns{Vec3{-3760,0,-197.85},Vec3{-3282,0,-197.85}};
    return verified_trigger_turns(pawn,target,start,forecourt,turns,axes,scale,ground_check,path_id,640);
}
constexpr ActivationBox oblivion_reward_hall{{820.,80800.,122.},{2440.,1730.,180.},0};
std::array<Vec3,4> oblivion_reward_turns(double y) {
    return {Vec3{2415.,y+164.,97.},Vec3{2800.,y+164.,157.15},
        Vec3{2800.,y+4.,157.15},Vec3{3060.,y+4.,157.15}};
}
std::optional<NativeRoute> oblivion_reward_passage_walk(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    if(!inside_box(oblivion_reward_hall,start))return {};
    const auto gate=capture_oblivion_reward_passage(pawn,target);
    if(!gate)return {};
    // The open door leads across a low threshold, then around the alcove wall.
    // Sweep the walked lane to the game's live transition box on the far side.
    return verified_trigger_turns(pawn,target,start,oblivion_reward_hall,oblivion_reward_turns(gate->center.y),
        axes,scale,ground_check,path_id,1100,
        log_query?std::string_view{"Oblivion Palace reward passage"}:std::string_view{});
}
std::optional<NativeRoute> oblivion_return_to_hall(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,Vec3 destination,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    if(!inside_box(oblivion_reward_hall,destination)||actor_world(target)!=actor_world(pawn))return {};
    const auto gate=capture_oblivion_reward_alcove(pawn,start);
    const auto sweep=gate?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    // The game returns the party behind the same wall. Rejoin the hall through
    // the open threshold before routing to an exit, door or interaction.
    const auto through=oblivion_reward_turns(gate->center.y);
    const bool across_hall=destination.x>1800.&&std::abs(destination.y-through.front().y)>scale*3.5;
    const Vec3 hall{across_hall?1900.:2200.,through.front().y,97.15};
    std::vector<Vec3> turns{through[2],through[1],through[0],hall};
    double arrival;
    if(const auto onward_gate=capture_oblivion_reward_passage(pawn,target)) {
        const auto onward=oblivion_reward_turns(onward_gate->center.y);
        const auto end=activation_approach(*onward_gate,{sweep->radius,sweep->half_height},onward.back(),scale);
        if(!end)return {};
        if(across_hall)turns.push_back({hall.x,onward.front().y,hall.z});
        turns.insert(turns.end(),onward.begin(),onward.end());
        arrival=end->arrival_metres;
    } else {
        const auto box=is(target,L"/Script/mucha.CPP_MapTransitionTrigger")?capture_activation_box(target):
            capture_interaction_box(target,pawn);
        if(!box||!current_walking_mesh(pawn,library,mesh))return {};
        // Cross the hall before turning toward the next door, clear of the resident.
        if(across_hall)turns.push_back({hall.x,destination.y,hall.z});
        const auto from=turns.back();
        auto onward=interaction_route_on_mesh(*sweep,library,mesh,from,*box,destination.z,scale);
        if(!onward||onward->path.points.size()<2)return {};
        const auto join=onward->path.points.front();
        if(std::hypot(join.x-from.x,join.y-from.y)>scale*.05)return {};
        turns.insert(turns.end(),onward->path.points.begin()+1,onward->path.points.end());
        arrival=onward->arrival_metres;
    }
    return verified_walking_turns(*sweep,oblivion_reward_hall,start,turns,axes,scale,ground_check,path_id,arrival,1700,
        log_query?std::string_view{"Oblivion Palace return to hall"}:std::string_view{});
}
bool oblivion_first_chamber_safe(UObject* target) {
    return read<int>(target,L"m_UniqueId")==58&&
        path(target)==L"/Game/Map/Town/02Lan/02Lan_22/GD/Town_02Lan_22_01_GD.Town_02Lan_22_01_GD:"
            L"PersistentLevel.BP_MapGimmick_TreasureBox_Safe_C_2";
}
std::optional<NativeRoute> oblivion_safe_walk(const CapsuleSweep& sweep,const ActivationBox& interaction,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    constexpr ActivationBox chamber{{2790.,67280.,350.},{2048.,1280.,350.},0};
    // Use the centre aisle to climb, then turn to the safe's lower-left corner.
    constexpr std::array turns{Vec3{2760.22,67250.,302.149},Vec3{2760.22,67510.732,305.996},
        Vec3{2789.276,67510.732,307.575}};
    const auto arrival=activation_approach(interaction,{sweep.radius,sweep.half_height},turns.back(),scale);
    if(!arrival)return {};
    return verified_walking_turns(sweep,chamber,start,turns,axes,scale,ground_check,path_id,arrival->arrival_metres,650,
        log_query?std::string_view{"Oblivion Palace first chamber safe"}:std::string_view{});
}
std::optional<NativeRoute> olderion_south_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox road{{3240,-3420,420},{5000,3710,450},0};
    // Keep clear of the upper street residents, use the stair centerline and
    // cross the center of the bridge before turning around the lower plaza.
    constexpr std::array turns{
        Vec3{7785,-754,722.15},Vec3{7710,-650,722.15},Vec3{7450,-470,722.15},
        Vec3{7280,-450,722.15},Vec3{7130,-365,722.15},Vec3{6650,0,722.15},
        Vec3{6540,-175,722.15},Vec3{5260,-175,122.15},Vec3{5200,0,122.15},
        Vec3{4900,0,122.15},Vec3{4770,-430,122.15},Vec3{4640,-725,122.15},
        Vec3{4420,-1030,122.15},Vec3{3900,-1030,122.15},
        Vec3{2990,-790,122.15},Vec3{2498,-1282,457.15},Vec3{1869,-1911,457.15},
        Vec3{1395,-2385,122.24},Vec3{1010,-2220,122.15},Vec3{774,-2107,122.15},
        Vec3{580,-2010,122.15},Vec3{390,-1910,122.15},Vec3{310,-1696,122.15},
        Vec3{-260,-700,147.15},Vec3{-690,-240,147.15},Vec3{-730,-220,147.15},
        Vec3{-1600,10,52.15},Vec3{-1660,10,52.15}
    };
    return verified_trigger_turns(pawn,target,start,road,turns,axes,scale,ground_check,path_id,2400);
}
std::optional<direct_nav::Path> join_verified_walking_prefix(UObject* pawn,UObject* system,UObject* mesh,
        std::vector<Vec3> points,Vec3 goal,double scale,const CapsuleSweep* sweep=nullptr) {
    if(points.size()<2||!current_walking_mesh(pawn,system,mesh))return {};
    auto onward=direct_nav::find_path(direct_navigation_api(),pawn,system,mesh,points.back(),goal);
    if(!onward.valid||onward.points.empty())return {};
    const auto join=onward.points.front();
    const auto gap=std::hypot(join.x-points.back().x,join.y-points.back().y);
    if(gap>scale*.05) {
        if(!sweep||gap>scale*.65)return {};
        const auto floor=checked_walking_leg(points.back(),join,scale,sweep->floor_z,sweep->ground_probe());
        if(!floor||std::abs(floor->z-join.z)>sweep->step_height)return {};
        points.push_back(*floor);
    }
    points.insert(points.end(),onward.points.begin()+1,onward.points.end());
    onward.points=std::move(points);
    onward.offset_points.clear();
    return onward;
}
std::optional<NativeRoute> dungeon_gate_crossing(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox passage{{1535,-47055,2},{440,170,100},0};
    constexpr Vec3 landing{1847,-47055.25,2.15},exit{4000,-47520,74.04};
    if(start.x>=landing.x-scale*.05||!inside_box(passage,start))return {};
    // Opening the gate updates collision, while the two baked surfaces stay
    // separate. Verify the short crossing to a point on the onward surface.
    const auto sweep=capture_capsule_sweep(pawn);
    const auto box=sweep?capture_activation_box(target):std::nullopt;
    if(!box)return {};
    const auto floor=room_lane(*sweep,passage,start,landing,scale);
    const auto goal=floor?project_navigation(pawn,library,mesh,exit,{scale*.04,scale*.04,scale*.22}):std::nullopt;
    if(!goal||!goal->on_mesh)return {};
    auto native=join_verified_walking_prefix(pawn,library,mesh,{start,*floor},goal->position,scale);
    if(!native)return {};
    const auto approach=activation_approach(*box,{sweep->radius,sweep->half_height},native->points.back(),scale);
    if(!approach)return {};
    PathSnapshot snapshot{std::move(native->points),axes.right,axes.up,scale,true,false};
    if(!describe_route(snapshot))return {};
    std::optional<GroundCoverage> ground;
    std::string reason;
    std::size_t rejoin{};
    if(ground_check) {
        if(const auto policy=capture_ground_policy(pawn,scale))
            ground=ordinary_ground_path(pawn,library,mesh,snapshot,path_id,policy->budget,reason,rejoin,
                GroundProof::CapsulePrefix,1);
        else reason="The character's walking and braking state could not be read.";
    }
    return NativeRoute{.snapshot=std::move(snapshot),.ground=ground,.ground_reason=std::move(reason),
        .activation_arrival_metres=approach->arrival_metres,.swept_mesh=ground&&ground->swept_ground?path(mesh):std::wstring{}};
}
std::optional<direct_nav::Path> surveyed_walking_turn(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale,std::size_t& prefix_legs,std::optional<double>* arrival=nullptr) {
    const auto name=path(target);
    const auto id=read<int>(target,L"m_UniqueId");
    const bool reizan=id==5&&name==L"/Game/Map/Dng/09Pha/09Pha_40/EV/Dng_09Pha_40_01_EV.Dng_09Pha_40_01_EV:"
        L"PersistentLevel.BP_MapGimmick_EventTrigger_C_1";
    const auto main_trail_pickup=id==22?thunderclap_collectible_approach(target):std::nullopt;
    const bool thunderclap=main_trail_pickup.has_value()||
        (id==9&&name==L"/Game/Map/Dng/04Dir/04Dir_40/EV/Dng_04Dir_40_01_EV.Dng_04Dir_40_01_EV:"
            L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_3");
    constexpr std::wstring_view mountain= L"/Game/Map/Dng/04Dir/04Dir_40/GD/"
        L"Dng_04Dir_40_01_GD.Dng_04Dir_40_01_GD:PersistentLevel.";
    const bool lower_chest=name.starts_with(mountain)&&
        ((id==24&&std::wstring_view(name).substr(mountain.size())==L"BP_MapGimmick_TreasureBox002_C_1")||
         (id==25&&std::wstring_view(name).substr(mountain.size())==L"BP_MapGimmick_TreasureBox002_C_2"));
    const bool lower_exit=id==2&&thunderclap_lower_exit(target);
    const bool tower_chamber=tower_chamber_return(target);
    const bool lower_tower_portal=id==2&&name==L"/Game/Map/Dng/10Cry/10Cry_40/GD/Dng_10Cry_40_01_GD.Dng_10Cry_40_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_4";
    const bool middle_reach=id==12&&name==L"/Game/Map/Dng/10Cry/10Cry_40/GD/Dng_10Cry_40_01_GD.Dng_10Cry_40_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_17";
    const bool enterprise_helm=id==1&&name==L"/Game/Map/Town/00Com/00Com_01/GD/Town_00Com_01_GD.Town_00Com_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_2";
    if(enterprise_helm) {
        // The bake can lead into the port railing from the aft deck. Cross
        // the flat deck at the player's X before joining the native approach.
        constexpr ActivationBox deck{{1200.,0.,16.},{100.,270.,45.},0};
        if(start.y>=180.||!inside_box(deck,start))return {};
        const auto sweep=capture_capsule_sweep(pawn);
        const auto cross=sweep?room_lane(*sweep,deck,start,{start.x,200.,start.z},scale):std::nullopt;
        auto route=cross?join_verified_walking_prefix(pawn,system,mesh,{start,*cross},goal,scale):std::nullopt;
        if(route)prefix_legs=1;
        return route;
    }
    if(!reizan&&!thunderclap&&!lower_chest&&!lower_exit&&!tower_chamber&&!middle_reach&&!lower_tower_portal)return {};
    const auto interaction=(thunderclap||lower_chest)&&arrival?capture_interaction_box(target,pawn):std::nullopt;
    if((thunderclap||lower_chest)&&!interaction)return {};
    constexpr ActivationBox lower{{-9285.,8820.,1445.},{335.,610.,180.},0};
    constexpr ActivationBox middle{{-7270.,8310.,3040.},{260.,230.,190.},0};
    constexpr ActivationBox upper{{-6880.,10545.,4010.},{345.,330.,175.},0};
    constexpr std::array low_turn{Vec3{-9241.8,9004.1,1502.15},Vec3{-9241.8,9165.9,1502.15},
        Vec3{-9203.,9225.7,1502.15},Vec3{-9031.,9268.5,1502.15}};
    constexpr std::array mid_turn{Vec3{-7369.,8196.,3002.15},Vec3{-7240.,8196.,3002.15},
        Vec3{-7110.,8215.,3002.15},Vec3{-7108.5,8460.,3079.}};
    constexpr std::array high_turn{Vec3{-7098.8,10660.9,4052.15},Vec3{-6907.,10675.9,4052.15},
        Vec3{-6708.6,10675.9,4052.15},Vec3{-6685.,10300.4,4052.15}};
    // The Thunderclap bake cuts the wall while descending. Keep the
    // capsule on the ramp until the level section opens to the west.
    constexpr ActivationBox descent{{4548.,1645.,655.},{200.,560.,290.},0};
    constexpr std::array ramp_turn{Vec3{4560.,1420.,698.8},Vec3{4560.,1810.,503.8},
        Vec3{4560.,2104.,402.15},Vec3{4485.,2155.,402.15}};
    // On the side trail, stay right of the inside rock and rejoin after
    // turning onto the lower shelf. Rejoining on the ramp restarts the bend.
    constexpr ActivationBox side_descent{{3260.,-10050.,1010.},{300.,750.,240.},0};
    constexpr std::array side_turn{Vec3{3390.,-9690.,960.},Vec3{3404.,-10325.,802.15},
        Vec3{3404.,-10718.,802.15},Vec3{2966.,-10559.,802.15}};
    // Portal 7's bake cuts the lower chamber ramp's inside wall.
    constexpr ActivationBox chamber_turn{{-1390.,-90810.,947.},{490.,240.,120.},0};
    constexpr std::array chamber_ramp{Vec3{-1440.7,-90735.5,881.96},Vec3{-1579.6,-90735.5,895.85},
        Vec3{-1696.,-90896.,956.15}};
    // Both meshes contain the centre of the rising stair strip. Join away
    // from the outer rail and its adjacent lower-floor polygons.
    constexpr ActivationBox middle_approach{{540.,-297550.,2710.},{540.,370.,375.},0.};
    constexpr std::array middle_stairway{Vec3{205.,-297650.,2482.15},Vec3{420.,-297650.,2590.},
        Vec3{950.,-297650.,2942.}};
    // The native route can stall where it crosses the lip of the lower
    // portal walkway. Use the path walked with the controller.
    constexpr ActivationBox portal_walkway{{9150.,16525.,510.},{330.,80.,65.},0.};
    constexpr std::array portal_turn{Vec3{9408.,16525.,502.15}};
    const ActivationBox* lane=nullptr;
    std::span<const Vec3> turns;
    if(tower_chamber&&start.x>-1696.&&inside_box(chamber_turn,start)){lane=&chamber_turn;turns=chamber_ramp;}
    else if(middle_reach&&start.x<920.&&inside_box(middle_approach,start)){lane=&middle_approach;turns=middle_stairway;}
    else if(lower_tower_portal&&start.x<9360.&&inside_box(portal_walkway,start)){lane=&portal_walkway;turns=portal_turn;}
    else if(thunderclap&&start.y<2110.&&inside_box(descent,start)){lane=&descent;turns=ramp_turn;}
    else if((lower_chest||lower_exit)&&start.x>3035.&&inside_box(side_descent,start)){lane=&side_descent;turns=side_turn;}
    else if(reizan&&inside_box(lower,start)&&start.x<-9095.){lane=&lower;turns=low_turn;}
    else if(reizan&&inside_box(middle,start)&&start.y<8415.){lane=&middle;turns=mid_turn;}
    else if(reizan&&inside_box(upper,start)&&(start.x<-6810.||start.y>10540.)){lane=&upper;turns=high_turn;}
    if(!lane)return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    // Join the native route after the inside corner, using the slope and
    // railing clearance from the same live capsule. On the chamber
    // ramp, retain the entrance pivot until the party has passed the wall.
    const std::size_t last_join=tower_chamber&&start.x>chamber_ramp[1].x+8.?
        chamber_ramp.size()-1:turns.size();
    for(std::size_t first=last_join;first>0;--first) {
        std::vector<Vec3> prefix{start};
        for(const auto next:turns.subspan(first-1)) {
            const auto floor=room_lane(*sweep,*lane,prefix.back(),next,scale);
            if(!floor||std::abs(floor->z-next.z)>scale*.22)break;
            prefix.push_back(*floor);
        }
        const auto legs=prefix.size()-1;
        if(legs!=turns.size()-first+1)continue;
        if(interaction) {
            // Keep the interaction solver's swept approach at the far end.
            auto onward=interaction_route_on_mesh(*sweep,system,mesh,prefix.back(),*interaction,goal.z,scale,
                lower_chest,main_trail_pickup,main_trail_pickup.has_value());
            if(!onward||onward->path.points.empty()||
               std::hypot(onward->path.points.front().x-prefix.back().x,
                          onward->path.points.front().y-prefix.back().y)>scale*.05)continue;
            prefix.insert(prefix.end(),onward->path.points.begin()+1,onward->path.points.end());
            onward->path.points=std::move(prefix);
            onward->path.offset_points.clear();
            *arrival=onward->arrival_metres;
            prefix_legs=legs;
            return std::move(onward->path);
        }
        if(auto route=join_verified_walking_prefix(pawn,system,mesh,std::move(prefix),goal,scale)) {
            prefix_legs=legs;
            return route;
        }
    }
    return {};
}

std::optional<direct_nav::Path> cave_world_switchback(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale) {
    constexpr ActivationBox road{{660,5360,120},{225,220,70},0};
    if(!inside_box(road,start))return {};
    const bool toward_cave=cave_world_south_entrance(target)&&start.x<737.&&start.y>=5180.;
    const bool toward_olderion=olderion_world_entrance(target)&&start.x>=600.&&start.y>5372.;
    if(!toward_cave&&!toward_olderion)return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    // The baked funnel cuts across the trees on the inside of this bend.
    constexpr Vec3 foot{605,5362,105.66},outer{605,5502,117.56},top{747,5502,129.74};
    std::vector<Vec3> points{start};
    const auto append=[&](Vec3 turn) {
        if(std::hypot(turn.x-points.back().x,turn.y-points.back().y)<scale*.06)return true;
        const auto floor=room_lane(*sweep,road,points.back(),turn,scale);
        if(!floor)return false;
        points.push_back(*floor);
        return true;
    };
    if(toward_cave) {
        if(start.y<5350.&&!append(foot))return {};
        if(start.y<5494.&&!append(outer))return {};
        if(!append(top))return {};
    } else {
        if(start.x>740.&&start.y<5494.&&!append(top))return {};
        if(start.x>615.&&!append(outer))return {};
        if(!append(foot))return {};
    }
    return join_verified_walking_prefix(pawn,system,mesh,std::move(points),goal,scale);
}
std::optional<direct_nav::Path> factory_desert_bend(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale) {
    if(path(target)!=L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_38"||
       read<int>(target,L"m_UniqueId")!=33)return {};
    constexpr ActivationBox road{{-10320,18015,690},{180,535,130},0};
    if(!inside_box(road,start)||start.y<17518.)return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    // Descend to the open side of the rock before following the native route.
    constexpr std::array turns{Vec3{-10334,18303,690.45},Vec3{-10382,18235,654.28},Vec3{-10382,17510,607.48}};
    std::vector<Vec3> points{start};
    for(const auto turn:turns) {
        if(start.y-turn.y<scale*.06)continue;
        const auto floor=room_lane(*sweep,road,points.back(),turn,scale);
        if(!floor)return {};
        points.push_back(*floor);
    }
    return join_verified_walking_prefix(pawn,system,mesh,std::move(points),goal,scale);
}
std::optional<NativeRoute> cave_lake_walking_route(UObject* pawn,UObject* target,Vec3 start,Vec3 goal,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr std::wstring_view level=
        L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:PersistentLevel.";
    const auto name=path(target);
    if(!name.starts_with(level))return {};
    const auto actor=std::wstring_view(name).substr(level.size());
    const auto id=read<int>(target,L"m_UniqueId");
    constexpr ActivationBox corridor{{1540,-4500,-350},{1810,690,470},0};
    // Recast splits the bottom of the drained ramp. Follow the physical
    // center of the passage with the player's capsule and floor checks.
    constexpr Vec3 turn{-100,-4950,2.15};
    if(id==1&&actor==L"BP_MapTransitionTrigger_C_10") {
        constexpr std::array points{turn,Vec3{3200,-4950,-699.23}};
        return verified_trigger_turns(pawn,target,start,corridor,points,axes,scale,ground_check,path_id);
    }
    if(id==17&&actor==L"BP_MapTransitionTrigger_C_9") {
        constexpr std::array points{turn,Vec3{-100,-3820,2.15}};
        return verified_trigger_turns(pawn,target,start,corridor,points,axes,scale,ground_check,path_id);
    }
    constexpr ActivationBox lower_landing{{920,-9250,100},{400,650,140},0};
    constexpr Vec3 corner{1030,-9750,102.15},foot{1030,-8800,102.15};
    if(id==3&&actor==L"BP_MapTransitionTrigger_C_12") {
        constexpr std::array points{foot,corner,Vec3{620,-9750,102.15}};
        return verified_trigger_turns(pawn,target,start,lower_landing,points,axes,scale,ground_check,path_id);
    }
    if(id==1&&actor==L"BP_MapGimmick_Object_Ladderwood_C_0"&&std::abs(goal.z-102.15)<60.) {
        constexpr std::array points{corner,foot,Vec3{1180,-8800,102.15}};
        const auto sweep=capture_capsule_sweep(pawn);
        if(sweep)return verified_walking_turns(*sweep,lower_landing,start,points,axes,scale,ground_check,path_id,.08);
    }
    return {};
}
std::optional<NativeRoute> old_town_story_route(UObject* pawn,UObject* target,int event,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    // After the party splits, both live bakes can lose the lower streets.
    // These lanes stay on the dry floor and use the active event volume.
    constexpr double street_floor=-657.85;
    if(event==3) {
        if(start.y>-7000&&start.x>300)return {};
        constexpr ActivationBox street{{1200,-7250,street_floor},{1560,1875,110},0};
        constexpr std::array turns{Vec3{78,-8060,street_floor},Vec3{483,-8372,street_floor},
            Vec3{483,-8649,street_floor},Vec3{2625,-8649,street_floor}};
        return verified_trigger_turns(pawn,target,start,street,turns,axes,scale,ground_check,path_id);
    }
    if(event==2) {
        constexpr ActivationBox bridge{{4800,-8070,-625},{2150,820,160},0};
        constexpr std::array turns{Vec3{5159,-8665,-608.14},Vec3{5693,-8357,street_floor},
            Vec3{6720,-7484,street_floor}};
        return verified_trigger_turns(pawn,target,start,bridge,turns,axes,scale,ground_check,path_id);
    }
    constexpr ActivationBox square{{6100,-3560,street_floor},{1250,3860,120},0};
    // Finish the crossing before turning into the last street. The diagonal
    // from the square clips the inside corner with the player's capsule.
    constexpr std::array turns{Vec3{6635,-5205,street_floor},Vec3{6635,-3701,street_floor},
        Vec3{6439,-3380,street_floor},Vec3{5460,-2859,street_floor},Vec3{5221,-2859,street_floor},
        Vec3{5221,-990,street_floor},Vec3{5460,-990,street_floor}};
    return verified_trigger_turns(pawn,target,start,square,turns,axes,scale,ground_check,path_id,1600,
        "Old Town square");
}
std::optional<NativeRoute> verified_interaction_turns(UObject* pawn,UObject* target,Vec3 start,
        const ActivationBox& bounds,std::span<const Vec3> turns,WalkingAxes axes,double scale,
        bool ground_check,std::uint64_t path_id,std::string_view diagnostic={},bool repair_corner=false,
        double join_metres=8.,std::size_t probes=1600) {
    if(!inside_box(bounds,start)||turns.empty())return {};
    const auto box=capture_interaction_box(target,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const auto approach=activation_approach(*box,{sweep->radius,sweep->half_height},turns.back(),scale);
    if(!approach) {
        if(!diagnostic.empty())log("NAV "+std::string(diagnostic)+" endpoint outside interaction area: "+coordinates(turns.back()));
        return {};
    }
    return verified_walking_turns(*sweep,bounds,start,turns,axes,scale,ground_check,path_id,
        approach->arrival_metres,probes,diagnostic,repair_corner,join_metres);
}

// A talk prompt surrounds an occupied capsule. Choose a clear face or
// corner from the last stretch, then prove every turn from the live pawn.
std::optional<NativeRoute> verified_talk_walk(UObject* pawn,UObject* target,Vec3 start,
        const ActivationBox& bounds,std::span<const Vec3> lane,WalkingAxes axes,double scale,
        bool ground_check,std::uint64_t path_id,std::string_view diagnostic) {
    if(lane.empty()||!inside_box(bounds,start))return {};
    const auto box=capture_interaction_box(target,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    const auto last=lane.back();
    auto candidates=box_corner_approaches(*box,capsule,last.z);
    for(const auto gap:{.60,.82}) {
        const auto sides=interaction_side_approaches(*box,capsule,last.z,gap,.85);
        candidates.insert(candidates.end(),sides.begin(),sides.end());
    }
    const auto distance=[&](Vec3 point){return std::hypot(point.x-last.x,point.y-last.y);};
    std::stable_sort(candidates.begin(),candidates.end(),[&](Vec3 a,Vec3 b){return distance(a)<distance(b);});
    std::size_t probes=480;
    for(const auto point:candidates) {
        const auto floor=room_lane(*sweep,bounds,last,point,scale,&probes);
        if(!floor||std::abs(floor->z-last.z)>scale*.2)continue;
        const auto approach=activation_approach(*box,capsule,*floor,scale);
        if(!approach)continue;
        std::vector<Vec3> turns(lane.begin(),lane.end());
        turns.push_back(*floor);
        return verified_walking_turns(*sweep,bounds,start,turns,axes,scale,ground_check,path_id,
            approach->arrival_metres,3100,diagnostic,true,12.);
    }
    if(!diagnostic.empty())log("NAV "+std::string(diagnostic)+" no clear approach at "+coordinates(last));
    return {};
}

std::optional<NativeRoute> gaberada_street(UObject* pawn,UObject* target,Vec3 start,WalkingAxes axes,double scale,
        bool ground_check,std::uint64_t path_id,bool log_query) {
    constexpr ActivationBox town{{2050,-1900,95},{2350,2050,270},0};
    if(!inside_box(town,start))return {};
    // The navmesh cuts into the kerb near the upper street. Step clear,
    // then use the ramps on the correct side of the row of buildings.
    constexpr Vec3 corner{2670.76,-3517.02,161.97};
    constexpr Vec3 ramp{2720.76,-3367.02,161.97};
    constexpr Vec3 store{1560,-2610,82.15};
    constexpr Vec3 lodging{3770,-2110,240.17};
    if(path(target)==L"/Game/Map/Town/08Gro/08Gro_01/GD/Town_08Gro_01_01_GD.Town_08Gro_01_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_2"&&start.y<-2600.&&start.x>2200.) {
        constexpr std::array leave{corner,ramp,Vec3{2375.76,-1567.02,156.30},Vec3{1790.76,-1112.02,156.30},
            Vec3{1270.76,-787.02,81.24},Vec3{-80,-300,-97.85}};
        return verified_trigger_turns(pawn,target,start,town,leave,axes,scale,ground_check,path_id,1600,
            log_query?"Gaberada exit":"",false,20.);
    }
    if(gaberada_facility_door_open(target)!=false)return {};
    const bool inn=read<int>(target,L"m_UniqueId")==2;
    const auto walk=[&](std::span<const Vec3> turns) {
        return verified_interaction_turns(pawn,target,start,town,turns,axes,scale,ground_check,path_id,
            log_query?"Gaberada street":"",false,20.);
    };
    if(inn) {
        constexpr std::array from_town{Vec3{1390,-860,96.43},Vec3{2300,-1490,156.30},Vec3{2440,-1770,156.30},
            Vec3{2440,-1910,156.30},Vec3{2510,-1980,156.30},lodging};
        constexpr std::array from_store{Vec3{1485,-2335,82.15},Vec3{1485,-1620,164.74},Vec3{1650,-1455,211.08},
            Vec3{2255,-1455,156.30},Vec3{2475,-1675,156.30},Vec3{2475,-1950,156.30},Vec3{2585,-2005,156.30},lodging};
        constexpr std::array from_street{corner,Vec3{3670.76,-2167.02,240.18},lodging};
        if(start.x>=2300.)return walk(from_street);
        if(start.y<-1530.)return walk(from_store);
        return walk(from_town);
    }
    constexpr std::array from_town{Vec3{1416,-876,105.02},Vec3{1480,-2540,82.15},store};
    constexpr std::array from_street{corner,ramp,Vec3{2320.76,-1517.02,156.30},Vec3{2220.76,-1467.02,156.30},
        Vec3{1620.76,-1467.02,211.08},Vec3{1520.76,-1567.02,183.72},Vec3{1470.76,-2467.02,82.15},store};
    constexpr std::array from_inn{Vec3{2540,-2000,156.30},Vec3{2375,-1835,156.30},Vec3{2320,-1505,156.30},
        Vec3{1880,-1450,178.19},Vec3{1605,-1505,202.13},Vec3{1495,-1615,167.52},Vec3{1440,-2440,82.15},store};
    if(start.x<1700.)return walk(from_town);
    if(start.x>3000.&&start.y>-2800.)return walk(from_inn);
    return walk(from_street);
}

std::optional<NativeRoute> mysidia_story_walk(UObject* pawn,UObject* target,Vec3 start,Vec3 goal,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    auto* world=actor_world(pawn);
    if(actor_world(target)!=world)return {};
    const auto area=path(world);
    const auto id=read<int>(target,L"m_UniqueId");
    const bool exit=is(target,L"/Script/mucha.CPP_MapTransitionTrigger");
    const bool event=is(target,L"/Script/mucha.CPP_MapGimmick_EventTrigger");
    if(exit&&id==45&&area==L"/Game/Map/Wld/Wld_PL.Wld_PL"&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_69") {
        // The mesh shortcut out of town crosses a break in the hillside.
        // Follow the supported ridge west of the tower to the shrine gate.
        constexpr ActivationBox road{{-17300,-9450,85},{900,1500,230},0};
        constexpr std::array turns{Vec3{-17463,-8324,32.29},Vec3{-17463,-8515,75.12},
            Vec3{-17403,-8506,60.30},Vec3{-17140,-8498,85.78},Vec3{-17000,-8498,108.51},
            Vec3{-17038,-8787,124.49},Vec3{-17038,-8837,131.17},Vec3{-17042,-8978,131.17},Vec3{-17145,-8981,115.02},
            Vec3{-17136,-9238,131.19},Vec3{-17136,-9755,128.23},Vec3{-17226,-9876,122.95},
            Vec3{-17168,-10044,113},Vec3{-17166,-10404,65},Vec3{-17135,-10446,64},
            Vec3{-16957,-10447,87},Vec3{-16793,-10520,45},Vec3{-16719,-10520,43},Vec3{-16708,-10573,43.42}};
        if(auto route=verified_trigger_turns(pawn,target,start,road,turns,axes,scale,ground_check,path_id,
                3000,"Victoria shrine road",true,6.))return route;
    }
    if(exit&&id==77&&area==L"/Game/Map/Wld/Wld_PL.Wld_PL"&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_77") {
        // The approach from town bends around a gap in the hillside before
        // following the ridge. Verify the footholds and the entrance overlap.
        constexpr ActivationBox road{{-17400.,-8810.,90.},{820.,1200.,240.},0.};
        constexpr std::array turns{Vec3{-17930.,-8091.,8.24},Vec3{-17785.,-8267.,7.89},
            Vec3{-17427.,-8273.,18.46},Vec3{-17338.,-8339.,18.76},Vec3{-17203.,-8474.,51.09},
            Vec3{-17068.,-8609.,106.63},Vec3{-17038.,-8787.,124.49},Vec3{-17038.,-9154.,131.13},
            Vec3{-17038.,-9534.,143.06},Vec3{-17019.5,-9558.6,146.76},Vec3{-16930.1,-9558.6,170.24}};
        return verified_trigger_turns(pawn,target,start,road,turns,axes,scale,ground_check,path_id,
            2600,"Mysidia tower road",true);
    }
    if(area==L"/Game/Map/Com/00Com/00Com_49/Com_00Com_49_PL.Com_00Com_49_PL"&&exit&&id==0) {
        // The final step is a right turn after the second rise. The
        // transition box sits above the lane at the end of the crossing.
        constexpr ActivationBox lane{{5600,50400,5330},{6500,1330,360},0};
        constexpr std::array turns{Vec3{1800,50000,5102.15},Vec3{2800,50000,5102.15},
            Vec3{3800,50000,5102.15},Vec3{4800,50000,5102.15},Vec3{5800,50000,5278.76},
            Vec3{6800,50000,5302.15},Vec3{7800,50000,5302.15},Vec3{8800,50000,5378.76},
            Vec3{9800,50000,5502.15},Vec3{10900,50000,5502.15},Vec3{10900,51150,5502.15}};
        return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
            3200,"Battlefield crossing",true,14.);
    }
    if(area==L"/Game/Map/Com/00Com/00Com_47/Com_00Com_47_PL.Com_00Com_47_PL"&&event&&id==6) {
        constexpr ActivationBox lane{{16900,280,200},{2040,2450,250},0};
        if(!inside_box(lane,start))return {};
        const auto box=capture_activation_box(target);
        const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
        if(!sweep)return {};
        const WalkingCapsule capsule{sweep->radius,sweep->half_height};
        const std::array goals{Vec3{17140.,1450.,202.15},box->center,Vec3{17860.,1450.,202.15}};
        const auto probe=sweep->ground_probe();
        const auto walk=[&](Vec3 from,Vec3 to)->std::optional<Vec3> {
            to.z=from.z;
            if(!inside_box(lane,to))return {};
            const auto feet=probe.project(to);
            if(!feet||!inside_box(lane,*feet)||probe.blocked(from,*feet)!=false)return {};
            return feet;
        };
        const auto route=checked_walking_path(start,goals,.58*scale,780,walk,[&](Vec3 feet) {
            return activation_approach(*box,capsule,feet,scale).has_value();
        });
        if(!route)return {};
        return verified_trigger_turns(pawn,target,start,lane,std::span{*route}.subspan(1),axes,scale,ground_check,
            path_id,2600,"Battlefield beyond save",false,5.);
    }
    if(area==L"/Game/Map/Dng/07Mys/07Mys_44/Dng_07Mys_44_PL.Dng_07Mys_44_PL") {
        if(exit&&id==18) {
            constexpr ActivationBox lane{{-850,16600,40},{1840,1500,220},0};
            constexpr std::array turns{Vec3{-580,16500,2.15},Vec3{100,16500,2.15},Vec3{430,16500,2.15}};
            return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
                1600,"Psyche Battlefield gate",true);
        }
        if(exit&&id==0) {
            constexpr ActivationBox lane{{-1810,15130,40},{920,2140,220},0};
            constexpr std::array turns{Vec3{-1890.,14758.,2.15},Vec3{-1890.,13290.,2.15}};
            return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
                1600,"Fina's psyche entrance passage",true);
        }
        // After the tower, the gate opens onto a continuation outside the first visit's mesh.
        if((event&&id==14)||(exit&&id==11)) {
            constexpr ActivationBox lane{{-1350,18100,40},{1390,2450,220},0};
            constexpr std::array approach{Vec3{-1100,16500,2.15},Vec3{-1100,18864,2.15}};
            constexpr std::array passage{Vec3{-1100,18864,2.15},Vec3{-1540,19140,2.15},Vec3{-1540,20052,-41.10}};
            return verified_trigger_turns(pawn,target,start,lane,event?std::span<const Vec3>(approach):
                std::span<const Vec3>(passage),axes,scale,ground_check,path_id,2000,"Psyche open gate",true);
        }
        if(!is(target,L"/Script/mucha.CPP_MapGimmick_InteractEventTrigger"))return {};
        constexpr ActivationBox courtyard{{-1140.,16500.,60.},{1400.,2900.,200.},0.};
        constexpr std::array gate{Vec3{-1640.,15820.,2.15},Vec3{-710.,15820.,2.15},
            Vec3{-710.,16245.,2.15},Vec3{-445.,16245.,2.15}};
        constexpr std::array chasm{Vec3{-1100.,16500.,2.15},Vec3{-1100.,18965.,2.15},Vec3{-1475.,19180.,2.15}};
        constexpr std::array book{Vec3{-1559.,16625.,2.15},Vec3{-1559.,16575.,2.15}};
        std::span<const Vec3> turns;
        if(id==1)turns=gate;
        else if(id==2)turns=chasm;
        else if(id==27)turns=book;
        else return {};
        return verified_interaction_turns(pawn,target,start,courtyard,turns,axes,scale,ground_check,path_id,
            "Fina's psyche courtyard",true);
    }
    if(area==L"/Game/Map/Dng/07Mys/07Mys_45/Dng_07Mys_45_PL.Dng_07Mys_45_PL"&&start.y>73500.) {
        constexpr ActivationBox camp{{-2450,77250,150},{1920,2390,180},0};
        if(exit&&(id==14||id==16)) {
            const std::array turns{Vec3{-2500,77350,102.15},Vec3{id==14?-3900.:-900.,77350,102.15}};
            return verified_trigger_turns(pawn,target,start,camp,turns,axes,scale,ground_check,path_id,
                1800,"Psyche camp",true,15.);
        }
        if(is(target,L"/Script/mucha.CPP_MapUnit_NPC")&&inside_box(camp,start)) {
            // The two southern contacts are behind a row of other people.
            // Leave room for the person immediately beside the player.
            const bool west=std::hypot(goal.x+2380.,goal.y-75460.)<10.;
            const bool east=std::hypot(goal.x+1230.,goal.y-75520.)<10.;
            if(west||east) {
                const std::array turns{Vec3{-2680,76140,102.15},Vec3{-2744,75825,102.15},
                    Vec3{-2450,75700,102.15},Vec3{-1980,75600,102.15},Vec3{-1500,75520,102.15}};
                return verified_talk_walk(pawn,target,start,camp,
                    std::span{turns}.first(west?3:5),axes,scale,ground_check,path_id,"Veritas camp contact");
            }
        }
    }
    if(area==L"/Game/Map/Dng/07Mys/07Mys_46/Dng_07Mys_46_PL.Dng_07Mys_46_PL"&&start.z>50.) {
        // The map icon is the disclosed objective while the parallel memory
        // trigger is inactive. Its approach starts along the entry corridor.
        constexpr ActivationBox lane{{-2280,41150,125},{5460,4070,240},0};
        if(path(target)==L"/Game/Map/Dng/07Mys/07Mys_46/EV/Dng_07Mys_46_EV.Dng_07Mys_46_EV:"
                L"PersistentLevel.BP_MapIconPoint_C_2"&&std::hypot(goal.x+1167.,goal.y-39704.)<20.) {
            const std::array turns{Vec3{1000,39700,102.15},Vec3{100,39700,102.15},Vec3{goal.x,goal.y,102.15}};
            if(const auto sweep=capture_capsule_sweep(pawn))
                return verified_walking_turns(*sweep,lane,start,turns,axes,scale,ground_check,path_id,.38,
                    1900,"Psyche junction",true,14.);
        }
        if(event&&id==19) {
            constexpr std::array turns{Vec3{1000,39700,102.15},Vec3{100,39700,102.15},Vec3{-787,39702,102.15}};
            return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
                1900,"Psyche memory",true,14.);
        }
        if(exit&&id==12) {
            constexpr std::array turns{Vec3{1000,39700,102.15},Vec3{1000,38400,102.15},Vec3{1000,37100,102.15}};
            return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
                1900,"Psyche return junction",true,14.);
        }
        if(exit&&(id==13||id==15)) {
            // The short west lane ends at a wall. Both directions must use
            // the walkways around the outside of the courtyard.
            constexpr std::array around{
                Vec3{-1280,39700,102.15},Vec3{-1280,40900,102.15},Vec3{-1280,42100,102.15},
                Vec3{-1280,43300,102.15},Vec3{-1280,44700,102.15},Vec3{-2710,44700,102.15},
                Vec3{-4140,44700,102.15},Vec3{-5600,44700,102.15},Vec3{-5600,43400,102.15},
                Vec3{-5600,42100,102.15}};
            std::array<Vec3,around.size()+3> turns;
            if(id==13) {
                turns[0]={-3830,39700,102.15};
                turns[1]={-2550,39700,102.15};
                std::copy(around.begin(),around.end(),turns.begin()+2);
                turns.back()={-7000,42100,102.15};
            } else {
                std::reverse_copy(around.begin(),around.end(),turns.begin());
                turns[around.size()]={100,39700,102.15};
                turns[around.size()+1]={1400,39700,102.15};
                turns.back()={2760,39700,102.15};
            }
            return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
                4100,"Psyche north road",true,16.);
        }
    }
    if(area==L"/Game/Map/Dng/07Mys/07Mys_46/Dng_07Mys_46_PL.Dng_07Mys_46_PL"&&((event&&id==2)||(exit&&id==0))) {
        // The south section's collision wraps around a wall outside the baked mesh.
        constexpr ActivationBox lane{{150,-33450,45},{3800,3740,180},0};
        constexpr std::array corners{Vec3{3215,-31100,2.15},Vec3{3130,-32792,2.15},Vec3{3130,-34600,2.15},
            Vec3{3130,-36145,2.15},Vec3{3105,-36595,2.15},Vec3{-2675,-36595,2.15},Vec3{-2750,-35555,2.15}};
        std::array<Vec3,corners.size()+1> turns;
        if(event)std::copy(corners.begin(),corners.end(),turns.begin());
        else std::reverse_copy(corners.begin(),corners.end(),turns.begin());
        turns.back()=event?Vec3{-2750,-33992,2.15}:Vec3{3251,-30284,2.15};
        return verified_trigger_turns(pawn,target,start,lane,turns,axes,scale,ground_check,path_id,
            2600,"Fina's psyche southern passage",true);
    }
    if(area==L"/Game/Map/Town/07Mys/07Mys_01/Town_07Mys_01_PL.Town_07Mys_01_PL") {
        if(exit&&id==0) {
            constexpr ActivationBox room{{-3085.,15600.,2012.15},{350.,225.,110.},0.};
            constexpr std::array turns{Vec3{-3339.,15600.,2000.}};
            return verified_trigger_turns(pawn,target,start,room,turns,axes,scale,ground_check,path_id);
        }
        if(const auto pad=capture_mysidia_warp(pawn,target,true)) {
            constexpr ActivationBox street{{17850,1810,172.15},{750,980,115},0};
            const std::array turns{Vec3{17824.,1251.,172.15},
                Vec3{pad->center.x,pad->center.y,172.15}};
            return verified_interaction_turns(pawn,target,start,street,turns,axes,scale,ground_check,path_id,
                "Mysidia lower portal",true);
        }
    }
    if(area==L"/Game/Map/Dng/07Mys/07Mys_43/Dng_07Mys_43_PL.Dng_07Mys_43_PL"&&id==12&&
       is(target,L"/Script/mucha.CPP_MapGimmick_Object_DoorBase")&&
       std::hypot(goal.x-chapter_five::tower_entrance_landing.x,goal.y-chapter_five::tower_entrance_landing.y,
           goal.z-chapter_five::tower_entrance_landing.z)<1.) {
        constexpr ActivationBox approach{{-425.,0.,170.},{1460.,650.,100.},0};
        constexpr std::array turns{Vec3{640.,0.,170.},chapter_five::tower_entrance_landing};
        if(const auto sweep=capture_capsule_sweep(pawn))
            return verified_walking_turns(*sweep,approach,start,turns,axes,scale,ground_check,path_id,
                .16,1100,"Mysidia tower entrance",true);
    }
    return {};
}

std::optional<NativeRoute> kol_village_walk(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(actor_world(target)!=actor_world(pawn))return {};
    constexpr std::wstring_view outdoors=L"/Game/Map/Town/02Lan/02Lan_20/GD/"
        L"Town_02Lan_20_01_GD.Town_02Lan_20_01_GD:PersistentLevel.";
    constexpr std::wstring_view scott_path=L"/Game/Map/Town/02Lan/02Lan_20/EV/"
        L"Town_02Lan_20_01_EV.Town_02Lan_20_01_EV:PersistentLevel.BP_MapUnit_NPC_C_18";
    const auto name=path(target);
    const auto id=read<int>(target,L"m_UniqueId");
    const bool scott=id==9&&is(target,L"/Script/mucha.CPP_MapUnit_NPC")&&name==scott_path;
    constexpr ActivationBox street{{7950.,7035.,-35.},{1510.,2035.,180.},0};
    if(id==11&&is(target,L"/Script/mucha.CPP_MapUnit_NPC")&&
       name==L"/Game/Map/Town/02Lan/02Lan_20/EV/Town_02Lan_20_01_EV.Town_02Lan_20_01_EV:"
             L"PersistentLevel.BP_MapUnit_NPC_C_3") {
        constexpr std::array to_stablehand{Vec3{7374.,6034.,-32.65},Vec3{7374.,6675.,-124.06},
            Vec3{7041.,6682.,-47.16},Vec3{7022.,7654.,-6.5},Vec3{6905.,7668.,-7.68}};
        return verified_interaction_turns(pawn,target,start,street,to_stablehand,axes,scale,ground_check,path_id,
            "Kol stablehand");
    }
    if(!scott&&!name.starts_with(outdoors))return {};
    const auto suffix=scott?std::wstring_view{}:std::wstring_view(name).substr(outdoors.size());
    // Both native meshes omit part of the lane around the oasis. The bends
    // come from a controller replay and each route is swept from the live feet.
    if(scott||(id==8&&suffix==L"BP_MapGimmick_Object_Door_Single002_C_5")) {
        constexpr ActivationBox oasis_street{{7800.,7035.,-35.},{1660.,2035.,180.},0};
        if(!inside_box(oasis_street,start))return {};
        std::vector<Vec3> street_turns{{6650.,8080.,7.},{6650.,7385.,-7.06},{7000.,7386.,-3.28},
            {7036.,6716.,-45.24},{7342.,6716.,-113.35},{7342.,6105.,-40.61}};
        if(scott) {
            street_turns.insert(street_turns.end(),{{7406.83,6118.23,-46.74},{7406.83,5789.95,2.38}});
            const auto box=capture_interaction_box(target,pawn);
            const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
            if(!sweep)return {};
            const WalkingCapsule capsule{sweep->radius,sweep->half_height};
            const auto approaches=box_corner_approaches(*box,capsule,street_turns.back().z);
            // The approach has a rounded obstacle beside the talk box.
            // A single chord cuts through it where native walking slides around.
            constexpr ActivationBox talk_area{{7375.,5750.,3.},{170.,155.,70.},0};
            std::size_t probes=480;
            const auto route=checked_walking_path(street_turns.back(),approaches,scale*.20,90,
                [&](Vec3 from,Vec3 to){return room_lane(*sweep,talk_area,from,to,scale,&probes);},
                [&](Vec3 feet){return activation_approach(*box,capsule,feet,scale).has_value();});
            if(!route)return {};
            street_turns.insert(street_turns.end(),route->begin()+1,route->end());
        } else street_turns.insert(street_turns.end(),{{8381.,6102.,-44.03},{8992.,6102.,-16.},{9094.,6001.,-.8}});
        if(auto route=verified_interaction_turns(pawn,target,start,oasis_street,street_turns,axes,scale,ground_check,path_id,
            scott?"Kol Scott":"Kol inn door",true))return route;
        // Along the north bank, a straight connection to the street cuts the oasis wall.
        constexpr ActivationBox bank{{7150.,8410.,-35.},{800.,650.,100.},0};
        if(!inside_box(bank,start))return {};
        const auto sweep=capture_capsule_sweep(pawn);
        if(!sweep)return {};
        const std::array street_joins{Vec3{6650.,8440.,4.},street_turns.front()};
        const auto probe=sweep->ground_probe();
        const auto walk=[&](Vec3 from,Vec3 to)->std::optional<Vec3> {
            to.z=from.z;
            if(!inside_box(bank,to))return {};
            const auto floor=probe.project(to);
            return floor&&probe.blocked(from,*floor)==false?floor:std::nullopt;
        };
        const auto joined=[&](Vec3 feet) {
            return std::any_of(street_joins.begin(),street_joins.end(),[&](Vec3 join) {
                return std::hypot(feet.x-join.x,feet.y-join.y)<=scale*.18&&std::abs(feet.z-join.z)<=scale*.2;
            });
        };
        const auto prefix=checked_walking_path(start,street_joins,scale*.30,420,walk,joined);
        if(!prefix)return {};
        std::vector<Vec3> turns;
        for(std::size_t i=1;i+1<prefix->size();++i) {
            const auto a=(*prefix)[i-1],b=(*prefix)[i],c=(*prefix)[i+1];
            const auto x=b.x-a.x,y=b.y-a.y,u=c.x-b.x,v=c.y-b.y;
            if(std::abs(x*v-y*u)>scale*scale*.0001||x*u+y*v<=0.)turns.push_back(b);
        }
        turns.push_back(prefix->back());
        turns.insert(turns.end(),street_turns.begin(),street_turns.end());
        return verified_interaction_turns(pawn,target,start,oasis_street,turns,axes,scale,ground_check,path_id,
            {},true);
    }
    if(id==5&&suffix==L"BP_MapTransitionTrigger_C_5") {
        constexpr std::array through_inn{Vec3{9100.,6033.,1.},Vec3{9230.,6033.,2.}};
        return verified_trigger_turns(pawn,target,start,street,through_inn,axes,scale,ground_check,path_id,400,
            "Kol inn doorway");
    }
    return {};
}
std::optional<NativeRoute> mobliz_service_lift_walk(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(actor_world(target)!=actor_world(pawn)||!is(target,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact")||
       read<int>(target,L"m_UniqueId")!=0||
       path(target)!=L"/Game/Map/Dng/04Dir/04Dir_43/GD/Dng_04Dir_43_01_GD.Dng_04Dir_43_01_GD:"
                     L"PersistentLevel.BP_MapGimmick_Floor_Elevator_Interact_002_C_1")return {};
    const auto dock=getter<Vec3>(target,L"K2_GetActorLocation");
    if(!dock||!finite(*dock)||std::abs(dock->z+10.)>15.)return {};
    // The upper walkway meets the docked platform at the opening between the railings.
    constexpr ActivationBox landing{{3800.,3600.,0.},{1150.,470.,105.},0};
    constexpr std::array turns{Vec3{3928.,3600.,10.57},Vec3{4560.,3600.,13.29},Vec3{4626.,3812.,13.29}};
    return verified_interaction_turns(pawn,target,start,landing,turns,axes,scale,ground_check,path_id,"Mobliz lift dock");
}
std::optional<NativeRoute> sian_ayaka_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool diagnostic) {
    constexpr std::wstring_view courtyard=L"/Game/Map/Town/09Pha/09Pha_01/EV/Town_09Pha_01_01_EV."
        L"Town_09Pha_01_01_EV:PersistentLevel.";
    if(!is(target,L"/Script/mucha.CPP_MapUnit_NPC"))return {};
    const auto name=path(target);
    if(!name.starts_with(courtyard))return {};
    const auto actor=std::wstring_view(name).substr(courtyard.size());
    const auto id=read<int>(target,L"m_UniqueId");
    if(!(id==1&&actor==L"BP_MapUnit_NPC_C_1")&&!(id==3&&actor==L"BP_MapUnit_NPC_C_10"))return {};
    constexpr ActivationBox town{{-150.,-290.,220.},{2620.,2000.,270.},0};
    // The native path cuts the bridge rail and the corner of the second stairs.
    // Stay between the bridge rails, then line up with each stair landing.
    const std::array turns{Vec3{-2050.,0.,2.15},Vec3{-1440.13,-1646.78,2.15},
        Vec3{-1000.,-1650.,2.15},
        Vec3{-613.,-1660.,8.2},Vec3{-211.,-1667.,143.46},Vec3{53.,-1641.,54.53},
        Vec3{228.,-1670.,2.15},Vec3{417.,-1424.,2.15},Vec3{588.,-990.,2.15},
        Vec3{605.,-535.,202.15},Vec3{605.,-210.,202.15},Vec3{690.,-55.,202.15},
        Vec3{690.,0.,202.15},Vec3{1240.,0.,402.15},Vec3{1615.,-30.,402.15},
        id==1?Vec3{1910.,-125.,402.15}:Vec3{1744.,-229.,402.15}};
    return verified_interaction_turns(pawn,target,start,town,turns,axes,scale,ground_check,path_id,
        diagnostic?"Sian upper courtyard":"",true);
}

std::optional<NativeRoute> chapter_seven_walking_route(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool diagnostic) {
    const auto name=path(target);
    const auto id=read<int>(target,L"m_UniqueId");
    const auto follow=[&](const ActivationBox& bounds,std::span<const Vec3> points,const char* label,
                          std::size_t probes,double join=8.) {
        return verified_trigger_turns(pawn,target,start,bounds,points,axes,scale,ground_check,path_id,
            probes,diagnostic?label:"",true,join);
    };
    if(id==1&&name==L"/Game/Map/Town/09Pha/09Pha_01/GD/Town_09Pha_01_01_GD.Town_09Pha_01_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_2") {
        constexpr ActivationBox town{{-150.,-290.,220.},{2620.,2000.,270.},0};
        constexpr std::array points{Vec3{1240.,0.,402.15},Vec3{690.,0.,202.15},Vec3{690.,-55.,202.15},
            Vec3{605.,-210.,202.15},Vec3{605.,-535.,202.15},Vec3{588.,-990.,2.15},
            Vec3{417.,-1424.,2.15},Vec3{228.,-1670.,2.15},Vec3{53.,-1641.,54.53},
            Vec3{-211.,-1667.,143.46},Vec3{-613.,-1660.,8.2},Vec3{-1000.,-1650.,2.15},
            Vec3{-1440.13,-1646.78,2.15},Vec3{-2050.,0.,2.15},Vec3{-2420.,0.,2.15}};
        return follow(town,points,"Sian main exit",2600);
    }
    if(id==28&&name==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_30") {
        // Follow the bend uphill to the gate, including the short live approach
        // beyond the final polygon of the Default bake.
        constexpr ActivationBox approach{{-4790.,-17490.,115.},{1670.,410.,140.},0};
        constexpr std::array points{Vec3{-3900.,-17435.,38.},Vec3{-4496.,-17480.,39.05},
            Vec3{-4850.,-17497.,35.97},Vec3{-5149.,-17534.,35.97},Vec3{-5434.,-17530.,34.37},
            Vec3{-5514.,-17512.,46.},Vec3{-5544.,-17482.,52.2},Vec3{-5584.,-17448.,61.2},
            Vec3{-5700.,-17370.,86.},Vec3{-5763.,-17329.,98.5},Vec3{-5808.,-17320.,107.5},
            Vec3{-5888.,-17320.,122.6},Vec3{-5950.,-17328.,135.},Vec3{-6023.,-17378.,147.55},
            Vec3{-6108.,-17458.,169.77},Vec3{-6165.,-17534.,179.64},Vec3{-6192.,-17534.,181.5},Vec3{-6186.,-17577.,185.85}};
        // Look for the next bend before testing shortcuts across the rock.
        return follow(approach,onward_lane(start,points,scale,3.),"Pharm road to Mt. Reizan",2300,3.);
    }

    if(id==5&&name==L"/Game/Map/Town/00Com/00Com_01/EV/Town_00Com_01_EV.Town_00Com_01_EV:"
        L"PersistentLevel.BP_MapUnit_NPC_C_8") {
        // Approach the side of the bridge from the foot of the ramp.
        constexpr ActivationBox bridge{{1100.,300.,150.},{1250.,460.,205.},0};
        constexpr std::array points{Vec3{1150.,0.,16.},Vec3{1150.,424.,16.},Vec3{1242.,424.,16.},
            Vec3{1665.,458.,260.09},Vec3{1895.,458.,272.71},
            Vec3{2013.,525.,272.71},Vec3{2117.,561.,272.71}};
        return verified_interaction_turns(pawn,target,start,bridge,points,axes,scale,ground_check,path_id,
            diagnostic?"Enterprise bridge to Lid":"",true);
    }

    constexpr std::wstring_view waterfall=L"/Game/Map/Dng/05Old/05Old_43/EV/Dng_05Old_43_01_EV."
        L"Dng_05Old_43_01_EV:PersistentLevel.";
    if(name.starts_with(waterfall)) {
        const auto actor=std::wstring_view(name).substr(waterfall.size());
        if(id==4&&actor==L"BP_MapGimmick_InteractEventTrigger_C_2") {
            constexpr ActivationBox lane{{1180.,5480.,2.15},{1350.,365.,90.},0};
            constexpr std::array points{Vec3{1200.,5480.,2.15},Vec3{2270.,5475.,2.15}};
            return verified_interaction_turns(pawn,target,start,lane,points,axes,scale,ground_check,path_id,
                diagnostic?"Waterfall Way water ley line":"");
        }
        if(id==7&&actor==L"BP_MapGimmick_FieldItem_C_1") {
            constexpr ActivationBox lane{{230.,19030.,2.15},{650.,1050.,90.},0};
            constexpr std::array points{Vec3{45.,19045.,2.15},Vec3{180.,18616.,2.15},
                Vec3{385.,18396.,2.15},Vec3{480.,18376.,2.15}};
            return verified_interaction_turns(pawn,target,start,lane,points,axes,scale,ground_check,path_id,
                diagnostic?"Waterfall Way flower":"",true);
        }
    }

    // The floating road is physically walkable above the world navigation bake.
    // The end of each route lies inside the active gate, away from its wall.
    constexpr std::wstring_view pharm=L"/Game/Map/Wld/GD/Wld_09Pha_02_GD.Wld_09Pha_02_GD:PersistentLevel.";
    if(name.starts_with(pharm)) {
        const auto actor=std::wstring_view(name).substr(pharm.size());
        if(id==65&&actor==L"BP_MapTransitionTrigger_C_1") {
            constexpr ActivationBox path_bounds{{-8340.,-15870.,1185.},{270.,620.,190.},0};
            constexpr std::array points{Vec3{-8425.,-15930.,1174.36},Vec3{-8345.,-15640.,1259.07},
                Vec3{-8325.,-15560.,1260.50},Vec3{-8245.,-15370.,1261.66}};
            return follow(path_bounds,points,"Lake Ryusei to Forest Path",1000);
        }
        if(id==64&&actor==L"BP_MapTransitionTrigger_C_0") {
            constexpr ActivationBox path_bounds{{-7715.,-14780.,1260.},{320.,260.,120.},0};
            constexpr std::array points{Vec3{-7670.,-14755.,1274.16},Vec3{-7665.,-14755.,1274.39}};
            return follow(path_bounds,points,"Forest Path to Wandering Lands",880);
        }
    }
    if(id==0&&name==L"/Game/Map/Dng/09Pha/09Pha_41/GD/Dng_09Pha_41_01_GD.Dng_09Pha_41_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_0") {
        // The live bake returns a partial route across the two shallow ramps.
        constexpr ActivationBox trail{{5650.,50500.,5310.},{5900.,1000.,295.},0};
        // Rejoin the middle of the trail before the wall on the right.
        // Heading straight to the ramp from the shoulder clips that wall.
        constexpr std::array points{Vec3{5200.,50120.,5102.27},Vec3{5490.,50124.,5122.},
            Vec3{6048.,50136.,5302.15},Vec3{7640.,50172.,5302.15},Vec3{8682.,50196.,5320.},
            Vec3{9072.,50204.,5502.15},
            Vec3{9770.,50160.,5502.11},Vec3{11150.,50820.,5502.11},Vec3{11150.,51150.,5502.11}};
        return follow(trail,onward_lane(start,points,scale),"Wandering Lands outer trail",2600);
    }
    if(wandering_crystal_gate(target)) {
        // The native Default path has a connected gate approach, but its
        // inset corners still skim the upper trail's jagged railings.
        constexpr ActivationBox trail{{13945.,95.,107.},{3740.,1760.,155.},0};
        constexpr std::array points{Vec3{11082.,8.,2.15},Vec3{12190.,-1081.,2.15},
            Vec3{12355.,-1288.,2.15},Vec3{12363.,-1465.,2.15},Vec3{12650.,-1480.,2.15},
            Vec3{12990.,-1430.,2.15},Vec3{15004.,-1430.,154.8},Vec3{15553.,-1430.,202.15},
            Vec3{15729.,-1418.,202.15},Vec3{15950.,-1327.,202.15},Vec3{16188.,-1182.,202.15},
            Vec3{16327.,-1037.,202.15},Vec3{16528.,-840.,202.15},Vec3{16435.,-130.,202.15},
            Vec3{16427.,492.,202.15},Vec3{16377.,610.,202.15},Vec3{16377.,850.,202.15},
            Vec3{16385.,1008.,202.15},
            Vec3{16461.,1104.,202.15},Vec3{16527.,1142.,202.15},Vec3{16718.,1251.,202.15},
            Vec3{17376.,1632.,202.15}};
        return follow(trail,onward_lane(start,points,scale),"Wandering Lands Dark Crystal trail",4200);
    }
    // The Forest Path bakes do not cover the floor between the native gates.
    // Use the authored ground and wall lanes, checked against the live capsule.
    constexpr ActivationBox lower{{220.,-34090.,2.15},{3560.,4000.,125.},0};
    constexpr ActivationBox upper{{-1510.,41000.,102.15},{4610.,4100.,130.},0};
    constexpr std::wstring_view forest_gate=L"/Game/Map/Dng/09Pha/09Pha_42/GD/Dng_09Pha_42_01_GD."
        L"Dng_09Pha_42_01_GD:PersistentLevel.";
    if(name.starts_with(forest_gate)) {
        const auto actor=std::wstring_view(name).substr(forest_gate.size());
        if(id==0&&actor==L"BP_MapTransitionTrigger_C_0") {
            constexpr std::array points{
            Vec3{-2897.75,-37529.09,2.15},Vec3{-2553.24,-36917.79,2.15},Vec3{-2450.17,-36751.71,2.15},
            Vec3{-2418.11,-36720.88,2.15},Vec3{-2261.14,-36631.83,2.15},Vec3{-2225.84,-36620.57,2.15},
            Vec3{-2028.19,-36600.46,2.15},Vec3{2633.35,-36330.00,2.15},Vec3{2644.25,-36329.34,2.15},
            Vec3{2827.02,-36307.04,2.15},Vec3{2859.53,-36296.55,2.15},Vec3{2998.55,-36220.01,2.15},
            Vec3{3035.73,-36181.26,2.15},Vec3{3109.78,-36032.41,2.15},Vec3{3118.19,-36005.78,2.15},
            Vec3{3142.41,-35845.64,2.15},Vec3{3143.42,-35832.08,2.15},Vec3{3238.,-35775.,2.15},Vec3{3243.,-35220.,2.15},
            Vec3{3243.43,-30309.61,2.15}};
            return follow(lower,onward_lane(start,points,scale),"Forest Path lower trail",3500);
        }
        if(id==2&&actor==L"BP_MapTransitionTrigger_C_2") {
            constexpr std::array points{
            Vec3{-1215.17,40040.00,102.15},Vec3{-780.55,39903.39,102.15},Vec3{-601.15,39862.27,102.15},
            Vec3{-581.04,39860.00,102.15},Vec3{2214.70,39679.55,102.15}};
            return follow(upper,onward_lane(start,points,scale),"Forest Path upper exit",2000);
        }
    }
    if(id==6&&name==L"/Game/Map/Dng/09Pha/09Pha_42/EV/Dng_09Pha_42_01_EV.Dng_09Pha_42_01_EV:"
        L"PersistentLevel.BP_MapGimmick_EventTrigger_C_0") {
        constexpr std::array points{
            Vec3{-5596.85,43164.43,102.15},Vec3{-5500.00,44011.74,102.15},Vec3{-5495.66,44039.33,102.15},
            Vec3{-5431.71,44237.85,102.15},Vec3{-5421.15,44259.84,102.15},Vec3{-5316.79,44417.92,102.15},
            Vec3{-5292.84,44442.38,102.15},Vec3{-5168.26,44528.43,102.15},Vec3{-5141.09,44541.13,102.15},
            Vec3{-4976.11,44586.75,102.15},Vec3{-4952.13,44590.00,102.15},Vec3{-2054.19,44590.00,102.15},
            Vec3{-2023.93,44584.76,102.15},Vec3{-1827.73,44514.74,102.15},Vec3{-1808.86,44505.38,102.15},
            Vec3{-1660.35,44408.65,102.15},Vec3{-1636.47,44385.88,102.15},Vec3{-1537.89,44249.19,102.15},
            Vec3{-1524.96,44223.31,102.15},Vec3{-1474.07,44059.91,102.15},Vec3{-1470.00,44033.15,102.15},
            Vec3{-1215.17,40121.69,102.15}};
        return follow(upper,onward_lane(start,points,scale),"Forest Path Story trail",3500);
    }
    return {};
}

constexpr ActivationBox factory_upper_walkway{{2840,13700,2190},{1740,1300,190},0};
constexpr std::array factory_maze_turns{
    Vec3{2099,12898,2102.15},Vec3{2092,13804,2102.15},Vec3{2755,13808,2094.3},
    Vec3{2755,14707,2095.3},Vec3{3548,14707,2095.3},Vec3{3548,13808,2094.3},
    Vec3{4340,13808,2102.15}
};
std::optional<NativeRoute> walk_on_live_floor(UObject* pawn,UObject* library,UObject* mesh,
        std::vector<Vec3> points,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,double arrival) {
    PathSnapshot route{std::move(points),axes.right,axes.up,scale,true,false};
    if(!describe_route(route))return {};
    std::optional<GroundCoverage> ground;
    std::string reason;
    std::size_t rejoin{};
    if(ground_check) {
        if(const auto policy=capture_ground_policy(pawn,scale))
            ground=ordinary_ground_path(pawn,library,mesh,route,path_id,policy->budget,reason,rejoin,GroundProof::CapsuleSweep);
        else reason="The character's walking and braking state could not be read.";
    }
    return NativeRoute{.snapshot=std::move(route),.ground=ground,.ground_reason=std::move(reason),
        .activation_arrival_metres=arrival,.swept_mesh=ground&&ground->swept_ground?path(mesh):std::wstring{},
        .bypass_rejoin=rejoin};
}
std::vector<Vec3> walking_lane_suffix(Vec3 start,std::span<const Vec3> walkway,double scale,
        double start_height_tolerance_metres=2.25,double minimum_join_gap_metres=.07) {
    Vec3 join{};
    double distance=scale*2.7;
    std::size_t next{};
    for(std::size_t i=1;i<walkway.size();++i) {
        const auto a=walkway[i-1],b=walkway[i];
        const double x=b.x-a.x,y=b.y-a.y;
        const auto length_squared=x*x+y*y;
        if(length_squared<=0.)continue;
        const auto t=std::clamp(((start.x-a.x)*x+(start.y-a.y)*y)/length_squared,0.,1.);
        const Vec3 point{a.x+x*t,a.y+y*t,a.z+(b.z-a.z)*t};
        const auto gap=std::hypot(start.x-point.x,start.y-point.y);
        if(gap<=distance&&std::abs(start.z-point.z)<scale*start_height_tolerance_metres) {
            join=point;distance=gap;next=i;
        }
    }
    if(!next)return {};
    std::vector<Vec3> points{start};
    if(distance>scale*minimum_join_gap_metres)points.push_back(join);
    for(;next<walkway.size();++next) {
        const auto point=walkway[next];
        if(std::hypot(points.back().x-point.x,points.back().y-point.y)>scale*.025)
            points.push_back(point);
    }
    return points;
}
std::optional<NativeRoute> zoldaad_tunnel_ladder_crossing(UObject* pawn,UObject* ladder,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    const auto fail=[&](const char* reason)->std::optional<NativeRoute> {
        if(log_query)log(std::string("NAV tunnel ladder: ")+reason+" from="+coordinates(start));
        return {};
    };
    if(start.y<500.||start.z>-300.||!current_walking_mesh(pawn,library,mesh))return {};
    const auto box=capture_interaction_box(ladder,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return fail("live landing or walking capsule unavailable");
    // At this chapter's open passage, the two native meshes still end on
    // opposite sides of the old gate. Join the verified walking strips.
    constexpr ActivationBox passage{{-2528.,665.,-598.},{140.,250.,90.},0.};
    constexpr Vec3 near_side{-2539.,802.,-598.},far_side{-2528.,470.,-598.};
    std::vector<Vec3> points{start};
    if(!inside_box(passage,start)) {
        auto prefix=direct_nav::find_path(direct_navigation_api(),pawn,library,mesh,start,near_side);
        if(!prefix.valid||prefix.points.size()<2)return fail("near side is unreachable");
        points=std::move(prefix.points);
    }
    const auto support=sweep->ground_probe().project(points.back());
    const auto crossing=support?room_lane(*sweep,passage,*support,far_side,scale):std::nullopt;
    if(!crossing)return fail("open passage lacks continuous support");
    auto onward=interaction_route_on_mesh(*sweep,library,mesh,*crossing,*box,box->center.z,scale,false,{},true);
    if(!onward||onward->path.points.size()<2||
       std::hypot(onward->path.points.front().x-crossing->x,onward->path.points.front().y-crossing->y)>scale*.06)return fail("the ladder landing cannot be joined from the far side");
    points.back()=*support;
    points.push_back(*crossing);
    points.insert(points.end(),onward->path.points.begin()+1,onward->path.points.end());
    return walk_on_live_floor(pawn,library,mesh,std::move(points),axes,scale,ground_check,path_id,onward->arrival_metres);
}
std::optional<direct_nav::Path> burning_castle_east_return(UObject* pawn,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale,bool log_query) {
    if(!burning_castle_world(actor_world(pawn))||goal.x<-12400.||goal.z<1000.||
       std::abs(start.z-402.15)>65.)return {};
    auto prefix=std::vector<Vec3>{start};
    if(start.x>-13580.&&start.x<-13080.&&start.y>=6270.&&start.y<=7180.) {
        // Leave the treasure alcove beside the chest before turning down the hall.
        prefix.push_back({-13585.,start.y,402.15});
    } else if(start.x>=-14815.&&start.x<-13800.&&start.y>=-560.&&start.y<=1175.&&
              (start.y>=540.||start.x<-14655.)) {
        // Pass the end of the landing rail before turning back toward the stairs.
        if(std::abs(start.x+14742.)>scale*.15)prefix.push_back({-14742.,start.y,402.15});
        prefix.push_back({-14742.,-642.,402.15});
    } else return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    const auto probe=sweep->ground_probe();
    for(std::size_t i=1;i<prefix.size();++i) {
        const auto floor=checked_walking_leg(prefix[i-1],prefix[i],scale,sweep->floor_z,probe);
        if(!floor) {
            if(log_query)log("NAV castle return floor rejected from="+coordinates(prefix[i-1])+" to="+coordinates(prefix[i]));
            return {};
        }
        prefix[i]=*floor;
    }
    auto route=join_verified_walking_prefix(pawn,system,mesh,std::move(prefix),goal,scale,&*sweep);
    if(log_query)log(std::string("NAV castle return ")+(route?"joined native route":"native rejoin unavailable")+
        " from="+coordinates(start)+" goal="+coordinates(goal));
    return route;
}
std::optional<direct_nav::Path> grandshelt_courtyard_departure(UObject* pawn,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale,bool log_query) {
    if(path(actor_world(pawn))!=L"/Game/Map/Town/01Gra/01Gra_01/Town_01Gra_01_PL.Town_01Gra_01_PL"||
       start.x>=5532.||goal.x<=5900.)return {};
    constexpr ActivationBox courtyard{{3638.,610.,2.25},{2180.,1200.,110.},0.};
    if(!inside_box(courtyard,start))return {};
    // The baked polygons cut through the hedge borders. Use the open aisle
    // along the east side of the fountain and reconnect past the far hedge.
    constexpr std::array lane{Vec3{1968.,479.,2.25},Vec3{1968.,1336.,2.25},
        Vec3{4250.,1336.,2.25},Vec3{4250.,1459.42,2.25},Vec3{5389.,1459.42,2.25},
        Vec3{5389.14,304.14,2.25},Vec3{5707.72,304.14,2.25}};
    auto prefix=walking_lane_suffix(start,lane,scale,.70);
    if(prefix.empty()&&start.y<1400.) {
        // Recover from either hedge when the player walks toward its centre.
        if(start.x<2020.)prefix={start,{start.x,1336.,2.25}};
        else if(start.x>=4150.&&start.x<4770.)prefix={start,{4250.,start.y,2.25},{4250.,1336.,2.25}};
        if(!prefix.empty()) {
            const auto lane_tail=std::span(lane).subspan(start.x<2020.?1:2);
            prefix.insert(prefix.end(),lane_tail.begin(),lane_tail.end());
        }
    }
    const auto sweep=prefix.size()>=2?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const auto probe=sweep->ground_probe();
    for(std::size_t i=1;i<prefix.size();++i) {
        const auto floor=checked_walking_leg(prefix[i-1],prefix[i],scale,sweep->floor_z,probe);
        if(!floor||!inside_box(courtyard,*floor)) {
            if(log_query)log("NAV capital courtyard floor rejected from="+coordinates(prefix[i-1])+" to="+coordinates(prefix[i]));
            return {};
        }
        prefix[i]=*floor;
    }
    auto route=join_verified_walking_prefix(pawn,system,mesh,std::move(prefix),goal,scale,&*sweep);
    if(log_query)log(std::string("NAV capital courtyard ")+(route?"joined native route":"native rejoin unavailable")+
        " from="+coordinates(start)+" goal="+coordinates(goal));
    return route;
}
std::optional<direct_nav::Path> grandshelt_castle_steps(UObject* pawn,UObject* target,UObject* system,
        UObject* mesh,Vec3 start,Vec3 goal,double scale) {
    if(start.x<8950.||start.x>9700.||std::abs(start.y)<scale*.40||std::abs(start.y)>380.||
       std::abs(start.z-2.25)>25.||read<int>(target,L"m_UniqueId")!=1||
       path(target)!=L"/Game/Map/Town/01Gra/01Gra_01/GD/Town_01Gra_01_GD.Town_01Gra_01_GD:PersistentLevel.BP_MapTransitionTrigger_C_4")
        return {};
    // Line up with the stairs before walking between the two guards.
    const auto sweep=capture_capsule_sweep(pawn);
    const auto center=sweep?checked_walking_leg(start,{start.x,0.,2.25},scale,sweep->floor_z,sweep->ground_probe()):std::nullopt;
    return center?join_verified_walking_prefix(pawn,system,mesh,{start,*center},goal,scale,&*sweep):std::nullopt;
}

std::optional<direct_nav::Path> mitra_bridge_departure(UObject* pawn,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale,bool log_query) {
    // Follow the deck between its rails. The native corner goes into the
    // near-side rail when approaching the pickups across the river.
    if(!world_map(actor_world(pawn))||goal.x>=16150.||goal.x<12800.||
       goal.y<21100.||goal.y>23500.||start.x<16026.||start.x>16745.||
       start.y<22090.||start.y>23130.)return {};
    constexpr std::array bridge{Vec3{16652.47,22105.,-8.},Vec3{16652.47,22313.24,40.64},
        Vec3{16652.47,22485.61,84.82},Vec3{16563.50,22574.58,75.06},Vec3{16456.71,22681.38,58.89},
        Vec3{16207.87,22930.22,84.72},Vec3{16026.20,23111.90,83.64}};
    auto points=walking_lane_suffix(start,bridge,scale,.38);
    const auto sweep=points.size()>=2?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const auto probe=sweep->ground_probe();
    for(std::size_t i=1;i<points.size();++i) {
        const auto floor=checked_walking_leg(points[i-1],points[i],scale,sweep->floor_z,probe);
        if(!floor) {
            if(log_query)log("NAV Mitra bridge floor rejected from="+coordinates(points[i-1])+" to="+coordinates(points[i]));
            return {};
        }
        points[i]=*floor;
    }
    auto route=join_verified_walking_prefix(pawn,system,mesh,std::move(points),goal,scale,&*sweep);
    if(route&&log_query)log("NAV Mitra bridge route from="+coordinates(start)+" goal="+coordinates(goal));
    return route;
}

std::optional<direct_nav::Path> felicitas_ruins_departure(UObject* pawn,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale) {
    constexpr ActivationBox shoulder{{4720.,13940.,30.},{215.,250.,55.},0};
    constexpr Vec3 bend{4539.31,14053.36,20.79};
    constexpr ActivationBox gate_ramp{{4230.,16005.,-5.},{100.,130.,110.},0};
    const bool on_shoulder=inside_box(shoulder,start)&&start.x>bend.x+scale*.10;
    const bool above_gate=inside_box(gate_ramp,start)&&start.x<4280.&&start.y<16070.;
    if(on_shoulder||above_gate) {
        // Take the bend on the higher road, or descend along the ramp before
        // turning toward the gate. Both diagonals cut across steep edges.
        const auto turn=on_shoulder?bend:Vec3{start.x,16083.42,start.z};
        const auto sweep=capture_capsule_sweep(pawn);
        const auto floor=sweep?room_lane(*sweep,on_shoulder?shoulder:gate_ramp,start,turn,scale):std::nullopt;
        if(floor&&capsule_floor_on_mesh(*sweep,system,mesh,*floor,scale))
            if(auto route=join_verified_walking_prefix(pawn,system,mesh,{start,*floor},goal,scale))return route;
    }
    constexpr ActivationBox slope{{5530.,14380.,60.},{220.,360.,80.},0};
    if(!inside_box(slope,start)||start.y>=14699.)return {};
    // Follow the passable curve down the slope. The baked shortcuts cut
    // across the rock at the spawn and the drop below the next bend.
    constexpr std::array lane{
        Vec3{5697.41,14044.32,106.38},Vec3{5683.,14098.,105.80},Vec3{5680.88,14143.34,105.53},
        Vec3{5680.88,14240.54,93.48},Vec3{5693.26,14398.24,49.25},Vec3{5663.15,14497.18,24.84},
        Vec3{5663.15,14605.36,16.13},Vec3{5548.90,14605.36,15.46},
        Vec3{5526.36,14648.03,20.19},Vec3{5455.40,14699.24,24.09},Vec3{5349.60,14719.79,24.04}
    };
    auto prefix=walking_lane_suffix(start,lane,scale,.35,.03);
    const auto sweep=prefix.size()>=2?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    std::size_t supported=1;
    for(;supported<prefix.size();++supported) {
        const auto floor=room_lane(*sweep,slope,prefix[supported-1],prefix[supported],scale);
        if(!floor)break;
        prefix[supported]=*floor;
    }
    prefix.resize(supported);
    while(prefix.size()>=2) {
        if(capsule_floor_on_mesh(*sweep,system,mesh,prefix.back(),scale))
            if(auto route=join_verified_walking_prefix(pawn,system,mesh,prefix,goal,scale))return route;
        prefix.pop_back();
    }
    return {};
}
std::optional<direct_nav::Path> sanctum_capital_departure(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,Vec3 goal,double scale,bool log_query) {
    if(read<int>(target,L"m_UniqueId")!=68||
       path(target)!=L"/Game/Map/Wld/GD/Wld_02Lan_GD.Wld_02Lan_GD:PersistentLevel.BP_MapTransitionTrigger_C_0")
        return {};
    constexpr ActivationBox verge{{12790.,20025.,65.},{625.,845.,180.},0};
    if(!inside_box(verge,start)||start.y<19680.)return {};
    // The straight mesh approach cuts across the crest near the capital.
    // Rejoin the road below it using the surveyed, continuous walking lane.
    constexpr std::array lane{
        Vec3{12627.82,20636.00,132.41},Vec3{12627.82,20473.93,112.57},Vec3{12627.82,20260.09,53.67},
        Vec3{12627.82,19847.98,51.51},Vec3{12679.29,19668.94,65.18}
    };
    auto prefix=walking_lane_suffix(start,lane,scale,.45,.03);
    if(prefix.size()<2)return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    const auto probe=sweep->ground_probe();
    std::size_t supported=1;
    for(;supported<prefix.size();++supported) {
        const auto floor=checked_walking_leg(prefix[supported-1],prefix[supported],scale,sweep->floor_z,probe);
        if(!floor||!inside_box(verge,*floor)) {
            if(log_query)log("NAV Sanctum surveyed segment unavailable from="+coordinates(prefix[supported-1])+
                " to="+coordinates(prefix[supported]));
            break;
        }
        prefix[supported]=*floor;
    }
    prefix.resize(supported);
    // A later shoulder may be temporarily obstructed. Keep the longest
    // verified prefix that reaches a native polygon and still leads to this gate.
    while(prefix.size()>=2) {
        if(capsule_floor_on_mesh(*sweep,system,mesh,prefix.back(),scale))
            if(auto route=join_verified_walking_prefix(pawn,system,mesh,prefix,goal,scale))return route;
        if(log_query)log("NAV Sanctum surveyed rejoin unavailable at="+coordinates(prefix.back()));
        prefix.pop_back();
    }
    return {};
}
std::optional<NativeRoute> factory_west_walk(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,Vec3 goal,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    const bool ladder=zoldaad_factory_west_ladder(target,goal);
    const bool pedestal=zoldaad_factory_west_pedestal(target,52);
    constexpr ActivationBox catwalk{{2550,11475,700},{930,790,125},0};
    constexpr ActivationBox ramp{{1800,11430,360},{1690,2430,400},0};
    const auto& bounds=pedestal?catwalk:ramp;
    if(!inside_box(bounds,start))return {};
    std::vector<Vec3> walkway;
    if(pedestal) {
        walkway={{3268,10850,702.15},{3268,12002,699.58},{2578,12002,694.18},
            {1853,12002,702.15},{1754,12133,702.15}};
    } else {
        walkway={{313,12650,12.49},{998,11110,2.15},{998,10458,2.15},{1164,10431,2.15},
            {2554,10430,202.15},{2786,10431,202.15},{2786,11164,502.01},
            {1529,11164,702.15},{1529,9703,702.15}};
        if(ladder) {
            if(start.x<1680.&&start.y<9703.)
                walkway={{1529,9356,702.15},{1529,9703,702.15}};
            walkway.insert(walkway.end(),{{2379,9703,691.33},{3239,9703,702.15},{3240,9150,702.15},{3170,9150,702.15}});
        } else walkway.push_back({1529,9356,702.15});
    }
    double arrival=.09;
    if(!ladder) {
        const auto box=capture_interaction_box(target,pawn);
        const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
        if(!sweep)return {};
        const auto approach=activation_approach(*box,{sweep->radius,sweep->half_height},walkway.back(),scale);
        if(!approach)return {};
        arrival=approach->arrival_metres;
    }
    if(std::hypot(start.x-walkway.back().x,start.y-walkway.back().y)<=scale*arrival&&
       std::abs(start.z-walkway.back().z)<scale*.15)return NativeRoute{.activation_reached=true};
    auto route=walk_on_live_floor(pawn,library,mesh,walking_lane_suffix(start,walkway,scale),
        axes,scale,ground_check,path_id,arrival);
    if(route)route->capsule_room=bounds;
    return route;
}
std::optional<NativeRoute> factory_upper_walk(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool returning) {
    if(!inside_box(factory_upper_walkway,start))return {};
    // The middle and right intersections connect in this orientation.
    // Check the live floor and rails along the next part of the walkway.
    constexpr Vec3 prompt{4488,13679,2102.15},corner{4340,13679,2102.15};
    double arrival=.08;
    std::vector<Vec3> walkway;
    if(returning) {
        walkway={prompt,corner};
        walkway.insert(walkway.end(),factory_maze_turns.rbegin(),factory_maze_turns.rend());
        walkway.insert(walkway.end(),{{1323,12898,2102.15},{1323,12650,2102.15},{1242,12650,2102.15}});
    } else {
        const auto box=capture_interaction_box(target,pawn);
        const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
        if(!sweep)return {};
        const auto approach=activation_approach(*box,{sweep->radius,sweep->half_height},prompt,scale);
        if(!approach)return {};
        arrival=approach->arrival_metres;
        walkway={{1388,14350,2302.15},{1388,12898,2102.15}};
        walkway.insert(walkway.end(),factory_maze_turns.begin(),factory_maze_turns.end());
        walkway.insert(walkway.end(),{corner,prompt});
    }
    if(std::hypot(start.x-walkway.back().x,start.y-walkway.back().y)<=scale*arrival&&
       std::abs(start.z-walkway.back().z)<scale*.15)return NativeRoute{.activation_reached=true};
    auto route=walk_on_live_floor(pawn,library,mesh,walking_lane_suffix(start,walkway,scale),
        axes,scale,ground_check,path_id,arrival);
    if(route)route->capsule_room=factory_upper_walkway;
    return route;
}
std::optional<NativeRoute> factory_conveyor_walk(UObject* pawn,UObject* library,UObject* mesh,
        const ActivationBox& box,WalkingCapsule capsule,Vec3 start,WalkingAxes axes,double scale,
        bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox platform{{2750,17630,500},{310,1340,330},0};
    if(!inside_box(platform,start))return {};
    // The arch is straight in XY. Follow its live grade between the turns so
    // height samples do not become steering corners on the ramp seams.
    // Turn on the level strip above the lip, then descend into the overlap.
    constexpr std::array walkway{Vec3{2656,18850,302.15},Vec3{2656,16530,339.0},
        Vec3{2830,16530,339.0},Vec3{2830,16412,302.15}};
    const auto approach=activation_approach(box,capsule,walkway.back(),scale);
    if(!approach)return {};
    return walk_on_live_floor(pawn,library,mesh,walking_lane_suffix(start,walkway,scale,4.2),
        axes,scale,ground_check,path_id,approach->arrival_metres);
}
std::optional<NativeRoute> factory_bridge_walk(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool returning) {
    const ActivationBox bounds{{4200,returning?13700.:13070.,25},{4100,returning?470.:1400.,170},0};
    if(!inside_box(bounds,start))return {};
    // Each deck stays in place after its pedestal disables the attached blocker.
    constexpr std::wstring_view prefix=L"/Game/Map/Dng/06Zol/06Zol_41/GD/Dng_06Zol_41_01_GD.Dng_06Zol_41_01_GD:PersistentLevel.";
    constexpr std::array decks{2048.,3743.,5438.};
    constexpr std::array blockers{5,6,8};
    for(std::size_t i=0;i<decks.size();++i) {
        const auto named=[&](const wchar_t* name,int suffix) {
            const auto path=std::wstring(prefix)+name+std::to_wstring(suffix);
            return UObjectGlobals::StaticFindObject(path.c_str());
        };
        auto* floor=named(L"BP_MapGimmick_Floor_MoveBySwitch_bridge002_C_",static_cast<int>(i)+3);
        auto* blocker=named(L"BP_MapGimmick_BlockingBox_Switch_C_",blockers[i]);
        auto* root=object(blocker,L"m_pRootBoxComponent");
        const auto position=getter<Vec3>(floor,L"K2_GetActorLocation");
        if(!zoldaad_factory_gimmick(floor,static_cast<int>(i)+58,L"/Script/mucha.CPP_MapGimmick_Floor")||
           !zoldaad_factory_gimmick(blocker,static_cast<int>(i)+21,L"/Script/mucha.CPP_MapGimmick_BlockingBox")||
           !position||!finite(*position)||std::hypot(position->x-decks[i],position->y-13700.,position->z)>10.||
           !is(root,L"/Script/Engine.BoxComponent")||get_object(root,L"GetOwner")!=blocker||
           getter<unsigned char>(root,L"GetCollisionEnabled")!=0)return {};
    }
    const auto box=capture_activation_box(target);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    const auto at=activation_clearance(*box,capsule,start);
    if(at&&*at>0)return NativeRoute{.activation_reached=true};
    // The return door overlaps the hall before its blocking frame.
    const Vec3 end{returning?326.:6425.,13706.,2.15};
    const auto approach=activation_approach(*box,capsule,end,scale);
    if(!approach)return {};
    std::vector<Vec3> points{start};
    if(std::abs(start.y-end.y)>scale*.20)
        points.push_back({!returning&&start.y<13300.?772.:start.x,end.y,start.z});
    points.push_back(end);
    return walk_on_live_floor(pawn,library,mesh,std::move(points),axes,scale,ground_check,path_id,approach->arrival_metres);
}
std::optional<NativeRoute> olderion_arsha_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox plaza{{10500,6400,1090},{1090,680,160},0};
    constexpr std::array turns{Vec3{9847,6650,1042.15},Vec3{10600,6800,1042.15},Vec3{11242,6800,1142.15}};
    return verified_trigger_turns(pawn,target,start,plaza,turns,axes,scale,ground_check,path_id);
}
std::optional<NativeRoute> wardens_cape_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox hillside{{4900,-1380,160},{710,480,210},0};
    constexpr std::array turns{
        Vec3{4435,-1075,179.},Vec3{4425,-1192,167.63},Vec3{4688,-1192,87.21},
        Vec3{4688,-975,80.04},Vec3{5482,-1668,84.1}
    };
    return verified_trigger_turns(pawn,target,start,hillside,turns,axes,scale,ground_check,path_id);
}
std::optional<NativeRoute> shrine_bridge_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr ActivationBox bridge{{5980,-1727,86},{495,70,55},0};
    constexpr std::array turns{
        Vec3{5790,-1728,87.},Vec3{5850,-1728,85.26},Vec3{6240,-1728,85.26},Vec3{6350,-1728,85.26}
    };
    return verified_trigger_turns(pawn,target,start,bridge,turns,axes,scale,ground_check,path_id);
}
constexpr ActivationBox shrine_basin_east{{900,13840,306},{1380,2030,270},0};
constexpr std::array shrine_basin_stairs{
    Vec3{400,14700,102.15},Vec3{400,14900,102.15},Vec3{1700,14900,102.15},
    Vec3{1700,15620,302.15},Vec3{2050,15620,302.15},Vec3{2050,14110,502.15}
};
constexpr ActivationBox shrine_basin_west{{-1620,11315,304},{870,325,280},0};
constexpr Vec3 basin_dock{ -2360,11325,102.15 },basin_upper{ -1050,11325,502.15 };
constexpr ActivationBox shrine_lower_hall{{80,32100,-6498},{1080,460,100},0};
constexpr double shrine_lower_walkway_y=32150.;
std::optional<NativeRoute> shrine_dry_passage_approach(UObject* pawn,UObject* target,int passage,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(passage==4) {
        if(start.y<13950&&start.z<310)return {}; // The lower alcove has a native path back to the arch.
        std::array<Vec3,shrine_basin_stairs.size()> turns;
        std::copy(shrine_basin_stairs.rbegin()+1,shrine_basin_stairs.rend(),turns.begin());
        turns.back()={-250,14700,102.15};
        return verified_trigger_turns(pawn,target,start,shrine_basin_east,turns,axes,scale,ground_check,path_id);
    }
    if(passage==10) {
        // The return dock and hall passage are on opposite sides of a wall.
        constexpr ActivationBox bank{{375,43370,102},{530,690,110},0};
        constexpr std::array turns{Vec3{750,42850,102.15},Vec3{0,42850,102.15},Vec3{0,43893.8,102.15}};
        return verified_trigger_turns(pawn,target,start,bank,turns,axes,scale,ground_check,path_id);
    }
    if(passage==11) {
        // Stay centered on the ramp before turning through the lower hall.
        constexpr ActivationBox hall{{-1430,33050,-1410},{920,1150,275},0};
        constexpr std::array turns{
            Vec3{-2060,33500,-1197.85},Vec3{-2060,32150,-1597.85},
            Vec3{-700,32150,-1597.85},Vec3{-700,33910,-1597.85}
        };
        return verified_trigger_turns(pawn,target,start,hall,turns,axes,scale,ground_check,path_id);
    }
    if(passage==16) {
        constexpr ActivationBox hall{{100,32825,-1730},{1210,1160,275},0};
        constexpr std::array turns{Vec3{-700,32150,-1597.85},Vec3{1000,32150,-1897.85}};
        return verified_trigger_turns(pawn,target,start,hall,turns,axes,scale,ground_check,path_id);
    }
    if(passage==17) {
        // The lift keeps the pawn's offset on its platform, outside the baked mesh.
        const std::array turns{Vec3{start.x,shrine_lower_walkway_y,start.z},Vec3{1015,shrine_lower_walkway_y,-6497.85}};
        return verified_trigger_turns(pawn,target,start,shrine_lower_hall,turns,axes,scale,ground_check,path_id);
    }
    // Follow the dry sunken bridge down and back up before turning for the passage.
    constexpr ActivationBox hall{{-1550,31300,74},{970,1030,140},0};
    constexpr std::array turns{
        Vec3{-1800,32150,102.15},Vec3{-1650,32150,27.15},Vec3{-1400,32150,27.15},
        Vec3{-1250,32150,102.15},Vec3{-700,32150,102.15},Vec3{-700,30400,102.15}
    };
    return verified_trigger_turns(pawn,target,start,hall,turns,axes,scale,ground_check,path_id);
}
constexpr ActivationBox shrine_crate_room{{535,60100,-95},{830,930,270},0};
std::optional<NativeRoute> shrine_crate_walk(UObject* pawn,UObject* target,Vec3 start,Vec3 goal,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool push_side,bool log_query) {
    if(!inside_box(shrine_crate_room,start)||(!push_side&&start.z>=-200.))return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    constexpr Vec3 upper{1070,60075,102.15},lower{20,60075,-289.85};
    if(push_side) {
        constexpr Vec3 side_lane{20,60435,-289.85};
        const Vec3 behind_crate{goal.x,60435,-289.85};
        const auto diagnostic=log_query?"Water Shrine loose crate":"";
        if(start.z< -200.&&start.x<side_lane.x&&start.y>=60560) {
            // Cross behind the fixed row and turn from the clear right-hand aisle.
            constexpr Vec3 row_end{320,60662,-289.85},right_aisle{320,60435,-289.85};
            const std::array turns{Vec3{start.x,row_end.y,start.z},row_end,right_aisle,behind_crate,goal};
            if(auto route=verified_walking_turns(*sweep,shrine_crate_room,start,turns,axes,
                scale,ground_check,path_id,.22,1600,diagnostic))return route;
        }
        const std::array turns{upper,lower,side_lane,behind_crate,goal};
        return verified_walking_turns(*sweep,shrine_crate_room,start,turns,axes,scale,ground_check,path_id,.22,
            1600,diagnostic);
    }
    constexpr Vec3 prompt{1069,59522.49,102.15};
    const auto box=capture_interaction_box(target,pawn);
    const auto approach=box?activation_approach(*box,{sweep->radius,sweep->half_height},prompt,scale):std::nullopt;
    if(!approach)return {};
    constexpr std::array turns{Vec3{20,60650,-289.85},lower,upper,prompt};
    return verified_walking_turns(*sweep,shrine_crate_room,start,turns,axes,scale,ground_check,path_id,
        approach->arrival_metres);
}
std::optional<NativeRoute> waterfall_walking_route(UObject* pawn,UObject* target,Vec3 start,Vec3 goal,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(!waterfall_world(pawn)||actor_world(target)!=actor_world(pawn))return {};
    constexpr std::array first_ladder{
        Vec3{-830,11010,2.15},Vec3{-230,11010,182.15},Vec3{-230,12100,502.15},
        Vec3{-215,12505,502.15},Vec3{-750,12505,402.15},Vec3{-750,13295,402.15},
        Vec3{-380,13295,502.15},Vec3{-380,13525,502.15},Vec3{-615,13525,502.15},Vec3{-615,13720,502.15}
    };
    constexpr std::array second_ladder{
        Vec3{-700,-3600,2.15},Vec3{-700,-5700,2.15},Vec3{-1050,-5700,2.15},
        Vec3{-1050,-6300,2.15},Vec3{-700,-6300,2.15},Vec3{-700,-7100,2.15},
        Vec3{-1050,-7100,2.15},Vec3{-1050,-7600,2.15},Vec3{-700,-7600,2.15},
        Vec3{-700,-8400,2.15},Vec3{-1130,-8400,2.15},Vec3{-1130,-10300,302.15},
        Vec3{0,-10300,502.15},Vec3{0,-9000,502.15},Vec3{75,-9000,502.15}
    };
    constexpr std::array after_first{Vec3{0,13720,1802.15},Vec3{0,10100,1802.15}};
    constexpr std::array lower_gallery{Vec3{2895,6900,832.15},Vec3{2895,3680,1102.15}};
    constexpr std::array after_second{
        Vec3{340,-9000,1217.15},Vec3{340,-6900,1217.15},Vec3{400,-6900,1217.15},
        Vec3{400,-5000,1217.15},Vec3{1325,-5000,1217.15},Vec3{1325,-4390,1217.15}
    };
    constexpr std::array altar{Vec3{2895,7320,2802.15}};
    constexpr std::array north{Vec3{-400,18400,2.15},Vec3{0,18400,2.15},Vec3{0,19965,2.15}};
    constexpr std::array north_from_altar{Vec3{0,18985,2.15},Vec3{0,19965,2.15}};
    constexpr std::array altar_return{Vec3{-1155,52650,2.15}};
    constexpr std::array south_from_save{Vec3{670,5277,2.15},Vec3{-255,5277,2.15}};
    constexpr std::array return_south{Vec3{2340,6310,2.15},Vec3{2340,5480,2.15},
        Vec3{670,5277,2.15},Vec3{-255,5277,2.15}};
    constexpr std::array return_gallery{Vec3{2895,7100,816.},Vec3{2885,7280,802.15}};
    constexpr std::array return_lower{first_ladder[8],first_ladder[7],first_ladder[6],
        first_ladder[5],first_ladder[4],first_ladder[3],first_ladder[2],first_ladder[1],
        first_ladder[0],Vec3{-845,9930,2.15}};
    const std::array return_ladder{after_first[0],Vec3{goal.x,goal.y,1802.15}};
    ActivationBox walkway;
    std::span<const Vec3> turns;
    std::optional<ActivationBox> activation;
    if(const auto ladder=waterfall_ladder_id(target)) {
        if(*ladder==0&&goal.z>1600.) {
            const auto landing=ladder_component_position(target,L"m_TopLandingPoint");
            const auto sweep=capture_capsule_sweep(pawn);
            if(!landing||!sweep||std::hypot(landing->x-goal.x,landing->y-goal.y,landing->z-goal.z)>5.)return {};
            return verified_walking_turns(*sweep,{{-180,11920,1802},{680,2030,220},0},start,return_ladder,
                axes,scale,ground_check,path_id,.08,1600,"Waterfall ladder down",false,40.);
        }
        if(*ladder==0) {walkway={{-630,12060,270},{840,2200,390},0};turns=first_ladder;}
        else if(*ladder==2) {walkway={{-550,-6900,280},{900,3900,410},0};turns=second_ladder;}
        else return {};
        auto* bottom=object(target,L"m_pBottomBoxComponent");
        const auto bottom_position=getter<Vec3>(bottom,L"K2_GetComponentLocation");
        const auto collision=getter<unsigned char>(bottom,L"GetCollisionEnabled");
        if(!is(bottom,L"/Script/Engine.BoxComponent")||get_object(bottom,L"GetOwner")!=target||
           !bottom_position||!collision||(*collision!=1&&*collision!=3&&*collision!=5)||
           std::hypot(goal.x-bottom_position->x,goal.y-bottom_position->y,goal.z-bottom_position->z)>scale*.05)return {};
    } else if(is(target,L"/Script/mucha.CPP_MapTransitionTrigger")) {
        const auto id=read<int>(target,L"m_UniqueId");
        if(!id)return {};
        switch(*id) {
        case 1: walkway={{-180,11920,1802},{680,2030,220},0};turns=after_first;break;
        case 15: walkway={{2895,5430,955},{165,1980,300},0};turns=lower_gallery;break;
        case 2: walkway={{765,-6810,1217},{660,2450,250},0};turns=after_second;break;
        case 7: walkway={{2895,5550,2490},{165,1950,470},0};turns=altar;break;
        case 11:
            if(start.x>1100.||start.y>5650.)
                return verified_trigger_turns(pawn,target,start,{{950,5950,15},{1700,1250,160},0},
                    return_south,axes,scale,ground_check,path_id,2200,"Waterfall south exit",true,24.);
            walkway={{320,5210,2},{790,440,125},0};turns=south_from_save;break;
        case 13:return verified_trigger_turns(pawn,target,start,{{-630,12060,270},{840,2400,390},0},
                return_lower,axes,scale,ground_check,path_id,2400,"Waterfall lower return",true,16.);
        case 14:return verified_trigger_turns(pawn,target,start,{{2895,5430,955},{165,2030,300},0},
                return_gallery,axes,scale,ground_check,path_id,1400,"Waterfall gallery return",false,38.);
        case 4:
            walkway={{330,19000,2},{1070,1260,160},0};
            if(start.y>=18700.)turns=north_from_altar;
            else turns=north;
            break;
        case 18: walkway={{2500,52650,-460},{4030,240,630},0};turns=altar_return;break;
        default:return {};
        }
        activation=capture_activation_box(target);
        if(!activation)return {};
    } else return {};
    if(!inside_box(walkway,start))return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    double arrival=.05;
    if(activation) {
        const auto at=activation_clearance(*activation,capsule,start);
        if(at&&*at>0)return NativeRoute{.activation_reached=true};
        const auto approach=activation_approach(*activation,capsule,turns.back(),scale);
        if(!approach)return {};
        arrival=approach->arrival_metres;
    }
    return verified_walking_turns(*sweep,walkway,start,turns,axes,scale,ground_check,path_id,arrival,
        1600,{},false,turns.data()==after_first.data()?40.:8.);
}
bool sanctissimus_pot_ladder(UObject* ladder,Vec3 destination) {
    return is(ladder,L"/Script/mucha.CPP_MapGimmickLadder")&&destination.z<=1150.&&
        read<int>(ladder,L"m_UniqueId")==79&&
        path(ladder)==L"/Game/Map/Dng/08Gro/08Gro_43/GD/Dng_08Gro_43_01_GD.Dng_08Gro_43_01_GD:"
            L"PersistentLevel.BP_MapGimmick_Object_Ladderwood_C_1";
}

std::optional<NativeRoute> sanctissimus_pot_ladder_route(UObject* pawn,UObject* ladder,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    constexpr ActivationBox gallery{{960.,58260.,525.},{795.,885.,590.},0};
    if(!inside_box(gallery,start))return {};
    const auto bottom=capture_ladder_bottom_box(ladder);
    const auto sweep=bottom?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    const auto at=activation_clearance(*bottom,capsule,start);
    if(at&&*at>0)return NativeRoute{.activation_reached=true};
    // The two ramps overlap in plan. Follow each landing at its own height
    // and keep the capsule away from the inner rail at the switchbacks.
    constexpr std::array turns{Vec3{1446.,58980.,2.15},Vec3{1446.,57600.,502.15},
        Vec3{1062.,57600.,502.15},Vec3{1062.,58980.,502.15},Vec3{1446.,58980.,502.15},
        Vec3{1446.,57600.,1002.15},Vec3{1062.,57600.,1002.15},Vec3{1062.,58980.,1002.15},
        Vec3{800.,59050.,1002.15}};
    const auto approach=activation_approach(*bottom,capsule,turns.back(),scale);
    if(!approach)return {};
    return verified_walking_turns(*sweep,gallery,start,turns,axes,scale,ground_check,path_id,
        approach->arrival_metres,2400,log_query?"Sanctissimus Magic Pot ladder":"",true);
}

bool phantom_train_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/06Zol/06Zol_47/Dng_06Zol_47_PL.Dng_06Zol_47_PL";
}

constexpr ActivationBox phantom_train_first_car{{0.,3040.,8.},{820.,2240.,50.},0.};
constexpr ActivationBox phantom_train_second_car{{0.,-1755.,8.},{820.,1955.,50.},0.};

std::optional<NativeRoute> phantom_train_passage(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr std::wstring_view level=L"/Game/Map/Dng/06Zol/06Zol_47/GD/"
        L"Dng_06Zol_47_GD.Dng_06Zol_47_GD:PersistentLevel.";
    const auto name=path(target);
    if(!name.starts_with(level))return {};
    const auto id=read<int>(target,L"m_UniqueId");
    const auto actor=std::wstring_view(name).substr(level.size());
    const bool next_car=id==1&&actor==L"BP_MapTransitionTrigger_C_1";
    if(!next_car&&(id!=0||actor!=L"BP_MapTransitionTrigger_C_0"))return {};
    // The train changes cars as the capsule enters the passage. The first
    // approach enters that trigger before reaching the door's blocking box.
    const auto& car=next_car?phantom_train_first_car:phantom_train_second_car;
    const std::array turns{Vec3{0.,start.y,8.46},Vec3{0.,next_car?844.:160.,5.65}};
    return verified_trigger_turns(pawn,target,start,car,turns,axes,scale,ground_check,path_id);
}

std::optional<NativeRoute> phantom_train_passenger_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr std::wstring_view level=L"/Game/Map/Dng/06Zol/06Zol_47/EV/"
        L"Dng_06Zol_47_EV.Dng_06Zol_47_EV:PersistentLevel.";
    const auto name=path(target);
    if(!name.starts_with(level))return {};
    struct Passenger { int id; std::wstring_view actor; Vec3 standing_point; };
    constexpr std::array passengers{
        Passenger{1,L"BP_MapUnit_NPC_C_2",{-343.,4421.,5.65}},
        Passenger{2,L"BP_MapUnit_NPC_C_3",{405.,2398.,5.65}},
        Passenger{3,L"BP_MapUnit_NPC_C_4",{-306.,1431.,5.65}},
        Passenger{4,L"BP_MapUnit_NPC_C_5",{526.,3875.,5.65}},
        Passenger{5,L"BP_MapUnit_NPC_C_1",{499.,-1379.,5.85}},
        Passenger{6,L"BP_MapUnit_NPC_C_7",{483.,-3010.,5.65}}
    };
    const auto id=read<int>(target,L"m_UniqueId");
    const auto actor=std::wstring_view(name).substr(level.size());
    const auto passenger=std::find_if(passengers.begin(),passengers.end(),[&](const auto& entry) {
        return id==entry.id&&actor==entry.actor;
    });
    if(passenger==passengers.end())return {};

    const auto prompt=passenger->standing_point;
    const auto& car=prompt.y>0.?phantom_train_first_car:phantom_train_second_car;
    if(!inside_box(car,start))return {};
    // The native mesh omits some approaches between the seats. Cross at the
    // passenger's row and stop inside the talk box before the blocking capsule.
    const std::array turns{Vec3{0.,start.y,8.46},Vec3{0.,prompt.y,8.46},prompt};
    return verified_interaction_turns(pawn,target,start,car,turns,axes,scale,ground_check,path_id);
}

constexpr std::wstring_view nameless_ruins_gimmicks=
    L"/Game/Map/Dng/07Mys/07Mys_41/GD/Dng_07Mys_41_01_GD.Dng_07Mys_41_01_GD:PersistentLevel.";
constexpr ActivationBox nameless_guardian_hall{{1010.,-14000.,105.},{1880.,3350.,145.},0};

bool nameless_ruins_world(UObject* world) {
    return path(world)==L"/Game/Map/Dng/07Mys/07Mys_41/Dng_07Mys_41_PL.Dng_07Mys_41_PL";
}

UObject* nameless_guardian_door(bool entrance_side) {
    const auto door_path=std::wstring(nameless_ruins_gimmicks)+(entrance_side?
        L"BP_MapGimmick_TriggerDoor004_C_1":L"BP_MapGimmick_TriggerDoor004_C_0");
    auto* door=UObjectGlobals::StaticFindObject(door_path.c_str());
    const int id=entrance_side?22:21;
    return read<int>(door,L"m_UniqueId")==id?door:nullptr;
}

std::optional<NativeRoute> nameless_door_approach(const CapsuleSweep& sweep,UObject* door,
        const ActivationBox& bounds,Vec3 start,std::span<const Vec3> turns,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    const auto trigger=capture_swing_door_trigger(sweep.pawn,door);
    if(!trigger)return {};
    const auto approach=activation_approach(*trigger,{sweep.radius,sweep.half_height},turns.back(),scale);
    if(!approach)return {};
    // Reach the active overlap before pausing for the native door to move.
    auto route=verified_walking_turns(sweep,bounds,start,turns,axes,scale,ground_check,path_id,
        std::min(.12,approach->arrival_metres));
    if(route)route->door_approach=true;
    return route;
}

std::optional<NativeRoute> nameless_guardian_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr std::wstring_view level=L"/Game/Map/Dng/07Mys/07Mys_41/EV/"
        L"Dng_07Mys_41_01_EV.Dng_07Mys_41_01_EV:PersistentLevel.";
    const auto name=path(target);
    if(!name.starts_with(level))return {};
    const auto suffix=std::wstring_view(name).substr(level.size());
    const auto id=read<int>(target,L"m_UniqueId");
    if(id==3&&suffix==L"BP_MapUnit_NPC_C_4") {
        constexpr ActivationBox chamber{{-1400,-33700,110},{4040,940,260},0};
        constexpr std::array aisle{Vec3{-3800,-33695,2.15},Vec3{-2700,-33695,2.15},
            Vec3{-1600,-33695,2.15},Vec3{-500,-33695,2.15},Vec3{500,-33695,2.15},
            Vec3{950,-33695,66.37},Vec3{1300,-33695,153.87},Vec3{1580,-33695,202.15}};
        return verified_talk_walk(pawn,target,start,chamber,aisle,axes,scale,ground_check,path_id,"Nameless Ruins owner");
    }
    if(!inside_box(nameless_guardian_hall,start))return {};
    const bool near_guardian=id==1&&suffix==L"BP_MapUnit_NPC_C_0";
    if(!near_guardian&&(id!=0||suffix!=L"BP_MapUnit_NPC_C_1"))return {};
    const auto box=capture_interaction_box(target,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};

    // The mesh misses the floor by the doors. Use the hall and the verified
    // door centerlines, with live capsule clearance all the way to the prompt.
    constexpr double floor=102.15;
    const double door_y=near_guardian?-12046.:-16030.;
    const double other_y=near_guardian?-16030.:-12046.;
    const bool in_other_room=start.x>0.&&std::abs(start.y-other_y)<650.;
    const Vec3 hall_entry{-710.,in_other_room?other_y:start.y,floor};
    const Vec3 prompt=near_guardian?Vec3{1355.,-12056.,floor}:Vec3{1355.,-16028.,floor};
    const std::array turns{hall_entry,Vec3{-710.,door_y,floor},Vec3{-85.,door_y,floor},prompt};
    const auto overlap=activation_approach(*box,{sweep->radius,sweep->half_height},prompt,scale);
    if(!overlap)return {};
    if(start.x>160.&&std::abs(start.y-door_y)<950.) {
        const std::array room_turn{Vec3{start.x,door_y,floor},prompt};
        if(auto route=verified_walking_turns(*sweep,nameless_guardian_hall,start,room_turn,axes,scale,
            ground_check,path_id,overlap->arrival_metres))return route;
    }
    if(auto route=verified_walking_turns(*sweep,nameless_guardian_hall,start,turns,axes,scale,
        ground_check,path_id,overlap->arrival_metres))return route;

    if(start.x<=turns[2].x||in_other_room) {
        if(auto route=nameless_door_approach(*sweep,nameless_guardian_door(near_guardian),
            nameless_guardian_hall,start,std::span{turns}.first<3>(),axes,scale,ground_check,path_id))return route;
    }
    if(in_other_room&&start.x>=170.) {
        const std::array leave{Vec3{170.,other_y,floor}};
        return nameless_door_approach(*sweep,nameless_guardian_door(!near_guardian),nameless_guardian_hall,
            start,leave,axes,scale,ground_check,path_id);
    }
    return {};
}

std::optional<NativeRoute> library_walk_leg(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,Vec3 destination,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    using namespace chapter_five::library;
    if(!arcane_library_world(pawn)||actor_world(target)!=actor_world(pawn)||!current_walking_mesh(pawn,system,mesh))return {};
    const auto close_to=[](Vec3 a,Vec3 b,double tolerance) {
        return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z)<=tolerance;
    };
    const auto platform=is(target,L"/Script/mucha.CPP_MapGimmick_Floor_Elevator")?
        read<int>(target,L"m_UniqueId"):std::nullopt;
    const auto* boarding_link=platform?platform_connection(*platform):nullptr;
    const auto boarding_state=boarding_link?capture_library_platform_state(pawn,target):std::nullopt;
    const auto from_floor=floor_at(start);
    Vec3 join{},goal=destination;
    const LandingLink* seam=nullptr;
    bool board=false;
    for(const auto& link:connections) {
        if(link.platform_id>=0)continue;
        if(close_to(destination,link.second_walkway,1.)&&from_floor==link.first) {
            join=link.first_walkway;seam=&link;break;
        }
        if(close_to(destination,link.first_walkway,1.)&&from_floor==link.second) {
            join=link.second_walkway;seam=&link;break;
        }
    }
    std::optional<ActivationBox> activation;
    if(boarding_state&&boarding_state->dock>=0) {
        const auto landing=boarding_state->dock==0?boarding_link->first_walkway:boarding_link->second_walkway;
        // A dock approach remains a separate ground waypoint when Story is
        // asking the player to wait on the opposite floor.
        const auto center=boarding_state->position;
        if(std::hypot(destination.x-center.x,destination.y-center.y)<30.&&
           std::abs(destination.z-center.z)<100.) {
            join=landing;
            goal={center.x,center.y,landing.z};
            activation=capture_library_platform(pawn,target);
            if(!activation)return {};
            board=true;
        }
    }
    const bool waiting=boarding_link&&
        (close_to(destination,boarding_link->first_walkway,1.)||close_to(destination,boarding_link->second_walkway,1.));
    const auto tome=is(target,L"/Script/mucha.CPP_MapGimmick_InteractEventTrigger")?
        read<int>(target,L"m_UniqueId"):std::nullopt;
    const bool north_tome=tome==31&&from_floor==Floor::NorthGallery&&
        ((start.z<7650.&&start.y>=48070.)||(start.x<28340.&&start.y>=47945.&&start.z>=7650.));
    const bool south_tome=tome==10&&from_floor==Floor::SouthGallery&&
        start.x>=31080.&&start.y>=46050.&&start.z>=7670.&&start.z<=7750.;
    if(!seam&&!board&&!waiting&&!north_tome&&!south_tome)return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    constexpr ActivationBox library{{29630,46800,6600},{2470,2510,6150},0};
    const auto project=[&](Vec3 point)->std::optional<Vec3> {
        const auto surface=project_navigation(pawn,system,mesh,point,{scale*.10,scale*.10,scale*.85});
        return surface&&surface->on_mesh&&
            std::hypot(surface->position.x-point.x,surface->position.y-point.y)<scale*.11?
            std::optional{surface->position}:std::nullopt;
    };
    const auto grounded_leg=[&](Vec3 from,Vec3 to) {
        return room_lane(*sweep,library,from,to,scale);
    };
    std::vector<Vec3> route;
    const auto native_to=[&](Vec3 waypoint,Vec3 feet) {
        const auto on_mesh=project(waypoint);
        if(!on_mesh)return false;
        const auto offset=direct_nav::CornerOffset{scale*.45,scale};
        const auto from=[&](Vec3 proposal) {
            const auto origin=project_navigation(pawn,system,mesh,proposal,{scale,scale,scale*.45});
            if(!origin||!origin->on_mesh)return false;
            const auto joined=grounded_leg(feet,origin->position);
            if(!joined||std::abs(joined->z-origin->position.z)>sweep->step_height)return false;
            auto native=direct_nav::find_path(direct_navigation_api(),pawn,system,mesh,origin->position,*on_mesh,offset);
            if(!native.valid||native.points.empty()||!close_to(native.points.back(),*on_mesh,scale*.25))return false;
            route=native.offset_points.empty()?std::move(native.points):std::move(native.offset_points);
            route.front()=*joined;
            if(std::hypot(feet.x-joined->x,feet.y-joined->y)>scale*.05)route.insert(route.begin(),feet);
            else route.front()=feet;
            return true;
        };
        if(from(feet))return true;
        // A rider can leave the deck onto a sliver that the closest polygon
        // belongs to. Rejoin through the surveyed walkway on the same floor.
        for(const auto& link:connections) {
            for(const auto landing:{link.first_walkway,link.second_walkway}) {
                if(std::abs(feet.z-landing.z)<=sweep->step_height&&
                   std::hypot(feet.x-landing.x,feet.y-landing.y)<=scale*3.&&from(landing))return true;
            }
        }
        return false;
    };
    const auto west_ramp_prefix=[&]() {
        if(!seam||seam->leg!=Leg::SecondRamp||from_floor!=seam->first||!at_west_ramp_lower_landing(start))
            return std::vector<Vec3>{};
        // The patrolling actor stays near the inside of this bend. Lead
        // around the north and west sides before heading for the ramp, so a
        // clear sweep past the actor cannot send the route across its patrol.
        constexpr std::array turns{Vec3{29240.,48815.,2302.15},Vec3{28470.,48815.,2302.15},
            Vec3{28420.,48210.,2302.15},Vec3{28414.,48030.,2302.15},Vec3{28220.,47938.,2302.15},
            Vec3{28170.,47875.,2302.15},Vec3{28090.,47832.,2302.15},Vec3{28056.,47636.,2302.15}};
        const auto exit=turns.back();
        if(close_to(start,exit,scale*.10)||start.y<exit.y)return std::vector<Vec3>{};
        // Start ahead of a passed corner. From the entry side require the
        // outside turn until the pawn clears the patrol's standing capsule.
        std::size_t first_turns=turns.size();
        if(start.x>=28515.&&start.y>=48230.)first_turns=start.y>=48785.?2:1;
        else if(start.y>=48230.)first_turns=3;
        std::size_t probes=900;
        for(std::size_t i=first_turns;i>0&&probes;--i) {
            auto feet=start;
            std::vector<Vec3> prefix{start};
            for(std::size_t j=i-1;j<turns.size();++j) {
                std::string rejected;
                const auto next=room_lane(*sweep,library,feet,turns[j],scale,&probes,log_query?&rejected:nullptr);
                if(!next) {
                    if(log_query)log("NAV west library landing rejected from "+coordinates(feet)+" to "+
                        coordinates(turns[j])+" "+rejected);
                    break;
                }
                feet=*next;
                prefix.push_back(feet);
            }
            if(close_to(feet,exit,scale*.08))return prefix;
        }
        return std::vector<Vec3>{};
    };
    double arrival=.12;
    const auto crossing=[&](Vec3 from) -> std::optional<std::vector<Vec3>> {
        if(const auto end=grounded_leg(from,goal))return std::vector<Vec3>{*end};
        if(!seam)return {};
        const auto dx=goal.x-from.x,dy=goal.y-from.y;
        const auto run=std::hypot(dx,dy);
        if(run<=1.)return {};
        for(const double side:{-25.,25.,-55.,55.}) {
            const auto pivot=grounded_leg(from,{from.x+dx*.5-dy*side/run,from.y+dy*.5+dx*side/run,from.z});
            if(!pivot)continue;
            if(const auto end=grounded_leg(*pivot,goal))return std::vector<Vec3>{*pivot,*end};
        }
        return {};
    };
    if(north_tome) {
        // Detour cuts the inside of the turn at the top of the north ramp.
        // Give the live capsule room on the west side of the raised kerb,
        // then turn into the passage and rejoin Detour.
        constexpr Vec3 ramp_top{28106.,48197.,7702.09};
        constexpr Vec3 corner{28354.,47927.,7702.15};
        constexpr std::array standing_lane{Vec3{28060.,48150.,7702.15},Vec3{28060.,47990.,7702.15},
            Vec3{28200.,47930.,7702.15},corner};
        std::string rejected;
        const auto around_turn=[&](Vec3 from)->std::vector<Vec3> {
            // Both ends of a straight shortcut can be walkable even when
            // the line between them intersects the inside of the bend.
            for(std::size_t n=standing_lane.size();n>0;--n) {
                std::vector<Vec3> result;
                auto feet=from;
                for(std::size_t i=n-1;i<standing_lane.size();++i) {
                    const auto next=room_lane(*sweep,library,feet,standing_lane[i],scale,nullptr,log_query?&rejected:nullptr);
                    if(!next)break;
                    if(std::hypot(next->x-feet.x,next->y-feet.y)>scale*.01)result.push_back(*next);
                    feet=*next;
                }
                if(close_to(feet,corner,scale*.06))return result;
            }
            return {};
        };
        std::vector<Vec3> turn;
        if(close_to(start,ramp_top,scale*3.2)) {
            turn=around_turn(start);
            if(turn.empty()&&log_query)log("NAV north gallery direct floor check failed at "+coordinates(start)+" "+rejected);
            if(!turn.empty())route={start};
        }
        if(turn.empty()) {
            if(!native_to(ramp_top,start)) {
                if(log_query)log("NAV north gallery route to the ramp landing failed");
                return {};
            }
            const auto floor=sweep->ground_probe().project(route.back());
            if(!floor)return {};
            route.back()=*floor;
            turn=around_turn(*floor);
            if(turn.empty()) {
                if(log_query)log("NAV north gallery landing floor check failed at "+coordinates(*floor)+" "+rejected);
                return {};
            }
        }
        const auto box=capture_interaction_box(target,pawn);
        auto onward=box?interaction_route_on_mesh(*sweep,system,mesh,turn.back(),*box,goal.z,scale):std::nullopt;
        if(!onward&&box) {
            // Detour may begin outside the narrow approach polygon even
            // though the native capsule can stand on the gallery corner.
            constexpr Vec3 passage{28470.,48110.,7702.15};
            constexpr Vec3 gallery{28700.,48290.,7702.15};
            const auto middle=grounded_leg(turn.back(),passage);
            if(middle)if(const auto rejoin=grounded_leg(*middle,gallery)) {
                onward=interaction_route_on_mesh(*sweep,system,mesh,*rejoin,*box,goal.z,scale);
                if(onward) {
                    turn.push_back(*middle);
                    turn.push_back(*rejoin);
                }
            }
        }
        if(!onward||onward->path.points.size()<2) {
            if(log_query)log("NAV north gallery route to the tome failed at "+coordinates(turn.back()));
            return {};
        }
        route.insert(route.end(),turn.begin(),turn.end());
        route.insert(route.end(),onward->path.points.begin()+1,onward->path.points.end());
        arrival=onward->arrival_metres;
    } else if(south_tome) {
        // The east landing's baked path cuts across a gap in the floor.
        // Stay on the gallery rim until the walkway turns toward the tome.
        constexpr std::array turns{Vec3{31682.,46682.,7702.15},Vec3{31605.,46723.,7702.15},
            Vec3{31446.,46722.,7702.15},Vec3{31376.,46647.,7702.15},
            Vec3{31385.,46634.,7702.15},Vec3{31122.,46123.,7702.15}};
        const auto end=turns.back();
        std::size_t probes=740;
        for(std::size_t i=turns.size();i>0&&route.empty()&&probes;--i) {
            std::vector<Vec3> prefix{start};
            for(std::size_t j=i-1;j<turns.size();++j) {
                const auto next=room_lane(*sweep,library,prefix.back(),turns[j],scale,&probes);
                if(!next)break;
                if(std::hypot(next->x-prefix.back().x,next->y-prefix.back().y)>scale*.01)prefix.push_back(*next);
            }
            if(close_to(prefix.back(),end,scale*.05))route=std::move(prefix);
        }
        const auto box=capture_interaction_box(target,pawn);
        auto onward=box&&!route.empty()?interaction_route_on_mesh(*sweep,system,mesh,route.back(),*box,goal.z,scale):std::nullopt;
        if(!onward||onward->path.points.size()<2) {
            if(log_query)log("NAV south gallery "+std::string(route.empty()?"walkway check failed":"tome approach failed")+" at "+coordinates(start));
            return {};
        }
        if(log_query)log("NAV south gallery joined the tome route from "+coordinates(start)+" using the checked walkway");
        route.insert(route.end(),onward->path.points.begin()+1,onward->path.points.end());
        arrival=onward->arrival_metres;
    } else if(seam||board) {
        // Live physics has the seam and the dock. Detour covers the long
        // approach, then the normal walking capsule checks the final crossing.
        if(close_to(start,join,scale*3.2)||(board&&boarding_state->aboard)) {
            if(const auto legs=crossing(start)) {
                route={start};
                route.insert(route.end(),legs->begin(),legs->end());
            }
        }
        if(route.empty()) {
            const auto prefix=west_ramp_prefix();
            if(!prefix.empty()&&native_to(join,prefix.back())) {
                route.insert(route.begin(),prefix.begin(),prefix.end()-1);
                if(log_query)log("NAV west library landing used the checked route around the corners");
            } else if(!native_to(join,start))return {};
            const auto floor=sweep->ground_probe().project(route.back());
            const auto legs=floor?crossing(*floor):std::nullopt;
            if(!legs)return {};
            route.back()=*floor;
            route.insert(route.end(),legs->begin(),legs->end());
        }
        if(activation) {
            const auto touch=activation_approach(*activation,{sweep->radius,sweep->half_height},route.back(),scale);
            if(!touch)return {};
            arrival=std::min(touch->arrival_metres,.12);
        }
    } else if((boarding_state&&boarding_state->aboard)||!native_to(goal,start)) {
        const auto end=close_to(start,goal,scale*3.)?grounded_leg(start,goal):std::nullopt;
        if(!end)return {};
        route={start,*end};
    }
    PathSnapshot snapshot{std::move(route),axes.right,axes.up,scale,true,false};
    if(!describe_route(snapshot))return {};
    std::optional<GroundCoverage> ground;
    std::string reason;
    std::size_t bypass_rejoin{};
    if(ground_check) {
        if(const auto policy=capture_ground_policy(pawn,scale))
            ground=ordinary_ground_path(pawn,system,mesh,snapshot,path_id,policy->budget,reason,bypass_rejoin,
                GroundProof::CapsuleSweep);
        else reason="The character's walking and braking state could not be read.";
    }
    return NativeRoute{.snapshot=std::move(snapshot),.ground=ground,.ground_reason=std::move(reason),
        .activation_arrival_metres=arrival,.swept_mesh=path(mesh),.bypass_rejoin=bypass_rejoin,.capsule_room=library};
}
std::optional<NativeRoute> nameless_passage_walk(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    const auto name=path(target);
    if(!name.starts_with(nameless_ruins_gimmicks))return {};
    const auto suffix=std::wstring_view(name).substr(nameless_ruins_gimmicks.size());
    const auto id=read<int>(target,L"m_UniqueId");
    if(id==9&&suffix==L"BP_MapTransitionTrigger_C_5") {
        if(!inside_box(nameless_guardian_hall,start))return {};
        constexpr double floor=102.15,passage_y=-14000.;
        const bool in_room=start.x>0.&&std::abs(start.y-passage_y)>650.;
        const bool near_room=start.y>passage_y;
        const double room_y=near_room?-12046.:-16030.;
        const bool in_passage=std::abs(start.y-passage_y)<=.30*scale;
        const bool join_hall=in_room||(!in_passage&&start.x<=0.&&std::abs(start.x+720.)>.30*scale);
        const double hall_x=join_hall?-720.:start.x;
        const Vec3 room_center{std::min(start.x,1350.),room_y,floor};
        const bool align_room=in_room&&std::abs(start.y-room_y)>.20*scale;
        std::array turns{room_center,Vec3{hall_x,in_room?room_y:start.y,floor},
            Vec3{hall_x,passage_y,floor},Vec3{2700.,passage_y,floor}};
        // Once aligned, don't steer back to the hall corner on every refresh.
        std::size_t first=3;
        if(align_room)first=0;
        else if(join_hall)first=1;
        else if(!in_passage)first=2;
        const auto route_turns=std::span{turns}.subspan(first);
        if(auto route=verified_trigger_turns(pawn,target,start,nameless_guardian_hall,route_turns,axes,scale,
            ground_check,path_id))return route;
        const auto sweep=capture_capsule_sweep(pawn);
        if(!sweep)return {};

        // The final doorway can close when a save is loaded. Walk to its
        // live overlap trigger and let the game open the door before crossing.
        constexpr Vec3 doorway{2325.,passage_y,floor};
        CapsuleSweep::Obstacle obstacle{};
        const auto crossing=sweep->trace(doorway,turns.back(),&obstacle);
        if(crossing&&crossing->blocking&&!crossing->penetrating) {
            auto* door=get_object(obstacle.component,L"GetOwner");
            turns.back()=doorway;
            if(auto route=nameless_door_approach(*sweep,door,nameless_guardian_hall,start,route_turns,
                axes,scale,ground_check,path_id))return route;
        }
        if(in_room) {
            const std::array leave{room_center,Vec3{125.,room_y,floor}};
            return nameless_door_approach(*sweep,nameless_guardian_door(near_room),nameless_guardian_hall,
                start,std::span{leave}.subspan(align_room?0:1),axes,scale,ground_check,path_id);
        }
        return {};
    }
    const bool save=id==4&&suffix==L"BP_MapGimmick_SavePoint_C_3";
    if(!save&&(id!=3||suffix!=L"BP_MapTransitionTrigger_C_12"))return {};
    constexpr ActivationBox ramp{{2490.,-24600.,300.},{1830.,1700.,485.},0};
    if(!inside_box(ramp,start))return {};
    constexpr std::array turns{Vec3{1734.,-25500.,162.15},Vec3{1956.,-25204.,162.15},
        Vec3{1956.,-24480.,422.15},Vec3{3404.,-24480.,682.15},
        Vec3{3409.,-25410.,682.15},Vec3{4075.,-25410.,682.15}};
    if(save) {
        auto path=turns;
        path.back()={3495.,-25820.,682.15};
        return verified_interaction_turns(pawn,target,start,ramp,path,axes,scale,ground_check,path_id,
            "Nameless Ruins save point",true,14.,2600);
    }
    // Start on the current run after rounding a switchback. The longer
    // uphill leg still needs a full sweep from the pawn's current feet.
    std::size_t first=0;
    if(start.z>=662.&&start.x>=3385.)first=start.y<=-25385.?5:4;
    else if(start.z>=402.&&start.x>=1950.&&std::abs(start.y+24480.)<=50.)first=3;
    const auto through_ramp=[&](auto waypoints,std::size_t begin)->std::optional<NativeRoute> {
        const auto remaining=std::span{waypoints}.subspan(begin);
        if(auto route=verified_trigger_turns(pawn,target,start,ramp,remaining,
            axes,scale,ground_check,path_id))return route;
        auto* door=UObjectGlobals::StaticFindObject(L"/Game/Map/Dng/07Mys/07Mys_41/GD/Dng_07Mys_41_01_GD."
            L"Dng_07Mys_41_01_GD:PersistentLevel.BP_MapGimmick_TriggerDoor_Child005_C_2");
        if(read<int>(door,L"m_UniqueId")!=20)return {};
        const auto sweep=capture_capsule_sweep(pawn);
        if(!sweep)return {};
        waypoints.back()={3705.,-25390.,682.15};
        return nameless_door_approach(*sweep,door,ramp,start,remaining,axes,scale,ground_check,path_id);
    };
    if(auto route=through_ramp(turns,first))return route;
    if(first!=4||start.y<-24700.)return {};

    // The rail blocks the diagonal from the outside of the upper landing.
    // Rejoin the inside of the turn before following the final walkway.
    const std::array rejoin{Vec3{3385.,start.y,682.15},Vec3{3385.,-25410.,682.15},turns.back()};
    return through_ramp(rejoin,0);
}

std::optional<NativeRoute> burning_castle_ladder_route(UObject* pawn,UObject* ladder,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(!is(ladder,L"/Script/mucha.CPP_MapGimmickLadder")||actor_world(ladder)!=actor_world(pawn)||
       read<int>(ladder,L"m_UniqueId")!=4||start.x>-27200.||start.z>1100.||
       path(ladder)!=L"/Game/Map/Dng/01Gra/01Gra_42/GD/Dng_01Gra_42_01_GD.Dng_01Gra_42_01_GD:"
           L"PersistentLevel.BP_MapGimmickLadder_Child_C_1")return {};
    auto* door=UObjectGlobals::StaticFindObject(L"/Game/Map/Dng/01Gra/01Gra_42/GD/Dng_01Gra_42_01_GD."
        L"Dng_01Gra_42_01_GD:PersistentLevel.BP_MapGimmick_TriggerDoor_C_2");
    if(read<int>(door,L"m_UniqueId")!=34)return {};
    const auto trigger=capture_swing_door_trigger(pawn,door);
    const auto bottom=capture_ladder_bottom_box(ladder);
    const auto sweep=trigger&&bottom?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    if(activation_clearance(*bottom,capsule,start).value_or(0.)>0.)return NativeRoute{.activation_reached=true};
    constexpr Vec3 threshold{-30069.,5948.,802.15};
    constexpr ActivationBox landing{{-28830.,6170.,815.},{1550.,760.,190.},0};
    // Stage just outside the door leaf's sweep, then let the player step
    // through its opening trigger with the native controls.
    constexpr double door_arrival=.12;
    const auto at_door=[](std::optional<NativeRoute> route) {
        if(route)route->door_approach=true;
        return route;
    };
    if(inside_box(landing,start)) {
        if(start.x>-30120.) {
            // Leave the final step onto the ladder to the native climb input.
            constexpr std::array through{Vec3{-29900.,5950.,802.15},Vec3{-29410.,5948.,802.15},
                Vec3{-28900.,5945.,802.15},Vec3{-28455.,5943.,802.15},
                Vec3{-28480.,6549.,802.15},Vec3{-27955.,6549.,802.15}};
            if(auto route=verified_walking_turns(*sweep,landing,start,through,axes,scale,ground_check,path_id,.15))return route;
            if(start.x>trigger->center.x+sweep->radius)return {};
        }
        constexpr std::array to_door{threshold};
        if(auto route=verified_walking_turns(*sweep,landing,start,to_door,axes,scale,ground_check,path_id,
            door_arrival))return at_door(std::move(route));
    }
    if(!current_walking_mesh(pawn,library,mesh))return {};
    // The center stairs are blocked by fire. The western staircase and the
    // narrow gallery are continuous when their turns follow the standing lane.
    constexpr std::array stair_and_corridor{
        Vec3{-30980.,-7850.,22.15},Vec3{-30955.,-8620.,22.15},Vec3{-30955.,-8883.,22.15},
        Vec3{-30250.,-8883.,282.05},Vec3{-29220.,-8883.,802.15},
        Vec3{-29102.,-8150.,802.15},Vec3{-30230.,-8119.,802.15},Vec3{-30230.,-4040.,802.15},
        Vec3{-30225.,-3830.,802.15},Vec3{-29707.,-3810.,802.15},Vec3{-29691.,-1650.,802.15},
        Vec3{-28992.,-1650.,802.15},Vec3{-28988.,1570.,802.15},Vec3{-29865.,1570.,802.15},
        Vec3{-29865.,3950.,802.15},Vec3{-30229.,3950.,802.15},Vec3{-30229.,5683.,802.15},threshold};
    // On the staircase, estimate support from the live feet as the party
    // climbs. A lateral join has an interpolated height between real treads.
    const double join_gap=inside_box(castle_west_stair,start)?.25:.07;
    auto points=walking_lane_suffix(start,stair_and_corridor,scale,1.1,join_gap);
    if(points.empty()&&start.z<100.&&start.y>-8000.) {
        auto prefix=direct_nav::find_path(direct_navigation_api(),pawn,library,mesh,start,stair_and_corridor.front());
        if(prefix.valid&&!prefix.points.empty()&&std::hypot(prefix.points.back().x-stair_and_corridor.front().x,
            prefix.points.back().y-stair_and_corridor.front().y)<15.) {
            points=std::move(prefix.points);
            points.pop_back();
            points.insert(points.end(),stair_and_corridor.begin(),stair_and_corridor.end());
        }
    }
    if(!points.empty())
        if(auto route=walk_on_live_floor(pawn,library,mesh,std::move(points),axes,scale,ground_check,path_id,
            door_arrival))return at_door(std::move(route));
    auto native=direct_nav::find_path(direct_navigation_api(),pawn,library,mesh,start,threshold);
    if(!native.valid||native.points.size()<2||
       std::hypot(native.points.back().x-threshold.x,native.points.back().y-threshold.y)>15.)return {};
    return at_door(walk_on_live_floor(pawn,library,mesh,std::move(native.points),axes,scale,ground_check,path_id,
        door_arrival));
}
std::optional<NativeRoute> burning_castle_chamber_route(UObject* pawn,UObject* door,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    constexpr std::wstring_view level=L"/Game/Map/Dng/01Gra/01Gra_42/GD/Dng_01Gra_42_01_GD."
        L"Dng_01Gra_42_01_GD:PersistentLevel.";
    if(actor_world(door)!=actor_world(pawn)||read<int>(door,L"m_UniqueId")!=23||
       path(door)!=std::wstring(level)+L"BP_MapGimmick_Object_Door_Child007_C_0")return {};
    const auto box=capture_interaction_box(door,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    const WalkingCapsule capsule{sweep->radius,sweep->half_height};
    constexpr Vec3 prompt{-11648.,22.,1182.15};
    const auto arrival=activation_approach(*box,capsule,prompt,scale);
    if(!arrival)return {};
    constexpr ActivationBox chamber{{-12350.,-620.,1180.},{800.,920.,175.},0};
    constexpr std::array final_turn{Vec3{-12043.,-690.,1182.15},Vec3{-12043.,22.,1182.15},prompt};
    if(auto route=verified_walking_turns(*sweep,chamber,start,final_turn,axes,scale,ground_check,path_id,
        arrival->arrival_metres,1600,{},true))return route;
    constexpr ActivationBox west_hall{{-12350.,4900.,1182.},{1620.,1420.,160.},0};
    if(!inside_box(west_hall,start)||!current_walking_mesh(pawn,library,mesh))return {};
    constexpr std::array west_passage{Vec3{-13395.,5600.,1182.15},Vec3{-13464.,5600.,1182.15},
        Vec3{-13506.,3670.,1182.15}};
    auto prefix=walking_lane_suffix(start,west_passage,scale);
    if(!prefix.empty())if(auto full=join_verified_walking_prefix(pawn,library,mesh,std::move(prefix),prompt,scale))
        if(auto route=walk_on_live_floor(pawn,library,mesh,std::move(full->points),axes,scale,ground_check,path_id,
            arrival->arrival_metres))return route;
    auto* swing=UObjectGlobals::StaticFindObject((std::wstring(level)+L"BP_MapGimmick_TriggerDoor_C_3").c_str());
    if(read<int>(swing,L"m_UniqueId")!=35)return {};
    const auto trigger=capture_swing_door_trigger(pawn,swing);
    constexpr Vec3 door_threshold{-13220.,5600.,1182.15};
    const auto approach=trigger?activation_approach(*trigger,capsule,door_threshold,scale):std::nullopt;
    if(!approach)return {};
    // The ladder deposits the party west of the obstruction. Check that side
    // first so the route never needs to cross the obstruction to reach a detour.
    constexpr std::array from_ladder{Vec3{-12475.,5795.,1182.15},Vec3{-13065.,5600.,1182.15},door_threshold};
    if(auto route=verified_walking_turns(*sweep,west_hall,start,from_ladder,axes,scale,ground_check,path_id,
        approach->arrival_metres,900,"Castle ladder landing",true)) {
        route->door_approach=true;
        return route;
    }
    const std::array threshold{Vec3{-10925.,std::clamp(start.y,4960.,6320.),1182.15},
        Vec3{-10925.,4960.,1182.15},Vec3{-11325.,4960.,1182.15},Vec3{-11325.,5008.,1182.15},
        Vec3{-11920.,5008.,1182.15},Vec3{-12500.,5008.,1182.15},Vec3{-13065.,5008.,1182.15},
        Vec3{-13065.,5600.,1182.15},door_threshold};
    auto route=verified_walking_turns(*sweep,west_hall,start,threshold,axes,scale,ground_check,path_id,
        approach->arrival_metres,2400,"Castle east wing",true);
    if(route)route->door_approach=true;
    return route;
}

std::optional<NativeRoute> burning_castle_open_chamber_route(UObject* pawn,UObject* target,
        UObject* library,UObject* mesh,Vec3 start,WalkingAxes axes,double scale,bool ground_check,
        std::uint64_t path_id,bool log_query) {
    if(!burning_castle_chamber_exit(target)||!story_actor_available(pawn,target,true))return {};
    constexpr ActivationBox hall{{-12350.,-620.,1180.},{875.,920.,175.},0.};
    constexpr Vec3 landing{-11648.,22.,1182.15},threshold{-11554.,22.,1182.15};
    // The mesh cuts across the rail and the bodies on the central stairs.
    // Keep the clear side to the landing, then go behind the encounter.
    constexpr ActivationBox stairwell{{-12750.,-410.,805.},{1390.,1030.,435.},0.};
    constexpr std::array stair_turns{
        Vec3{-13901.,336.,432.72},Vec3{-13142.,336.,792.13},Vec3{-12610.,336.,792.13},
        Vec3{-12610.,-484.,814.42},Vec3{-12610.,-947.,1079.95},Vec3{-12610.,-1276.,1182.44},
        Vec3{-12393.,-1276.,1182.44},Vec3{-12338.,-1255.,1182.15},Vec3{-12254.,-1186.,1182.15},
        Vec3{-12188.,-1180.,1182.15},Vec3{-12188.,-693.,1182.15},Vec3{-12043.,-693.,1182.15},
        Vec3{-12043.,22.,1182.15},threshold
    };
    if(inside_box(stairwell,start)&&start.x<-12048.)
        if(auto route=verified_trigger_turns(pawn,target,start,stairwell,stair_turns,axes,scale,ground_check,path_id,
            1800,log_query?"King's chamber stair approach":"",true))return route;
    constexpr std::array final_turn{Vec3{-12043.,-690.,1182.15},Vec3{-12043.,22.,1182.15},threshold};
    if(auto route=verified_trigger_turns(pawn,target,start,hall,final_turn,axes,scale,ground_check,path_id,
        1000,{},true))return route;
    if(!current_walking_mesh(pawn,library,mesh))return {};

    // The open trigger projects onto a separate polygon beyond the door.
    // Route to the connected landing, then sweep the actual threshold.
    auto prefix=burning_castle_east_return(pawn,library,mesh,start,landing,scale,false);
    if(!prefix)prefix=direct_nav::find_path(direct_navigation_api(),pawn,library,mesh,start,landing);
    if(!prefix->valid||prefix->points.size()<2||
       std::hypot(prefix->points.back().x-landing.x,prefix->points.back().y-landing.y)>scale*.12)return {};
    const auto box=capture_activation_box(target);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    std::optional<CapsuleSweep::Contact> contact;
    const auto support=sweep->ground_probe(&contact).project(prefix->points.back());
    const auto end=support?room_lane(*sweep,hall,*support,threshold,scale):std::nullopt;
    const auto arrival=end?activation_approach(*box,{sweep->radius,sweep->half_height},*end,scale):std::nullopt;
    if(!arrival)return {};
    prefix->points.back()=*support;
    prefix->points.push_back(arrival->point);
    return walk_on_live_floor(pawn,library,mesh,std::move(prefix->points),axes,scale,ground_check,path_id,
        arrival->arrival_metres);
}

std::optional<NativeRoute> grandshelt_visit(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    if(actor_world(target)!=actor_world(pawn))return {};
    const auto name=path(target);
    constexpr ActivationBox hall{{-13200,-1450,825},{2320,2300,535},0};
    if(name==L"/Game/Map/Town/01Gra/01Gra_21/EV/Town_01Gra_21_01_EV.Town_01Gra_21_01_EV:"
            L"PersistentLevel.BP_MapGimmick_FieldItem_C_1"&&field_gimmick_event(target)=="ChrEv_0060_004_01") {
        // The upper hall is a different mesh. Join it by the two stair
        // flights and stop at the automatic garrison door while it is closed.
        constexpr std::array stairs{Vec3{-14420,336,402.15},Vec3{-13901,336,432.72},
            Vec3{-13142,336,792.13},Vec3{-12610,336,792.13},Vec3{-12610,-484,814.42},
            Vec3{-12610,-947,1079.95},Vec3{-12610,-1276,1182.44},Vec3{-12800,-2100,1182.15},
            Vec3{-12800,-3200,1182.15},Vec3{-12478,-3200,1182.15}};
        if(start.x<-12525.||std::abs(start.y+3200.)>250.) {
            auto* swing=UObjectGlobals::StaticFindObject(
                L"/Game/Map/Town/01Gra/01Gra_21/GD/Town_01Gra_21_01_GD.Town_01Gra_21_01_GD:"
                L"PersistentLevel.BP_MapGimmick_TriggerDoor_C_5");
            const auto trigger=capture_swing_door_trigger(pawn,swing);
            const auto sweep=trigger?capture_capsule_sweep(pawn):std::nullopt;
            if(sweep)if(const auto approach=activation_approach(*trigger,{sweep->radius,sweep->half_height},stairs.back(),scale)) {
                auto route=verified_walking_turns(*sweep,hall,start,stairs,axes,scale,ground_check,path_id,
                    approach->arrival_metres,2800,log_query?"Garrison stairs":"",true,12.);
                if(route)route->door_approach=true;
                return route;
            }
        }
        constexpr std::array inside{Vec3{-12220,-3200,1182.15},Vec3{-11562,-3212,1182.15}};
        return verified_interaction_turns(pawn,target,start,hall,inside,axes,scale,ground_check,path_id,
            log_query?"Garrison room":"",true);
    }
    const bool door=is(target,L"/Script/mucha.CPP_MapGimmick_Object_DoorBase")&&read<int>(target,L"m_UniqueId")==19;
    const bool passage=is(target,L"/Script/mucha.CPP_MapTransitionTrigger")&&read<int>(target,L"m_UniqueId")==1;
    if(!door&&!passage)return {};
    const std::array steps{Vec3{-12800,-3200,1182.15},Vec3{-12800,-2100,1182.15},Vec3{-12610,-1276,1182.44},
        Vec3{-12393,-1276,1182.44},Vec3{-12188,-1180,1182.15},Vec3{-12188,-690,1182.15},
        Vec3{-12043,-690,1182.15},Vec3{-12043,22,1182.15},Vec3{door?-11648.:-11554.,22,1182.15}};
    if(door)return verified_interaction_turns(pawn,target,start,hall,steps,axes,scale,ground_check,path_id,
        log_query?"Throne room approach":"",true,14.,2400);
    return verified_trigger_turns(pawn,target,start,hall,steps,axes,scale,ground_check,path_id,
        2400,log_query?"Throne room threshold":"",true,14.);
}
std::optional<NativeRoute> colosseum_lobby_route(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    const bool respite=path(target)==L"/Game/Map/Town/01Gra/01Gra_05/EV/Town_01Gra_05_01_EV.Town_01Gra_05_01_EV:"
        L"PersistentLevel.BP_MapGimmick_FieldItem_C_1"&&field_gimmick_event(target)=="ChrEv_0060_002_02";
    if(read<int>(target,L"m_UniqueId")!=1||(!respite&&
       (path(target)!=L"/Game/Map/Town/01Gra/01Gra_05/GD/Town_01Gra_05_01_GD.Town_01Gra_05_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_1"||!story_actor_available(pawn,target,true))))return {};
    // Native walking polygons end before the courtyard. Follow the lower
    // plaza around the retaining wall, up both flights, and into the doorway.
    constexpr ActivationBox grounds{{26700.,-6800.,274.},{2475.,3650.,335.},0.};
    constexpr std::array turns{
        Vec3{25276.,-4067.,2.15},Vec3{24794.,-4067.,2.15},Vec3{24501.,-4476.,2.15},
        Vec3{24501.,-6225.,2.15},Vec3{24845.,-6225.,2.15},
        Vec3{24845.,-6750.,197.75},Vec3{24845.,-7208.,202.12},Vec3{25252.,-7208.,325.05},
        Vec3{25892.,-7208.,402.15},Vec3{26421.,-7208.,502.15},Vec3{28898.,-7208.,502.15}
    };
    if(respite) {
        // Keep to the lobby aisle until abreast of the quest object. A
        // wandering character can block the diagonal across the plaza.
        std::array<Vec3,turns.size()+1> approach{};
        std::copy_n(turns.begin(),turns.size()-1,approach.begin());
        approach[turns.size()-1]={28178.,-7208.,502.15};
        approach.back()={28178.,-6825.,502.15};
        if(auto route=verified_interaction_turns(pawn,target,start,grounds,approach,axes,scale,ground_check,path_id,
            log_query?"Colosseum aisle":"",true,12.,2600))return route;
        auto diagonal=turns;
        diagonal.back()=approach.back();
        return verified_interaction_turns(pawn,target,start,grounds,diagonal,axes,scale,ground_check,path_id,
            log_query?"Colosseum quest stop":"",true,12.,2600);
    }
    return verified_trigger_turns(pawn,target,start,grounds,turns,axes,scale,ground_check,path_id,
        1600,log_query?"Colosseum lobby approach":"",true);
}

std::optional<NativeRoute> kolobos_bridge_walk(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(actor_world(target)!=actor_world(pawn))return {};
    const auto name=path(target);
    const auto id=read<int>(target,L"m_UniqueId");
    if(id==13&&name==L"/Game/Map/Dng/03Kol/03Kol_40/EV/Dng_03Kol_40_01_EV.Dng_03Kol_40_01_EV:"
            L"PersistentLevel.BP_MapGimmick_EventTrigger_C_1") {
        // Align with the opening between the bridge rails before crossing the seam.
        constexpr ActivationBox walkway{{5220.,9520.,-390.},{530.,1020.,125.},0};
        constexpr std::array turns{Vec3{5200.,10180.,-397.85},Vec3{5200.,10345.,-397.85}};
        if(auto route=verified_trigger_turns(pawn,target,start,walkway,turns,axes,scale,ground_check,path_id,1600,
            "Kolobos bridge approach"))return route;
        // The side room returns behind the railing and the column. Follow the
        // connected floor around both before entering the same bridge opening.
        constexpr ActivationBox bridge_hall{{6300.,9470.,-390.},{1640.,1110.,130.},0};
        constexpr std::array from_side_room{Vec3{7485.,9203.,-397.85},Vec3{7365.,9221.,-397.85},
            Vec3{6742.,9321.,-397.85},Vec3{6152.,9413.,-397.85},Vec3{6109.,9454.,-397.85},
            Vec3{6013.,9636.,-397.85},Vec3{5915.,9801.,-397.85},Vec3{5839.,9962.,-397.85},
            Vec3{5582.,9959.,-397.85},Vec3{5275.,9958.,-397.85},turns[0],turns[1]};
        return verified_trigger_turns(pawn,target,start,bridge_hall,from_side_room,axes,scale,ground_check,path_id,
            2800,"Kolobos side room bridge approach",true);
    }
    if(id==2&&name==L"/Game/Map/Dng/03Kol/03Kol_40/GD/Dng_03Kol_40_11_GD.Dng_03Kol_40_11_GD:"
            L"PersistentLevel.BP_MapGimmickLadder_C_0") {
        constexpr ActivationBox landing{{5750.,24000.,5.},{500.,640.,95.},0};
        constexpr std::array turns{Vec3{6000.,24000.,2.15},Vec3{6100.,24000.,2.15}};
        if(const auto sweep=capture_capsule_sweep(pawn))
            return verified_walking_turns(*sweep,landing,start,turns,axes,scale,ground_check,path_id,.12);
    }
    return {};
}
std::optional<NativeRoute> siren_summit_return_walk(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(actor_world(target)!=actor_world(pawn)||read<int>(target,L"m_UniqueId")!=2||
       path(target)!=L"/Game/Map/Dng/02Lan/02Lan_40/GD/Dng_02Lan_40_01_GD.Dng_02Lan_40_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_3")return {};
    constexpr ActivationBox summit{{9000.,0.,17790.},{400.,200.,100.},0};
    constexpr std::array turns{Vec3{8780.,0.,17790.378}};
    return verified_trigger_turns(pawn,target,start,summit,turns,axes,scale,ground_check,path_id);
}
std::optional<NativeRoute> siren_lift_dock_walk(UObject* pawn,UObject* library,UObject* mesh,
        Vec3 start,const ActivationBox& box,bool west,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    const double dock_z=box.center.z-50.;
    const auto& dock=west?(dock_z>3800.?siren_west_upper_landing:siren_west_lower_landing):siren_side_landing;
    std::vector<Vec3> points{start};
    if(!inside_box(dock,start)) {
        // The stationary walkway stops short of the moving platform in the bake.
        // Join it from its walkable edge, then check the dock and platform floor.
        const Vec3 rim=west?Vec3{-2120.,288.5,dock_z}:Vec3{9500.,2450.,dock_z};
        const auto floor=project_navigation(pawn,library,mesh,rim,{scale*.12,scale*.12,scale*.32});
        if(!floor||!floor->on_mesh)return {};
        auto prefix=direct_nav::find_path(direct_navigation_api(),pawn,library,mesh,start,floor->position);
        if(!prefix.valid||prefix.points.empty())return {};
        const auto end=sweep->ground_probe().project(prefix.points.back());
        if(!end||!inside_box(dock,*end))return {};
        prefix.points.back()=*end;
        points=std::move(prefix.points);
    }
    const auto end=room_lane(*sweep,dock,points.back(),{box.center.x,box.center.y,dock_z},scale);
    const auto arrival=end?activation_approach(box,{sweep->radius,sweep->half_height},*end,scale):std::nullopt;
    if(!arrival)return {};
    points.push_back(arrival->point);
    return walk_on_live_floor(pawn,library,mesh,std::move(points),axes,scale,ground_check,path_id,arrival->arrival_metres);
}
std::optional<NativeRoute> siren_ascent_walk(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(!siren_tower_passage(target)||actor_world(target)!=actor_world(pawn)||
       !current_walking_mesh(pawn,library,mesh))return {};
    // Rejoin the selected game mesh from the supported side of each stair or
    // railing. The baked path can end early or cut through these transitions.
    const ActivationBox* lane=nullptr;
    std::vector<Vec3> turns;
    if(start.x<-3330.&&inside_box(siren_entrance_stairs,start)) {
        lane=&siren_entrance_stairs;
        if(start.x<-5550.&&std::abs(start.y)>40.)turns.push_back({-5550.,0.,-.35});
        turns.push_back({-3319.,0.,179.65});
    } else if(start.y<-1280.&&inside_box(siren_upper_ramp,start)) {
        lane=&siren_upper_ramp;
        turns.push_back({2082.,-1252.,4433.55});
    } else if(start.x<6260.&&inside_box(siren_bridge_stairs,start)) {
        lane=&siren_bridge_stairs;
        if(start.x<3550.&&std::abs(start.y+26.)>55.)turns.push_back({start.x,-26.,start.z});
        turns.push_back({6438.,-26.,4779.65});
    } else if(start.y>990.&&inside_box(siren_outer_stairs,start)) {
        lane=&siren_outer_stairs;
        if(start.x<10975.)turns.push_back({10999.,1136.,5045.08});
        turns.push_back({11114.,969.,5103.13});
    }
    if(!lane)return {};
    const auto sweep=capture_capsule_sweep(pawn);
    const auto box=capture_activation_box(target);
    if(!sweep||!box)return {};
    std::vector<Vec3> prefix{start};
    std::size_t probes=1100;
    for(const auto next:turns) {
        std::string rejection;
        const auto floor=room_lane(*sweep,*lane,prefix.back(),next,scale,&probes,&rejection);
        if(!floor||std::abs(floor->z-next.z)>scale*.25) {
            log("NAV Siren's Tower stairs from="+coordinates(prefix.back())+" "+rejection);
            return {};
        }
        prefix.push_back(*floor);
    }
    auto route=join_verified_walking_prefix(pawn,library,mesh,std::move(prefix),box->center,scale);
    if(!route)return {};
    const auto arrival=activation_approach(*box,{sweep->radius,sweep->half_height},route->points.back(),scale);
    if(!arrival)return {};
    return walk_on_live_floor(pawn,library,mesh,std::move(route->points),axes,scale,ground_check,path_id,
        arrival->arrival_metres);
}
bool felicitas_world_exit(UObject* target) {
    return path(target)==L"/Game/Map/Town/03Kol/03Kol_20/GD/Town_03Kol_20_01_GD.Town_03Kol_20_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_11"&&read<int>(target,L"m_UniqueId")==2;
}
std::optional<NativeRoute> felicitas_exit_approach(UObject* pawn,UObject* target,Vec3 start,
        WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id) {
    if(actor_world(target)!=actor_world(pawn))return {};
    // The return scene leaves the player off the baked mesh. The first turn
    // clears the wall at the landing, and the second enters the open road.
    constexpr ActivationBox road{{-4590.,-355.,2.15},{830.,700.,115.},0};
    constexpr std::array turns{Vec3{-4015.,-380.,2.15},Vec3{-4155.,-410.,2.15},
        Vec3{-4200.,-692.,2.15},Vec3{-5225.,-692.,2.15}};
    return verified_trigger_turns(pawn,target,start,road,turns,axes,scale,ground_check,path_id,1800,
        "Felicitas exit approach",true);
}

std::optional<NativeRoute> town_ladder_landing_route(UObject* pawn,UObject* target,UObject* library,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,
        const std::optional<ActivationBox>& room) {
    if(!room)return {};
    const auto end=capture_interaction_box(target,pawn);
    const auto top=ladder_component_position(target,L"m_pTopBoxComponent");
    const auto landing=ladder_component_position(target,L"m_TopLandingPoint");
    if(!end||!top||!landing||std::abs(end->center.z-top->z)>scale*.05||!inside_box(*room,{landing->x,landing->y,start.z}))
        return {};
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return {};
    // The top box extends over the drop. Walk to the native standing marker
    // so that the player can move from the landing onto the ladder.
    std::optional<CapsuleSweep::Contact> contact;
    const auto floor=sweep->ground_probe(&contact).project({landing->x,landing->y,start.z});
    if(!floor||std::abs(floor->z-landing->z)>scale*.75)return {};
    if(std::hypot(start.x-floor->x,start.y-floor->y)<scale*.15&&std::abs(start.z-floor->z)<scale*.15)
        return NativeRoute{.activation_reached=true};
    if(felicitas_world(actor_world(pawn))&&read<int>(target,L"m_UniqueId")==3) {
        // Follow the walkway around the corner of the upper house.
        constexpr double walkway_z=922.15;
        const std::array turns{Vec3{-2920.,0.,walkway_z},Vec3{-2920.,565.,walkway_z},*floor};
        if(auto route=verified_walking_turns(*sweep,*room,start,turns,axes,scale,ground_check,path_id,
            .12,1200,"Felicitas upper walkway",true))return route;
    }
    const ActivationBox approach{{floor->x,floor->y,floor->z+scale*.3},{scale*.13,scale*.13,scale*.2},0.};
    return capsule_route(pawn,target,library,mesh,start,*floor,axes,scale,approach,ground_check,path_id,room);
}

// oni24: exits in places Buu's mod hasn't been taught, where walking as far as a partial path goes is
// the best guidance there is. Dragon's Maw (map 3010) only, for now.
bool partial_leg_exit(UObject* target) {
    return target&&path(target).starts_with(L"/Game/Map/Dng/01Gra/01Gra_41/");
}
// oni25 (TheBlindOni asked for it): the far exit of Dragon's Maw leads to the islet with the best
// grind spots. Starting automatic walking to it places the party leader in its trigger instead.
constexpr auto dragons_maw_island_exit=
    L"/Game/Map/Dng/01Gra/01Gra_41/GD/Dng_01Gra_41_GD.Dng_01Gra_41_GD:PersistentLevel.BP_MapTransitionTrigger_C_1";
bool dragons_maw_island_exit_target(UObject* target) {
    return target&&path(target)==dragons_maw_island_exit;
}
std::optional<bool> teleport_actor(UObject* actor,Vec3 to) {
    if(!valid(actor))return {};
    auto* function=actor->GetFunctionByNameInChain(L"K2_TeleportTo");
    alignas(16) std::array<std::byte,0x40> params{};
    if(!function||path(function)!=L"/Script/Engine.Actor:K2_TeleportTo"||
       function->GetParmsSize()>static_cast<int>(params.size())||function->GetPropertiesSize()>static_cast<int>(params.size())||
       !native_struct_shape(function,{{L"DestLocation",0,24},{L"DestRotation",0x18,24}}))return {};
    auto* returned=function->GetReturnProperty();
    if(!returned||returned->GetOffset_Internal()!=0x30||returned->GetSize()!=1)return {};
    const auto rotation=getter<std::array<double,3>>(actor,L"K2_GetActorRotation");
    std::memcpy(params.data(),&to,sizeof(Vec3));
    if(rotation)std::memcpy(params.data()+0x18,rotation->data(),24);
    stage="island skip teleport";
    actor->ProcessEvent(function,params.data());
    return params[0x30]!=std::byte{0};
}
// The two battle barriers in Dragon's Maw cut permanent gaps in both
// navigation bakes. The connected strips are on Default. Only join a gap
// when the whole crossing supports the live capsule in the current world.
bool tablet_shard_actor(UObject* target) {
    return is(target,L"/Script/mucha.CPP_MapGimmick_FieldItem")&&
        target->GetClassPrivate()->GetNamePrivate().ToString()==L"BP_MapGimmick_FieldItem_Medal_C";
}
// The two monster encounters in Dragon's Maw use a blocking volume and
// a proximity prompt. Their NPC event boxes do not accept player overlaps.
std::optional<ActivationBox> maw_gate(UObject* world,int index) {
    for(auto* gate:find(L"CPP_MapGimmick_BlockingBox")) {
        if(actor_world(gate)!=world||read<int>(gate,L"m_UniqueId")!=(index?11:7)||
           !get_bool(gate,L"GetActorEnableCollision"))continue;
        auto* root=object(gate,L"m_pRootBoxComponent");
        const auto mode=getter<unsigned char>(root,L"GetCollisionEnabled");
        if(!mode||(*mode!=1&&*mode!=3))continue;
        const auto center=getter<Vec3>(root,L"K2_GetComponentLocation");
        const auto half=getter<Vec3>(root,L"GetScaledBoxExtent");
        if(center&&half&&finite(*center)&&finite(*half)&&std::abs(half->y-50.)<1.&&
           std::abs(center->y-(index?-5895.:-12650.))<1.)return ActivationBox{*center,*half,0.};
    }
    return {};
}
std::optional<NativeRoute> dragons_maw_walk(UObject* pawn,UObject* target,UObject* system,UObject* mesh,
        Vec3 start,WalkingAxes axes,double scale,bool ground_check,std::uint64_t path_id,bool log_query) {
    const bool battle=is(target,L"/Script/mucha.CPP_MapUnit_NPC");
    const bool exit=is(target,L"/Script/mucha.CPP_MapTransitionTrigger");
    const auto unit=battle?read<int>(target,L"m_MapUnitId"):std::nullopt;
    if(battle&&unit!=10085&&unit!=10086)return {};
    auto* world=actor_world(pawn);
    const auto box=battle?maw_gate(world,unit==10086):
        exit?capture_activation_box(target):capture_interaction_box(target,pawn);
    const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
    if(!sweep)return {};
    constexpr ActivationBox cave{{0,-6000,0},{6500,13000,1800},0};
    constexpr std::array gates{
        std::array{Vec3{4500,-12805,-1120},Vec3{4500,-12300,-1190}},
        std::array{Vec3{-2490,-6110,0},Vec3{-2490,-5590,0}}};
    if(battle) {
        const bool upper=unit==10086;
        const double y=box->center.y-box->half_extent.y-sweep->radius-1.;
        const Vec3 stop{upper?-2470.:4500.,y,upper?2.:-1150.};
        // The last downward ramp is steeper than the simplified mesh. Prove
        // the whole final approach against the floor with the player's body.
        constexpr ActivationBox lower_slope{{4360,-13420,-955},{620,790,405},0};
        constexpr ActivationBox upper_slope{{-2480,-6420,85},{525,530,265},0};
        const auto& slope=upper?upper_slope:lower_slope;
        if(inside_box(slope,start)&&start.y<box->center.y) {
            std::string rejection;
            auto end=room_lane(*sweep,slope,start,stop,scale,nullptr,log_query?&rejection:nullptr);
            if(end&&std::abs(end->z-stop.z)<65.) {
                const std::array final_steps{*end};
                if(auto ramp=verified_walking_turns(*sweep,slope,start,final_steps,axes,scale,ground_check,path_id,.025))
                    return ramp;
            } else if(log_query)log("NAV Maw slope from="+coordinates(start)+" to="+coordinates(stop)+" "+rejection);
        }
    }
    const auto approach=[&](Vec3 from)->std::optional<InteractionRoute> {
        if(battle) {
            // Stop just short of the near face. Only the live prompt can
            // signal interaction, and the player decides whether to fight.
            const double y=box->center.y-box->half_extent.y-sweep->radius-5.;
            const Vec3 point{unit==10085?4500.:-2470.,y,unit==10085?-1160.:2.};
            auto path=direct_nav::find_path(direct_navigation_api(),pawn,system,mesh,from,point);
            if(!path.valid||path.points.empty())return {};
            const auto edge=path.points.back();
            if(std::hypot(edge.x-point.x,edge.y-point.y)>30.||std::abs(edge.z-point.z)>75.)return {};
            return InteractionRoute{std::move(path),.09};
        }
        const auto z=exit?(box->center.y>0?1100.:-400.):box->center.z;
        return interaction_route_on_mesh(*sweep,system,mesh,from,*box,z,scale,false,{},true);
    };
    auto tail=approach(start);
    std::vector<Vec3> chain;
    if(!tail) {
        for(int direction:{1,-1}) {
            for(int first=0;first<2&&!tail;++first) {
                Vec3 from=start;
                chain.clear();
                for(int i=first;i>=0&&i<2;i+=direction) {
                    if(maw_gate(world,i))break;
                    auto to=gates[i][direction<0],across=gates[i][direction>0];
                    auto prefix=direct_nav::find_path(direct_navigation_api(),pawn,system,mesh,from,to);
                    if(!prefix.valid||prefix.points.empty())break;
                    const auto edge=prefix.points.back();
                    if(std::hypot(edge.x-to.x,edge.y-to.y)>35.)break;
                    const auto floor=room_lane(*sweep,cave,edge,across,scale);
                    if(!floor||std::abs(floor->z-across.z)>35.)break;
                    chain.insert(chain.end(),prefix.points.begin(),prefix.points.end());
                    from=*floor;
                    tail=approach(from);
                    if(tail)break;
                }
            }
            if(tail)break;
        }
    }
    if(!tail||tail->path.points.empty())return {};
    chain.insert(chain.end(),tail->path.points.begin(),tail->path.points.end());
    PathSnapshot snapshot{std::move(chain),axes.right,axes.up,scale,true,false};
    if(!describe_route(snapshot))return {};
    std::optional<GroundCoverage> ground;
    std::string reason;
    std::size_t bypass{};
    if(ground_check) {
        const auto policy=capture_ground_policy(pawn,scale);
        if(!policy)return {};
        ground=ordinary_ground_path(pawn,system,mesh,snapshot,path_id,policy->budget,reason,bypass,GroundProof::CapsuleSweep,0);
        if(!ground)return {};
    }
    if(log_query)log("NAV Dragon's Maw approach from="+coordinates(start)+" to="+coordinates(snapshot.points.back()));
    return NativeRoute{std::move(snapshot),ground,std::move(reason),tail->arrival_metres,false,{},{},path(mesh),bypass};
}
std::optional<NativeRoute> route_on_mesh(UObject* p,UObject* target,Vec3 destination,bool ground_check,
        std::string* reason,std::uint64_t path_id,UObject* alternate=nullptr,bool log_query=true,
        bool town_collision=false,AreaRouteProbes* browse_probes=nullptr,bool quest_marker=false) {
    if(reason)reason->clear();
    const auto fail=[&](const char* message)->std::optional<NativeRoute>{if(reason)*reason=message;return {};};
    if(!ground_travel(p))return fail("The current ground travel state could not be verified.");
    const auto start=controlled_agent_position(p);
    std::string basis_reason;
    const auto axes=walking_input_axes(p,&basis_reason);
    if(!start||!finite(*start)||!finite(destination))return fail("The player position or destination could not be read.");
    if(!axes){if(reason)*reason=basis_reason;return {};}
    if(!wind_entrance_pickup_ready(p,target))return fail("Call the first elevator down to reach this pickup.");
    auto* library=nav_library(p);
    auto* mesh=alternate?alternate:library?walking_mesh(p,library,*start):nullptr;
    const bool has_mesh=library&&current_walking_mesh(p,library,mesh);
    auto* world=actor_world(p);if(!world)return fail("The current walking area is unavailable.");
    if(wind_shrine_world(world)&&!wind_entrance_pickup_ready(p,target))
        return fail("Call the first elevator down to reach this pickup.");
    const bool transition=is(target,L"/Script/mucha.CPP_MapTransitionTrigger");
    const bool person=is(target,L"/Script/mucha.CPP_MapUnit_NPC");
    const bool save_point=is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint");
    const bool checked_prop=requires_checked_interaction_box(target);
    const bool shard=tablet_shard_actor(target);
    const bool local_interaction=person||save_point||checked_prop||shard;
    const bool surveyed_waterfall=waterfall_world(p)&&(transition||waterfall_ladder_id(target));
    const bool shrine_bridge=is_story_shrine_bridge_goal(target,destination);
    const bool tunnel_exit=zoldaad_tunnel_exit(target);
    const bool castle_stairs=zoldaad_throne_approach(target)||zoldaad_roof_exit(target);
    auto room=inn_floor(p);
    if(!room)room=wind_walkable_floor(p,target,*start);
    if(!room)room=story_walkway(target,*start);
    if(!room)if(auto floor=mobliz_walkable_floor(p,target,*start)) {
        const auto surface=has_mesh?project_navigation(p,library,mesh,*start):std::nullopt;
        if(!surface||!surface->on_mesh)room=std::move(floor);
    }
    const bool swept_default=alternate&&swept_default_mesh(world,path(mesh));
    std::optional<float> scale;
    for(auto* setting:find(L"WorldSettings")) {
        if(actor_world(setting)==world) {
            const auto value=read<float>(setting,L"WorldToMeters");
            if(!value||!std::isfinite(*value)||*value<=0||(scale&&std::abs(*scale-*value)>.001f))return fail("The area's distance scale could not be verified.");
            scale=value;
        }
    }
    if(!scale)return fail("The area's distance scale is unavailable.");
    if(has_mesh&&dragons_maw(world)&&(swept_default||person)&&actor_world(target)==world)
        if(auto route=dragons_maw_walk(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(first_memory_camp_event(target)&&actor_world(target)==world&&inside_box(first_memory_camp,*start))
        if(const auto box=capture_activation_box(target))
            if(auto route=capsule_route(p,target,library,mesh,*start,{destination.x,destination.y,start->z},
                   *axes,*scale,box,ground_check,path_id,first_memory_camp))return route;
    if(quest_marker&&world_map(world)&&actor_world(target)==world&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapUnit_NPC_Field_C_3") {
        if(std::hypot(start->x+9970.,start->y+2037.)>1600.)
            return fail("Fly to the island. Fast travel to the airship, then select Side Quests in flight.");
        constexpr ActivationBox clearing{{-10240,-2280,-20},{570,520,160},0};
        constexpr std::array trail{Vec3{-10378,-2377,-52.5},Vec3{-10305,-2250,-48.89},
            Vec3{-10200,-2200,-28.21},Vec3{-10150,-2090,-24.19},Vec3{-10050,-2050,-23.09}};
        if(auto route=verified_interaction_turns(p,target,*start,clearing,trail,*axes,*scale,
                ground_check,path_id,log_query?"Black lizards":"",true))return route;
    }
    if(auto route=mysidia_story_walk(p,target,*start,destination,*axes,*scale,ground_check,path_id))return route;
    if(quest_marker&&actor_world(target)==world&&
       path(target)==L"/Game/Map/Dng/06Zol/06Zol_44/GD/Dng_06Zol_44_01_GD.Dng_06Zol_44_01_GD:"
           L"PersistentLevel.BP_MapGimmick_Object_Door_Child_06Zol_44_C_1"&&chapter_four_story_door_open(target)==false) {
        // From the capital, the stairs cross the local map section boundary.
        constexpr ActivationBox hall{{29200,0,790},{2100,830,540},0};
        constexpr std::array stairs{Vec3{28300,0,402.15},Vec3{29000,0,549.39},Vec3{29500,0,835.01},
            Vec3{29900,0,1063.51},Vec3{30300,0,1182.15},Vec3{31045,0,1182.15}};
        if(auto route=verified_interaction_turns(p,target,*start,hall,stairs,*axes,*scale,ground_check,
                path_id,log_query?"Zoldaad throne stairs":"",true,40.))return route;
    }
    if(quest_marker&&actor_world(target)==world&&
       path(target)==L"/Game/Map/Dng/06Zol/06Zol_44/EV/Dng_06Zol_44_01_EV.Dng_06Zol_44_01_EV:"
           L"PersistentLevel.BP_MapUnit_NPC_C_4") {
        constexpr ActivationBox aisle{{43900,0,202},{4600,720,300},0};
        constexpr std::array steps{Vec3{46100,0,202.15},Vec3{47500,0,354.1},Vec3{47803,0,402.15}};
        if(auto route=verified_interaction_turns(p,target,*start,aisle,steps,*axes,*scale,ground_check,
                path_id,log_query?"Throne room Shera":"",true,24.))return route;
    }
    if(waterfall_world(p)&&actor_world(target)==world&&
       path(target)==L"/Game/Map/Dng/05Old/05Old_43/EV/Dng_05Old_43_01_EV.Dng_05Old_43_01_EV:"
           L"PersistentLevel.BP_MapUnit_NPC_C_2") {
        // The sloping gallery is directly above the south entrance. Bound
        // the approach by height as well as the live talk volume.
        constexpr ActivationBox gallery{{2895,5430,955},{165,1980,300},0};
        const auto box=capture_interaction_box(target,p);
        const auto sweep=box&&inside_box(gallery,*start)?capture_capsule_sweep(p):std::nullopt;
        if(sweep) {
            // Her blocking capsule occupies the centre of the talk box.
            // Try its near edge and corners from either side of the ramp.
            const WalkingCapsule body{sweep->radius,sweep->half_height};
            const double side=start->y>=box->center.y?1.:-1.;
            const double edge=box->half_extent.y+body.radius;
            const double margin=.05 * *scale;
            for(double dx:{0.,box->half_extent.x,-box->half_extent.x}) {
                const std::array approach{Vec3{box->center.x+dx,box->center.y+side*(edge-margin),side>0?953.:973.}};
                const auto overlap=activation_approach(*box,body,approach.front(),*scale);
                if(!overlap)continue;
                if(auto route=verified_walking_turns(*sweep,gallery,*start,approach,*axes,*scale,ground_check,
                        path_id,overlap->arrival_metres,480,log_query?"Waterfall Way Amelia":""))return route;
            }
        }
    }
    if(transition&&world_map(world)) {
        if(auto route=grandshelt_world_gate_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
        if(auto route=mitra_world_gate_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    }
    if(!room&&town_collision&&actor_world(target)==world) {
        if(felicitas_world(world))room=felicitas_floor(*start);
        else if(sian_world(world)&&inside_box(sian_streets,*start)&&inside_box(sian_streets,destination))
            room=sian_streets;
        else if(kol_village_world(world)&&inside_box(kol_street,*start))room=kol_street;
        else if(transition||local_interaction||is(target,L"/Script/mucha.CPP_MapGimmick_Trigger_DoorBase"))
            room=nearby_town_floor(*start,destination,*scale);
        if(!room)return {};
    }
    if(is_zoldaad_tunnel_ladder(target))
        if(auto route=zoldaad_tunnel_ladder_crossing(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(is_town_ladder(target)||is_thunderclap_ladder(target)) {
        const auto landing=room?room:felicitas_world(world)?felicitas_floor(*start):std::nullopt;
        if(auto route=town_ladder_landing_route(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,landing))
            return route;
    }
    if(kol_village_world(world))
        if(auto route=kol_village_walk(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(oblivion_palace_world(world)) {
        if(transition)if(auto route=oblivion_reward_passage_walk(p,target,*start,*axes,*scale,ground_check,path_id,log_query))
            return route;
        if(auto route=oblivion_return_to_hall(p,target,library,mesh,*start,destination,*axes,*scale,ground_check,path_id,log_query))
            return route;
    }
    if(kolobos_ruins_world(world))
        if(auto route=kolobos_bridge_walk(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if((person||transition)&&actor_world(target)==world&&phantom_train_world(world)) {
        auto route=person?phantom_train_passenger_approach(p,target,*start,*axes,*scale,ground_check,path_id):
            phantom_train_passage(p,target,*start,*axes,*scale,ground_check,path_id);
        if(route)return route;
    }
    if(arcane_library_world(p)) {
        using namespace chapter_five::library;
        if(has_mesh) {
            if(path(target)==L"/Game/Map/Dng/07Mys/07Mys_42/EV/Dng_07Mys_42_01_EV.Dng_07Mys_42_01_EV:"
               L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_1"&&read<int>(target,L"m_UniqueId")==5&&
               floor_at(*start)==Floor::WestBalcony) {
                constexpr ActivationBox balcony{{28505.,45305.,2302.15},{650.,215.,95.},0.};
                constexpr std::array turns{Vec3{28996.71,45225.69,2302.15},Vec3{27909.13,45328.5,2302.15}};
                if(auto route=verified_interaction_turns(p,target,*start,balcony,turns,*axes,*scale,ground_check,path_id))
                    return route;
            }
            if(auto route=library_walk_leg(p,target,library,mesh,*start,destination,*axes,*scale,ground_check,path_id,log_query))
                return route;
        }
        if(is(target,L"/Script/mucha.CPP_MapGimmick_Floor_Elevator"))
            return fail("A walking approach to this library platform could not be verified.");
        const auto is_landing=[&](Vec3 point) {
            return std::hypot(destination.x-point.x,destination.y-point.y,destination.z-point.z)<1.;
        };
        if(std::any_of(connections.begin(),connections.end(),[&](const auto& link) {
            return link.platform_id<0&&(is_landing(link.first_walkway)||is_landing(link.second_walkway));
        }))return fail("A walking route across the library ramp could not be verified.");
    }
    if(person&&actor_world(target)==world&&
       path(world)==L"/Game/Map/Town/00Com/00Com_01/Town_00Com_01_PL.Town_00Com_01_PL") {
        // Both outside stairs meet the central landing. The shop counter
        // is one more flight down, on the inside of the lower railing.
        const bool weapon=std::hypot(destination.x-850.,destination.y-667.)<8.;
        const bool item=std::hypot(destination.x-976.,destination.y+696.)<8.;
        if(weapon||item) {
            const double side=start->y<0.?-1.:1.;
            constexpr ActivationBox deck{{1420,0,280},{1710,1130,350},0};
            std::array turns{Vec3{1070,side*880,538.59},Vec3{1340,side*880,538.59},
                Vec3{1910,side*880,272.71},Vec3{1910,side*445,272.71},Vec3{1685,side*445,272.71},
                Vec3{1243,side*445,16.},Vec3{980,side*445,16.},weapon?Vec3{980,445,16.}:Vec3{976,-445,16.}};
            if(start->x>2050.&&std::abs(start->y)<420.) {
                // The raised platform has a narrow gap on either side of
                // the middle railing. Hold the line through the opening.
                turns[0]={2450,side*127,307.93};
                turns[1]={2260,side*127,272.71};
                turns[2]={1910,side*127,272.71};
            }
            if(auto route=verified_talk_walk(p,target,*start,deck,turns,*axes,*scale,ground_check,path_id,
                    log_query?"Enterprise shop":""))return route;
        }
    }
    if((transition||person||save_point)&&actor_world(target)==world&&nameless_ruins_world(world)) {
        auto route=person?nameless_guardian_approach(p,target,*start,*axes,*scale,ground_check,path_id):
            nameless_passage_walk(p,target,*start,*axes,*scale,ground_check,path_id);
        if(route)return route;
    }
    if(transition&&siren_tower_world(world)) {
        if(auto route=siren_ascent_walk(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id))return route;
        if(auto route=siren_summit_return_walk(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    }
    if(transition&&felicitas_world_exit(target))
        if(auto route=felicitas_exit_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(mobliz_service_lift_world(world))
        if(auto route=mobliz_service_lift_walk(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(quest_marker&&path(world)==L"/Game/Map/Town/01Gra/01Gra_21/Town_01Gra_21_PL.Town_01Gra_21_PL")
        if(auto route=grandshelt_visit(p,target,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if((transition||quest_marker)&&path(world)==L"/Game/Map/Town/01Gra/01Gra_05/Town_01Gra_05_PL.Town_01Gra_05_PL")
        if(auto route=colosseum_lobby_route(p,target,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(burning_castle_world(world)) {
        if(transition)
            if(auto route=burning_castle_open_chamber_route(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,log_query))
                return route;
        if(auto route=burning_castle_ladder_route(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id))return route;
        if(auto route=burning_castle_chamber_route(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id))return route;
        if(inside_box(castle_north_chest_floor,*start)&&actor_world(target)==world&&
           is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox")&&read<int>(target,L"m_UniqueId")==63&&
           path(target)==L"/Game/Map/Dng/01Gra/01Gra_42/GD/Dng_01Gra_42_01_GD.Dng_01Gra_42_01_GD:"
               L"PersistentLevel.BP_MapGimmick_TreasureBox2_C_1") {
            if(auto route=capsule_route(p,target,library,mesh,*start,destination,*axes,*scale,std::nullopt,
                ground_check,path_id,castle_north_chest_floor,true))return route;
        }
    }
    if(earth_shrine_entrance(target)&&actor_world(target)==world)
        if(auto route=earth_shrine_door_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(transition&&actor_world(target)==world&&read<int>(target,L"m_UniqueId")==74&&
       path(target)==L"/Game/Map/Wld/GD/Wld_04Dir_GD.Wld_04Dir_GD:PersistentLevel.BP_MapTransitionTrigger_C_3") {
        // The diagonal mesh approach clips the sanctum wall. Cross the
        // forecourt to the open side before walking into the trigger.
        constexpr ActivationBox forecourt{{13378.,-1562.,-45.},{230.,195.,60.},0};
        constexpr std::array turns{Vec3{13228.75,-1455.54,-34.47},Vec3{13228.75,-1689.74,-70.83}};
        if(auto route=verified_trigger_turns(p,target,*start,forecourt,turns,*axes,*scale,ground_check,path_id,640,
            log_query?"Sanctum forecourt":""))return route;
    }
    if(passage_map(p)==PassageMap::Mitra&&world==actor_world(target)) {
        // The mesh route crosses an uncovered edge beside this stair.
        // Check the walked centerline and the native doorstep interaction.
        if(inside_box(mitra_weapon_stair,*start)) {
            if(read<int>(target,L"m_UniqueId")==32&&
               path(target)==L"/Game/Map/Town/01Gra/01Gra_20/GD/Town_01Gra_20_GD.Town_01Gra_20_GD:"
                   L"PersistentLevel.BP_MapGimmick_Object_Door_Single_C_3") {
                constexpr std::array landing{Vec3{1426,4135,295.15},Vec3{2244,4163,496.15}};
                if(auto route=verified_interaction_turns(p,target,*start,mitra_weapon_stair,landing,*axes,*scale,ground_check,path_id))
                    return route;
            }
            if(transition&&read<int>(target,L"m_UniqueId")==7&&
               path(target)==L"/Game/Map/Town/01Gra/01Gra_20/GD/Town_01Gra_20_GD.Town_01Gra_20_GD:"
                   L"PersistentLevel.BP_MapTransitionTrigger_C_2") {
                constexpr std::array entrance{Vec3{2244,4163,496.15},Vec3{2441,4144,496.15}};
                if(auto route=verified_trigger_turns(p,target,*start,mitra_weapon_stair,entrance,*axes,*scale,ground_check,path_id))
                    return route;
            }
        }
    }
    if(surveyed_waterfall)
        if(auto route=waterfall_walking_route(p,target,*start,destination,*axes,*scale,ground_check,path_id))return route;
    if(olderion_tree_local(target))
        if(auto route=olderion_tree_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(olderion_bridge_soldier(target)) {
        // Pass the outside of the plaza wall and approach the soldier's prompt from the open side.
        constexpr ActivationBox street{{2450,-1200,290},{2800,1450,260},0};
        constexpr std::array turns{Vec3{120,-700,147.15},Vec3{198,-1056,122.15},
            Vec3{310,-1696,122.15},Vec3{390,-1910,122.15},Vec3{580,-2010,122.15},
            Vec3{774,-2107,122.15},Vec3{1010,-2220,122.15},Vec3{1395,-2385,122.24},
            Vec3{1869,-1911,457.15},Vec3{2498,-1282,457.15},Vec3{2990,-790,122.15},
            Vec3{3900,-1030,122.15},Vec3{4420,-1030,122.15},Vec3{4640,-725,122.15},
            Vec3{4770,-430,122.15},Vec3{4900,0,122.15},Vec3{4998,-165,122.15}};
        if(auto route=verified_interaction_turns(p,target,*start,street,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(olderion_arsha_trigger(target))
        if(auto route=olderion_arsha_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(olderion_harbor_check(target)) {
        // The prompt is on the near edge of the jetty, past the road-to-deck seam.
        constexpr ActivationBox dock{{-1800,4700,-58},{340,360,90},0};
        constexpr std::array turns{Vec3{-1746.75,4659.30,-50.03},Vec3{-1984.62,4960.98,-68.85}};
        if(auto route=verified_interaction_turns(p,target,*start,dock,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(olderion_south_exit(target)&&read<int>(target,L"m_UniqueId")==9)
        if(auto route=olderion_south_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(olderion_inn_door_open(target)==false) {
        constexpr ActivationBox street{{-390,-1950,155},{1070,2250,155},0};
        constexpr std::array turns{Vec3{-260,-700,147.15},Vec3{0,-3672,122.15},
            Vec3{260,-3910,122.15},Vec3{535,-3905,191.29}};
        if(auto route=verified_interaction_turns(p,target,*start,street,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(path(target)==L"/Game/Map/Town/05Old/05Old_01/GD/Town_05Old_01_01_GD.Town_05Old_01_01_GD:"
        L"PersistentLevel.BP_MapTransitionTrigger_C_14"&&read<int>(target,L"m_UniqueId")==13) {
        constexpr ActivationBox threshold{{580,-3905,200},{145,105,80},0};
        constexpr std::array turns{Vec3{535,-3905,191.29},Vec3{620,-3905,202.15}};
        if(auto route=verified_trigger_turns(p,target,*start,threshold,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(cave_world_south_entrance(target)) {
        constexpr ActivationBox approach{{1640,4200,207},{165,160,70},0};
        constexpr std::array turns{Vec3{1638,4163,206.5},Vec3{1701,4207,207.24},Vec3{1701,4231,207.24}};
        if(auto route=verified_trigger_turns(p,target,*start,approach,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(cave_world_north_entrance(target)) {
        constexpr ActivationBox approach{{3330,5220,372},{270,135,65},0};
        constexpr std::array turns{Vec3{3234,5221,370.83},Vec3{3234,5153,372.17}};
        if(auto route=verified_trigger_turns(p,target,*start,approach,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==35&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_42") {
        // The baked route cuts the final rock corner. Follow the open line
        // where the native Gaberada gate accepted the interaction.
        constexpr ActivationBox road{{19170,-14603,535},{480,140,145},0};
        constexpr std::array turns{Vec3{19159,-14603.066,537.189566},Vec3{19420.893,-14603.066,525.0267}};
        if(auto route=verified_trigger_turns(p,target,*start,road,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(path(world)==L"/Game/Map/Town/08Gro/08Gro_01/Town_08Gro_01_PL.Town_08Gro_01_PL") {
        if(auto route=gaberada_street(p,target,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==0&&
       path(target)==L"/Game/Map/Town/08Gro/08Gro_01/GD/Town_08Gro_01_01_GD.Town_08Gro_01_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_1") {
        constexpr ActivationBox doorstep{{5490.,-3780.,490.},{220.,145.,110.},0.};
        constexpr std::array crossing{Vec3{5418.731,-3769.290,482.150},Vec3{5580.,-3776.,482.150}};
        if(auto route=verified_trigger_turns(p,target,*start,doorstep,crossing,*axes,*scale,ground_check,path_id))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==0&&path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/"
       L"Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:PersistentLevel.BP_MapTransitionTrigger_C_0") {
        // From the Level 3 doorway the baked path is partial. Check the
        // straight center aisle, including the threshold of the open door.
        constexpr ActivationBox aisle{{1100,0,30},{1750,270,90},0};
        constexpr std::array turns{Vec3{-435,0,31.93}};
        if(auto route=verified_trigger_turns(p,target,*start,aisle,turns,*axes,*scale,ground_check,path_id,900,
                log_query?"Research Center Ruins exit":""))return route;
    }
    // On returning from the east wing the closed east door is just
    // behind the player. Cross the raised strip into the north aisle.
    if(read<int>(target,L"m_UniqueId")==43&&path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/"
       L"Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:PersistentLevel.BP_MapGimmick_Object_Door_Slid_C_8") {
        constexpr ActivationBox hall{{2000,550,30},{680,600,90},0};
        constexpr std::array turns{Vec3{1585,959.54,28.67},Vec3{1970,399.54,4.9},Vec3{2565,0,9.90}};
        if(auto route=verified_interaction_turns(p,target,*start,hall,turns,*axes,*scale,ground_check,path_id,
            log_query?"Level 3 lab door":"",true))return route;
    }
    // The lift floor is separate from the baked walkway. Only join
    // the lower corridor when all samples are supported, including the
    // gap that opens if the lift is at the other landing.
    constexpr ActivationBox lower_lab{{720,19500,150},{1120,410,85},0};
    if(inside_box(lower_lab,*start)&&path(world)==L"/Game/Map/Dng/08Gro/08Gro_40/Dng_08Gro_40_PL.Dng_08Gro_40_PL") {
        const auto id=read<int>(target,L"m_UniqueId");
        const auto entry=id==47?capture_research_lab_lift_entry(p,target):
            id==48?capture_research_lab_doorway(p,target):std::nullopt;
        const auto sweep=entry?capture_capsule_sweep(p):std::nullopt;
        if(sweep) {
            // Approach the near edge of the trigger. The closed door
            // blocks the center until the player walks into the trigger.
            const std::array turns{Vec3{id==47?entry->center.x:1572.,entry->center.y,id==47?153.29:152.15}};
            const WalkingCapsule capsule{sweep->radius,sweep->half_height};
            const auto approach=activation_approach(*entry,capsule,turns.back(),*scale);
            if(approach)if(auto route=verified_walking_turns(*sweep,lower_lab,*start,turns,*axes,*scale,ground_check,
                    path_id,approach->arrival_metres,600,log_query?"Lower laboratory":""))return route;
        }
    }
    // The upper east wing portal faces a railing. Approach the gap on
    // the right before turning toward the rope or the lowered ladder.
    if(start->z>250.&&start->z<495.&&start->x>=1160.&&start->x<=1690.&&
       start->y>=5580.&&start->y<=6135.) {
        constexpr ActivationBox shelf{{1425,5850,375},{280,305,130},0};
        constexpr std::array turns{Vec3{1564,6058,296.65},Vec3{1430,6058,296.65},Vec3{1368,6005,296.65}};
        if(read<int>(target,L"m_UniqueId")==6&&path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/"
           L"Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:PersistentLevel.BP_MapGimmick_StringLadder_C_3") {
            if(auto route=verified_interaction_turns(p,target,*start,shelf,turns,*axes,*scale,ground_check,path_id,
                log_query?"East wing rope":"",true))return route;
        }
        if(read<int>(target,L"m_UniqueId")==20&&path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/"
           L"Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:PersistentLevel.BP_MapGimmickLadder_C_2") {
            constexpr std::array landing{turns[0],turns[1],Vec3{1334,6005,296.65}};
            if(const auto sweep=capture_capsule_sweep(p))
                if(auto route=verified_walking_turns(*sweep,shelf,*start,landing,*axes,*scale,ground_check,path_id,
                    .25,1600,log_query?"East wing ladder":"",true))return route;
        }
    }
    if(read<int>(target,L"m_UniqueId")==41&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:"
           L"PersistentLevel.BP_MapGimmick_Object_Door_Slid_C_4") {
        // The native prompt is reached from the front of the door, beyond
        // the inset edge of the baked mesh. Sweep the walked approach.
        constexpr ActivationBox hall{{1120,-845,35},{640,565,95},0};
        constexpr Vec3 prompt{1482.274,-1069.559,4.900};
        constexpr std::array turns{Vec3{993.829,-628.809,4.900},Vec3{1482.274,-1030.495,10.000},prompt};
        if(auto route=verified_interaction_turns(p,target,*start,hall,turns,*axes,*scale,ground_check,path_id))return route;
        constexpr std::array baked_turns{Vec3{1254.,-852.,10.},Vec3{1386.,-930.,20.},
            Vec3{1440.,-1025.,10.},prompt};
        if(auto route=verified_interaction_turns(p,target,*start,hall,baked_turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==1&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_1") {
        // The open leaf connects two separately baked surfaces. Use the
        // swept doorway only while the current collision gives clearance.
        constexpr ActivationBox corridor{{1510.,-1250.,30.},{180.,350.,95.},0};
        constexpr std::array crossing{Vec3{1478.,-1085.,4.9},Vec3{1478.,-1258.,2.4}};
        if(auto route=verified_trigger_turns(p,target,*start,corridor,crossing,*axes,*scale,ground_check,path_id))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==9&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_4") {
        // The inner wall clips a diagonal turn at the baked corner. Cross
        // the full-width aisle before following it to the passage.
        constexpr std::array crossing{Vec3{600.,-6598.,2.400},Vec3{605.,-6715.,2.150},Vec3{850.,-6715.,2.150}};
        if(auto route=verified_trigger_turns(p,target,*start,laboratory_west_passage,crossing,*axes,*scale,ground_check,path_id,1600,
            log_query?"laboratory west passage":""))return route;
    }
    if(transition&&start->x>650.&&read<int>(target,L"m_UniqueId")==8&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_3") {
        // After the card-room door opens, the baked path still starts on
        // the wrong side of the threshold. Prove the walked doorway and turn.
        constexpr ActivationBox corridor{{260.,-4730.,20.},{640.,390.,90.},0};
        constexpr std::array crossing{Vec3{685.77,-5030.07,2.15},Vec3{-209.4,-4826.,2.15},Vec3{-209.9,-4410.,2.15}};
        if(auto route=verified_trigger_turns(p,target,*start,corridor,crossing,*axes,*scale,ground_check,path_id,1600,
            log_query?"laboratory card room return":""))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==3&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_42/GD/Dng_08Gro_42_01_GD.Dng_08Gro_42_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_4") {
        // Recast cuts the cap of the stair rail. Follow the supported
        // outer lane around the cap and back down toward the trigger.
        constexpr ActivationBox landing{{2100.,12200.,-150.},{600.,325.,215.},0};
        constexpr std::array crossing{Vec3{2231.,12393.,-93.},Vec3{2494.,12294.,-82.},
            Vec3{2494.,12006.,-97.85},Vec3{1700.,12012.,-276.8}};
        if(auto route=verified_trigger_turns(p,target,*start,landing,crossing,*axes,*scale,ground_check,path_id,1600,
            log_query?"Gronoa entrance stairs":""))return route;
    }
    if(start->x<-3552.&&read<int>(target,L"m_UniqueId")==25&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_42/EV/Dng_08Gro_42_01_EV.Dng_08Gro_42_01_EV:"
           L"PersistentLevel.CPP_MapGimmick_EventTrigger_1") {
        // At the lower berth the platform stands outside the baked mesh.
        // Check the walk off the stopped lift and into the live trigger.
        constexpr ActivationBox landing{{-3490.,350.,-8090.},{735.,250.,95.},0};
        constexpr std::array crossing{Vec3{-3638.,383.45,-8081.47},Vec3{-3380.,380.,-8097.85},
            Vec3{-2920.,350.,-8097.85}};
        if(auto route=verified_trigger_turns(p,target,*start,landing,crossing,*axes,*scale,ground_check,path_id,1600,
            log_query?"Gronoa elevator landing":""))return route;
    }
    if(read<int>(target,L"m_UniqueId")==9&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_40/GD/Dng_08Gro_40_01_GD.Dng_08Gro_40_01_GD:"
           L"PersistentLevel.BP_MapGimmick_Warp_Child04_C_0") {
        // The funnel corners touch the inside walls on both ramps. Check
        // the centre of the ramps and the live portal interaction.
        constexpr ActivationBox pocket{{130.,9120.,-140.},{520.,365.,90.},0};
        constexpr std::array turns{Vec3{-90.,9373.,-98.91},Vec3{106.,9373.,-181.61},
            Vec3{323.68,9208.57,-197.85},Vec3{417.,9208.57,-197.85},
            Vec3{417.,9083.,-190.},Vec3{417.,8809.,-98.91}};
        if(auto route=verified_interaction_turns(p,target,*start,pocket,turns,*axes,*scale,ground_check,path_id,
            log_query?"East lab central portal":""))return route;
    }
    if(path(world)==L"/Game/Map/Dng/08Gro/08Gro_43/Dng_08Gro_43_PL.Dng_08Gro_43_PL"&&
       is(target,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact")) {
        struct Dock {int next_lift;double departure_y;double height;double aisle_x=45.;};
        constexpr std::array docks{Dock{117,102750.,650.},Dock{119,100850.,2650.},
            Dock{118,102590.,1650.},Dock{96,101350.,1150.},Dock{120,103650.,2150.,80.}};
        const auto id=read<int>(target,L"m_UniqueId");
        const auto dock=std::find_if(docks.begin(),docks.end(),[&](const Dock& entry){return id==entry.next_lift;});
        if(dock!=docks.end()&&std::abs(destination.z-dock->height)<=80.) {
            // The railing openings are in line with the lift centers.
            // Step off through the opening before following the landing.
            const auto z=dock->height;
            const auto y=dock->departure_y;
            const ActivationBox landing{{-190.,(y+destination.y)*.5,z},
                {420.,std::abs(y-destination.y)*.5+230.,95.},0};
            const std::array turns{Vec3{start->x,y,z+7.25},Vec3{dock->aisle_x,y,z+2.15},
                Vec3{dock->aisle_x,destination.y,z+2.15},Vec3{destination.x,destination.y,z+7.25}};
            if(auto route=verified_interaction_turns(p,target,*start,landing,onward_lane(*start,turns,*scale),
                    *axes,*scale,ground_check,path_id,log_query?"Sanctissimus lift landing":""))return route;
        }
    }
    if(read<int>(target,L"m_UniqueId")==90&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_43/GD/Dng_08Gro_43_01_GD.Dng_08Gro_43_01_GD:"
           L"PersistentLevel.BP_MapGimmick_Object_Door001_C_1") {
        // Leave the top lift on the same floor before approaching the door.
        constexpr ActivationBox landing{{0.,101850.,3155.},{490.,205.,85.},0};
        constexpr std::array turns{Vec3{-195.,101895.,3157.25},Vec3{-8.,101895.,3152.15},
            Vec3{313.,101890.,3152.15}};
        if(auto route=verified_interaction_turns(p,target,*start,landing,turns,*axes,*scale,ground_check,path_id,
            log_query?"Sanctissimus upper landing":""))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==8&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_43/GD/Dng_08Gro_43_01_GD.Dng_08Gro_43_01_GD:"
           L"PersistentLevel.BP_MapTransitionTrigger_C_17") {
        // The native courtyard transition starts the duel when approached
        // through the center aisle. Sweep that walk across the baked seam.
        constexpr ActivationBox courtyard{{-2990.,0.,45.},{1580.,300.,115.},0};
        constexpr std::array crossing{Vec3{-3975.,0.,2.15},Vec3{-3310.,0.,2.15},
            Vec3{-2630.,0.,2.15},Vec3{-1960.,0.,2.15},Vec3{-1585.,0.,2.15}};
        if(auto route=verified_trigger_turns(p,target,*start,courtyard,crossing,*axes,*scale,ground_check,path_id,1600,
            log_query?"Sanctissimus courtyard":""))return route;
    }
    if(read<int>(target,L"m_UniqueId")==0&&
       path(target)==L"/Game/Map/Dng/08Gro/08Gro_44/EV/Dng_08Gro_44_EV.Dng_08Gro_44_EV:"
           L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_1") {
        // The tablet's approach turns around the west edge of the pedestal.
        constexpr ActivationBox alcove{{6150.,-920.,30.},{530.,350.,90.},0};
        constexpr std::array turns{Vec3{6210.,-859.,2.15},Vec3{6210.,-1064.,2.15},
            Vec3{6397.,-1064.,2.15}};
        if(auto route=verified_interaction_turns(p,target,*start,alcove,turns,*axes,*scale,ground_check,path_id,
            log_query?"Bladerain tablet":""))return route;
    }
    if(path(target)==L"/Game/Map/Wld/08Gro/EV/Wld_08Gro_01_EV.Wld_08Gro_01_EV:"
           L"PersistentLevel.BP_MapGimmick_EventTrigger_C_2"&&read<int>(target,L"m_UniqueId")==173) {
        // The Holy scene's thin box spans the trail. Meet it from the
        // walkable side of the miasma bank.
        constexpr ActivationBox bank{{18920.,-14955.,655.},{295.,445.,125.},0};
        constexpr std::array turns{Vec3{18890.78,-14987.16,627.69},Vec3{18845.36,-15061.63,639.68},
            Vec3{18823.,-15112.,648.24},Vec3{18839.16,-15220.94,676.48},
            Vec3{18844.80,-15246.67,688.07}};
        if(auto route=verified_trigger_turns(p,target,*start,bank,turns,*axes,*scale,ground_check,path_id,1600,
            log_query?"Gaberada miasma approach":"",true))return route;
    }
    if(path(target)==L"/Game/Map/Wld/08Gro/EV/Wld_08Gro_01_EV.Wld_08Gro_01_EV:"
           L"PersistentLevel.BP_MapGimmick_EventTrigger_C_3"&&read<int>(target,L"m_UniqueId")==72) {
        // Stay on the trail across the far side of the mountain pass.
        constexpr ActivationBox trail{{16485.,-18640.,1530.},{540.,390.,110.},0};
        constexpr std::array turns{Vec3{16410.94,-18627.89,1516.56},Vec3{16355.75,-18652.57,1518.71},
            Vec3{16271.76,-18704.94,1520.63},Vec3{16170.88,-18767.84,1517.24},
            Vec3{16091.51,-18817.33,1517.24}};
        if(auto route=verified_trigger_turns(p,target,*start,trail,turns,*axes,*scale,ground_check,path_id,1600,
            log_query?"Mountain weather approach":"",true))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==36&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_43") {
        // The corner of the exit volume sits behind the roadside rock.
        // The flat lane through the middle reaches the live volume.
        constexpr ActivationBox lane{{18330.,-17474.,789.},{220.,295.,65.},0};
        constexpr std::array turns{Vec3{18306.,-17460.,788.83},Vec3{18306.,-17669.,789.03}};
        if(auto route=verified_trigger_turns(p,target,*start,lane,turns,*axes,*scale,ground_check,path_id,1200,
            log_query?"Rugged Mountain Path entrance":""))return route;
        constexpr ActivationBox road{{18700,-16100,680},{1050,1900,280},0};
        if(auto route=verified_trigger_turns(p,target,*start,road,chapter_six_roads::mountain,*axes,*scale,
            ground_check,path_id,1800,log_query?"Gaberada to mountain":"",false,20.))return route;
    }
    if(transition&&read<int>(target,L"m_UniqueId")==41&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_49") {
        constexpr ActivationBox road{{19900,-12500,800},{1250,2360,420},0};
        if(auto route=verified_trigger_turns(p,target,*start,road,chapter_six_roads::lab,*axes,*scale,
            ground_check,path_id,2400,log_query?"Gaberada to ruins":"",false,15.))return route;
        if(inside_box(road,*start)&&start->y>-13700.&&start->x<19800.) {
            using namespace chapter_six_roads;
            std::vector<Vec3> turns(lab_hillside.begin(),lab_hillside.end());
            turns.insert(turns.end(),lab.begin()+2,lab.end());
            if(auto route=verified_trigger_turns(p,target,*start,road,turns,*axes,*scale,
                ground_check,path_id,1800,log_query?"Ruins hillside":""))return route;
        }
    }
    if(transition) {
        constexpr ActivationBox road{{14100,-18500,1470},{3100,2150,285},0};
        const auto id=read<int>(target,L"m_UniqueId");
        if((id==39||id==40)&&inside_box(road,*start)&&
           path(target)==(id==39?L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_47":
               L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_48")) {
            const auto turns=chapter_six_roads::shrine_road(*start,id==40);
            const auto name=id==39?"Gronoa Shrine road":"Sanctissimus Shrine road";
            if(auto route=verified_trigger_turns(p,target,*start,road,turns,*axes,*scale,ground_check,path_id,2600,
                log_query?name:"",false,19.))return route;
        }
    }
    if(checked_prop&&world_map(world)&&read<int>(target,L"m_UniqueId")==193&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_9") {
        constexpr ActivationBox road{{14100,-18500,1470},{3100,2150,285},0};
        if(inside_box(road,*start)) {
            const auto turns=chapter_six_roads::sword_road(*start);
            if(auto route=verified_interaction_turns(p,target,*start,road,turns,*axes,*scale,ground_check,path_id,
                    log_query?"Gronoa precipice":"",false,12.,4200))return route;
        }
    }
    if(!town_collision&&!alternate)
        if(auto route=sian_ayaka_approach(p,target,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(auto route=chapter_seven_walking_route(p,target,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(auto route=mozul_station_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(has_mesh&&zoldaad_factory_maze_pedestal(target)) {
        if(auto route=factory_upper_walk(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,false))return route;
        if(start->x<3920.&&inside_box(factory_upper_walkway,*start))
            return fail("No clear route across the rotating walkways. Try the rotation pedestals.");
    }
    if(has_mesh&&zoldaad_factory_upper_ladder(target,destination))
        if(auto route=factory_upper_walk(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,true))return route;
    if(has_mesh&&(zoldaad_factory_west_ladder(target,destination)||zoldaad_factory_west_pedestal(target,38)||
       zoldaad_factory_west_pedestal(target,52)))
        if(auto route=factory_west_walk(p,target,library,mesh,*start,destination,*axes,*scale,ground_check,path_id))return route;
    if(has_mesh&&(zoldaad_factory_generator(target)||zoldaad_factory_bridge_return(target)))
        if(auto route=factory_bridge_walk(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id,
            zoldaad_factory_bridge_return(target)))return route;
    if(zoldaad_dungeon_castle_exit(target)) {
        if(has_mesh)if(auto route=dungeon_gate_crossing(p,target,library,mesh,*start,*axes,*scale,ground_check,path_id))
            return route;
        // The baked surfaces stay disconnected when the key opens the gate.
        // Check the corridor through the open gate and the start of the stairs.
        constexpr ActivationBox corridor{{2470,-47220,48},{1430,380,150},0};
        constexpr std::array turns{Vec3{1251,-47055,2.15},Vec3{1843,-47055,2.15},
            Vec3{3653,-47273,2.15},Vec3{3710,-47316,2.15},Vec3{3718,-47477,55.2}};
        if(auto route=verified_trigger_turns(p,target,*start,corridor,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(zoldaad_captain_exit(target)) {
        constexpr ActivationBox corridor{{30350,5600,1182},{1100,820,130},0};
        constexpr std::array exit{Vec3{30270,5600,1182.15},Vec3{29650,5600,1182.15},Vec3{29320,5600,1182.15}};
        if(const auto sweep=capture_capsule_sweep(p)) {
            if(auto route=verified_walking_turns(*sweep,corridor,*start,exit,*axes,*scale,ground_check,path_id,.08))return route;
            const std::span staging{exit.begin(),exit.size()-1};
            if(auto route=verified_walking_turns(*sweep,corridor,*start,staging,*axes,*scale,ground_check,path_id,.08))return route;
        }
    }
    if(path(target)==L"/Game/Map/Dng/06Zol/06Zol_40/EV/Dng_06Zol_40_01_EV.Dng_06Zol_40_01_EV:"
        L"PersistentLevel.BP_MapUnit_NPC_C_1"&&read<int>(target,L"m_UniqueId")==2) {
        // Use the aisle across the front of the car. Cutting the seat corner
        // shown on the walking mesh does not leave enough capsule clearance.
        constexpr ActivationBox aisle{{300,25,5.65},{390,230,90},0};
        constexpr std::array turns{Vec3{2,-139,5.65},Vec3{9,28,5.65},Vec3{522.6,70.1,5.65}};
        if(auto route=verified_interaction_turns(p,target,*start,aisle,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(waterfall_south_entrance(target)) {
        // The gate sits above the road. Follow the open side of the final
        // bend and overlap the trigger from the walkable edge.
        constexpr ActivationBox approach{{1850,-424,-24},{310,115,70},0};
        constexpr std::array turns{Vec3{1717,-418.15,-23.30},Vec3{1839,-418.15,-22.40},waterfall_south_road};
        if(auto route=verified_trigger_turns(p,target,*start,approach,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(const auto event=old_town_story_trigger(target))
        if(auto route=old_town_story_route(p,target,*event,*start,*axes,*scale,ground_check,path_id))return route;
    if(wardens_cape_trigger(target))
        if(auto route=wardens_cape_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(water_shrine_bridge_exit(target))
        if(auto route=shrine_bridge_approach(p,target,*start,*axes,*scale,ground_check,path_id))return route;
    if(amore_north_entrance(target)) {
        constexpr ActivationBox bank{{4090,-635,320},{150,215,105},0};
        constexpr std::array turns{Vec3{4043.34,-541.25,331.34}};
        if(auto route=verified_trigger_turns(p,target,*start,bank,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(amore_south_exit(target)) {
        // The southbound funnel clips the inner street corner on the return from the north bridge.
        constexpr ActivationBox street{{2630,1190,105},{1600,1100,115},0};
        constexpr std::array turns{Vec3{3540,1770,102.15},Vec3{3235,1770,102.15},
            Vec3{3235,1346,110.60},Vec3{2960,784,110.07},Vec3{2895,691,104.90},
            Vec3{2632,424,102.15},Vec3{2522,344,109.07},Vec3{1260,210,110.60}};
        if(auto route=verified_trigger_turns(p,target,*start,street,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(sanctissimus_pot_ladder(target,destination))
        if(auto route=sanctissimus_pot_ladder_route(p,target,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(transition||is(target,L"/Script/mucha.CPP_MapGimmickLadder"))
        if(auto route=cave_lake_walking_route(p,target,*start,destination,*axes,*scale,ground_check,path_id))return route;
    if(cave_of_waters_shard(target)) {
        // The shard is on the rim of the far bank, beyond both walking meshes.
        // Check the native prompt and collision along the controller-walked approach.
        constexpr ActivationBox bank{{2440,11350,2.15},{205,285,85},0};
        constexpr std::array turns{Vec3{2533.82,11100.22,2.15}};
        if(auto route=verified_interaction_turns(p,target,*start,bank,turns,*axes,*scale,ground_check,path_id,
            log_query?"Cave of Waters far-bank Tablet Shard":""))return route;
    }
    const bool waterfall_chest=is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox")&&
        read<int>(target,L"m_UniqueId")==41&&path(target)==
        L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:PersistentLevel.BP_MapGimmick_TreasureBox002_C_1";
    const bool waterfall_raft=is(target,L"/Script/mucha.CPP_MapGimmick_Object_Raft")&&
        read<int>(target,L"m_UniqueId")==46&&path(target)==
        L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:PersistentLevel.BP_MapGimmick_Raft001_C_4";
    if(waterfall_chest||waterfall_raft) {
        // The native disembark spot is outside the LocalMap polygons.
        constexpr ActivationBox bank{{1600,14025,2.15},{230,270,80},0};
        const std::array turns{waterfall_raft?Vec3{1560,13825,2.15}:Vec3{1560,14063.28,2.15}};
        if(auto route=verified_interaction_turns(p,target,*start,bank,turns,*axes,*scale,ground_check,path_id,
            !log_query?"":waterfall_raft?"Cave of Waters waterfall raft":"Cave of Waters waterfall chest"))return route;
    }
    if(actor_world(target)==world&&is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox")&&
       read<int>(target,L"m_UniqueId")==61&&path(target)==
       L"/Game/Map/Dng/05Old/05Old_44/GD/Dng_05Old_44_01_GD.Dng_05Old_44_01_GD:PersistentLevel.BP_MapGimmick_TreasureBox002_C_1") {
        // The lowered crate joins this chest's landing even when the baked
        // mesh cannot connect them. Sweep from the party's real footing.
        constexpr ActivationBox shelf{{820,60890,-289.85},{265,295,95},0};
        constexpr std::array turns{Vec3{820,60968.28,-289.85}};
        if(auto route=verified_interaction_turns(p,target,*start,shelf,turns,*axes,*scale,ground_check,path_id,
            log_query?"Water Shrine crate room chest":""))return route;
    }
    if(const auto passage=water_shrine_dry_passage(target))
        if(auto route=shrine_dry_passage_approach(p,target,*passage,*start,*axes,*scale,ground_check,path_id))return route;
    if(shrine_lower_save_point(target)&&inside_box(shrine_lower_hall,*start)) {
        const std::array turns{Vec3{start->x,shrine_lower_walkway_y,start->z},
            Vec3{465,shrine_lower_walkway_y,-6497.85},Vec3{465,31765,-6497.85}};
        if(auto route=verified_interaction_turns(p,target,*start,shrine_lower_hall,turns,
            *axes,*scale,ground_check,path_id,log_query?"Water Shrine lower save point":""))return route;
    }
    if(shrine_crate_push_goal(target,destination)) {
        if(auto route=shrine_crate_walk(p,target,*start,destination,*axes,*scale,ground_check,path_id,true,log_query))return route;
        return fail("A clear walking route to the side of the crate could not be verified.");
    }
    if(shrine_water_switch(target,54))
        if(auto route=shrine_crate_walk(p,target,*start,destination,*axes,*scale,ground_check,path_id,false,log_query))return route;
    if(shrine_water_switch(target,53)) {
        const auto diagnostic=log_query?"Water Shrine basin stairs":"";
        if(start->y<13950&&start->z<310&&has_mesh&&inside_box(shrine_basin_east,*start)) {
            // The native path can leave the chest alcove, but ends below the stairs.
            constexpr auto stair_foot=shrine_basin_stairs[2];
            auto path=direct_nav::find_path(direct_navigation_api(),p,library,mesh,*start,stair_foot);
            if(path.valid&&path.points.size()>=2) {
                path.points.erase(path.points.begin());
                path.points.insert(path.points.end(),shrine_basin_stairs.begin()+3,shrine_basin_stairs.end());
                if(auto route=verified_interaction_turns(p,target,*start,shrine_basin_east,path.points,
                    *axes,*scale,ground_check,path_id,diagnostic))return route;
            }
        }
        if(auto route=verified_interaction_turns(p,target,*start,shrine_basin_east,shrine_basin_stairs,
            *axes,*scale,ground_check,path_id,diagnostic))return route;
    }
    if(shrine_water_switch(target,52)) {
        constexpr std::array turns{basin_dock,basin_upper,Vec3{-1050,11245,502.15}};
        if(auto route=verified_interaction_turns(p,target,*start,shrine_basin_west,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(shrine_basin_boat(target)) {
        constexpr std::array turns{basin_upper,basin_dock,Vec3{-2360,11470,102.15}};
        if(auto route=verified_interaction_turns(p,target,*start,shrine_basin_west,turns,*axes,*scale,ground_check,path_id))return route;
    }
    if(shrine_tower_ladder_base(target,destination)) {
        constexpr ActivationBox landing{{-800,12200,103},{190,250,115},0};
        constexpr std::array turns{Vec3{-775,12090,102.15},Vec3{-775,12260,102.15}};
        const auto sweep=capture_capsule_sweep(p);
        if(sweep)
            if(auto route=verified_walking_turns(*sweep,landing,*start,turns,*axes,*scale,ground_check,path_id,.07))return route;
    }
    if(shrine_lower_ladder_top(target,destination)) {
        constexpr ActivationBox stairs{{-640,31600,-2100},{1600,1030,640},0};
        constexpr std::array turns{
            Vec3{-2100,32150,-1597.85},Vec3{-2100,30780,-2097.85},
            Vec3{-485,30780,-2597.85},Vec3{-485,31050,-2597.85}
        };
        const auto sweep=capture_capsule_sweep(p);
        if(sweep)
            if(auto route=verified_walking_turns(*sweep,stairs,*start,turns,*axes,*scale,ground_check,path_id,.09))return route;
    }
    if(shrine_bridge) {
        const auto bridge=capture_story_shrine_bridge(p,target,destination);
        const auto sweep=bridge?capture_capsule_sweep(p):std::nullopt;
        if(sweep)
            if(auto route=verified_walking_turns(*sweep,bridge->bounds,*start,bridge->turns,*axes,*scale,
                ground_check,path_id,.18))return route;
        return fail("The floating crates do not give a verified route to the far landing.");
    }
    if(!has_mesh&&!room&&(!(transition||local_interaction)||world_map(world))) {
        return fail(library?"A compatible registered walking mesh could not be verified for this character.":
            "The game's navigation system is unavailable in this area.");
    }
    const bool trigger_door=is(target,L"/Script/mucha.CPP_MapGimmick_Trigger_DoorBase");
    const auto castle_leg=trigger_door?capture_castle_leg(p):std::nullopt;
    const bool room_door=castle_leg&&castle_leg->actor==target;
    const auto room_door_id=room_door?utf8(path(target)):std::string{};
    const auto conveyor=capture_factory_conveyor(p,target);
    const auto lab_lift=capture_research_lab_lift_entry(p,target);
    const bool siren_lift=is_siren_tower_lift(target);
    const auto tower_lift=siren_lift?capture_siren_lift_entry(p,target):std::nullopt;
    if(siren_lift&&!tower_lift)return fail("The tower lift is unavailable to board.");
    const bool sandworm_area=world_map(world)&&is(target,L"/Script/mucha.CPP_DestAreaBox")&&
        path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_DestAreaBox_C_11";
    // The Journal can mark a whole hunt area. Its centre may be on a cliff
    // or off the walking surface even when the near edge is reachable.
    const auto region=(sandworm_area||(quest_marker&&world_map(world)))?
        capture_map_destination_box(target):std::nullopt;
    const bool hunt_area=sandworm_area||(region&&std::min(region->half_extent.x,region->half_extent.y)>*scale);
    const bool activation_target=trigger_door||transition||conveyor||lab_lift||tower_lift||hunt_area||
        is(target,L"/Script/mucha.CPP_MapGimmick_EventTrigger");
    std::optional<ActivationBox> box;
    WalkingCapsule capsule;
    const auto local_bounds=[&](const ActivationBox& target_area,bool use_section)->std::optional<ActivationBox> {
        if(alternate||world_map(world))return {};
        if(use_section)if(const auto section=capture_walking_section(p,false,*start))return section->bounds;
        const auto edge=closest_activation_point(target_area,*start);
        if(!edge||std::hypot(edge->x-start->x,edge->y-start->y,edge->z-start->z)>*scale*3.)return {};
        return ActivationBox{*start,{*scale*3.,*scale*3.,*scale},0.};
    };
    const auto direct_transition=[&](bool use_section)->std::optional<NativeRoute> {
        if(!transition||!box)return {};
        const auto approach=closest_activation_point(*box,*start);
        const auto bounds=local_bounds(*box,use_section);
        if(!approach||!bounds)return {};
        auto route=capsule_route(p,target,library,mesh,*start,*approach,*axes,*scale,box,
            ground_check,path_id,bounds,true);
        if(route&&log_query)log("NAV collision-proven exit approach target="+utf8(path(target))+
            " registered_mesh="+std::to_string(has_mesh));
        return route;
    };
    const auto direct_interaction=[&](const ActivationBox& interaction)->std::optional<NativeRoute> {
        const auto bounds=local_bounds(interaction,true);
        if(!bounds)return {};
        auto route=capsule_route(p,target,library,mesh,*start,destination,*axes,*scale,std::nullopt,
            ground_check,path_id,bounds,true);
        if(route&&log_query)log("NAV collision-proven interaction approach target="+utf8(path(target)));
        return route;
    };
    std::string projection_reason;
    const auto approach_from=[&](ActivationAnchor anchor) {
        std::optional<Vec3> requested,projected;
        const auto approach=projected_activation_approach(*box,capsule,*start,*scale,[&](Vec3 point)->std::optional<Vec3> {
            requested=point;
            // The hunt pin floats above the terrain. Search for a nearby
            // surface within the height range of the hunt's walkable ground.
            const auto extent=hunt_area?Vec3{*scale*.10,*scale*.10,*scale*3.}:Vec3{};
            const auto surface=project_navigation(p,library,mesh,point,extent);
            if(surface&&surface->on_mesh)projected=surface->position;
            return projected;
        },anchor);
        if(log_query) {
            const bool centerline=anchor==ActivationAnchor::Centerline;
            static std::array<std::string,static_cast<std::size_t>(ActivationAnchor::NearestAtBoxHeight)+1> last_approaches;
            auto& last_approach=last_approaches[static_cast<std::size_t>(anchor)];
            const auto outcome="target="+utf8(path(target))+" centerline="+std::to_string(centerline)+
                " capsule_height="+std::to_string(anchor==ActivationAnchor::CapsuleHeight)+
                " at_box_height="+std::to_string(anchor==ActivationAnchor::NearestAtBoxHeight)+
                " projection="+std::to_string(projected.has_value())+
                " overlap="+std::to_string(approach.has_value());
            if(outcome!=last_approach) {
                last_approach=outcome;
                log("NAV approach "+outcome+" requested="+(requested?coordinates(*requested):"unavailable")+
                    " projected="+(projected?coordinates(*projected):"unavailable")+
                    " arrival_metres="+(approach?std::to_string(approach->arrival_metres):"unavailable"));
            }
        }
        if(!approach)projection_reason=projected?"The projected walking point does not give a verified approach to this activation area.":
            "The game's walking surface could not be verified at this approach.";
        return approach;
    };
    auto initial_anchor=ActivationAnchor::Nearest;
    bool has_activation_goal=false;
    if(activation_target) {
        box=hunt_area?region:
            conveyor?conveyor:lab_lift?lab_lift:tower_lift?tower_lift:capture_activation_box(target);
        if(!box||actor_world(target)!=world)return fail("The target's activation area could not be verified.");
        auto* component=object(p,L"CapsuleComponent");
        if(!component||component!=object(p,L"RootComponent")||
           !is(component,L"/Script/Engine.CapsuleComponent")||get_object(component,L"GetOwner")!=p)
            return fail("The player's walking shape could not be verified.");
        const auto rotation=getter<Vec3>(component,L"K2_GetComponentRotation");
        if(!rotation||!finite(*rotation)||std::abs(std::remainder(rotation->x,360.))>.001||
           std::abs(std::remainder(rotation->z,360.))>.001)
            return fail("The player's walking shape is not upright.");
        const auto radius=getter<float>(component,L"GetScaledCapsuleRadius");
        const auto height=getter<float>(component,L"GetScaledCapsuleHalfHeight");
        if(!radius||!height)return fail("The player's walking shape could not be verified.");
        capsule={*radius,*height};
        if(hunt_area) {
            // The map box marks an area, with a thin presentation volume above
            // the ground. Use its footprint and keep the feet inside the edge
            // when the capsule reaches the smaller navigation goal.
            const double inset=capsule.radius+*scale*.5;
            const double top=box->center.z+box->half_extent.z;
            const double bottom=box->center.z-*scale*3.;
            box->center.z=(top+bottom)*.5;
            box->half_extent={box->half_extent.x-inset,box->half_extent.y-inset,(top-bottom)*.5};
        }
        const auto clearance=activation_clearance(*box,capsule,*start);
        if(!clearance)return fail("The player's walking shape could not be verified.");
        if(*clearance>0)return NativeRoute{.activation_reached=true,.room_door=room_door_id};
        if(tower_lift&&has_mesh) {
            const bool west=read<int>(target,L"m_UniqueId")==14;
            if(west||box->center.z<6000.)
                if(auto route=siren_lift_dock_walk(p,library,mesh,*start,*box,west,*axes,*scale,ground_check,path_id))return route;
        }
        if(has_mesh&&conveyor&&zoldaad_factory_pedestal_conveyor(target))
            if(auto route=factory_conveyor_walk(p,library,mesh,*box,capsule,*start,*axes,*scale,ground_check,path_id))return route;
        if(path(target)==L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_14"&&read<int>(target,L"m_UniqueId")==5) {
            // The native disembark point is outside the first polygon on the
            // bank. Check the walking capsule from the actual landing.
            constexpr ActivationBox bank{{2470,11580,15},{250,290,105},0};
            constexpr std::array turns{Vec3{2620,11501.4,2.15}};
            if(inside_box(bank,*start)) {
                const auto sweep=capture_capsule_sweep(p);
                const auto arrival=activation_approach(*box,capsule,turns.back(),*scale);
                if(sweep&&arrival)
                    if(auto route=verified_walking_turns(*sweep,bank,*start,turns,*axes,*scale,ground_check,
                        path_id,arrival->arrival_metres))return route;
            }
        }
        const auto sliding_door=has_mesh?sliding_door_approach(target):std::nullopt;
        if(sliding_door) {
            // The sliding door opens when the pawn enters its own trigger.
            // Approach it on the mesh, then check the road through the open door.
            const auto& [join,gate,road,failure]=*sliding_door;
            const auto sweep=capture_capsule_sweep(p);
            const auto local=inside_box(road,*start);
            const auto end=local&&sweep?room_lane(*sweep,road,*start,gate,*scale):std::nullopt;
            const auto entry=end?activation_approach(*box,capsule,*end,*scale):std::nullopt;
            constexpr double staging_arrival=.10;
            if(local&&sweep) {
                const auto floor=entry?std::optional<Vec3>{entry->point}:room_lane(*sweep,road,*start,join,*scale);
                if(floor) {
                    const auto arrival=entry?entry->arrival_metres:staging_arrival;
                    if(std::hypot(floor->x-start->x,floor->y-start->y)<=*scale*arrival)
                        return NativeRoute{.activation_reached=true};
                    PathSnapshot path{{*start,*floor},axes->right,axes->up,*scale,true,false};
                    std::optional<GroundCoverage> proof;
                    if(ground_check) {
                        const auto metres=route_arc_metres(path,{1,1});
                        if(!metres)return fail(failure);
                        proof=GroundCoverage{.path_id=path_id,.end={1,1},.end_point=*floor,.metres=*metres,
                            .reaches_end=true,.follow_surface=true};
                    }
                    return NativeRoute{.snapshot=std::move(path),.ground=proof,
                        .activation_arrival_metres=arrival,.capsule_room=road};
                }
            } else if(!local) {
                auto route=direct_nav::find_path(direct_navigation_api(),p,library,mesh,*start,join);
                if(route.valid&&!route.points.empty()&&std::hypot(route.points.back().x-join.x,
                    route.points.back().y-join.y)<=*scale*.05) {
                    PathSnapshot path{std::move(route.points),axes->right,axes->up,*scale,true,false};
                    std::optional<GroundCoverage> proof;
                    std::string issue;
                    std::size_t rejoin{};
                    if(ground_check)if(const auto policy=capture_ground_policy(p,*scale))
                        proof=ordinary_ground_path(p,library,mesh,path,path_id,policy->budget,issue,rejoin);
                    return NativeRoute{.snapshot=std::move(path),.ground=proof,.ground_reason=std::move(issue),
                        .activation_arrival_metres=staging_arrival,.bypass_rejoin=rejoin};
                }
            }
        }
        if(olderion_south_exit(target)) {
            // The gate opens from a prompt on the walkway. The transition's
            // box extends past the end of the standing surface.
            const ActivationBox entrance_walkway{{-1025,0,150},{1250,330,250},0};
            const Vec3 prompt{-1660,0,52.15};
            if(inside_box(entrance_walkway,*start)&&read<unsigned char>(target,L"m_IsAutoTransition")==0) {
                constexpr double arrival=.04;
                if(std::hypot(start->x-prompt.x,start->y-prompt.y)<=*scale*arrival&&
                    std::abs(start->z-prompt.z)<10)
                    return NativeRoute{.activation_reached=true};
                const auto mover=capture_capsule_sweep(p);
                const auto end=mover?room_lane(*mover,entrance_walkway,*start,prompt,*scale):std::nullopt;
                if(end&&std::abs(end->z-prompt.z)<10) {
                    PathSnapshot snapshot{{*start,*end},axes->right,axes->up,*scale,true,false};
                    std::optional<GroundCoverage> proof;
                    if(ground_check) {
                        const auto distance=route_arc_metres(snapshot,{1,1});
                        if(!distance)return fail("The approach to the south gate could not be measured.");
                        proof=GroundCoverage{.path_id=path_id,.end={1,1},.end_point=*end,.metres=*distance,
                            .reaches_end=true,.follow_surface=true};
                    }
                    return NativeRoute{.snapshot=std::move(snapshot),.ground=proof,.activation_arrival_metres=arrival,
                        .capsule_room=entrance_walkway};
                }
            }
        }
        if(room) {
            const auto approach=closest_activation_point(*box,*start);
            if(!approach)return fail("The doorway's walking approach could not be read.");
            auto route=capsule_route(p,target,library,mesh,*start,*approach,*axes,*scale,box,ground_check,path_id,room,
                false,browse_probes);
            if(!route)return fail("A clear walking approach for this doorway could not be verified.");
            return route;
        }
        if(transition&&(!has_mesh||(!alternate&&passage_map(p)!=PassageMap::Other&&
           boolean(target,L"m_IsSameMapTrasition")))) {
            if(auto route=direct_transition(!has_mesh))return route;
            if(!has_mesh)return fail("A clear walking approach to this exit could not be verified.");
        }
        std::optional<ActivationApproach> approach;
        std::optional<Vec3> road;
        if(amore_south_exit(target))road=Vec3{1260,210,110};
        else if(olderion_world_entrance(target))road=Vec3{48,2394,-40};
        else if(waterfall_south_entrance(target))road=waterfall_south_road;
        else if(cave_world_south_entrance(target))road=Vec3{1701,4231,210};
        else if(cave_world_north_entrance(target))road=Vec3{3234,5153,372};
        else if(dwarven_forge_south_entrance(target))road=Vec3{16067.,-292.,289.};
        // The capsule overlaps the low west edge before the rock face.
        else if(kolobos_world_entrance(target))road=Vec3{4353.,16078.,-66.27};
        // The entrance volume is high above the road. Project its walkable
        // west edge at ground height and require the live capsule to overlap.
        else if(wind_shrine_world_entrance(target))road=Vec3{20729.,1671.59,-22.36};
        // Approaching the high-trail gate at the near edge of its trigger
        // cuts the inside wall. Aim for the open surface farther in.
        else if(thunderclap_high_entrance(target))road=Vec3{17545.,2899.,589.};
        // The exit box overlaps disconnected polygons. Approach from the
        // lower trail's connected floor on its east side.
        else if(thunderclap_lower_exit(target))road=Vec3{-306.513,-16556.625,7.054};
        else if(const auto zoldaad=zoldaad_world_approach(target))road=*zoldaad;
        else if(tunnel_exit)road=Vec3{-10644,14960,-1087};
        else if(zoldaad_dungeon_castle_exit(target))road=Vec3{4000,-47520,74.04};
        else if(path(target)==L"/Game/Map/Town/06Zol/06Zol_21/GD/Town_06Zol_21_01_GD.Town_06Zol_21_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_5"&&read<int>(target,L"m_UniqueId")==5)
            road=Vec3{2810,1970,317.35};
        else if(transition&&path(target)==L"/Game/Map/Dng/10Cry/10Cry_40/GD/Dng_10Cry_40_01_GD.Dng_10Cry_40_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_3"&&read<int>(target,L"m_UniqueId")==1)
            road=Vec3{11880.,-49800.,1691.1};
        else if(transition&&path(target)==L"/Game/Map/Dng/10Cry/10Cry_40/GD/Dng_10Cry_40_01_GD.Dng_10Cry_40_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_17"&&read<int>(target,L"m_UniqueId")==12)
            road=Vec3{3490.,-302850.,3290.};
        else if(tower_spiral_exit(target)==TowerSpiralExit::RestStop)
            road=chapter_eight::rest_stop_approach;
        else if(olderion_south_exit(target)&&path(mesh).ends_with(L".RecastNavMesh-Default"))
            road=Vec3{-1692,0,50};
        else if(wandering_crystal_gate(target)&&path(mesh).ends_with(L".RecastNavMesh-Default"))
            road=Vec3{17376,1632,210};
        else if(path(target)==L"/Game/Map/Dng/05Old/05Old_40/GD/Dng_05Old_40_01_GD.Dng_05Old_40_01_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_11"&&read<int>(target,L"m_UniqueId")==2)
            road=Vec3{2958,-9200,1810};
        if(has_mesh&&road) {
            // Use the connected approach when projecting the box's center
            // would land on a wall, disconnected polygon, or above the road.
            const Vec3 extent{*scale*.04,*scale*.04,*scale*.22};
            const auto floor=project_navigation(p,library,mesh,*road,extent);
            if(floor&&floor->on_mesh)approach=activation_approach(*box,capsule,floor->position,*scale);
        }
        // A street can pass below the far end of a ramp. Project the near
        // edge at the trigger's height before trying its center on that floor.
        for(const auto anchor:{ActivationAnchor::Nearest,ActivationAnchor::CapsuleHeight,
                ActivationAnchor::NearestAtBoxHeight,ActivationAnchor::Centerline,ActivationAnchor::BoxCenter}) {
            if(approach)break;
            approach=approach_from(anchor);
            if(approach) {initial_anchor=anchor;break;}
        }
        if(!approach&&!alternate) {
            // A registered bake can stop short of a live transition volume.
            // Verify continuous floor, capsule clearance and actual overlap.
            if(auto route=direct_transition(true))return route;
            return fail(projection_reason.c_str());
        }
        has_activation_goal=approach.has_value();
        if(approach)destination=approach->point;
        else destination={box->center.x,box->center.y,start->z};
    }
    if(!has_mesh&&!activation_target&&!room) {
        if(actor_world(target)==world)if(const auto interaction=capture_interaction_box(target,p))
            if(auto route=direct_interaction(*interaction))return route;
        return fail("A clear walking approach to this interaction could not be verified.");
    }
    if(room) {
        auto route=capsule_route(p,target,library,mesh,*start,destination,*axes,*scale,box,ground_check,path_id,room,
            false,browse_probes);
        if(!route)return fail("A clear walking approach on this floor could not be verified.");
        return route;
    }
    if(alternate&&!swept_default&&!olderion_south_exit(target)&&!wandering_crystal_gate(target)) {
        auto route=capsule_route(p,target,library,mesh,*start,destination,*axes,*scale,box,ground_check,path_id);
        if(!route)return fail("A clear walking approach for the player could not be verified.");
        route->room_door=room_door_id;
        return route;
    }
    const auto offset_radius=swept_default&&ground_check?
        getter<float>(object(p,L"CapsuleComponent"),L"GetScaledCapsuleRadius"):std::nullopt;
    const direct_nav::CornerOffset corner_offset{offset_radius.value_or(0.f),*scale};
    std::vector<Vec3> best_partial;double best_partial_left=0;
    const auto query=[&](Vec3 goal,ActivationAnchor anchor,bool face_center=false) {
        if(!current_walking_mesh(p,library,mesh))return direct_nav::Path{.reason="The current walking mesh changed before pathfinding."};
        stage="direct native walking path";
        auto result=direct_nav::find_path(direct_navigation_api(),p,library,mesh,*start,goal,corner_offset);
        if(log_query) {
            const bool centerline=anchor==ActivationAnchor::Centerline;
            static std::array<std::string,5> last_queries;
            auto& last_query=last_queries[face_center?4:static_cast<std::size_t>(anchor)];
            const auto diagnostic="target="+utf8(path(target))+" activation="+std::to_string(activation_target)+
                " centerline="+std::to_string(centerline)+" capsule_height="+std::to_string(anchor==ActivationAnchor::CapsuleHeight)+
                (swept_default?" mesh=Default face_center="+std::to_string(face_center):std::string{})+
                " status="+std::to_string(result.status)+
                " flags="+(result.native_flags?std::to_string(*result.native_flags):"unavailable")+
                " points="+std::to_string(result.points.size())+
                (swept_default&&ground_check?" offset_points="+std::to_string(result.offset_points.size()):std::string{})+
                " valid="+std::to_string(result.valid)+
                " partial="+std::to_string(result.partial)+" reason="+result.reason;
            if(diagnostic!=last_query) {
                last_query=diagnostic;
                log("NAV direct "+diagnostic+" start="+coordinates(*start)+" goal="+coordinates(goal));
            }
        }
        if(!current_walking_mesh(p,library,mesh))return direct_nav::Path{.reason="The current walking mesh changed during pathfinding."};
        if(result.partial&&result.partial_points.size()>=2) {
            const auto end=result.partial_points.back();
            const double left=std::hypot(end.x-goal.x,end.y-goal.y,end.z-goal.z);
            if(best_partial.empty()||left<best_partial_left){best_partial=result.partial_points;best_partial_left=left;}
        }
        return result;
    };
    std::optional<double> arrival_metres;
    const bool chest=is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox");
    const bool mailbox=is(target,L"/Script/mucha.CPP_MapGimmick_Object_DLC");
    const bool interact_door=mitra_passage_door(target)!=nullptr;
    const auto interaction=!activation_target?capture_interaction_box(target,p):std::nullopt;
    const auto sweep=interaction?capture_capsule_sweep(p):std::nullopt;
    const auto boarding=interaction?capture_raft_boarding_point(target,p):std::nullopt;
    if(person&&(!interaction||!sweep||actor_world(target)!=world))
        return fail("This person's talk area could not be verified.");
    auto preferred_approach=olderion_harbor_check(target)?std::optional{Vec3{-1984.62,4960.98,-65.}}:std::nullopt;
    const auto mountain_approach=thunderclap_collectible_approach(target);
    if(mountain_approach)preferred_approach=mountain_approach;
    const bool victoria_resident=person&&read<int>(target,L"m_UniqueId")==0&&
        path(target)==L"/Game/Map/Dng/07Mys/07Mys_49/EV/Dng_07Mys_49_01_EV.Dng_07Mys_49_01_EV:"
            L"PersistentLevel.BP_MapUnit_NPC_C_1";
    // The connected aisle turns outside the talk box. Try the standing
    // point where the native prompt is available, with live capsule overlap.
    if(victoria_resident)preferred_approach=Vec3{5943.,-1204.,2.15};
    const bool lab_portal=is(target,L"/Script/mucha.CPP_MapGimmick_Warp")&&
        path(target).starts_with(L"/Game/Map/Dng/08Gro/08Gro_40/GD/");
    if(lab_portal&&read<int>(target,L"m_UniqueId")==18)preferred_approach=Vec3{-31.475,-9852.154,103.215};
    const bool elder_door=gaberada_elder_door_open(target)==false;
    constexpr Vec3 elder_prompt{5418.731,-3769.290,482.150};
    const bool chest_landing=chest&&shrine_or_cave_chest(p,target);
    // The chase boxes move at body height, including over the sloped bridges.
    // Project the player's feet, then require the final swept step to overlap
    // this prompt. A box centre above the bake can miss the whole street.
    const bool chase=interaction&&sweep&&is(target,L"/Script/mucha.CPP_MapGimmick_InteractEventTrigger")&&
        capture_mog_tag(p,target,*start).has_value();
    const auto feet_z=chase?interaction->center.z-sweep->half_height:destination.z;
    if(chase)preferred_approach=Vec3{interaction->center.x,interaction->center.y,feet_z};
    auto approach=!boarding&&interaction&&sweep&&actor_world(target)==world?
        interaction_route_on_mesh(*sweep,library,mesh,*start,*interaction,feet_z,*scale,
            chest||mailbox||interact_door||checked_prop||shard,elder_door?std::optional{elder_prompt}:preferred_approach,
            chase||lab_portal||mountain_approach.has_value()||chest_landing||victoria_resident||shard):std::nullopt;
    // A moogle can fly above the street or beyond the edge of a bridge.
    // Follow it to the nearest supported path, never to a guessed landing
    // or a predicted position. Only the live interaction list authorizes a tag.
    bool chase_approach=false;
    if(chase&&!approach&&has_mesh&&current_walking_mesh(p,library,mesh)) {
        const auto& aim=*preferred_approach;
        const auto metre=*scale;
        const auto ground=sweep->ground_probe();
        const auto id=read<int>(target,L"m_UniqueId").value_or(-1);
        // Try either side of the join between the street and ramp where the
        // bake rises earlier than the physical floor.
        struct Sample { Vec3 point; double extent,limit; };
        std::array<Sample,5> samples{};
        std::size_t count{};
        for(const auto offset:{0.,-160.,160.})
            if(auto bridge=quest_approach::mog_bridge(id,interaction->center,offset))
                samples[count++]={*bridge,.75,7.5};
        samples[count++]={aim,2.,5.};
        samples[count++]={aim,5.,5.};
        for(const auto& sample:std::span(samples).first(count)) {
            const auto reach=sample.extent*metre;
            const auto surface=project_navigation(p,library,mesh,sample.point,{reach,reach,reach});
            if(!surface||!surface->on_mesh)continue;
            auto lane=query(surface->position,ActivationAnchor::Nearest);
            if(!lane.valid||lane.points.size()<2)continue;
            const auto end=lane.points.back(),prior=lane.points[lane.points.size()-2];
            const auto run=std::hypot(prior.x-end.x,prior.y-end.y);
            if(run<.01*metre)continue;
            for(const auto inset:{0.,.45,1.}) {
                const double fraction=inset*metre/run;
                if(fraction>=1.)break;
                const Vec3 spot{end.x+fraction*(prior.x-end.x),end.y+fraction*(prior.y-end.y),
                    end.z+fraction*(prior.z-end.z)};
                const auto floor=ground.project(spot);
                if(!floor||std::abs(floor->z-spot.z)>sweep->step_height||
                   std::hypot(aim.x-floor->x,aim.y-floor->y)>sample.limit*metre||
                   std::abs(aim.z-floor->z)>5.*metre)continue;
                lane.points.back()=*floor;
                lane.offset_points.clear();
                approach=InteractionRoute{std::move(lane),.35};
                chase_approach=true;
                if(log_query)log("NAV Mog Tag nearby path from="+coordinates(*start)+" toward="+
                    coordinates(interaction->center)+" end="+coordinates(*floor));
                break;
            }
            if(approach)break;
        }
    }
    if(approach&&quest_marker&&sweep&&start->z>5200.&&start->z<5500.&&
       (start->x<19170.||start->y>440.)&&
       path(target)==L"/Game/Map/Town/07Mys/07Mys_01/EV/Town_07Mys_01_01_EV.Town_07Mys_01_01_EV:"
           L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_1"&&read<int>(target,L"m_UniqueId")==12) {
        // The line from the upper portal grazes the blocked side of the
        // terrace. Cross the open paving before turning towards the prompt.
        constexpr Vec3 crossing{19250.,340.,5312.15};
        auto entry=query(crossing,ActivationAnchor::Nearest);
        if(entry.valid&&!entry.points.empty()&&
           std::hypot(entry.points.back().x-crossing.x,entry.points.back().y-crossing.y)<*scale*.05&&
           std::abs(entry.points.back().z-crossing.z)<sweep->step_height) {
            const auto prompt=approach->path.points.back();
            if(auto route=join_verified_walking_prefix(p,library,mesh,std::move(entry.points),prompt,*scale)) {
                route->points.back()=prompt;
                approach->path=std::move(*route);
            }
        }
    }
    if(!approach&&chest&&sweep&&interaction&&oblivion_first_chamber_safe(target))
        if(auto route=oblivion_safe_walk(*sweep,*interaction,*start,*axes,*scale,ground_check,path_id,log_query))return route;
    if(!approach&&elder_door&&interaction&&sweep&&has_mesh) {
        // The door's standing prompt is ahead of the authored outside spawn.
        // Join its native route to a swept approach across the stone landing.
        constexpr Vec3 landing{5300.,-3780.,490.};
        constexpr ActivationBox doorstep{{5350.,-3776.,490.},{265.,200.,130.},0.};
        auto prefix=query(landing,ActivationAnchor::Nearest);
        if(prefix.valid&&!prefix.points.empty()) {
            const auto join=prefix.points.back();
            const auto floor=sweep->ground_probe().project(join);
            if(floor&&std::hypot(floor->x-landing.x,floor->y-landing.y)<=*scale*.05) {
                const auto end=room_lane(*sweep,doorstep,*floor,elder_prompt,*scale);
                const auto overlap=end?activation_approach(*interaction,{sweep->radius,sweep->half_height},
                    *end,*scale):std::nullopt;
                if(overlap) {
                    prefix.points.back()=*floor;
                    prefix.points.push_back(overlap->point);
                    approach=InteractionRoute{std::move(prefix),overlap->arrival_metres};
                }
            }
        }
    }
    if(approach&&elder_door&&sweep&&start->x<2320.) {
        // The baked line grazes the outside of the lower ramp. Check the
        // inside line before rejoining the complete route on the landing.
        constexpr std::array turns{Vec3{1120.,-713.,15.},Vec3{1380.,-821.,100.},Vec3{1727.022,-1104.918,156.301},
            Vec3{2307.607,-1512.492,156.301},Vec3{2324.210,-1534.638,156.301}};
        auto entry=verified_walking_turns(*sweep,gaberada_elder_ramp,*start,turns,*axes,*scale,false,path_id,.12,850,
            log_query?"Gaberada ramp":"");
        if(!entry&&start->x<2240.)
            entry=verified_walking_turns(*sweep,gaberada_elder_ramp,*start,std::span{turns}.first<4>(),*axes,*scale,false,path_id,.12,850);
        if(entry&&entry->snapshot.valid) {
            auto points=entry->snapshot.points;
            auto onward=direct_nav::find_path(direct_navigation_api(),p,library,mesh,points.back(),approach->path.points.back());
            if(onward.valid&&std::hypot(onward.points.front().x-points.back().x,onward.points.front().y-points.back().y)<*scale*.05) {
                onward.points.back()=approach->path.points.back();
                points.insert(points.end(),onward.points.begin()+1,onward.points.end());
                approach->path.points=std::move(points);
            }
        }
    }
    if(!boarding&&!approach&&checked_prop&&interaction&&sweep&&actor_world(target)==world) {
        approach=wind_lift_landing_route(*sweep,library,mesh,*start,*interaction,destination.z,*scale,log_query);
        if(approach&&log_query)log("NAV collision-proven lift landing and onward route target="+utf8(path(target)));
    }
    if(!approach&&interaction&&sweep&&has_mesh&&siren_tower_world(world))
        approach=siren_lift_landing_route(*sweep,library,mesh,*start,*interaction,destination.z,*scale);
    if(!approach&&checked_prop&&interaction&&sweep&&has_mesh&&actor_world(target)==world&&
       read<int>(target,L"m_UniqueId")==133&&
       path(target)==L"/Game/Map/Dng/10Cry/10Cry_40/GD/Dng_10Cry_40_01_GD.Dng_10Cry_40_01_GD:"
           L"PersistentLevel.BP_MapGimmick_InteractEventTrigger_C_1") {
        // From Upper Reach the native path turns onto the approach to the
        // white portal. Join at the measured slope before checking the prompt.
        constexpr Vec3 landing{13182.94,-55294.47,2019.06};
        constexpr Vec3 entry{15678.,-55300.,2482.15},prompt{15778.,-55300.,2482.15};
        constexpr ActivationBox platform{{15730.,-55300.,2482.15},{150.,140.,80.},0.};
        auto prefix=query(landing,ActivationAnchor::Nearest);
        if(prefix.valid&&!prefix.points.empty()) {
            const auto join=prefix.points.back();
            const auto floor=sweep->ground_probe().project(entry);
            const auto end=floor?room_lane(*sweep,platform,*floor,prompt,*scale):std::nullopt;
            const auto overlap=end?activation_approach(*interaction,{sweep->radius,sweep->half_height},*end,*scale):std::nullopt;
            if(floor&&overlap&&std::hypot(join.x-landing.x,join.y-landing.y)<=*scale*.05&&
               std::abs(join.z-landing.z)<=sweep->step_height) {
                auto onward=join_verified_walking_prefix(p,library,mesh,std::move(prefix.points),*floor,*scale);
                if(onward&&std::hypot(onward->points.back().x-floor->x,onward->points.back().y-floor->y)<=*scale*.05&&
                   std::abs(onward->points.back().z-floor->z)<=sweep->step_height) {
                    onward->points.back()=*floor;
                    onward->points.push_back(overlap->point);
                    approach=InteractionRoute{std::move(*onward),overlap->arrival_metres};
                }
            }
        }
    }
    if(!boarding&&!approach&&local_interaction&&interaction&&sweep&&actor_world(target)==world)
        if(auto route=direct_interaction(*interaction))return route;
    if(!approach&&person&&interaction&&sweep&&
       path(target)==L"/Game/Map/Town/05Old/05Old_01/EV/Town_05Old_01_01_EV.Town_05Old_01_01_EV:"
           L"PersistentLevel.BP_MapUnit_NPC_C_4") {
        // The soldier's prompt is reachable from the flat walkway. Join a
        // complete native route to that walkway to the short swept approach.
        constexpr Vec3 walkway{4900.,-260.,122.15};
        constexpr Vec3 prompt{4983.,-260.,122.15};
        const ActivationBox bounds{walkway,{300.,250.,120.},0.};
        auto prefix=query(walkway,ActivationAnchor::Nearest);
        if(prefix.valid&&!prefix.points.empty()) {
            const auto join=prefix.points.back();
            const auto floor=sweep->ground_probe().project(join);
            if(floor&&std::hypot(floor->x-walkway.x,floor->y-walkway.y)<=*scale*.05&&
               std::abs(floor->z-walkway.z)<=sweep->step_height) {
                const auto end=room_lane(*sweep,bounds,*floor,prompt,*scale);
                const auto overlap=end?activation_approach(*interaction,{sweep->radius,sweep->half_height},
                    *end,*scale):std::nullopt;
                if(overlap) {
                    prefix.points.back()=*floor;
                    prefix.points.push_back(overlap->point);
                    approach=InteractionRoute{std::move(prefix),overlap->arrival_metres};
                }
            }
        }
    }
    direct_nav::Path native;
    std::size_t surveyed_turn_prefix{};
    if(boarding) {
        if(!boarding->level_with_bank)return fail("Wait for the water to rise to the bank before boarding.");
        const auto& landing=boarding->position;
        native=query(landing,ActivationAnchor::Nearest);
        if(native.valid&&(native.points.empty()||
            std::hypot(native.points.back().x-landing.x,native.points.back().y-landing.y)>*scale*.10))
            return fail("The walking path does not reach the boat's boarding point.");
        arrival_metres=.12;
    } else if(approach) {
        arrival_metres=approach->arrival_metres;
        native=std::move(approach->path);
        if(!native.points.empty()) {
            if(auto turn=surveyed_walking_turn(p,target,library,mesh,*start,native.points.back(),*scale,surveyed_turn_prefix,&arrival_metres))
                native=std::move(*turn);
        }
    } else if(interact_door) {
        const auto edge=interaction?closest_activation_point(*interaction,*start):std::nullopt;
        if(edge&&std::hypot(edge->x-start->x,edge->y-start->y,edge->z-start->z)<=*scale*3.) {
            const ActivationBox threshold{*start,{*scale*3.,*scale*3.,*scale},0.};
            auto route=capsule_route(p,target,library,mesh,*start,destination,*axes,*scale,box,
                ground_check,path_id,threshold,true);
            if(route)return route;
        }
        return fail("A clear approach to the door's interaction could not be verified.");
    } else if(mailbox) {
        return fail("A clear approach to the mailbox could not be verified.");
    } else if(checked_prop) {
        return fail("A clear approach to the interaction point could not be verified.");
    } else if(person) {
        const auto leg=capture_castle_leg(p);
        if(leg&&leg->hall_side&&leg->actor!=target&&current_walking_mesh(p,library,mesh)&&
           interaction_route_on_mesh(*sweep,library,mesh,*leg->hall_side,*interaction,destination.z,*scale))
            return route_on_mesh(p,leg->actor,leg->position,ground_check,reason,path_id,nullptr,log_query);
        return fail("A clear walking approach to this person's talk area could not be verified.");
    } else if(!box||has_activation_goal) {
        auto turn=swept_default?cave_world_switchback(p,target,library,mesh,*start,destination,*scale):std::nullopt;
        if(swept_default&&!turn)turn=factory_desert_bend(p,target,library,mesh,*start,destination,*scale);
        if(!turn)turn=surveyed_walking_turn(p,target,library,mesh,*start,destination,*scale,surveyed_turn_prefix);
        native=turn?std::move(*turn):query(destination,initial_anchor);
    }
    else native.reason=projection_reason;
    if(box&&has_activation_goal&&!native.valid) {
        // A trigger can sit on a lower floor, and a box can overlap disconnected polygons.
        // Try both heights and keep only a complete native path into the volume.
        for(const auto anchor:{ActivationAnchor::NearestAtBoxHeight,ActivationAnchor::Centerline,ActivationAnchor::BoxCenter}) {
            if(anchor==initial_anchor)continue;
            const auto alternative=approach_from(anchor);
            if(!alternative||std::hypot(alternative->point.x-destination.x,alternative->point.y-destination.y,
                                        alternative->point.z-destination.z)<=.001)continue;
            native=query(alternative->point,anchor);
            if(native.valid)break;
        }
    }
    if(box&&has_activation_goal&&!native.valid&&has_mesh&&siren_tower_world(world)) {
        const auto mover=capture_capsule_sweep(p);
        const auto floor=mover?siren_lift_departure_floor(*mover,library,mesh,*start,*scale):std::nullopt;
        if(floor)if(auto route=join_verified_walking_prefix(p,library,mesh,{*start,*floor},destination,*scale)) {
            native=std::move(*route);
            surveyed_turn_prefix=1;
        }
    }
    const auto world_sweep=swept_default&&box?capture_capsule_sweep(p):std::nullopt;
    if(box&&swept_default&&!world_sweep)return fail("The player's walking collision could not be verified for this approach.");
    if(sandworm_area&&world_sweep) {
        // The last diagonal from the southeast crosses a low wall. Follow the
        // corner into the hunt only while both legs have live walking support.
        constexpr std::array turns{Vec3{-14465.,16336.,637.96},Vec3{-14465.,16312.,637.39},
            Vec3{-14622.,16337.,637.52},Vec3{-14622.,16501.6,638.22}};
        if(const auto entry=activation_approach(*box,capsule,turns.back(),*scale))
            if(auto route=verified_walking_turns(*world_sweep,sandworm_hunt_corner,*start,turns,*axes,*scale,ground_check,
                    path_id,entry->arrival_metres,160);route&&route->snapshot.valid)
                if(const auto finish=activation_approach(*box,capsule,route->snapshot.points.back(),*scale)) {
                    route->activation_arrival_metres=finish->arrival_metres;
                    return route;
                }
    }
    const auto box_endpoint=[&](const direct_nav::Path& candidate)->std::optional<ActivationApproach> {
        if(!candidate.valid||candidate.points.empty()||!box)return {};
        const auto end=candidate.points.back();
        if(!swept_default)return activation_approach(*box,capsule,end,*scale);
        if(!world_sweep||!activation_approach(*box,capsule,end,*scale))return {};
        std::optional<CapsuleSweep::Contact> contact;
        const auto floor=world_sweep->ground_probe(&contact).project(end);
        if(!floor||std::abs(floor->z-end.z)>world_sweep->step_height||
           std::hypot(floor->x-end.x,floor->y-end.y)>*scale*.01)return {};
        return activation_approach(*box,capsule,*floor,*scale);
    };
    auto endpoint=box_endpoint(native);
    if(box&&!endpoint)if(auto route=direct_transition(true))return route;
    if(box&&(swept_default||transition)&&!endpoint) {
        // The nearest box corner can project beyond capsule overlap even
        // when another face sits on the connected walking surface.
        for(const auto sample:box_face_approaches(*box,start->z)) {
            const auto surface=project_navigation(p,library,mesh,sample);
            if(!surface||!surface->on_mesh||!activation_approach(*box,capsule,surface->position,*scale))continue;
            auto trial=query(surface->position,ActivationAnchor::Nearest,true);
            if(auto overlap=box_endpoint(trial)) {
                native=std::move(trial);endpoint=overlap;
                break;
            }
            if(!native.valid)native.reason=trial.valid?"No supported capsule overlap at this exit could be verified.":std::move(trial.reason);
        }
    }
    if(transition&&!native.valid&&!best_partial.empty()&&partial_leg_exit(target)) {
        // oni24 (TheBlindOni): Dragon's Maw isn't taught, and the game's path to the far exit
        // stops short (a boss, a gate, a jump). Walk as far as the game's own path goes.
        const auto end=best_partial.back();
        const double walk=std::hypot(end.x-start->x,end.y-start->y,end.z-start->z);
        static std::string last_leg;
        const auto note="target="+utf8(path(target))+" from="+coordinates(*start)+" end="+coordinates(end)+
            " walk_m="+std::to_string(walk / *scale)+" left_m="+std::to_string(best_partial_left / *scale);
        if(walk>*scale*3.) {
            if(current_walking_mesh(p,library,mesh)) {
                auto leg=direct_nav::find_path(direct_navigation_api(),p,library,mesh,*start,end);
                if(leg.valid&&current_walking_mesh(p,library,mesh)) {
                    if(log_query&&note!=last_leg){last_leg=note;log("NAV partial leg "+note);}
                    native=std::move(leg);box.reset();has_activation_goal=false;endpoint.reset();
                }
            }
        } else {
            if(log_query&&note!=last_leg){last_leg=note;log("NAV partial leg ends here "+note);}
            return fail("The game's walking path ends here, short of this exit. A boss, a closed gate or a jump may be in the way.");
        }
    }
    if(native.partial&&quest_marker&&world_map(world)&&actor_world(target)==world&&
       path(target)==L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapGimmick_FieldItem_C_0"&&
       std::hypot(destination.x-15475.,destination.y-9422.)<125.)
        return fail("Fly to the island. Fast travel to the airship, then select Side Quests in flight.");
    if(!activation_target&&native.partial) {
        // Rain's room and the hall have separate walking surfaces. Verify the
        // requested target is reachable from the hall side before offering the
        // door as a separate first leg. Only the player's side is walked.
        const auto leg=capture_castle_leg(p);
        if(leg&&leg->hall_side&&leg->actor!=target&&current_walking_mesh(p,library,mesh)) {
            const auto onward=direct_nav::find_path(direct_navigation_api(),p,library,mesh,*leg->hall_side,destination);
            if(onward.valid&&current_walking_mesh(p,library,mesh))
                return route_on_mesh(p,leg->actor,leg->position,ground_check,reason,path_id,alternate,log_query);
        }
    }
    if(!native.valid&&!best_partial.empty()) {
        // oni27 (TheBlindOni): "there are plenty of areas where the navi cuts off if you try to
        // explore". Anywhere the game's path stops short, walk as far as it goes (oni24 did this
        // only in Dragon's Maw) and say so where it ends. Buu's own special legs above go first.
        const auto end=best_partial.back();
        const double walk=std::hypot(end.x-start->x,end.y-start->y,end.z-start->z);
        static std::string last_partial;
        const auto note="target="+utf8(path(target))+" from="+coordinates(*start)+" end="+coordinates(end)+
            " walk_m="+std::to_string(walk / *scale)+" left_m="+std::to_string(best_partial_left / *scale);
        if(walk<=*scale*3.) {
            if(log_query&&note!=last_partial){last_partial=note;log("NAV partial leg ends here "+note);}
            return fail("The game's walking path ends here, short of the target. A jump, a closed way or a ledge may be in the way.");
        }
        if(current_walking_mesh(p,library,mesh)) {
            auto leg=direct_nav::find_path(direct_navigation_api(),p,library,mesh,*start,end);
            if(leg.valid&&current_walking_mesh(p,library,mesh)) {
                if(log_query&&note!=last_partial){last_partial=note;log("NAV partial leg "+note);}
                native=std::move(leg);box.reset();has_activation_goal=false;endpoint.reset();
            }
        }
    }
    if(!native.valid){if(reason)*reason=native.reason;return {};}
    if(box) {
        if(!endpoint)return fail("The native route does not reach the target's activation area.");
        arrival_metres=endpoint->arrival_metres;
    }
    bool centered_spiral=false;
    const auto spiral_exit=box?tower_spiral_exit(target):TowerSpiralExit::None;
    if(spiral_exit!=TowerSpiralExit::None) {
        auto centerline=chapter_eight::spiral_route(*start,spiral_exit==TowerSpiralExit::RestStop);
        const auto overlap=centerline?activation_approach(*box,capsule,centerline->back(),*scale):std::nullopt;
        if(overlap) {
            native.points=std::move(*centerline);
            native.offset_points.clear();
            arrival_metres=overlap->arrival_metres;
            centered_spiral=true;
        }
    }
    if(swept_default&&transition&&endpoint) {
        const bool ruins=kolobos_world_entrance(target);
        auto departure=ruins?felicitas_ruins_departure(p,library,mesh,*start,native.points.back(),*scale):
            sanctum_capital_departure(p,target,library,mesh,*start,native.points.back(),*scale,log_query);
        if(departure) {
            if(const auto verified_end=box_endpoint(*departure)) {
                native=std::move(*departure);
                arrival_metres=verified_end->arrival_metres;
                if(log_query)log(std::string(ruins?"NAV Felicitas departure verified from=":
                    "NAV Sanctum departure verified from=")+coordinates(*start));
            }
        }
    }
    auto capital_departure=grandshelt_courtyard_departure(p,library,mesh,*start,native.points.back(),*scale,log_query);
    if(!capital_departure&&transition)
        capital_departure=grandshelt_castle_steps(p,target,library,mesh,*start,native.points.back(),*scale);
    bool capital_detour=false;
    if(capital_departure) {
        auto& departure=*capital_departure;
        const auto verified_end=box?box_endpoint(departure):std::nullopt;
        if(!box||verified_end) {
            native=std::move(departure);
            if(verified_end)arrival_metres=verified_end->arrival_metres;
            capital_detour=true;
        }
    }
    std::size_t bypass_rejoin{};
    if(auto departure=burning_castle_east_return(p,library,mesh,*start,native.points.back(),*scale,log_query)) {
        const auto verified_end=box?box_endpoint(*departure):std::nullopt;
        if(!box||verified_end) {
            native=std::move(*departure);
            if(verified_end)arrival_metres=verified_end->arrival_metres;
        }
    }
    if(swept_default&&(ground_check||log_query)&&is(target,L"/Script/mucha.CPP_MapGimmick_FieldItem")) {
        if(auto crossing=mitra_bridge_departure(p,library,mesh,*start,native.points.back(),*scale,log_query)) {
            const auto verified_end=box?box_endpoint(*crossing):std::nullopt;
            if(!box||verified_end) {
                native=std::move(*crossing);
                if(verified_end)arrival_metres=verified_end->arrival_metres;
            }
        }
    }
    if(swept_default&&(earth_shrine_exterior(world)||wind_shrine_world(world)||
       (world_map(world)&&is(target,L"/Script/mucha.CPP_MapGimmick_FieldItem")&&(ground_check||log_query)))) {
        if(auto departure=route_around_start_contact(p,library,mesh,*start,native,*scale,bypass_rejoin)) {
            native=std::move(*departure);
            if(log_query)log("NAV collision-proven departure from live feet target="+utf8(path(target))+
                " from="+coordinates(*start)+" rejoin="+coordinates(native.points[bypass_rejoin]));
        }
    }
    PathSnapshot snapshot{std::move(native.points),axes->right,axes->up,*scale,true,false};
    if(!describe_route(snapshot))return fail("The native path points could not be converted to walking instructions.");
    std::optional<GroundCoverage> ground;std::string ground_reason;
    if(ground_check) {
        const auto policy=capture_ground_policy(p,*scale);
        if(policy) {
            const auto swept_prefix=surveyed_turn_prefix?surveyed_turn_prefix:(approach?approach->lift_prefix:0);
            const bool harbor_stair=grandport_world(world)&&grandport_stair_step(*start,*start);
            const bool kolobos_ramp=kolobos_ruins_world(world)&&kolobos_narrow_ramp_floor(*start);
            const auto proof=elder_door?GroundProof::CapsuleSweep:swept_prefix?GroundProof::CapsulePrefix:
                (swept_default||capital_detour||centered_spiral||tunnel_exit||castle_stairs||burning_castle_world(world)||
                 siren_tower_passage(target)||tower_lift||harbor_stair||kolobos_ramp)?
                    GroundProof::CapsuleSweep:GroundProof::MeshFirst;
            ground=ordinary_ground_path(p,library,mesh,snapshot,path_id,policy->budget,ground_reason,bypass_rejoin,
                proof,swept_prefix);
            const bool try_offset=swept_default&&!native.offset_points.empty()&&
                (!ground||ground->limit==GroundLimit::Obstruction||ground->limit==GroundLimit::Projection||
                 ground->limit==GroundLimit::Surface);
            if(try_offset) {
                PathSnapshot adjusted{std::move(native.offset_points),axes->right,axes->up,*scale,true,false};
                std::size_t adjusted_rejoin{};
                std::string adjusted_reason;
                const auto alternative=describe_route(adjusted)?
                    ordinary_ground_path(p,library,mesh,adjusted,path_id,policy->budget,adjusted_reason,
                        adjusted_rejoin,GroundProof::CapsuleSweep):std::nullopt;
                const auto original_clear=ground?horizontal_arc_metres(snapshot,ground->end).value_or(0.):0.;
                const auto adjusted_clear=alternative?horizontal_arc_metres(adjusted,alternative->end).value_or(0.):0.;
                if(alternative&&(!ground||alternative->reaches_end||adjusted_clear>original_clear+.05)) {
                    log("NAV world native corner offset verified_metres="+std::to_string(adjusted_clear)+
                        " previous_metres="+std::to_string(original_clear));
                    snapshot=std::move(adjusted);ground=alternative;
                    ground_reason=std::move(adjusted_reason);bypass_rejoin=adjusted_rejoin;
                }
            }
        }
        else ground_reason="The character's walking and braking state could not be read.";
        if(swept_default&&!ground&&ground_reason.empty())ground_reason="The walking capsule could not verify clear ground ahead.";
    }
    return NativeRoute{std::move(snapshot),ground,std::move(ground_reason),arrival_metres,false,room_door_id,
        {},ground&&ground->swept_ground?path(mesh):std::wstring{},bypass_rejoin,{},false,chase_approach};
}
// oni35 (TheBlindOni): "please make the whole town navigatable". A walking map of each place, made by
// the mod itself: from where you stand it steps outward about every 75 cm, testing each step with your own
// capsule (room_lane, so stairs count), a few milliseconds a frame. Saved next to the mod (WalkMap_<map>.tsv)
// so a place is only mapped once. When the game's own path fails, routes go across this map and are then
// proven with Buu's verified_* helpers, like his hand-made Sian and Gaberada lanes.
namespace walkmap {
constexpr double cell=75.,max_rise=60.,same_floor=45.;
constexpr std::size_t max_nodes=30000;
constexpr ActivationBox everywhere{{0.,0.,0.},{90000.,90000.,20000.},0.};
struct Node { Vec3 p; std::vector<int> links; int next_dir{}; };
struct Map {
    int map_id{-1};
    std::vector<Node> nodes;
    std::map<std::pair<int,int>,std::vector<int>> grid;
    std::deque<int> open;
    bool dirty{};
    ULONGLONG saved{};
    bool logged_done{};
};
Map& state() {static Map value;return value;}
std::filesystem::path& folder() {static std::filesystem::path value;return value;}
std::pair<int,int> key(Vec3 p) {return {static_cast<int>(std::floor(p.x/cell+.5)),static_cast<int>(std::floor(p.y/cell+.5))};}
int find(const Map& m,Vec3 p,double dz=same_floor) {
    const auto it=m.grid.find(key(p));
    if(it==m.grid.end())return -1;
    for(const int i:it->second)if(std::abs(m.nodes[i].p.z-p.z)<=dz)return i;
    return -1;
}
int add(Map& m,Vec3 p,bool expand=true) {
    const int i=static_cast<int>(m.nodes.size());
    m.nodes.push_back({p,{},expand?0:8});
    m.grid[key(p)].push_back(i);
    if(expand)m.open.push_back(i);
    m.dirty=true;
    return i;
}
void link(Map& m,int a,int b) {
    if(a==b)return;
    auto& la=m.nodes[a].links;
    if(std::find(la.begin(),la.end(),b)!=la.end())return;
    la.push_back(b);m.nodes[b].links.push_back(a);m.dirty=true;
}
std::filesystem::path file(int map_id) {return folder()/(L"WalkMap_"+std::to_wstring(map_id)+L".tsv");}
void save(Map& m) {
    if(m.map_id<0||folder().empty()||!m.dirty)return;
    std::ofstream out(file(m.map_id),std::ios::trunc);
    for(const auto& n:m.nodes) {
        out<<n.p.x<<' '<<n.p.y<<' '<<n.p.z<<' '<<(n.next_dir>=8?1:0)<<' ';
        for(std::size_t i=0;i<n.links.size();++i)out<<(i?",":"")<<n.links[i];
        out<<'\n';
    }
    m.dirty=false;m.saved=GetTickCount64();
}
void load(Map& m,int map_id) {
    m=Map{};m.map_id=map_id;m.saved=GetTickCount64();
    std::ifstream in(file(map_id));
    std::vector<std::vector<int>> links;
    for(std::string line;std::getline(in,line);) {
        std::istringstream row(line);
        Vec3 p;int done=0;std::string list;
        if(!(row>>p.x>>p.y>>p.z>>done))continue;
        row>>list;
        add(m,p,!done);
        std::vector<int> l;std::istringstream items(list);
        for(std::string item;std::getline(items,item,',');)if(!item.empty())l.push_back(std::atoi(item.c_str()));
        links.push_back(std::move(l));
    }
    for(std::size_t i=0;i<links.size();++i)for(const int j:links[i])
        if(j>=0&&static_cast<std::size_t>(j)<m.nodes.size())link(m,static_cast<int>(i),j);
    m.dirty=false;
    log("WALKMAP loaded map="+std::to_string(map_id)+" nodes="+std::to_string(m.nodes.size())+" open="+std::to_string(m.open.size()));
}
// Called each frame on foot outside the world map: a few milliseconds of mapping.
void grow(UObject* pawn) {
    const auto location=capture_field_location(pawn);
    if(!location||location->map<=0)return;
    auto& m=state();
    if(m.map_id!=location->map){save(m);load(m,location->map);}
    const auto feet=controlled_agent_position(pawn);
    if(!feet||!finite(*feet))return;
    // Seed wherever you stand that isn't mapped yet (a new area, or past a passage).
    if(find(m,*feet,same_floor)<0&&m.nodes.size()<max_nodes) {
        bool mapped=false;
        for(int dx=-1;dx<=1&&!mapped;++dx)for(int dy=-1;dy<=1&&!mapped;++dy)
            mapped=find(m,{feet->x+dx*cell,feet->y+dy*cell,feet->z},same_floor)>=0;
        if(!mapped){add(m,*feet);m.logged_done=false;log("WALKMAP seed "+coordinates(*feet));}
    }
    if(m.open.empty()) {
        if(!m.logged_done&&!m.nodes.empty()){m.logged_done=true;log("WALKMAP complete map="+std::to_string(m.map_id)+" nodes="+std::to_string(m.nodes.size()));}
        if(m.dirty)save(m);
        return;
    }
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return;
    const auto spatial=story_spatial_context(pawn);
    const double scale=spatial&&spatial->world_to_metres>0?spatial->world_to_metres:100.;
    constexpr std::array<std::pair<int,int>,8> dirs{{{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}}};
    const auto started=std::chrono::steady_clock::now();
    while(!m.open.empty()&&std::chrono::steady_clock::now()-started<std::chrono::microseconds(4000)) {
        const int n=m.open.front();
        auto& node=m.nodes[n];
        if(node.next_dir>=8){m.open.pop_front();continue;}
        const auto [dx,dy]=dirs[node.next_dir++];
        const auto [kx,ky]=key(node.p);
        const Vec3 to{(kx+dx)*cell,(ky+dy)*cell,node.p.z};
        const int known=find(m,to,same_floor);
        if(known>=0&&std::find(node.links.begin(),node.links.end(),known)!=node.links.end())continue;
        std::size_t probes=40;
        const auto floor=room_lane(*sweep,everywhere,node.p,to,scale,&probes);
        if(!floor||std::abs(floor->z-node.p.z)>max_rise)continue;
        int j=find(m,*floor,same_floor);
        if(j<0) {
            if(m.nodes.size()>=max_nodes)continue;
            j=add(m,*floor);
        }
        link(m,n,j);
    }
    if(m.dirty&&GetTickCount64()-m.saved>15000)save(m);
}
// A route across the walking map to the target, proven with the live capsule.
std::optional<NativeRoute> route(UObject* pawn,UObject* target,Vec3 destination,bool ground_check,std::uint64_t path_id,
        std::string* reason) {
    auto& m=state();
    const auto location=capture_field_location(pawn);
    if(m.nodes.empty()||!location||location->map!=m.map_id)return {};
    const auto start=controlled_agent_position(pawn);
    const auto axes=walking_input_axes(pawn);
    const auto sweep=capture_capsule_sweep(pawn);
    if(!start||!axes||!sweep)return {};
    const auto spatial=story_spatial_context(pawn);
    const double scale=spatial&&spatial->world_to_metres>0?spatial->world_to_metres:100.;
    // Start: the nearest mapped point within two steps on your floor.
    int s=-1;double best=1e18;
    for(int dx=-2;dx<=2;++dx)for(int dy=-2;dy<=2;++dy) {
        const auto it=m.grid.find({key(*start).first+dx,key(*start).second+dy});
        if(it==m.grid.end())continue;
        for(const int i:it->second) {
            const auto& p=m.nodes[i].p;
            if(std::abs(p.z-start->z)>100.)continue;
            const double d=std::hypot(p.x-start->x,p.y-start->y);
            if(d<best){best=d;s=i;}
        }
    }
    if(s<0)return {};
    const bool exit=is(target,L"/Script/mucha.CPP_MapTransitionTrigger");
    const auto box=exit?capture_activation_box(target):capture_interaction_box(target,pawn);
    const Vec3 goal=box?box->center:destination;
    const auto is_goal=[&](const Vec3& p) {
        if(box&&exit)return std::abs(p.x-box->center.x)<=box->half_extent.x+100.&&std::abs(p.y-box->center.y)<=box->half_extent.y+100.&&
            std::abs(p.z-box->center.z)<=box->half_extent.z+150.;
        return std::hypot(p.x-goal.x,p.y-goal.y)<=260.&&std::abs(p.z-goal.z)<=220.;
    };
    // Dijkstra over the map.
    std::vector<double> cost(m.nodes.size(),1e18);std::vector<int> from(m.nodes.size(),-1);
    using Item=std::pair<double,int>;
    std::priority_queue<Item,std::vector<Item>,std::greater<Item>> queue;
    cost[s]=0;queue.push({0,s});
    int reached=-1;
    while(!queue.empty()) {
        const auto [c,n]=queue.top();queue.pop();
        if(c>cost[n])continue;
        if(is_goal(m.nodes[n].p)){reached=n;break;}
        for(const int k:m.nodes[n].links) {
            const auto& a=m.nodes[n].p;const auto& b=m.nodes[k].p;
            const double next=c+std::hypot(b.x-a.x,b.y-a.y,b.z-a.z);
            if(next<cost[k]){cost[k]=next;from[k]=n;queue.push({next,k});}
        }
    }
    if(reached<0) {
        log("WALKMAP no mapped way to "+utf8(path(target))+" nodes="+std::to_string(m.nodes.size())+" open="+std::to_string(m.open.size()));
        return {};
    }
    std::vector<Vec3> lane;
    for(int n=reached;n>=0;n=from[n])lane.push_back(m.nodes[n].p);
    std::reverse(lane.begin(),lane.end());
    // Straighten: from each point, the farthest point up to 12 steps on that can be walked to directly.
    std::vector<Vec3> turns;
    std::size_t i=0,checks=60;
    while(i+1<lane.size()) {
        std::size_t j=std::min(lane.size()-1,i+12);
        while(j>i+1&&checks) {
            --checks;
            std::size_t probes=200;
            const auto floor=room_lane(*sweep,everywhere,lane[i],lane[j],scale,&probes);
            if(floor&&std::abs(floor->z-lane[j].z)<scale*.3)break;
            --j;
        }
        turns.push_back(lane[j]);
        i=j;
    }
    if(turns.empty())turns.push_back(lane.back());
    std::optional<NativeRoute> route;
    if(exit)route=verified_trigger_turns(pawn,target,*start,everywhere,turns,*axes,scale,ground_check,path_id,4000,"walk map",true,12.);
    else route=verified_talk_walk(pawn,target,*start,everywhere,turns,*axes,scale,ground_check,path_id,"walk map");
    log("WALKMAP route to "+utf8(path(target))+" lane="+std::to_string(lane.size())+" turns="+std::to_string(turns.size())+
        " verified="+std::to_string(route.has_value()));
    if(route&&reason)reason->clear();
    return route;
}
}
std::optional<NativeRoute> route_snapshot_base(UObject* pawn,UObject* target,Vec3 destination,bool ground_check,
        std::string* reason,std::uint64_t path_id,bool log_query,AreaRouteProbes* browse_probes,bool quest_marker);
std::optional<NativeRoute> route_snapshot(UObject* pawn,UObject* target,Vec3 destination,bool ground_check,
        std::string* reason=nullptr,std::uint64_t path_id=0,bool log_query=true,AreaRouteProbes* browse_probes=nullptr,
        bool quest_marker=false) {
    auto route=route_snapshot_base(pawn,target,destination,ground_check,reason,path_id,log_query,browse_probes,quest_marker);
    // oni35: when the game's own path fails off the world map, try the mod's walking map.
    if(!route&&!browse_probes&&target&&!world_map(actor_world(pawn))&&ground_travel(pawn)==NativeGroundTravel::Walking)
        route=walkmap::route(pawn,target,destination,ground_check,path_id,reason);
    return route;
}
std::optional<NativeRoute> route_snapshot_base(UObject* pawn,UObject* target,Vec3 destination,bool ground_check,
        std::string* reason,std::uint64_t path_id,bool log_query,AreaRouteProbes* browse_probes,bool quest_marker) {
    const auto world=actor_world(pawn);
    if(ground_travel(pawn)==NativeGroundTravel::Chocobo) {
        auto* system=nav_library(pawn);
        auto* mesh=system?registered_default_surface(pawn,system):nullptr;
        if(mesh)return route_on_mesh(pawn,target,destination,ground_check,reason,path_id,mesh,log_query,false,nullptr,quest_marker);
        if(reason)*reason="The world map's mounted route surface is unavailable.";
        return {};
    }
    if(actor_world(target)==world&&tower_spiral_exit(target)!=TowerSpiralExit::None) {
        // LocalMap can return a complete path while the party stands in a
        // seam it cannot project onto. Keep the same continuous bake for the
        // measured spiral and sweep the actual capsule along the route.
        const auto start=controlled_agent_position(pawn);
        auto* system=nav_library(pawn);
        auto* mesh=start&&system?registered_default_surface(pawn,system):nullptr;
        const auto surface=mesh?project_navigation(pawn,system,mesh,*start):std::nullopt;
        if(surface&&surface->on_mesh&&std::hypot(surface->position.x-start->x,surface->position.y-start->y)<25.)
            if(auto route=route_on_mesh(pawn,target,destination,ground_check,reason,path_id,mesh,log_query))
                return route;
    }
    if(world_map(world)&&read<unsigned char>(pawn,L"m_MapMovementMethod")==1) {
        const auto start=controlled_agent_position(pawn);
        auto* system=nav_library(pawn);
        auto* preferred=start&&system?walking_mesh(pawn,system,*start):nullptr;
        if(preferred) {
            // World MakeWall can register without supplying a floor at the
            // pawn. Select the proven Default before projecting the target.
            auto* alternate=default_walking_surface(pawn,system,preferred,*start);
            if(alternate)return route_on_mesh(pawn,target,destination,ground_check,reason,path_id,alternate,log_query,false,nullptr,quest_marker);
            auto native=route_on_mesh(pawn,target,destination,ground_check,reason,path_id,nullptr,log_query,false,nullptr,quest_marker);
            if(native)return native;
            // MakeWall can cover the player's feet but end before the city
            // entrance. Retry on Default only where it also covers this start.
            auto* candidate=registered_default_surface(pawn,system);
            const auto projected=candidate&&candidate!=preferred?
                project_navigation(pawn,system,candidate,*start):std::nullopt;
            if(projected&&projected->on_mesh&&std::hypot(projected->position.x-start->x,projected->position.y-start->y)<25.)
                return route_on_mesh(pawn,target,destination,ground_check,reason,path_id,candidate,log_query,false,nullptr,quest_marker);
            return {};
        }
    }
    auto native=route_on_mesh(pawn,target,destination,ground_check,reason,path_id,nullptr,log_query,false,browse_probes,quest_marker);
    if(browse_probes&&browse_probes->deferred())return {};
    const bool shrine_walkway=wind_shrine_world(world)||dragons_maw(world);
    const bool shard=tablet_shard_actor(target);
    const bool blocked_shrine_route=shrine_walkway&&native&&native->ground&&
        native->ground->limit==GroundLimit::Obstruction;
    if(native&&!blocked_shrine_route)return native;
    const auto start=controlled_agent_position(pawn);
    auto* system=nav_library(pawn);
    if(!start||!system)return native;
    if(felicitas_world(world)&&felicitas_floor(*start))
        if(auto local=route_on_mesh(pawn,target,destination,ground_check,reason,path_id,nullptr,log_query,true))
            return local;
    auto* preferred=walking_mesh(pawn,system,*start);
    // Some levels stream only the Default mesh. Use it only when the player
    // has no surface on the preferred mesh and their real capsule fits the route.
    auto* alternate=preferred?default_walking_surface(pawn,system,preferred,*start):nullptr;
    // At the Cave of Waters' waterfall dock, LocalMap can project to the
    // shelf farther from the water even though only Default covers the
    // party's actual disembark position. Require a nearby sample on this bank.
    constexpr ActivationBox waterfall_dock{{1580,14020,2.15},{250,285,75},0};
    const auto dock_interaction=path(world)==L"/Game/Map/Dng/05Old/05Old_40/Dng_05Old_40_PL.Dng_05Old_40_PL"&&
        inside_box(waterfall_dock,*start)?capture_interaction_box(target,pawn):std::nullopt;
    const bool cave_dock=dock_interaction&&inside_box(waterfall_dock,dock_interaction->center);
    const bool chest_landing=shrine_or_cave_chest(pawn,target);
    if(!alternate&&(town_world(world)||wandering_crystal_gate(target)||
       crystal_tower_spiral(world)||shrine_walkway||cave_dock||chest_landing||shard)) {
        // The local bake can cover the party while leaving a connected
        // walkway or landing on the Default bake. Check the party's feet
        // before using that surface for an onward route.
        auto* candidate=registered_default_surface(pawn,system);
        const auto projected=candidate&&candidate!=preferred?
            project_navigation(pawn,system,candidate,*start):std::nullopt;
        if(projected&&projected->on_mesh&&std::hypot(projected->position.x-start->x,projected->position.y-start->y)<25.&&
           (!(cave_dock||chest_landing||shard||dragons_maw(world))||std::abs(projected->position.z-start->z)<25.))
            alternate=candidate;
    }
    if(alternate&&chest_landing) {
        const auto feet=project_navigation(pawn,system,alternate,*start);
        if(!feet||!feet->on_mesh||std::hypot(feet->position.x-start->x,feet->position.y-start->y)>=25.||
           std::abs(feet->position.z-start->z)>=25.)alternate=nullptr;
    }
    if(alternate) {
        auto route=route_on_mesh(pawn,target,destination,ground_check,reason,path_id,alternate,log_query,false,browse_probes,quest_marker);
        if(route&&(!blocked_shrine_route||(route->ground&&
           (route->ground->reaches_end||route->ground->limit==GroundLimit::Horizon))))
            return route;
    }
    if(native) {
        if(reason)reason->clear();
        return native;
    }
    if(reason&&dragons_maw(world)&&!is(target,L"/Script/mucha.CPP_MapUnit_NPC")) {
        for(int index:{0,1}) {
            const auto gate=maw_gate(world,index);
            if(gate&&(start->y-gate->center.y)*(destination.y-gate->center.y)<0.) {
                *reason="A monster blocks the passage. Choose People to approach it.";
                break;
            }
        }
    }
    // On compact station platforms and dungeon landings a pickup can
    // sit beyond the mesh. Reuse the bounded room walk only if every
    // footstep and the final overlap are proved by the live capsule.
    if((town_world(world)&&!felicitas_world(world))||
       (shard&&!dragons_maw(world)&&!world_map(world)&&capture_interaction_box(target,pawn))) {
        std::string fallback_reason;
        if(auto local=route_on_mesh(pawn,target,destination,ground_check,&fallback_reason,path_id,nullptr,log_query,true,browse_probes)) {
            if(reason)reason->clear();
            return local;
        }
    }
    return {};
}
bool area_target_reachable(UObject* pawn,const AreaTarget& target,AreaRouteProbes* browse_probes) {
    if(target.snapshot.interactable)return true;
    // oni25: Dragon's Maw's exits always stay listed, so the island skip can be picked from anywhere.
    if(partial_leg_exit(target.actor)&&is(target.actor,L"/Script/mucha.CPP_MapTransitionTrigger"))return true;
    const auto map=passage_map(pawn);
    const auto section=map!=PassageMap::Other?capture_walking_section(pawn,false):std::nullopt;
    const auto location=section?capture_walking_section(target.actor,false,target.position):std::nullopt;
    if(location&&separate_walking_room(map,section->id,location->id))return false;
    const auto route=route_snapshot(pawn,target.actor,target.position,false,nullptr,0,false,browse_probes);
    return route&&(route->snapshot.valid||route->activation_reached)&&
        (route->room_door.empty()||route->room_door==utf8(path(target.actor)));
}
bool same_area_position(Vec3 a,Vec3 b) {
    return a.x==b.x&&a.y==b.y&&a.z==b.z;
}
bool same_area_origin(Vec3 a,Vec3 b) {
    return std::hypot(a.x-b.x,a.y-b.y)<=.05&&std::abs(a.z-b.z)<=.05;
}
bool nearby_area_origin(Vec3 a,Vec3 b,double capsule_radius) {
    // Keep a browse result during footing jitter and small steps
    // in the same field section. Starting a route always checks live feet.
    return std::isfinite(capsule_radius)&&std::hypot(a.x-b.x,a.y-b.y)<=.5*capsule_radius&&
        std::abs(a.z-b.z)<=.25*capsule_radius;
}
constexpr std::uint64_t area_route_proof_ms=8000;
struct DestinationOptions {
    std::vector<LiveTravelPassage> first;
    std::vector<DestinationRoute> places;
    std::vector<TravelPassage> blocked;
};
// A ground inspection requires a nonzero path ID. Preview coverage is
// discarded here and never submitted to the active navigation follower.
constexpr std::uint64_t quest_preview_path_id=std::numeric_limits<std::uint64_t>::max();
bool quest_approach_blocked(UObject* pawn,const NativeRoute& route) {
    if(route.activation_reached||!route.ground||route.ground->limit!=GroundLimit::Obstruction)return false;
    const auto policy=capture_ground_policy(pawn,route.snapshot.world_to_metres);
    if(!policy||route.ground->penetrating_contact)return true;
    const auto usable=horizontal_arc_metres(route.snapshot,route.ground->end);
    return !usable||*usable<=walking_stop_metres(policy->stop_margin_metres,policy->brake_reserve_metres);
}
std::optional<TravelLocation> loaded_travel_location(UObject* pawn) {
    const auto location=capture_travel_location(pawn);
    return location&&travel_catalog::matches_world(location->point.map,path(actor_world(pawn)))?location:std::nullopt;
}
DestinationOptions destination_options(UObject* pawn,const TravelLocation& location,std::span<const TravelPassage> completed,
        const TrackedQuest* quest=nullptr) {
    stage="planning field destinations";
    DestinationOptions options;
    const auto map=passage_map(pawn);
    const auto section=map!=PassageMap::Other?capture_walking_section(pawn,false):std::nullopt;
    for(auto& leg:capture_travel_passages(pawn,location)) {
        const auto& target=leg.target;
        if(area_input_detail::map_title(leg.passage.arrival.map).empty()||
           std::find(completed.begin(),completed.end(),leg.passage)!=completed.end())continue;
        const auto target_section=section?capture_walking_section(target.actor,false,target.position):std::nullopt;
        if(target_section&&separate_walking_room(map,section->id,target_section->id))continue;
        const auto route=route_snapshot(pawn,target.actor,target.position,false,nullptr,0,false);
        if(route&&(route->snapshot.valid||route->activation_reached)&&route->room_door.empty())
            options.first.push_back(std::move(leg));
    }
    if(options.first.empty())return options;
    std::vector<TravelPassage> first;
    for(const auto& leg:options.first)first.push_back(leg.passage);
    const auto links=travel_catalog::available_links(evaluate_travel_condition);
    if(quest) {
        auto plan=plan_quest_route(location.point.map,quest->goals,first,links,completed,[&](std::size_t index) {
            const auto& target=options.first[index].target;
            const auto path=route_snapshot(pawn,target.actor,target.position,true,nullptr,quest_preview_path_id,false);
            if(!path||(!path->snapshot.valid&&!path->activation_reached)||!path->room_door.empty())return false;
            if(!quest_approach_blocked(pawn,*path))return true;
            log("TRAVEL quest approach blocked trigger="+std::to_string(first[index].trigger));
            return false;
        });
        if(plan.route)options.places.push_back(*plan.route);
        options.blocked=std::move(plan.blocked);
        return options;
    }
    const auto current=area_input_detail::map_title(location.point.map);
    std::map<std::string_view,DestinationRoute> by_name;
    for(const auto& place:plan_destinations(first,links,completed)) {
        const auto name=area_input_detail::map_title(place.map);
        if(!name.empty()&&name!=current)by_name.try_emplace(name,place);
    }
    for(const auto& [name,place]:by_name)options.places.push_back(place);
    return options;
}
std::string journal_label(const TrackedQuest& quest) {
    return quest.destination.empty()||quest.title.find(quest.destination)!=std::string::npos?quest.title:
        trf("{0}. {1}",{quest.title,quest.destination});
}
const DestinationRoute* destination_choice(const DestinationOptions& options,int map) {
    const auto name=area_input_detail::map_title(map);
    const auto i=std::find_if(options.places.begin(),options.places.end(),[&](const auto& place) {
        return area_input_detail::map_title(place.map)==name;
    });
    return i!=options.places.end()?std::addressof(*i):nullptr;
}
std::string field_selection_context(UObject* pawn) {
    auto context=utf8(path(actor_world(pawn)))+"|"+utf8(path(pawn));
    if(const auto location=capture_field_location(pawn))
        context+="|"+std::to_string(location->map)+":"+std::to_string(location->area);
    return context;
}

enum NavigationKey : std::size_t { CategoryBack,CategoryForward,TargetBack,TargetForward,GuidanceKey,AutomaticKey };
struct NavigationGuard {
    UObject* pawn{};
    bool eligible{},foreground{},physical_input{},actuator{},field_surface{},controller_allowed{},rowing{},flying{};
    bool ground{};
    std::array<bool,6> allowed{};
    std::array<std::string,6> conflicts;
    std::string reason="Native navigation input state is unavailable.";
    std::string actuator_reason;
};
bool ordinary_walking(UObject* pawn) {
    return ground_travel(pawn)==NativeGroundTravel::Walking;
}
bool navigation_controller_available() {
    const auto cached=controller_backend_status();
    if(!cached.ready||cached.connected>1)return false;
    if(cached.connected==1)return true;
    // A long native route query can outlive the last game-owned XInput sample.
    const auto current=controller_walking_state(true);
    return current.ready&&!current.read_failed&&current.connected==1;
}
constexpr auto antlion_warning="Beware the Antlion. Cross by chocobo only.";
std::optional<WalkingCapsule> antlion_player_capsule(UObject* pawn) {
    auto* capsule=object(pawn,L"CapsuleComponent");
    if(!is(capsule,L"/Script/Engine.CapsuleComponent"))return {};
    const auto radius=getter<float>(capsule,L"GetScaledCapsuleRadius");
    const auto half=getter<float>(capsule,L"GetScaledCapsuleHalfHeight");
    if(!radius||!half||!std::isfinite(*radius)||!std::isfinite(*half)||*radius<=0||*half<*radius)return {};
    return WalkingCapsule{*radius,*half};
}
FieldWallCues capture_field_walls(UObject* pawn,const StorySpatialContext& spatial,std::span<const ActivationBox> passages) {
    FieldWallCues cues{};
    if(!ground_travel(pawn))return cues;
    auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return cues;
    auto* field=sweep->trace_function->FindProperty(FName(L"OutHit",FNAME_Find));
    if(!field||field->GetOffset_Internal()!=0x68||field->GetSize()!=256||
       !field->field_class()||field->field_class()->GetName()!=L"StructProperty")return cues;
    auto& handle=static_cast<FStructProperty*>(field)->GetStruct();
    UScriptStruct* hit_type{};
    std::memcpy(&hit_type,std::addressof(handle),sizeof hit_type);
    if(!native_metadata(hit_type,NativeMetadataKind::ScriptStruct)||path(hit_type)!=L"/Script/Engine.HitResult"||
       hit_type->GetPropertiesSize()!=256||
       !native_struct_shape(hit_type,{{L"Time",4,4},{L"ImpactPoint",40,24},{L"ImpactNormal",88,24},{L"Component",216,8}}))
        return cues;

    const double full_height=sweep->half_height;
    const double reach=field_wall_radius_metres*spatial.world_to_metres;
    // Start the sweep above ordinary steps. Keep its top within the live
    // walking capsule so a doorway's lintel does not close a usable passage.
    sweep->half_height=std::max(sweep->radius,sweep->half_height*.64f);
    const double lift=std::min<double>(sweep->step_height+2.15,2.*(full_height-sweep->half_height));
    const Vec3 feet{spatial.origin.x,spatial.origin.y,spatial.origin.z-full_height};
    const Vec3 from{feet.x,feet.y,feet.z+lift};
    const WalkingCapsule walking{sweep->radius,full_height};
    const std::array<Vec3,4> axes{spatial.up,spatial.right,{-spatial.up.x,-spatial.up.y,0},
        {-spatial.right.x,-spatial.right.y,0}};
    constexpr std::array<std::string_view,4> directions{"up","right","down","left"};
    auto* world=actor_world(pawn);
    // A wall-like blocking hit on level geometry owned by this world, never a pawn or map unit.
    const auto wall_hit=[&](const std::optional<CapsuleSweep::Hit>& hit,const CapsuleSweep::Obstacle& obstacle) {
        if(!hit||!hit->blocking||!is(obstacle.component,L"/Script/Engine.PrimitiveComponent"))return false;
        auto* owner=get_object(obstacle.component,L"GetOwner");
        return actor_world(owner)==world&&!is(owner,L"/Script/Engine.Pawn")&&!is(owner,L"/Script/mucha.CPP_MapUnit_Object");
    };
    std::string apertures,aperture_sides;
    for(std::size_t i=0;i<axes.size();++i) {
        const double length=std::hypot(axes[i].x,axes[i].y);
        if(!std::isfinite(length)||length<.01)continue;
        const Vec3 direction{axes[i].x/length,axes[i].y/length,0};
        const Vec3 side{direction.y,-direction.x,0};
        CapsuleSweep::Obstacle obstacle{};
        const auto hit=sweep->trace(from,{from.x+reach*direction.x,from.y+reach*direction.y,from.z},&obstacle);
        if(!wall_hit(hit,obstacle))continue;
        auto cue=field_wall_cue(obstacle.point,obstacle.normal,direction,
            obstacle.fraction*field_wall_radius_metres,sweep->floor_z,spatial,directions[i]);
        if(!cue)continue;
        Vec3 stopped{hit->location.x,hit->location.y,feet.z};
        bool penetrating=hit->penetrating;
        // The probe is as wide as the player. Beside an opening it clips the jamb at
        // the edge of its width; the hit then sits off the axis. A side-step of one
        // radius that still travels a full capsule farther proves a usable aperture:
        // no tone for that direction, or the farther wall seen through it.
        const double hit_depth=obstacle.fraction*reach;
        for(const double shift:wall_aperture_shifts(wall_probe_lateral(from,obstacle.point,direction),sweep->radius)) {
            const Vec3 shifted{from.x+side.x*shift,from.y+side.y*shift,from.z};
            const auto step=sweep->trace(from,shifted);
            if(!step||step->blocking)continue; // That side-step is itself obstructed or unverifiable.
            CapsuleSweep::Obstacle ahead{};
            const auto through=sweep->trace(shifted,{shifted.x+reach*direction.x,shifted.y+reach*direction.y,shifted.z},&ahead);
            if(!through)continue;
            const std::optional<double> depth=through->blocking?std::optional<double>(ahead.fraction*reach):std::nullopt;
            if(!wall_aperture_open(hit_depth,depth,sweep->radius))continue;
            std::optional<FieldProximityCue> beyond;
            if(through->blocking&&wall_hit(through,ahead))
                beyond=field_wall_cue(ahead.point,ahead.normal,direction,ahead.fraction*field_wall_radius_metres,
                    sweep->floor_z,spatial,directions[i]);
            apertures+=" "+std::string(directions[i])+":hit_m="+std::to_string(hit_depth/spatial.world_to_metres)+
                ",shift_cm="+std::to_string(shift)+",beyond_m="+(depth?std::to_string(*depth/spatial.world_to_metres):"clear");
            aperture_sides+=" "+std::string(directions[i]);
            cue=std::move(beyond);
            stopped={through->location.x,through->location.y,feet.z};
            penetrating=through->penetrating;
            break;
        }
        if(cue&&!penetrating&&std::any_of(passages.begin(),passages.end(),[&](const auto& passage) {
            return reaches_activation_before_wall(passage,walking,feet,stopped,spatial.world_to_metres);
        }))cue.reset();
        cues[i]=std::move(cue);
    }
    // One line when the set of excused directions changes, with that moment's geometry.
    static std::string previous;
    if(aperture_sides!=previous) {
        previous=aperture_sides;
        log(apertures.empty()?std::string("WALL aperture none"):"WALL aperture"+apertures);
    }
    return cues;
}
int raft_map(UObject* pawn) {
    const auto world=path(actor_world(pawn));
    if(world==L"/Game/Map/Dng/05Old/05Old_40/Dng_05Old_40_PL.Dng_05Old_40_PL")return 3080;
    if(world==L"/Game/Map/Dng/05Old/05Old_44/Dng_05Old_44_PL.Dng_05Old_44_PL")return 3110;
    return 0;
}
bool native_rowing(UObject* pawn) {
    return is(pawn,L"/Script/mucha.CPP_MapUnit_Ship")&&read<unsigned char>(pawn,L"m_MapMovementMethod")==4&&
        raft_map(pawn)!=0;
}
bool native_airship(UObject* pawn) {
    return is(pawn,L"/Script/mucha.CPP_MapUnit_AirShip")&&read<unsigned char>(pawn,L"m_MapMovementMethod")==2&&
        path(actor_world(pawn))==L"/Game/Map/Wld/Wld_PL.Wld_PL";
}
std::optional<bool> airship_can_land(UObject* pawn) {
    auto* shadow=object(pawn,L"m_pShadowDecalMaterialIntanceDynamic");
    if(!is(shadow,L"/Script/Engine.MaterialInstanceDynamic"))return {};
    // The native landing check writes CanLanding to the rendered ship shadow.
    const FName parameter(L"CanLanding",FNAME_Find);
    if(!parameter.ComparisonIndex)return {};
    Call state(shadow,L"K2_GetScalarParameterValue",12,8);
    if(!state)return {};
    state.put(0,parameter);
    state.invoke(shadow);
    const auto value=state.get<float>(8);
    if(value==1.f||value==0.f)return value==1.f;
    return {};
}
std::string landing_status(std::optional<bool> can_land) {
    if(!can_land)return {};
    return *can_land?tr("Landing is available here."):tr("Landing is unavailable here.");
}
std::string airship_landing_status(UObject* pawn) {
    return landing_status(airship_can_land(pawn));
}
std::string flight_instruction(const NavigationFrame& frame,std::optional<bool> landing) {
    auto message=describe_route(frame.path).value_or("");
    append_menu_text(message,landing_status(landing));
    return message;
}
UObject* navigation_blocking_widget() {
    auto* top=top_widget();if(!top)return nullptr;
    if(!navigation_field_surface(top))return top;
    bool blocked=false;
    walk(top,[&](auto* widget) {
        if(blocked)return;
        if(is(widget,L"/Script/mucha.CPP_WBP_Talk")||is(widget,L"/Script/mucha.CPP_WBP_BattleSequencer")) {
            auto* window=object(object(widget,L"WindowManager"),L"m_pWindow");
            if(visible(window))blocked=true;
        }
        if(is(widget,L"/Script/EnhancedUI.CPP_WBP_MenuBase")&&selection(widget).entry)blocked=true;
    });
    return blocked?top:nullptr;
}
NavigationGuard capture_navigation_guard(bool controller_gate_only=false) {
    const auto capture_started=std::chrono::steady_clock::now();
    NavigationGuard result;
    DWORD foreground{};GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    result.foreground=foreground==GetCurrentProcessId();
    result.pawn=player();
    auto* blocking=navigation_blocking_widget();
    const auto input=capture_navigation_input(result.pawn,blocking,controller_gate_only);
    auto* top=top_widget();
    const bool field_layout=navigation_field_surface(top);
    result.field_surface=result.pawn&&!blocking&&(field_layout||(!top&&input.unit_input_enabled==InputFact::Yes))&&
        input.selecting_key!=InputFact::Yes&&input.text_entry!=InputFact::Yes&&
        input.talk_event!=InputFact::Yes&&input.paused!=InputFact::Yes&&input.blocking_context!=InputFact::Yes;
    result.ground=ground_travel(result.pawn).has_value();
    result.rowing=native_rowing(result.pawn);
    result.flying=native_airship(result.pawn);
    const bool supported_movement=result.ground||result.rowing||result.flying;
    result.eligible=result.foreground&&input.known&&input.field_control&&supported_movement&&actor_world(result.pawn);
    if(!result.pawn)result.reason="A field character is unavailable.";
    else if(input.selecting_key==InputFact::Yes)result.reason="Key assignment is active.";
    else if(input.text_entry==InputFact::Yes)result.reason="Text entry is active.";
    else if(blocking||input.blocking_context==InputFact::Yes)result.reason="A menu or scene is active.";
    else if(input.talk_event==InputFact::Yes)result.reason="A scripted scene is active.";
    else if(input.paused==InputFact::Yes)result.reason="The game is paused.";
    else if(!supported_movement) {
        result.reason="Navigation is unavailable in this travel mode.";
        log_unsupported_travel(result.pawn);
    }
    else if(!actor_world(result.pawn))result.reason="The current field location could not be read.";
    else if(!input.known)result.reason="Field controls could not be read.";
    else result.reason=result.eligible?"":"Field controls are unavailable.";
    auto key=[&](const char* name)->const KeyBindingFact* {
        for(const auto& fact:input.keys)if(fact.key==name)return &fact;
        return nullptr;
    };
    const auto modifier=controller_modifier();
    const auto* button=key(modifier==ControllerModifier::RightShoulder?"Gamepad_RightShoulder":
        modifier==ControllerModifier::RightTrigger?"Gamepad_RightTrigger":"Gamepad_LeftTrigger");
    const auto* axis=key(modifier==ControllerModifier::RightTrigger?"Gamepad_RightTriggerAxis":"Gamepad_LeftTriggerAxis");
    result.controller_allowed=controller_bindings_supported(modifier,button&&button->conflict!=InputFact::Unknown,
        button?std::span<const std::string>(button->mappings):std::span<const std::string>{},
        axis&&axis->conflict!=InputFact::Unknown,
        axis?std::span<const std::string>(axis->mappings):std::span<const std::string>{});
    if(controller_gate_only)return result;
    const std::array<const char*,6> names={"Home","End","PageUp","PageDown","Delete","Delete"};
    const std::array<const char*,6> spoken={"Home","End","Page Up","Page Down","Delete","Shift Delete"};
    for(std::size_t i=0;i<names.size();++i) {
        const auto* fact=key(names[i]);
        result.allowed[i]=fact&&fact->conflict==InputFact::No;
        if(!result.allowed[i])result.conflicts[i]=trf(fact&&fact->conflict==InputFact::Yes?
            "{0} navigation is unavailable because it is assigned to a game control.":
            "{0} navigation is unavailable because its current game binding could not be read.",{tr(spoken[i])});
    }
    // Shift's existing dash action remains native. Reject a reassignment of the
    // modifier to another action rather than firing both unrelated commands.
    for(const auto& [vk,name]:std::array<std::pair<int,const char*>,2>{{{VK_LSHIFT,"LeftShift"},{VK_RSHIFT,"RightShift"}}})if(GetAsyncKeyState(vk)&0x8000) {
        const auto* fact=key(name);
        const bool known_dash=fact&&fact->conflict!=InputFact::Unknown&&std::all_of(fact->mappings.begin(),fact->mappings.end(),[](const auto& mapping) {
            return mapping=="KBM_Dash"||mapping=="MapUnit_Dash"||mapping=="Dash"||mapping=="MapUnit_LeftAnalogStickPush";
        });
        if(!known_dash){result.allowed[AutomaticKey]=false;result.conflicts[AutomaticKey]="Automatic walking is unavailable because Shift is assigned to another game control or could not be read.";}
    }
    // Only the game's movement action or its current held movement keys
    // take over from the separate Pawn input supplied by the mod.
    result.physical_input=input.native_move_input==InputFact::Yes;
    const bool physical_known=input.native_move_input!=InputFact::Unknown;
    const auto retained_speed=read<float>(object(result.pawn,L"CharacterMovement"),L"MaxWalkSpeed",L"FloatProperty");
    const bool speed_known=retained_speed&&std::isfinite(*retained_speed)&&*retained_speed>0;
    result.actuator=result.ground&&physical_known&&speed_known&&native_walking_ready();
    if(!physical_known)result.actuator_reason="Physical controls could not be read.";
    else if(!speed_known)result.actuator_reason="The current walking speed could not be read.";
    else if(!native_walking_ready())result.actuator_reason="Native walking input is unavailable.";
    static std::string last;
    auto diagnostic="field="+std::to_string(result.eligible)+" known="+std::to_string(input.known)+" physical_known="+std::to_string(physical_known)+
        " local="+std::to_string(static_cast<int>(input.local_player_pawn))+" unit="+std::to_string(static_cast<int>(input.unit_input_enabled))+
        " paused="+std::to_string(static_cast<int>(input.paused))+" ignored="+std::to_string(static_cast<int>(input.move_input_ignored))+
        " UIblocked="+std::to_string(static_cast<int>(input.ui_blocked))+" event="+std::to_string(static_cast<int>(input.talk_event))+
        " selector="+std::to_string(static_cast<int>(input.selecting_key))+" text="+std::to_string(static_cast<int>(input.text_entry))+
        " speed_known="+std::to_string(speed_known)+" dash="+std::to_string(boolean(result.pawn,L"m_IsDash"))+
        " retained_speed="+(retained_speed?std::to_string(*retained_speed):"unknown")+" contexts=";
    for(std::size_t i=0;i<input.contexts.size()&&i<16;++i) {
        const auto& context=input.contexts[i];diagnostic+=std::to_string(context.parent)+"[";
        for(std::size_t n=0;n<context.children.size()&&n<16;++n)diagnostic+=std::to_string(context.children[n])+",";
        diagnostic+="]";
    }
    diagnostic+=" keys=";for(bool allowed:result.allowed)diagnostic+=allowed?'1':'0';
    diagnostic+=" surface="+utf8(path(top))+" field_surface="+std::to_string(field_layout)+
        " widget_blocking="+std::to_string(blocking!=nullptr)+" reason="+input.reason;
    if(diagnostic!=last){last=diagnostic;log("NAV input "+diagnostic);}
    const auto microseconds=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-capture_started).count();
    static double sum_us=0,max_us=0;static unsigned samples=0;static unsigned long long measured_at=0;
    sum_us+=microseconds;max_us=std::max(max_us,microseconds);++samples;
    const auto measured_now=GetTickCount64();
    if(measured_now-measured_at>=5000) {
        log("NAV guard cost samples="+std::to_string(samples)+" mean_us="+std::to_string(sum_us/samples)+" max_us="+std::to_string(max_us));
        measured_at=measured_now;sum_us=0;max_us=0;samples=0;
    }
    return result;
}
std::optional<NarrationClock> sequence_clock(UObject* player,std::string session,
                                            std::string_view prefix,double sampled,bool foreground) {
    auto* asset=get_object(player,L"GetSequence");
    if(!asset)return {};
    // The exact QualifiedFrameTime return includes a FrameNumber, SubFrame,
    // and FrameRate numerator and denominator.
    struct QualifiedTime { int frame; float fraction; int numerator,denominator; };
    const auto current=getter<QualifiedTime>(player,L"GetCurrentTime");
    const auto rate=getter<float>(player,L"GetPlayRate");
    if(!current||!rate||current->numerator<=0||current->denominator<=0||
       !std::isfinite(current->fraction)||current->fraction<0||current->fraction>=1)return {};
    const auto seconds=(static_cast<double>(current->frame)+current->fraction)*current->denominator/current->numerator;
    return NarrationClock{std::move(session),std::string(prefix)+utf8(path(asset)),seconds,
        sampled,*rate,true,get_bool(player,L"IsPlaying"),get_bool(player,L"IsPaused"),foreground,false};
}

std::optional<NarrationClock> movie_clock(UObject* player,double sampled,bool foreground,
                                        bool battle_cinematic) {
    auto* source=get_object(player,L"GetMovieSource");
    if(!source)source=object(player,L"ManaMovie");
    const auto ticks=getter<long long>(player,L"GetMovieTime");
    const auto rate=getter<float>(player,L"GetRate");
    if(!source||!ticks||*ticks<0||!rate||!std::isfinite(*rate))return {};
    const auto source_path=path(source);
    auto name=utf8(source->GetNamePrivate().ToString());
    if(name.ends_with("_vp9"))name.resize(name.size()-4);
    const bool battle_movie=(source_path.starts_with(L"/Game/Movies/Summon/")&&name.starts_with("MV_summon"))||
        (source_path.starts_with(L"/Game/Movies/Skill/")&&name.starts_with("MV_Skill"));
    const bool playing=get_bool(player,L"IsPlaying"),paused=get_bool(player,L"IsPaused");
    if(battle_cinematic&&(!battle_movie||(!playing&&!paused)))return {};
    return NarrationClock{utf8(path(player)),battle_movie?"battle:movie:"+name:"movie:"+utf8(source_path),
        static_cast<double>(*ticks)/10000000.,sampled,*rate,true,playing,paused,foreground,
        get_bool(player,L"IsSeeking")};
}

constexpr auto battle_cinematic_layout =
    L"/Game/UI/Battle/Cinematic/Widget/WBP_BtlCinematicLayout.WBP_BtlCinematicLayout_C";

std::optional<DialogueSnapshot> vision_finisher_subtitle(UObject* top,const NarrationClock& movie) {
    if(!is_vision_finisher_movie(movie.scene)||!movie.playing||movie.seeking||!visible(top)||
       !is(top,battle_cinematic_layout))return {};

    // The native caption window is a child of the battle sequencer's window
    // manager. Previous battles can leave hidden sequencers alive.
    std::optional<DialogueSnapshot> subtitle;
    for(auto* battle:find(L"CPP_BtlManager")) {
        auto* sequencer=object(battle,L"m_pSequencerManager");
        auto* layout=object(sequencer,L"m_pSequencerWidget");
        auto* parent=object(layout,L"WindowManager");
        auto* window=object(sequencer,L"m_pCaptionTalkWidget");
        auto* block=object(window,L"m_pTextBlock");
        if(!visible(layout)||!visible(parent)||!visible(window)||!visible(block)||
           boolean(window,L"IsClosingProcess")||get_object(window,L"GetParent")!=parent||
           !get_bool(block,L"IsTextFinished"))continue;
        auto line=clean(text(block,L"Text"));
        if(line.empty())continue;
        if(subtitle)return {};
        subtitle=DialogueSnapshot{movie.session+"|"+utf8(path(window)),{},std::move(line),
            true,true,DialogueVoice::Voiced,{},true};
    }
    return subtitle;
}

std::vector<NarrationClock> capture_narration_clocks(UObject* top,bool foreground,bool battle_present) {
    std::vector<NarrationClock> result;
    const auto sampled=static_cast<double>(GetTickCount64())/1000.;
    ProjectedMovie epilogue{
        "sequence:/Game/Sequencer/Event/Main_Event/C08/Ev_C08_822_02/SEQ_C08_822_02.SEQ_C08_822_02",
        "movie:/Game/Movies/Event/C08/MV_C08_822_02.MV_C08_822_02",
        "movie:/Game/Movies/Event/C08/MV_C08_822_02_vp9.MV_C08_822_02_vp9"};
    ProjectedMovie credits{
        "sequence:/Game/Sequencer/Event/Main_Event/C08/Ev_StuffedRoll/SEQ_StaffRoll.SEQ_StaffRoll",
        "movie:/Game/Movies/Event/C08/MV_Ending.MV_Ending",
        "movie:/Game/Movies/Event/C08/MV_Ending_vp9.MV_Ending_vp9"};
    const auto observe=[&](NarrationClock& clock) {
        if(!epilogue.observe(clock)&&!credits.observe(clock))result.push_back(std::move(clock));
    };
    // Only a manager's current scene/player is authoritative. Loaded sequence
    // assets, templates, preloaded future scenes and unrelated players are ignored.
    for(auto* manager:find(L"CPP_TalkEventManager")) {
        auto* scene=object(manager,L"m_pScene");
        if(!scene||object(scene,L"m_pEventManager")!=manager) continue;
        auto* event=object(scene,L"m_pEventPlayer");
        if(!is(event,L"/Script/mucha.CPP_TalkEventSequenceBase")||object(event,L"m_pEventManager")!=manager) continue;
        auto* sequence_player=object(event,L"m_pSequencePlayer");
        if(auto clock=sequence_clock(sequence_player,utf8(path(scene))+"|"+utf8(path(sequence_player)),
                                    "sequence:",sampled,foreground)) {
            observe(*clock);
        }
    }
    const bool cinematic_layout=visible(top)&&is(top,battle_cinematic_layout);
    if(battle_present||cinematic_layout) {
        const auto managers=find(L"CPP_BtlManager");
        if(managers.size()==1) {
            auto* jobs=object(managers.front(),L"m_pBattleJobManager");
            for(auto* job:array<UObject*>(jobs,L"m_WorkingJobList")) {
                if(!valid(job)||!is(job,L"/Script/mucha.CPP_BtlJobSkill")||!object(job,L"m_pSkill"))continue;
                auto* actor=object(job,L"m_pLevelSequenceActor");
                auto* player=object(actor,L"SequencePlayer");
                if(auto clock=sequence_clock(player,utf8(path(job))+"|"+utf8(path(player)),
                                            "battle:sequence:",sampled,foreground);
                   clock&&(clock->playing||clock->paused))
                    result.push_back(std::move(*clock));
            }
        }
    }
    // Movie screens can also be played outside a TalkEvent root. Require the
    // actual live viewport projector rather than enumerating all Mana assets.
    std::set<UObject*> seen;
    for(const auto* type:{L"CPP_WBP_MovieScreen",L"CPP_WBP_Movie"}) for(auto* screen:find(type)) {
        if(!visible(screen)) continue;
        auto* projector=object(screen,L"Projector");
        if(!get_bool(screen,L"IsInViewport")&&!get_bool(projector,L"IsInViewport")) continue;
        auto* movie_player=object(screen,L"m_pManaPlayer");
        if(!movie_player||!seen.insert(movie_player).second) continue;
        if(auto clock=movie_clock(movie_player,sampled,foreground,false)) {
            observe(*clock);
        }
    }
    epilogue.append_to(result);
    credits.append_to(result);
    // The battle cinematic layout composites a Mana texture outside MovieScreen.
    // Its player can keep looping after the layout disappears. Require the
    // visible native cinematic and just one active battle movie while it is up.
    if(cinematic_layout) {
        std::optional<NarrationClock> cinematic;
        bool ambiguous=false;
        for(auto* player:find(L"ManaPlayer")) {
            if(seen.contains(player))continue;
            auto clock=movie_clock(player,sampled,foreground,true);
            if(!clock)continue;
            if(cinematic){ambiguous=true;break;}
            cinematic=std::move(clock);
        }
        if(cinematic&&!ambiguous)result.push_back(std::move(*cinematic));
    }
    return result;
}
}
void UnrealReader::navigation_output(const NavigationUpdate& update,bool passive) {
    if(description_busy_||controller_start_pending_)
        beacon_.publish(NavigationMode::Off,{});
    else
        beacon_.publish(update.mode,update.beacon);
    haptics::beacon(update,description_busy_||controller_start_pending_);
    if(update.mode!=NavigationMode::Automatic) {
        navigation_input_path_id_=0;
        navigation_start_wait_until_=0;
        navigation_motion_origin_.reset();
    }
    if(update.mode==NavigationMode::Off) {
        navigation_field_exit_.reset();
        navigation_door_approach_=false;
        navigation_path_={};navigation_path_sample_=0;navigation_ground_.reset();
        navigation_crossing_.reset();
        navigation_capsule_mesh_.clear();
        navigation_capsule_room_.reset();
        navigation_swept_mesh_.clear();navigation_bypass_rejoin_=0;
        controller_start_pending_=false;
        clear_controller_starter_grace();
    }
    auto events=navigation_speech_for_output(update,passive);
    if(update.mode==NavigationMode::Off)vibration_fallback_announced_=false;
    else if(!description_busy_&&!controller_start_pending_&&audio_settings_.beacon_output!=BeaconOutput::Audio) {
        const auto channels=beacon_.channels(audio_settings_);
        if(channels.vibration)vibration_fallback_announced_=false;
        else if(!vibration_fallback_announced_) {
            const auto notice=tr(channels.audio?"Vibration unavailable. Using the audio beacon.":
                "Vibration unavailable. Using spoken directions.");
            if(events.empty())events.push_back({notice,false});
            else events.front().text=notice+" "+events.front().text;
            vibration_fallback_announced_=true;
        }
    }
    if(events.empty())return;
    DWORD foreground{};GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    const bool focused=foreground==GetCurrentProcessId();
    const bool defer_stop=update.mode==NavigationMode::Off&&
        (!focused||!speech_.ready()||(passive&&description_busy_));
    for(const auto& event:events) {
        if(defer_stop)navigation_speech_stop_pending_=event.text;
        else if(focused)speech_.say(event.text,event.interrupt);
    }
}
void UnrealReader::stop_navigation(std::string reason,bool passive) {
    auto update=navigation_.stop(tr(reason));
    navigation_path_={};navigation_path_sample_=0;navigation_path_reason_.clear();navigation_ground_.reset();navigation_ground_reason_.clear();navigation_controller_=false;
    navigation_activation_arrival_metres_.reset();
    navigation_room_door_.clear();
    navigation_input_path_id_=0;
    navigation_output(update,passive);
}
void UnrealReader::apply_story_update(const StoryUpdate& update) {
    if(navigation_.mode()==NavigationMode::Manual&&navigation_crossing_)return;
    if(!update.navigation_invalidated||!story_target(target_id_))return;
    const auto& snapshot=story_.snapshot();
    const auto destinations=story_destinations(snapshot);
    const auto selected=std::find_if(destinations.begin(),destinations.end(),[&](const auto& d){return story_target_id(snapshot,d)==target_id_;});
    const bool still_listed=selected!=destinations.end();
    // A read failure on another candidate cannot stop this still-authorized
    // destination. Actual objective/context/filtered-destination changes still do.
    if(!update.context_changed&&!update.objective_changed&&!update.destination_changed&&still_listed&&story_route_available(snapshot,*selected))return;
    auto stopped=story_walk_&&suspend_auto_walk_trip()?std::nullopt:
        stop_changed_story_navigation(update,true,navigation_);
    if(stopped) {
        if(snapshot.library_riding)
            for(auto& event:stopped->speech)event.text=tr("Platform ride started. Stay on the platform until it stops.");
        else if(still_listed&&!update.objective_changed&&!update.context_changed&&!update.destination_changed&&!selected->unavailable_reason.empty())
            for(auto& event:stopped->speech)event.text=trf("Story navigation stopped. {0}",{tr(selected->unavailable_reason)});
        else if(!update.context_changed&&!update.objective_changed&&(!snapshot.ready||snapshot.map_id<0||snapshot.destination_epoch.empty()))
            for(auto& event:stopped->speech)event.text=trf("Story navigation stopped. {0}",
                {tr(snapshot.unavailable_reason.empty()?"The current destination data is unavailable.":snapshot.unavailable_reason)});
        navigation_output(*stopped,true);
    }
    active_target_.reset();
    // Unknown native reads revoke coordinates and movement, while retaining only
    // the opaque deliberate selection until the source can authorize it again.
    if(!update.context_changed&&!update.objective_changed&&(!snapshot.ready||snapshot.map_id<0||snapshot.destination_epoch.empty()))return;
    if(!update.context_changed&&!update.objective_changed&&!update.destination_changed&&still_listed)return;
    target_id_.clear();target_type_.clear();
    for(auto& [key,selection]:navigation_selections_)selection.targets[story_category].clear();
}
// ---- TheBlindOni: airship lists (grind spots, Espers) and landing search ----
// Each entry lands you by a named world-map entrance (its live destination map).
// exit (oni27): an exact world-map entrance instead of a destination map, for event-only places
// you fly into and then use the airship's Interact (Ifrit's vortex).
struct AirshipPlace { int map; int kind; const char* label; const wchar_t* exit=nullptr; };
constexpr int exp_kind=1,mrp_kind=2,gil_kind=3,esper_kind=4,ancient_kind=5,vision_kind=6;
constexpr std::array airship_places{
    AirshipPlace{10058,exp_kind,"Metal Cactuars by Jotunn Cave, Shiva's Island. Enemies about level 37. Use hits that can't miss, like Barrage."},
    AirshipPlace{10235,exp_kind,"Metal Cactuars by the Sanctum of Vaan."},
    AirshipPlace{2050,exp_kind,"Metal Minituars in the valley by the Dwarven Forge. 2,500 EXP each."},
    AirshipPlace{3240,exp_kind,"Tonberries inside Gronoa Shrine. 14,400 EXP a group, about 1 fight in 8. Chapter 6 area."},
    AirshipPlace{3010,exp_kind,"Metal Gigantuars, 150,000 EXP each, on the islet past Dragon’s Maw. Dragon’s Maw is a level 52 dungeon; land by its entrance and go through."},
    AirshipPlace{10227,mrp_kind,"Cactuars west of the Sanctum of Onion Knight. Guides call these encounters guaranteed. About 220 MRP each, weak to Water and Ice."},
    AirshipPlace{10232,mrp_kind,"Cactuars around the Sanctum of Y’shtola, best just south of it. Weak to Water and Ice."},
    AirshipPlace{3250,mrp_kind,"Gigantuars north of Sanctissimus Shrine, Gronoa. Not confirmed by your fights yet. 600 MRP each, weak to Ice and Water."},
    AirshipPlace{10062,mrp_kind,"Gigantuars northeast of Catacumba Cave, Gronoa. Rare here: the game data says about 1 fight in 38. The Gronoa field 12 entry is about 1 in 10."},
    AirshipPlace{3010,mrp_kind,"Gigantuars on the islet past Dragon’s Maw, Pharm: about 1 fight in 3, the best rate in the game. Dragon’s Maw is a level 52 dungeon; land by its entrance and go through."},
    AirshipPlace{2140,gil_kind,"Gil Snappers in the fields of Mysidia, by the Village of Sunioo. 13,000 gil each, level 36, weak only to Ice. The best Mysidia zone gives one about every 3 fights, the others about 1 in 25. Not confirmed by your fights yet."},
    AirshipPlace{2070,gil_kind,"Mini Gil Snappers around Olderion. 1,500 gil each, level 18, weak to Ice."},
    AirshipPlace{3010,gil_kind,"King Gil Snappers, 28,000 gil each, on the islet past Dragon’s Maw. Weak only to Ice. Land by Dragon’s Maw and go through."},
    AirshipPlace{10218,esper_kind,"Sephiroth. Optional boss in Whirlpool Hollow, under a whirlpool at sea in Grandshelt, by the great bridge between its two islands. Land the airship on the whirlpool, go in, and use the Vision Crystal to start the fight; you can leave if you aren't ready. Level 45, 250,000 HP. Heartless Angel drops the whole party to 1 HP, so keep a party heal ready. In his last phase he is weak to Light and absorbs Dark. Winning gives his Vision."},
    AirshipPlace{10051,esper_kind,"Titan. Sealed rock northeast of Marauder Cave. First win Fledgling League battle 5 at the Colosseum for the Gaia Hammer. Use it on the rock, then fight Titan: level 30, weak to Wind, immune to Earth."},
    AirshipPlace{-1,esper_kind,"Ifrit. The fiery vortex over the volcano west of the Sanctum of Y’shtola. Fly into it with the airship and don't land; when the airship's Interact comes up, use it and choose Of Course I Am. Level 33, weak to Water, immune to Fire.",
        L"/Game/Map/Wld/GD/Wld_GD.Wld_GD:PersistentLevel.BP_MapTransitionTrigger_C_3"},
    AirshipPlace{2070,esper_kind,"Leviathan. In Olderion, talk to Nichol for the side quest Nichol's Duty; Quest givers lists him. No fight."},
    AirshipPlace{10058,esper_kind,"Shiva. Icy vortex west of Jotunn Cave, in the snowstorm. The Sunioo innkeeper marks it on your map. Touch it and choose Challenge. Level 35, weak to Fire, absorbs Ice."},
    AirshipPlace{10060,esper_kind,"Odin. Bladerain Stele, east Gronoa, chapter 6. Fina needs Holy. Examine the tablet to start Iron Splitter, win at the second stele south of the Gronoa Shrine crossroads, then take the Broken Sword Blade to the NPC in the north room of the Nameless Ruins. Level 45, weak to Lightning."},
    AirshipPlace{2130,esper_kind,"Bahamut. After the other 8 Espers and the Aether fight in chapter 7, talk to Evan aboard the airship and choose Yes. Recommended level 50."},
    // oni28 (TheBlindOni): where each Ancient piece comes from (primagames.com and allthings.how guides).
    AirshipPlace{3290,ancient_kind,"Chamber of Arms. Take an Ancient piece to its altar and win its trial; level 50 is recommended. In the chamber, Objects lists the altars."},
    AirshipPlace{2017,ancient_kind,"Ancient Greatsword and Ancient Cuirass. Colosseum in Grandshelt, the Royal Capital: the first win of Fledgling League battle 3, recommended level 29, gives the Greatsword; the first win of Brawler League battle 5, level 48, gives the Cuirass."},
    AirshipPlace{2190,ancient_kind,"Ancient Rod. Chest in the Abandoned Cabin, north Pharm. The door is locked: examine it first, then get the Cabin Key from the man in black in front of the inn in the Town of Sian, and come back to open the chest."},
    AirshipPlace{2170,ancient_kind,"Ancient Rod, the cabin key. Town of Sian: after examining the Abandoned Cabin's locked door, talk to the man in black on the raised ground in front of the inn. People lists everyone in Sian now, even when the walking path isn't proven."},
    AirshipPlace{10031,ancient_kind,"Ancient Accessory. Chest inside Quarry Cave, on the small island off Zoldaad's west coast. Land near the cave and go in."},
    AirshipPlace{2040,ancient_kind,"Ancient Bow. Town of Felicitas: after the side quest Secrets Unearthed, talk to Chloe in the northern item shop. Then speak to her again by the bow altar in the Chamber of Arms to receive it."},
    AirshipPlace{2031,ancient_kind,"Ancient Firearm and Ancient Whip. Oblivion Palace: give the Enigmatic Princess 76 Tablet Shards for the Firearm, chest 4 in Treasure Room 3, and 84 for the Whip, chest 6."},
    AirshipPlace{2150,ancient_kind,"Treasure radar, step 1: the Magi-tenna. From the hooded person in the east of Gaberada, the Undertown, chapter 6. Give it to Lid on the airship's bridge. Then fly and press R2 to scan; Lid calls the direction, and a scan right over the spot pulls the treasure up."},
    AirshipPlace{2050,ancient_kind,"Ancient Hammer. Radar treasure in the western bay of Dirnado, just west of the Dwarven Forge. It's a second-round treasure: Lid only installs the Resonance Stone, from a chest on Mt. Reizan's main path after the bridges, once all five first-round treasures are found. Fly west from the Dwarven Forge and scan with R2."},
    AirshipPlace{2160,ancient_kind,"Ancient Garment. First-round radar treasure on the cliffs east of the Town of Duggle, in Gronoa's Rift. Fly east from Duggle and scan with R2."},
    // oni32 (TheBlindOni): the rest of the radar treasures (playnews.gg). Lid installs each upgrade only
    // after every treasure of the round before is found.
    AirshipPlace{2070,ancient_kind,"Radar treasure, first round: Adamantite, north of Olderion. Fly north from Olderion and scan with R2."},
    AirshipPlace{2110,ancient_kind,"Radar treasure, first round: Magicite, in the north of Zoldaad's lands. Scan with R2 north of the Imperial Capital."},
    AirshipPlace{2190,ancient_kind,"Radar treasure, first round: Berserker Ring, at the northern tip of Pharm, beyond the Abandoned Cabin. Scan with R2."},
    AirshipPlace{2130,ancient_kind,"Radar treasure, first round: Spell Jacket, south of Mysidia. Fly south from the city and scan with R2."},
    AirshipPlace{2017,ancient_kind,"Radar treasure, second round: Magicite Cryst, northeast of Grandshelt, the Royal Capital. Scan with R2."},
    AirshipPlace{2170,ancient_kind,"Radar treasure, second round: High Caster, southwest of the Town of Sian. Scan with R2."},
    AirshipPlace{2110,ancient_kind,"Radar treasure, second round: Philosopher's Stone, in the bay south of Zoldaad. Scan with R2."},
    AirshipPlace{2140,ancient_kind,"Radar treasure, third round, at sea: Magicite Cryst, southeast of Mysidia, out from the Village of Sunioo. Needs the High-Power Generator, 60,000 gil from a Merchant Ship in chapter 8."},
    AirshipPlace{2170,ancient_kind,"Radar treasure, third round, at sea: Dark Rosary, east of Pharm, between two continents."},
    AirshipPlace{2180,ancient_kind,"Radar treasure, third round, at sea: Evil Eye, west of Mysidia, out from Lake Ryusei."},
    AirshipPlace{2020,ancient_kind,"Radar treasure, third round, at sea: Mastery Pendant, northeast of the Village of Kol."},
    // oni28 (TheBlindOni): side quests that give Visions, and Gilgamesh (games.gg, videogameschronicle.com, allthings.how).
    AirshipPlace{2060,vision_kind,"Aileen, from Forger of Wills. After first boarding the airship, talk to the Gossiping Girl in Dilmagia. Then talk to Aileen at the Dilmagia Shipyard; ask the Military Engineer at Dilmagia's weapon shop, the Affable Woman in the Village of Kol and the Former Rebel in the Rebel Hideout; then answer Aileen's three questions."},
    AirshipPlace{2110,vision_kind,"Amelia, part 1, Token Legacy. After the Nameless Ruins story event, sleep at any inn to start it. Talk to the Info Dealer in the Zoldaad Slums, take the train from Capital Station to Kellis Station and examine both objective points, then talk to Shera at Zoldaad Castle."},
    AirshipPlace{2110,vision_kind,"Amelia, part 2, Errand's End. After Token Legacy, examine The Drofox Gazette Vol. 4 board at the Zoldaad Imperial Hotel. Talk to Shera at Zoldaad Castle, find Amelia near the Olderion Inn, then on the rock bridge above the Waterfall Way save point, then go back to the Gazette board. Track it and Side Quests guides each step."},
    AirshipPlace{2030,vision_kind,"Charlotte, from The Shield of the Weak, chapter 7. Talk to Charlotte at Grandport Harbor. Talk to two marked people and examine the marked shelf in Grandshelt Castle, beat the hooded men at Kolobos Ruins with Thunder, talk to the Mother at the Cavern of Swords and beat the Magitek Weapon, then talk to Charlotte in front of Grandshelt Castle."},
    AirshipPlace{2170,vision_kind,"Ayaka, from The Admirable Apprentice, chapter 7, once the story sends you to Mt. Reizan. Talk to Ayaka in Sian. Visit the first room of Waterfall Way, fly into the fire vortex by the Zoldaad volcano to Infernal Hollow and beat the Ashasaur, visit Mt. Thunderclap, then go back to Ayaka."},
    AirshipPlace{3100,vision_kind,"Gilgamesh, the talk he needs first. He appears on the airship only after you've talked to him in Waterfall Way, in the area 1 corridor on the third floor. Guides place him there during the chapter 3 story; if he's gone, you may already have talked to him."},
    AirshipPlace{2040,vision_kind,"Gilgamesh, Battle at the Big Bridge. After the Sunioo story, when battle music plays on the airship deck, talk to him there and win, level 40. Then take him to four bridges: northeast Zoldaad, northeast Dilmagia, south of Waterfall Way and near Mozul Station. Last, the Kolobos Bridge north of Felicitas: choose to cross with him and win, level 45, for the Genji Armor."}};
// oni32 (TheBlindOni): Tablet Shards by place (thegameswiki.com counts, 99 in all). maps: the place's
// map ids; the first with a world-map entrance is where the airship goes.
struct ShardPlace { const char* name; int count; std::array<int,6> maps; const char* note=""; };
constexpr std::array shard_places{
    ShardPlace{"Grandshelt, the Royal Capital",2,{2010,2011,2013,2015,2016,2017}," One is in the Colosseum district once it reopens."},
    ShardPlace{"Village of Kol",1,{2020}},
    ShardPlace{"Town of Felicitas",2,{2040}},
    ShardPlace{"Kolobos Ruins",2,{3040}},
    ShardPlace{"Grandport Harbor",2,{2030,10045}},
    ShardPlace{"Siren's Tower",3,{3030}},
    ShardPlace{"Cavern of Swords",1,{3031}},
    ShardPlace{"Dilmagia",2,{2060}},
    ShardPlace{"Dilmagia Shipyard",2,{2061}},
    ShardPlace{"Mt. Thunderclap",3,{3050}," One is reached through the separate entrance near the Sanctum of Light."},
    ShardPlace{"Dwarven Forge",2,{2050}," One is in the mine to the west, once its stairs open."},
    ShardPlace{"Mobliz Shipyard",3,{3060,3061,3062}},
    ShardPlace{"Wind Shrine",3,{3070}},
    ShardPlace{"Olderion",4,{2070}},
    ShardPlace{"Cave of Waters",3,{3080}," One appears on the return trip, after the water falls."},
    ShardPlace{"Waterfall Way",3,{3100}},
    ShardPlace{"Town of Amore",2,{2090}},
    ShardPlace{"Water Shrine",3,{3110,3111}},
    ShardPlace{"Mozul Station",1,{2100}},
    ShardPlace{"Capital Station",1,{2102}},
    ShardPlace{"Kellis Station",0,{2101}},
    ShardPlace{"Zoldaad, the Imperial Capital",3,{2110,2111,2112,2113,2114}," One is in the Residential District on a later visit."},
    ShardPlace{"Underground Tunnel",2,{3140}},
    ShardPlace{"Rebel Hideout",2,{2120}},
    ShardPlace{"Weapons Factory",2,{3130,3131}},
    ShardPlace{"Zoldaad Dungeon",2,{3150}},
    ShardPlace{"Zoldaad Castle",2,{3160,5100}},
    ShardPlace{"Town of Sian",1,{2170}},
    ShardPlace{"Mysidia",3,{2130,5197}},
    ShardPlace{"Arcane Library",2,{3190}," One is in the forbidden wing."},
    ShardPlace{"Village of Sunioo",2,{2140}},
    ShardPlace{"Nameless Ruins",2,{3180}},
    ShardPlace{"Fina's Psyche",4,{3210,3211,3212,5195}," One appears only on the return visit, after the new bridge."},
    ShardPlace{"Tower of Mysidia",4,{3200}},
    ShardPlace{"Gaberada, the Undertown",1,{2150}},
    ShardPlace{"Research Center Ruins",3,{3220,5156}},
    ShardPlace{"Rugged Mountain Path",2,{3230}},
    ShardPlace{"Town of Duggle",1,{2160}},
    ShardPlace{"Gronoa Shrine",3,{3240}},
    ShardPlace{"Sanctissimus Shrine",2,{3250}},
    ShardPlace{"Mt. Reizan",2,{3260}},
    ShardPlace{"Lake Ryusei",1,{2180}},
    ShardPlace{"Forest Path",2,{3271}," One appears after the story scenes there."},
    ShardPlace{"Wandering Lands",2,{3270,3272,5180,5181}},
    ShardPlace{"Crystal Tower",3,{3280,3281,5153,5154,5190,5191}},
    ShardPlace{"Dragon's Maw",1,{3010}," After the Rogue Magitek Weapon battle."},
};
// Places where you actually fought grind enemies, saved next to the mod.
// zones: the game's encounter zones (CPP_MapEncountCollision m_Id) the spot stands in (oni10).
struct FoundSpot { int kind; std::string enemy; Vec3 position; std::vector<int> zones; bool zones_known{}; };
std::vector<FoundSpot>& found_spots() {static std::vector<FoundSpot> spots;return spots;}
std::filesystem::path& found_spots_file() {static std::filesystem::path file;return file;}
int grind_kind(std::string name) {
    while(name.size()>2&&name[name.size()-2]==' '&&std::isupper(static_cast<unsigned char>(name.back())))name.resize(name.size()-2);
    if(name.find("Gil Snapper")!=std::string::npos)return gil_kind;
    if(name.starts_with("Metal ")||name.find("Tonberry")!=std::string::npos)return exp_kind;
    if(name.find("Cactuar")!=std::string::npos||name.find("Gigantuar")!=std::string::npos)return mrp_kind;
    return 0;
}
void load_found_spots(const std::filesystem::path& file) {
    found_spots_file()=file;
    std::ifstream in(file);
    std::string line;
    while(std::getline(in,line)) {
        std::istringstream row(line);
        FoundSpot spot;std::string kind;
        if(std::getline(row,kind,'\t')&&std::getline(row,spot.enemy,'\t')&&(row>>spot.position.x>>spot.position.y>>spot.position.z)) {
            spot.kind=std::atoi(kind.c_str());
            std::string zones;
            if(row>>zones&&zones.starts_with("z:")) {
                spot.zones_known=true;
                std::istringstream list(zones.substr(2));
                for(std::string id;std::getline(list,id,',');)if(!id.empty())spot.zones.push_back(std::atoi(id.c_str()));
            }
            if(spot.kind>=exp_kind&&spot.kind<=gil_kind)found_spots().push_back(std::move(spot));
        }
    }
}
// Called at each new battle on the world map with the enemies' names.
void record_found_spot(const std::string& enemy,Vec3 position,double scale,const std::vector<int>& zones,bool zones_known) {
    const int kind=grind_kind(enemy);
    if(!kind)return;
    std::string base=enemy;
    while(base.size()>2&&base[base.size()-2]==' '&&std::isupper(static_cast<unsigned char>(base.back())))base.resize(base.size()-2);
    // Every battle start is a sample (oni9): encounter tables follow the ground underfoot, so a
    // few metres or a ledge away can be a different table. Keep points 12 m apart, 30 an enemy.
    int same=0;
    for(auto& spot:found_spots()) {
        if(spot.enemy!=base)continue;
        ++same;
        if(std::hypot(spot.position.x-position.x,spot.position.y-position.y)<=12.*scale&&
           std::abs(spot.position.z-position.z)<=1.5*scale) {
            if(!spot.zones_known&&zones_known){spot.zones=zones;spot.zones_known=true;}
            return;
        }
    }
    if(same>=30)return;
    found_spots().push_back({kind,base,position,zones,zones_known});
    std::string zone_text;
    for(const int id:zones)zone_text+=(zone_text.empty()?"":",")+std::to_string(id);
    log("GRIND found "+base+" at "+std::to_string(position.x)+","+std::to_string(position.y)+","+std::to_string(position.z)+
        " zones="+(zones_known?zone_text:std::string("unknown")));
    if(found_spots_file().empty())return;
    std::ofstream out(found_spots_file(),std::ios::app);
    out<<kind<<'\t'<<base<<'\t'<<position.x<<' '<<position.y<<' '<<position.z;
    if(zones_known)out<<" z:"<<zone_text;
    out<<'\n';
}
// Espers you've won, saved next to the mod (EspersObtained.txt, one name a line).
constexpr std::array esper_names{"Titan","Ifrit","Leviathan","Shiva","Odin","Bahamut","Sephiroth"};
std::set<std::string>& obtained_espers() {static std::set<std::string> names;return names;}
std::filesystem::path& obtained_espers_file() {static std::filesystem::path file;return file;}
// An Esper entry's label starts with the Esper's name.
bool esper_obtained(std::string_view label) {
    for(const auto& name:obtained_espers())if(label.starts_with(name)&&label.size()>name.size()&&label[name.size()]=='.')return true;
    return false;
}
void load_obtained_espers(const std::filesystem::path& file) {
    obtained_espers_file()=file;
    std::ifstream in(file);
    for(std::string line;std::getline(in,line);) {
        while(!line.empty()&&(line.back()=='\r'||line.back()==' '))line.pop_back();
        if(!line.empty())obtained_espers().insert(line);
    }
}
void record_obtained_esper(const std::string& name) {
    if(!obtained_espers().insert(name).second)return;
    log("ESPER obtained "+name);
    if(obtained_espers_file().empty())return;
    std::ofstream(obtained_espers_file(),std::ios::app)<<name<<'\n';
}
// oni32 (TheBlindOni): "we want the visions we get to drop off". Visions you have, saved next to the
// mod (VisionsObtained.txt). The game's Vision list reads "Amelia. MR. 9..." for one you own.
constexpr std::array vision_names{"Aileen","Amelia","Charlotte","Ayaka","Wilhelm","Victoria","Gilgamesh"};
std::mutex& visions_lock() {static std::mutex value;return value;}
std::set<std::string>& obtained_visions() {static std::set<std::string> names;return names;}
std::filesystem::path& obtained_visions_file() {static std::filesystem::path file;return file;}
bool vision_obtained(std::string_view label) {
    std::lock_guard guard(visions_lock());
    for(const auto& name:obtained_visions())if(label.starts_with(name)&&label.size()>name.size()&&label[name.size()]==',')return true;
    return false;
}
void load_obtained_visions(const std::filesystem::path& file) {
    std::lock_guard guard(visions_lock());
    obtained_visions_file()=file;
    std::ifstream in(file);
    for(std::string line;std::getline(in,line);) {
        while(!line.empty()&&(line.back()=='\r'||line.back()==' '))line.pop_back();
        if(!line.empty())obtained_visions().insert(line);
    }
}
std::atomic<bool>& obtained_pending() {static std::atomic<bool> value{false};return value;}
void notice_speech(const std::string& text) {
    if(text.starts_with("You obtained"))obtained_pending()=true;
    for(const char* name:vision_names) {
        const std::string n=name;
        if(!text.starts_with(n+". MR. ")&&text.find(n+" is currently equipped by")==std::string::npos)continue;
        std::lock_guard guard(visions_lock());
        if(!obtained_visions().insert(n).second)return;
        log("VISION obtained "+n);
        if(!obtained_visions_file().empty())std::ofstream(obtained_visions_file(),std::ios::app)<<n<<'\n';
        return;
    }
}
// The Esper in the current battle, if any; a shown result page means it was won.
std::string& esper_in_battle() {static std::string name;return name;}
void append_hidden_places(UObject* pawn,std::vector<NativeMapMarker>& markers,std::string_view only_id) {
    const auto exits=capture_world_exits(pawn,true);
    std::vector<NativeMapMarker> hidden;
    const auto add=[&](std::string id,std::string label,Vec3 position,UObject* actor,int kind,bool fly_in=false) {
        if(!only_id.empty()&&id!=only_id)return;
        NativeMapMarker marker;
        if(!label.empty()&&label.back()=='.')label.pop_back();
        marker.id=std::move(id);marker.label=std::move(label);marker.actor=actor;marker.position=position;
        marker.hidden=true;marker.hidden_kind=kind;marker.flight_interaction=fly_in;
        hidden.push_back(std::move(marker));
    };
    {
        // oni28: Merchant Ships move, so each read gives their current place. Trade from the airship.
        const auto ships=capture_merchant_ships(pawn);
        for(std::size_t i=0;i<ships.size();++i)
            add("hidden:ship:"+std::to_string(i),trf("Merchant Ship {0}. Sells the Ancient Cloak, 40,000 gil, and the Ancient Tome, "
                "45,000 gil, from chapter 7; not every ship carries both. Fly up beside it and use the airship's Interact.",
                {std::to_string(i+1)}),ships[i].position,ships[i].actor,ancient_kind,true);
    }
    for(std::size_t i=0;i<airship_places.size();++i) {
        const auto& place=airship_places[i];
        if(place.kind==esper_kind&&esper_obtained(place.label))continue;
        if(place.kind==vision_kind&&vision_obtained(place.label))continue;
        for(const auto& exit:exits)if(place.exit?path(exit.actor)==place.exit:(exit.map_id>0&&exit.map_id==place.map)) {
            add("hidden:place:"+std::to_string(i),tr(place.label),exit.position,exit.actor,place.kind,place.exit!=nullptr);
            break;
        }
    }
    // oni32: Tablet Shards by place, with what the mod has seen there.
    for(std::size_t i=0;i<shard_places.size();++i) {
        const auto& place=shard_places[i];
        if(!place.count)continue;
        int seen=0,collected=0;
        for(const int map:place.maps)if(map>0){const auto [s,c]=tablet_shards_seen(map);seen+=s;collected+=c;}
        if(seen>=place.count&&collected>=seen)continue;
        std::string status;
        if(!seen)status=" Not checked with the mod yet; Objects lists any still on the ground when you're there.";
        else if(seen<place.count)status=" "+std::to_string(seen-collected)+" still on the ground of the "+std::to_string(seen)+
            " the mod has seen so far.";
        else status=" "+std::to_string(seen-collected)+" still on the ground.";
        for(const auto& exit:exits)
            if(exit.map_id>0&&std::find(place.maps.begin(),place.maps.end(),exit.map_id)!=place.maps.end()) {
                add("hidden:shards:"+std::to_string(i),"Tablet Shards, "+std::string(place.name)+": "+std::to_string(place.count)+
                    (place.count==1?" here.":" here.")+status+place.note,exit.position,exit.actor,ancient_kind);
                break;
            }
    }
    // oni13: say once which places have no world-map entrance loaded (Whirlpool Hollow's
    // whirlpool may not be an ordinary exit).
    static bool listed=false;
    if(!listed&&only_id.empty()&&!exits.empty()) {
        listed=true;
        std::string ids,missing;
        for(const auto& exit:exits)ids+=std::to_string(exit.map_id)+" ";
        for(const auto& place:airship_places)
            if(std::none_of(exits.begin(),exits.end(),[&](const WorldExit& exit){return exit.map_id==place.map;}))
                missing+=std::to_string(place.map)+" ";
        log("NAV world exits maps="+ids+"missing places="+missing);
    }
    const bool flying=native_airship(pawn);
    const auto spatial=story_spatial_context(pawn);
    const double scale=spatial&&spatial->world_to_metres>0?spatial->world_to_metres:100.;
    for(std::size_t i=0;i<found_spots().size();++i) {
        const auto& spot=found_spots()[i];
        // From the air one entry per enemy and area is enough; on foot every point counts.
        if(flying&&std::any_of(found_spots().begin(),found_spots().begin()+static_cast<std::ptrdiff_t>(i),[&](const FoundSpot& other) {
               return other.enemy==spot.enemy&&std::hypot(other.position.x-spot.position.x,other.position.y-spot.position.y)<=150.*scale;}))
            continue;
        // The nearest entrance stands in as the guide's actor; the spot is the position.
        UObject* proxy=nullptr;double best=0;
        for(const auto& exit:exits) {
            const double d=std::hypot(exit.position.x-spot.position.x,exit.position.y-spot.position.y);
            if(!proxy||d<best){proxy=exit.actor;best=d;}
        }
        if(!proxy)continue;
        add("hidden:found:"+std::to_string(i),trf("Confirmed: {0}, right where you fought one.",{spot.enemy}),spot.position,proxy,spot.kind);
    }
    static bool logged=false;
    if(!logged&&only_id.empty()){logged=true;log("NAV airship lists "+std::to_string(hidden.size())+" entries from "+
        std::to_string(exits.size())+" world exits and "+std::to_string(found_spots().size())+" found spots");}
    for(auto& marker:hidden)markers.push_back(std::move(marker));
}
// Search points around a place: the place itself, then rings farther out.
std::vector<Vec3> landing_search_points(Vec3 anchor,double scale) {
    std::vector<Vec3> points{anchor};
    for(const double metres:{35.,70.,110.,160.,220.}) {
        const int count=metres<100.?8:12;
        for(int i=0;i<count;++i) {
            const double angle=6.283185307179586*i/count;
            points.push_back({anchor.x+std::cos(angle)*metres*scale,anchor.y+std::sin(angle)*metres*scale,anchor.z});
        }
    }
    return points;
}
// oni14: the game's own airship landing points (CPP_MapAirShipLandingPoint). Every world-map
// entrance names one (CPP_MapTransitionTrigger.m_LandingAirShipPointId); the airship can land
// there. A place without one uses the nearest point within 250 m.
struct LandingPoint { int id{-1}; Vec3 position; };
std::vector<LandingPoint> game_landing_points(UObject* pawn) {
    std::vector<LandingPoint> points;
    auto* world=actor_world(pawn);
    std::set<UObject*> seen;
    for(const auto* name:{L"CPP_MapAirShipLandingPoint",L"BP_MapAirShipLandingPoint_C"})
        for(auto* actor:find(name)) {
            if(!valid(actor)||!seen.insert(actor).second||actor_world(actor)!=world||
               !is(actor,L"/Script/mucha.CPP_MapAirShipLandingPoint"))continue;
            const auto position=getter<Vec3>(actor,L"K2_GetActorLocation");
            if(!position||!finite(*position))continue;
            points.push_back({read<int>(actor,L"m_Id",L"IntProperty").value_or(-1),*position});
        }
    static bool logged=false;
    if(!logged&&!points.empty()) {
        logged=true;
        log("NAV landing points "+std::to_string(points.size()));
        for(const auto& point:points)log("NAV landing point id="+std::to_string(point.id)+" at="+coordinates(point.position));
    }
    return points;
}
std::optional<Vec3> game_landing_point(UObject* pawn,const NativeMapMarker& destination,double scale) {
    // destination: id, position and actor (the entrance, or a stand-in for spots and zones).
    const auto points=game_landing_points(pawn);
    if(points.empty())return std::nullopt;
    const bool entrance=destination.id.starts_with("hidden:place:")||destination.id.starts_with("exit:")||!destination.hidden;
    if(entrance&&valid(destination.actor)&&is(destination.actor,L"/Script/mucha.CPP_MapTransitionTrigger"))
        if(const auto id=read<int>(destination.actor,L"m_LandingAirShipPointId",L"IntProperty");id&&*id>=0)
            for(const auto& point:points)if(point.id==*id) {
                log("NAV landing point for "+destination.id+" id="+std::to_string(*id)+" at="+coordinates(point.position));
                return point.position;
            }
    const LandingPoint* best=nullptr;double nearest=0;
    for(const auto& point:points) {
        const double d=std::hypot(point.position.x-destination.position.x,point.position.y-destination.position.y);
        if(!best||d<nearest){best=&point;nearest=d;}
    }
    if(!best||nearest>250.*scale)return std::nullopt;
    log("NAV landing point for "+destination.id+" nearest id="+std::to_string(best->id)+" "+std::to_string(nearest/scale)+" m away");
    return best->position;
}
// ---- TheBlindOni: the game's own encounter zones (oni10) ----
// Random battles come from CPP_MapEncountCollision zones (each with an m_Id and an m_Priority)
// placed over the world map. A grind enemy belongs to the zone you fought it in, so the whole
// zone is good ground, not just the point you stood on.
struct EncounterZone { UObject* actor{}; int id{-1}; int priority{}; ActivationBox box; int shape{}; };
std::vector<EncounterZone> capture_encounter_zones(UObject* pawn) {
    std::vector<EncounterZone> zones;
    auto* world=actor_world(pawn);
    if(!world)return zones;
    std::vector<UObject*> actors;
    for(auto* storage:find(L"CPP_MapEncountStorage"))
        for(auto* actor:array<UObject*>(storage,L"m_EncountCollisionList"))actors.push_back(actor);
    for(auto* actor:find(L"CPP_MapEncountCollision"))actors.push_back(actor);
    std::set<UObject*> seen;
    for(auto* actor:actors) {
        if(!valid(actor)||!seen.insert(actor).second||actor_world(actor)!=world||
           !is(actor,L"/Script/mucha.CPP_MapEncountCollision"))continue;
        EncounterZone zone;zone.actor=actor;
        zone.id=read<int>(actor,L"m_Id",L"IntProperty").value_or(-1);
        zone.priority=read<int>(actor,L"m_Priority",L"IntProperty").value_or(0);
        auto* shape=object(actor,L"m_pRootShapeComponent");
        if(!valid(shape))continue;
        const auto center=getter<Vec3>(shape,L"K2_GetComponentLocation");
        if(!center||!finite(*center))continue;
        if(is(shape,L"/Script/Engine.BoxComponent")) {
            const auto extent=getter<Vec3>(shape,L"GetScaledBoxExtent");
            const auto rotation=getter<Vec3>(shape,L"K2_GetComponentRotation");
            if(!extent||!rotation||!finite(*extent))continue;
            zone.shape=1;zone.box={*center,*extent,rotation->y};
        } else if(is(shape,L"/Script/Engine.SphereComponent")) {
            const auto radius=getter<float>(shape,L"GetScaledSphereRadius");
            if(!radius||!std::isfinite(*radius))continue;
            zone.shape=2;zone.box={*center,{*radius,*radius,*radius},0};
        } else if(is(shape,L"/Script/Engine.CapsuleComponent")) {
            const auto radius=getter<float>(shape,L"GetScaledCapsuleRadius");
            const auto half=getter<float>(shape,L"GetScaledCapsuleHalfHeight");
            if(!radius||!half)continue;
            zone.shape=3;zone.box={*center,{*radius,*radius,*half},0};
        } else {
            static std::set<std::wstring> logged;
            const auto type=path(shape->GetClassPrivate());
            if(logged.insert(type).second)log("ZONE unsupported shape "+utf8(type));
            continue;
        }
        zones.push_back(zone);
    }
    return zones;
}
bool zone_contains(const EncounterZone& zone,Vec3 point) {
    const double dx=point.x-zone.box.center.x,dy=point.y-zone.box.center.y,dz=point.z-zone.box.center.z;
    const auto& h=zone.box.half_extent;
    if(zone.shape==2)return dx*dx+dy*dy+dz*dz<=h.x*h.x;
    if(zone.shape==3)return std::hypot(dx,dy)<=h.x&&std::abs(dz)<=h.z;
    const double a=-zone.box.yaw_degrees*3.141592653589793/180.;
    const double lx=dx*std::cos(a)-dy*std::sin(a),ly=dx*std::sin(a)+dy*std::cos(a);
    return std::abs(lx)<=h.x&&std::abs(ly)<=h.y&&std::abs(dz)<=h.z;
}
// The zones in the current world, refreshed every few seconds (they're level actors).
void remember_zones(const std::vector<EncounterZone>& zones);
const std::vector<EncounterZone>& world_encounter_zones(UObject* pawn) {
    static std::vector<EncounterZone> zones;
    static UObject* world=nullptr;
    static ULONGLONG sampled=0;
    auto* current=actor_world(pawn);
    const auto now=GetTickCount64();
    if(current!=world||now-sampled>=5000) {
        const bool changed=current!=world;
        world=current;sampled=now;
        zones=capture_encounter_zones(pawn);
        (void)changed;
        remember_zones(zones);
        // Log each zone once as it streams in, so test logs show the real zone layout.
        static std::set<UObject*> logged;
        static int lines=0;
        for(const auto& zone:zones)if(lines<3000&&logged.insert(zone.actor).second) {
            ++lines;
            log("ZONE id="+std::to_string(zone.id)+" priority="+std::to_string(zone.priority)+
                " shape="+std::to_string(zone.shape)+" center="+coordinates(zone.box.center)+
                " half="+coordinates(zone.box.half_extent)+" yaw="+std::to_string(zone.box.yaw_degrees)+
                " actor="+utf8(path(zone.actor)));
        }
    }
    return zones;
}
std::vector<int> zones_at(UObject* pawn,Vec3 point) {
    std::vector<int> ids;
    for(const auto& zone:world_encounter_zones(pawn))if(zone_contains(zone,point))ids.push_back(zone.id);
    std::sort(ids.begin(),ids.end());
    ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    return ids;
}
// Zones seen in earlier sessions, saved next to the mod (EncounterZones.tsv), so the lists can
// offer them from anywhere: the world map only loads the zones near you.
std::vector<EncounterZone>& known_zones() {static std::vector<EncounterZone> zones;return zones;}
std::filesystem::path& known_zones_file() {static std::filesystem::path file;return file;}
void load_known_zones(const std::filesystem::path& file) {
    known_zones_file()=file;
    std::ifstream in(file);
    EncounterZone zone;
    while(in>>zone.id>>zone.shape>>zone.box.center.x>>zone.box.center.y>>zone.box.center.z>>
          zone.box.half_extent.x>>zone.box.half_extent.y>>zone.box.half_extent.z>>zone.box.yaw_degrees)known_zones().push_back(zone);
}
void remember_zones(const std::vector<EncounterZone>& zones) {
    for(const auto& zone:zones) {
        if(std::any_of(known_zones().begin(),known_zones().end(),[&](const EncounterZone& known) {
               return known.id==zone.id&&std::hypot(known.box.center.x-zone.box.center.x,known.box.center.y-zone.box.center.y)<1.;}))continue;
        auto copy=zone;copy.actor=nullptr;
        known_zones().push_back(copy);
        if(known_zones_file().empty())continue;
        std::ofstream out(known_zones_file(),std::ios::app);
        out<<zone.id<<' '<<zone.shape<<' '<<zone.box.center.x<<' '<<zone.box.center.y<<' '<<zone.box.center.z<<' '<<
            zone.box.half_extent.x<<' '<<zone.box.half_extent.y<<' '<<zone.box.half_extent.z<<' '<<zone.box.yaw_degrees<<'\n';
    }
}
// A zone's m_Id is region digit, field number, then a two-digit box number: 81201 is Gronoa
// (region 8) field 12, box 1; 7500 is Mysidia (7) field 5. The field numbers match meowdb's
// game-file encounter tables, which give each enemy's rate per field.
struct GrindField { int field; int kind; const char* enemy; const char* label; };
constexpr std::array grind_fields{
    GrindField{811,mrp_kind,"Gigantuar","Gigantuar ground, Gronoa field 11. About 1 fight in 4, the best in Gronoa. 600 MRP each, weak to Ice and Water."},
    GrindField{812,mrp_kind,"Gigantuar","Gigantuar ground, Gronoa field 12. About 1 fight in 10. 600 MRP each, weak to Ice and Water."},
    GrindField{87,mrp_kind,"Gigantuar","Gigantuar ground, Gronoa field 7. About 1 fight in 20."},
    GrindField{98,mrp_kind,"Gigantuar","Gigantuar ground, Pharm field 8, the islet past Dragon’s Maw. About 1 fight in 3."},
    GrindField{75,gil_kind,"Gil Snapper","Gil Snapper ground, Mysidia field 5. About 1 fight in 3. A small patch, about 3 by 6 metres. 13,000 gil each, weak only to Ice."},
    GrindField{76,exp_kind,"Metal Cactuar","Metal Cactuar ground, Mysidia field 6, where you've been winning them."}};
const GrindField* grind_field(int zone_id) {
    for(const auto& field:grind_fields)if(field.field==zone_id/100)return &field;
    return nullptr;
}
// Spots saved before zones were known get theirs from their position.
void fill_found_spot_zones(UObject* pawn,Vec3 feet) {
    if(world_encounter_zones(pawn).empty())return;
    // The world map streams in pieces; only trust zones for spots near you.
    for(auto& spot:found_spots())if(!spot.zones_known&&std::hypot(spot.position.x-feet.x,spot.position.y-feet.y)<=15000.) {
        spot.zones=zones_at(pawn,spot.position);
        spot.zones_known=true;
        std::string text;
        for(const int id:spot.zones)text+=(text.empty()?"":",")+std::to_string(id);
        log("ZONE spot "+spot.enemy+" at "+coordinates(spot.position)+" zones="+text);
    }
}
// Short soft chimes, made once: rising when you step onto grind ground, falling when you leave.
const std::vector<char>& grind_chime(bool entering) {
    static const auto make=[](bool up) {
        constexpr int rate=22050;
        std::vector<short> samples;
        const double first=up?659.25:880.,second=up?880.:659.25;
        for(const double tone:{first,second}) {
            const int count=rate*11/100;
            for(int i=0;i<count;++i) {
                const double t=static_cast<double>(i)/rate;
                const double envelope=std::min(1.,i/220.)*std::min(1.,(count-i)/900.);
                samples.push_back(static_cast<short>(std::sin(6.283185307179586*tone*t)*envelope*7000.));
            }
        }
        std::vector<char> wav(44+samples.size()*2);
        auto put=[&](std::size_t at,std::uint32_t value,int bytes){for(int i=0;i<bytes;++i)wav[at+i]=static_cast<char>((value>>(8*i))&0xff);};
        std::memcpy(wav.data(),"RIFF",4);put(4,static_cast<std::uint32_t>(wav.size()-8),4);std::memcpy(wav.data()+8,"WAVEfmt ",8);
        put(16,16,4);put(20,1,2);put(22,1,2);put(24,rate,4);put(28,rate*2,4);put(32,2,2);put(34,16,2);
        std::memcpy(wav.data()+36,"data",4);put(40,static_cast<std::uint32_t>(samples.size()*2),4);
        std::memcpy(wav.data()+44,samples.data(),samples.size()*2);
        return wav;
    };
    static const auto rising=make(true),falling=make(false);
    return entering?rising:falling;
}
// The game's own grind zones as list entries (oni11). From the airship, one entry per field:
// its biggest box. On foot, every box.
void append_zone_places(UObject* pawn,std::vector<NativeMapMarker>& markers,std::string_view only_id,bool flying) {
    const auto exits=capture_world_exits(pawn);
    std::map<int,std::size_t> best;
    for(std::size_t i=0;i<known_zones().size();++i) {
        const auto& zone=known_zones()[i];
        if(!grind_field(zone.id))continue;
        if(!flying){best[static_cast<int>(i)+100000]=i;continue;}
        const auto field=zone.id/100;
        const auto area=[&](std::size_t at){return known_zones()[at].box.half_extent.x*known_zones()[at].box.half_extent.y;};
        if(!best.contains(field)||area(i)>area(best[field]))best[field]=i;
    }
    for(const auto& [key,i]:best) {
        const auto& zone=known_zones()[i];
        const auto* field=grind_field(zone.id);
        auto id="hidden:zone:"+std::to_string(i);
        if(!only_id.empty()&&id!=only_id)continue;
        UObject* proxy=nullptr;double nearest=0;
        for(const auto& exit:exits) {
            const double d=std::hypot(exit.position.x-zone.box.center.x,exit.position.y-zone.box.center.y);
            if(!proxy||d<nearest){proxy=exit.actor;nearest=d;}
        }
        if(!proxy)continue;
        NativeMapMarker marker;
        marker.id=std::move(id);marker.label=tr(field->label);
        if(!marker.label.empty()&&marker.label.back()=='.')marker.label.pop_back();
        marker.actor=proxy;marker.position={zone.box.center.x,zone.box.center.y,zone.box.center.z-zone.box.half_extent.z/2};
        marker.hidden=true;marker.hidden_kind=field->kind;
        markers.push_back(std::move(marker));
    }
}
// A chime when you step onto ground whose zone has given you a grind enemy, another when you leave.
void grind_ground_update(UObject* field) {
    static bool inside=false;
    static UObject* world=nullptr;
    static ULONGLONG sampled=0;
    const auto now=GetTickCount64();
    if(now-sampled<300)return;
    sampled=now;
    if(actor_world(field)!=world){world=actor_world(field);inside=false;}
    const auto position=tracked_actor_position(field);
    if(!position)return;
    fill_found_spot_zones(field,*position);
    const auto here=zones_at(field,*position);
    std::string enemies;
    std::set<std::string> named;
    for(const auto& spot:found_spots()) {
        if(spot.kind<exp_kind||spot.kind>gil_kind||spot.zones.empty())continue;
        if(std::none_of(spot.zones.begin(),spot.zones.end(),[&](int id){return std::find(here.begin(),here.end(),id)!=here.end();}))continue;
        if(named.insert(spot.enemy).second)enemies+=(enemies.empty()?"":", ")+spot.enemy;
    }
    for(const int id:here)if(const auto* field=grind_field(id);field&&named.insert(field->enemy).second)
        enemies+=(enemies.empty()?"":", ")+std::string(field->enemy);
    const bool now_inside=!enemies.empty();
    if(now_inside==inside)return;
    inside=now_inside;
    std::string ids;
    for(const int id:here)ids+=(ids.empty()?"":",")+std::to_string(id);
    log(std::string("ZONE grind ground ")+(inside?"enter":"leave")+" zones="+ids+" enemies="+enemies);
    PlaySoundW(reinterpret_cast<LPCWSTR>(grind_chime(inside).data()),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT);
    haptics::grind(inside);
}
void append_flight_exits(UObject* pawn,std::vector<NativeMapMarker>& markers,std::string_view only_id) {
    static bool logged=false;
    if(!logged&&only_id.empty()) {
        logged=true;
        int destinations=0,side=0,other=0;
        for(const auto& marker:markers)(marker.side_quest?side:marker.destination?destinations:other)++;
        log("NAV flight map pins destinations="+std::to_string(destinations)+" side_quests="+std::to_string(side)+
            " markers="+std::to_string(other));
    }
    const auto spatial=story_spatial_context(pawn);
    const double scale=spatial&&spatial->world_to_metres>0?spatial->world_to_metres:100.;
    std::set<int> seen;
    std::vector<NativeMapMarker> added;
    for(const auto& exit:capture_world_exits(pawn)) {
        if(exit.map_id<0||!seen.insert(exit.map_id).second)continue;
        const auto id="exit:"+std::to_string(exit.map_id);
        if(!only_id.empty()&&id!=only_id)continue;
        auto title=std::string(localized_map_title(exit.map_id,current_language()));
        if(title.empty())continue;
        // A pin the map already shows for this place wins.
        if(std::any_of(markers.begin(),markers.end(),[&](const NativeMapMarker& marker) {
               return marker.destination&&std::hypot(marker.position.x-exit.position.x,marker.position.y-exit.position.y)<=60.*scale;}))
            continue;
        NativeMapMarker marker;
        marker.id=id;marker.label=std::move(title);marker.actor=exit.actor;marker.position=exit.position;marker.destination=true;
        added.push_back(std::move(marker));
    }
    for(auto& marker:added)markers.push_back(std::move(marker));
}
std::vector<NativeMapMarker> UnrealReader::navigation_markers(UObject* pawn,std::string_view only_id) {
    const bool flying=native_airship(pawn);
    std::optional<NativeMapMarker> encounter;
    if(!flying&&!thunderclap_esper_id_.empty()&&(only_id.empty()||only_id==thunderclap_esper_id_)) {
        encounter=capture_thunderclap_esper(pawn,thunderclap_esper_id_);
        if(encounter&&!only_id.empty())return {std::move(*encounter)};
    }
    auto markers=presented_map_markers(pawn,only_id,thunderclap_esper_id_,flying);
    // Optional guide locations, separate from native icons and never used
    // as walking goals. Both clearings were landed on in the Steam build.
    if(flying&&world_map(actor_world(pawn))) {
        const auto site=[&](std::string id,std::string label,Vec3 position) {
            if(label.ends_with('.'))label.pop_back();
            if(only_id.empty()||id==only_id)markers.push_back({std::move(id),std::move(label),nullptr,position});
        };
        site("landing:dirnado",tr("Dirnado. Cactuars for MRP."),{13612,-3330,0});
        site("landing:mysidia",tr("Mysidia. Snow island for EXP."),{-19200,-12000,0});
    }
    if(!flying&&only_id.empty()&&world_map(actor_world(pawn))) {
        std::erase_if(markers,[&](const NativeMapMarker& marker) {
            if(marker.interactable||!is(marker.actor,L"/Script/mucha.CPP_MapTransitionTrigger"))return false;
            const auto route=route_snapshot(pawn,marker.actor,marker.position,marker.side_quest,nullptr,
                marker.side_quest?quest_preview_path_id:0,false);
            return !route||(!route->snapshot.valid&&!route->activation_reached)||
                (marker.side_quest&&quest_approach_blocked(pawn,*route));
        });
    }
    if(encounter)markers.push_back(std::move(*encounter));
    // oni10: from the airship, every named world-map entrance is a Destination. Since oni6 the
    // map's own pins gave none, so Destinations, Map Markers and Side Quests were skipped.
    if(flying&&(only_id.empty()||only_id.starts_with("exit:")))append_flight_exits(pawn,markers,only_id);
    if(only_id.empty()||only_id.starts_with("hidden:")) {
        if(flying) {
            append_hidden_places(pawn,markers,only_id);
            append_zone_places(pawn,markers,only_id,true);
        } else if(world_map(actor_world(pawn))) {
            // On foot, only the places you can walk to from here.
            std::vector<NativeMapMarker> hidden;
            append_hidden_places(pawn,hidden,only_id);
            append_zone_places(pawn,hidden,only_id,false);
            // A route that stops short (a ledge, the other side of a cliff) doesn't count:
            // a few metres off can be a different set of enemies.
            const auto feet=tracked_actor_position(pawn);
            const auto here=feet?zones_at(pawn,*feet):std::vector<int>{};
            if(only_id.empty())std::erase_if(hidden,[&](const NativeMapMarker& marker) {
                const auto route=route_snapshot(pawn,marker.actor,marker.position,false,nullptr,0,false);
                if(!route)return true;
                if(route->activation_reached) {
                    // oni10: "At" a remembered spot only counts on its own ground: the same encounter
                    // zone, or within 1.5 m of its height (not a ledge above it).
                    if(!marker.id.starts_with("hidden:found:")||!feet)return false;
                    const auto index=static_cast<std::size_t>(std::atoi(marker.id.c_str()+13));
                    if(index<found_spots().size())for(const int id:found_spots()[index].zones)
                        if(std::find(here.begin(),here.end(),id)!=here.end())return false;
                    return std::abs(feet->z-marker.position.z)>150.;
                }
                return !route->snapshot.valid||route->snapshot.partial;
            });
            for(auto& marker:hidden)markers.push_back(std::move(marker));
        }
    }
    return markers;
}
resonance::unreal::UObject* UnrealReader::refresh_navigation_target(resonance::unreal::UObject* pawn) {
    active_target_.reset();
    navigation_target_reason_.clear();
    if(!valid(pawn)||target_id_.empty())return nullptr;
    const auto world=utf8(path(actor_world(pawn))),owner=utf8(path(pawn));
    // A Journal selection has no position. While travelling, resolve only
    // the verified live exit for the same tracked step on this leg.
    const bool quest_trip=navigation_category_==side_quests_category&&destination_leg_&&destination_leg_->quest;
    if(quest_trip&&capture_tracked_quest(pawn)!=destination_leg_->quest) {
        navigation_target_reason_="The tracked objective changed. Review Side Quests.";
        destination_leg_.reset();
        destination_excluded_.clear();
        return nullptr;
    }
    const bool quest_exit=quest_trip&&!destination_leg_->quest_exit.empty()&&
        target_id_==destination_leg_->quest->journal_id();
    if((marker_category(navigation_category_)||navigation_category_==regions_category)&&!quest_exit) {
        const auto markers=navigation_markers(pawn,target_id_);
        for(const auto& marker:markers) {
            if(marker.id!=target_id_)continue;
            if(navigation_category_==regions_category) {
                if(!marker.destination||!destination_region(marker.destination_map))continue;
            } else if(!ground_marker_matches(marker,navigation_category_))continue;
            if(!marker.side_quest&&thunderclap_esper_marker(marker.actor)) {
                thunderclap_esper_id_=marker.id;
                // The Esper pin represents the high trail region. Its centre
                // is in the air, so route to the live entrance to that trail.
                auto* gate=UObjectGlobals::StaticFindObject(thunderclap_high_gate);
                const auto exit=capture_story_exit_route(pawn,gate);
                if(!exit||exit->actor!=gate||exit->event_only||exit->destination_map!=3050||exit->destination_point!=1||
                   !thunderclap_high_entrance(gate)) {
                    navigation_target_reason_="The marker's trail entrance is unavailable.";
                    return nullptr;
                }
                const auto label=trf("{0}. {1}",{marker.label,exit->label});
                active_target_=KnownTarget{marker.id,world,owner,label,path(gate->GetClassPrivate()),exit->position};
                return gate;
            }
            const auto type=path(marker.actor->GetClassPrivate());
            active_target_=KnownTarget{marker.id,world,owner,marker.label,type,marker.position};
            return marker.actor;
        }
        if(navigation_category_==side_quests_category) {
            const auto quest=capture_tracked_quest(pawn);
            if(quest&&target_id_.starts_with(quest->prefix())) {
                navigation_target_reason_=journal_label(*quest)+". "+tr("Destination kept. Start guidance to find a route from here.");
                return nullptr;
            }
        }
        navigation_target_reason_="The map no longer shows this marker.";
        return nullptr;
    }
    if(story_target(target_id_)) {
        const auto& snapshot=story_.snapshot();
        if(!snapshot.ready||snapshot.map_id<0||snapshot.destination_epoch.empty()) {
            navigation_target_reason_=snapshot.unavailable_reason.empty()?"The current story destination could not be read.":snapshot.unavailable_reason;
            return nullptr;
        }
        if(snapshot.world!=world||snapshot.player!=owner)return nullptr;
        for(const auto& destination:story_destinations(snapshot))if(story_target_id(snapshot,destination)==target_id_) {
            if(!story_route_available(snapshot,destination)||!destination.actor_available||
               destination.actor_id.empty()||destination.actor_type.empty()) {
                navigation_target_reason_=destination.unavailable_reason;return nullptr;
            }
            for(auto* actor:find(destination.actor_type.c_str()))if(utf8(path(actor))==destination.actor_id) {
                if(actor_world(actor)!=actor_world(pawn))return nullptr;
                const bool opening=destination.id.find(":opening:")!=std::string::npos;
                std::optional<Vec3> leg_position;
                if(!destination.exit_source.empty()) {
                    auto* source=UObjectGlobals::StaticFindObject(destination.exit_source.c_str());
                    const auto route=capture_story_exit_route(pawn,source);
                    if(!route||route->actor!=actor||route->route_key!=destination.exit_route_key) {
                        navigation_target_reason_="The selected Story exit has changed. Choose the current destination.";
                        return nullptr;
                    }
                    leg_position=route->position;
                } else if(destination.castle_leg) {
                    const auto leg=capture_castle_leg(pawn);
                    if(!leg||leg->actor!=actor) {
                        navigation_target_reason_="The current castle doorway or passage has changed.";
                        return nullptr;
                    }
                    leg_position=leg->position;
                } else if(destination.mitra_leg) {
                    const auto leg=capture_mitra_leg(pawn);
                    if(!leg||leg->actor!=actor) {
                        navigation_target_reason_="The current Mitra passage has changed.";
                        return nullptr;
                    }
                    leg_position=leg->position;
                } else if(destination.transition_map) {
                    const auto section=capture_walking_section(pawn);
                    if(!section||section->id!=0) {
                        navigation_target_reason_="The current Battlefield walking section could not be verified.";
                        return nullptr;
                    }
                    if(active_section_exit(pawn,*section,*destination.transition_map,navigation_target_reason_)!=actor) {
                        if(navigation_target_reason_.empty())
                            navigation_target_reason_="The selected Battlefield exit has changed.";
                        return nullptr;
                    }
                } else if(opening||destination.event_trigger) {
                    const auto state=getter<unsigned char>(actor,L"GetGimmickCondition");
                    const auto collision=getter<bool>(actor,L"GetActorEnableCollision");
                    if(!state||!collision){navigation_target_reason_="The story trigger's current state could not be read.";return nullptr;}
                    if(*state!=0||!*collision)return nullptr;
                } else if(!story_actor_available(pawn,actor,destination.exit)) {
                    navigation_target_reason_=area_actor_unavailable_reason();return nullptr;
                }
                const bool story_step=destination.id.find("|step:")!=std::string::npos;
                const auto point=leg_position?leg_position:story_step?destination.position:tracked_actor_position(actor);
                if(!point||!finite(*point)){navigation_target_reason_="The story target's position could not be read.";return nullptr;}
                active_target_=KnownTarget{target_id_,world,owner,destination.label,destination.actor_type,*point};
                return actor;
            }
            return nullptr;
        }
        return nullptr;
    }
    stage="refresh area target";
    const auto current=capture_area_target(pawn,quest_exit?destination_leg_->quest_exit:target_id_);
    const auto summary=last_area_capture_summary();
    if(summary!=area_refresh_status_){area_refresh_status_=summary;log("NAV area refresh "+summary);}
    const auto report=area_capture_report();
    navigation_target_reason_=!report.unavailable_reason.empty()?report.unavailable_reason:
        report.unreadable[0]?report.first_issue[0]:std::string{};
    if(!current)return nullptr;
    target_type_=current->type;
    active_target_=KnownTarget{quest_exit?target_id_:current->snapshot.id,world,owner,current->snapshot.label,current->type,current->position};
    return current->actor;
}
bool nearby_navigation_target(UObject* pawn,UObject* target) {
    if(!valid(pawn)||!valid(target))return false;
    const auto units=array<UObject*>(pawn,L"m_InteractMapUnitList");
    const auto objects=array<UObject*>(pawn,L"m_pInteractMapGimmickList");
    return std::find(units.begin(),units.end(),target)!=units.end()||
        std::find(objects.begin(),objects.end(),target)!=objects.end();
}
namespace {
struct RowingTarget {
    ActivationBox box;
    bool can_disembark{};
};
std::optional<RowingTarget> rowing_target(UObject* pawn,const chapter_three::Crossing& crossing) {
    auto* world=actor_world(pawn);
    UObject* actor=nullptr;
    for(auto* item:find(crossing.landing?L"CPP_MapGimmick_Raft_GetOff":L"CPP_MapTransitionTrigger")) {
        if(actor_world(item)!=world||read<int>(item,L"m_UniqueId")!=crossing.actor)continue;
        if(actor)return {};
        actor=item;
    }
    if(!actor)return {};
    if(!crossing.landing) {
        const auto exit=capture_story_exit_route(pawn,actor);
        const auto box=capture_activation_box(actor);
        if(!exit||!box||exit->actor!=actor||exit->event_only||exit->destination_map!=crossing.map||
            exit->destination_point!=crossing.entry||read<unsigned char>(actor,L"m_IsAutoTransition")!=1)return {};
        return RowingTarget{*box};
    }
    UObject* component=nullptr;
    const auto name=L"."+std::wstring(crossing.landing);
    auto components=array<UObject*>(actor,L"m_GetOffBoxComponentList");
    components.push_back(object(actor,L"m_GetOffAreaBoxComponent"));
    components.push_back(object(actor,L"m_GetOffAreaBoxComponent2"));
    for(auto* item:components) {
        if(!valid(item)||!is(item,L"/Script/mucha.CPP_MapGimmick_Raft_GetOff_BoxComponent")||
            !path(item).ends_with(name)||get_object(item,L"GetOwner")!=actor)continue;
        if(component&&component!=item)return {};
        component=item;
    }
    if(!component)return {};
    const auto collision=getter<unsigned char>(component,L"GetCollisionEnabled");
    const auto center=getter<Vec3>(component,L"K2_GetComponentLocation");
    const auto extent=getter<Vec3>(component,L"GetScaledBoxExtent");
    const auto rotation=getter<Vec3>(component,L"K2_GetComponentRotation");
    if(!collision||(*collision!=1&&*collision!=3&&*collision!=5)||!center||!extent||!rotation||
        !finite(*rotation)||std::abs(rotation->x)>.05||std::abs(rotation->z)>.05||
        std::hypot(center->x-crossing.goal.x,center->y-crossing.goal.y)>125.)return {};
    const ActivationBox box{*center,*extent,rotation->y};
    if(!closest_activation_point(box,*center))return {};
    bool overlapping=false;
    if(auto* function=component->GetFunctionByNameInChain(L"IsOverlappingActor");
       path(function)==L"/Script/Engine.PrimitiveComponent:IsOverlappingActor"&&
       native_struct_shape(function,{{L"Other",0,8},{L"ReturnValue",8,1}})) {
        Call overlap(component,L"IsOverlappingActor",16,8);
        if(overlap) {
            overlap.put(0,pawn);
            overlap.invoke(component);
            overlapping=overlap.get<unsigned char>(8)==1;
        }
    }
    return RowingTarget{box,overlapping&&nearby_navigation_target(pawn,actor)};
}
bool rowing_lane(const CapsuleSweep& sweep,Vec3 from,Vec3 to) {
    const auto hit=sweep.trace(from,to);
    if(!hit||hit->blocking)return false;
    // Match the live raft's support plane. This excludes an open sightline
    // over an unfilled pool, a dry terrace, or another water level.
    const auto length=std::hypot(to.x-from.x,to.y-from.y);
    const auto steps=std::max(1,static_cast<int>(std::ceil(length/85.)));
    for(int i=1;i<=steps;++i) {
        const auto fraction=static_cast<double>(i)/steps;
        const auto x=from.x+(to.x-from.x)*fraction,y=from.y+(to.y-from.y)*fraction;
        const auto floor=sweep.trace({x,y,from.z+8.},{x,y,from.z-12.});
        if(!floor||!floor->blocking||floor->penetrating||floor->normal.z<.8||
            std::abs(floor->location.z-sweep.half_height+2.15-from.z)>10.)return false;
    }
    return true;
}
// Stamp a frame after the mod's own synchronous work. The game thread was
// held since the previous stamp, so that time is a stall, not lost progress.
double restamp_after_check(NavigationFrame& frame) {
    const auto now=static_cast<double>(GetTickCount64())/1000.;
    frame.stall_seconds+=std::max(0.,now-frame.sample_seconds);
    return frame.sample_seconds=now;
}
}
NavigationFrame UnrealReader::rowing_frame(UObject* pawn,NavigationFrame frame,bool refresh) {
    frame.field_eligible=!frame.world.empty();
    frame.target_available=false;
    const auto& story=story_.snapshot();
    const bool browse_exits=navigation_category_==exits_category;
    const bool live_story=story.ready&&story.world==frame.world&&story.player==frame.player&&story.crossing;
    const auto selected=browse_exits?raft_exit_:live_story?story.crossing:std::nullopt;
    if(!selected) {
        frame.target_unavailable_reason=browse_exits?"No reachable raft exit could be verified.":
            "The current Story crossing is unavailable.";
        return frame;
    }
    const auto crossing=chapter_three::crossing(*selected);
    if(!crossing||crossing->map!=raft_map(pawn))return frame;
    frame.target="rowing:"+std::to_string(static_cast<unsigned>(*selected));
    frame.target_label=tr(crossing->label);
    frame.arrival_message=trf(crossing->landing?"Near {0}. Row toward the landing until the interaction appears.":
        "At {0}. Row through it to continue.",{frame.target_label});
    const auto hull=getter<Vec3>(pawn,L"K2_GetActorLocation");
    const auto half=getter<float>(object(pawn,L"CapsuleComponent"),L"GetScaledCapsuleHalfHeight");
    if(!hull||!finite(*hull)||!half||!std::isfinite(*half)||*half<=0) {
        frame.target_unavailable_reason="The raft's current position could not be read.";
        return frame;
    }
    frame.position={hull->x,hull->y,hull->z-*half};
    if(!crossing->water.contains(frame.position)) {
        frame.target_unavailable_reason=browse_exits?"The selected exit is in another raft channel.":
            "The raft is outside the current Story crossing.";
        return frame;
    }
    frame.target_available=true;
    const bool stale=frame.sample_seconds-navigation_path_sample_>=.25;
    const bool refresh_path=refresh||stale||navigation_crossing_!=selected;
    const bool near_landing=crossing->landing&&
        std::hypot(frame.position.x-crossing->goal.x,frame.position.y-crossing->goal.y)<100.;
    const auto target=refresh_path||near_landing?rowing_target(pawn,*crossing):std::nullopt;
    if(target&&target->can_disembark) {
        frame.activation_reached=true;
        frame.arrival_message=trf("At {0}. Use the game's interaction control to disembark.",{frame.target_label});
        return frame;
    }
    if(refresh_path) {
        const auto sweep=capture_capsule_sweep(pawn,true);
        const auto spatial=story_spatial_context(pawn);
        if(!target||!sweep||!spatial) {
            frame.route_unavailable_reason=!target?"The native landing or passage is unavailable.":
                !sweep?"The raft's collision could not be verified.":"The raft's steering directions could not be read.";
            navigation_path_={};navigation_path_sample_=frame.sample_seconds;
            navigation_path_reason_=frame.route_unavailable_reason;
            log("NAV rowing "+frame.target+" "+frame.route_unavailable_reason);
            return frame;
        }
        const auto clear=[&](Vec3 from,Vec3 to) {return rowing_lane(*sweep,from,to);};
        const Vec3 goal{crossing->goal.x,crossing->goal.y,frame.position.z};
        const auto approach=activation_approach(target->box,{sweep->radius,sweep->half_height},goal,spatial->world_to_metres);
        const auto leg=navigation_.leg();
        bool reuse=false;
        if(approach&&!refresh&&navigation_crossing_==selected&&navigation_path_.valid&&leg) {
            auto end=leg->second;end.z=frame.position.z;
            const auto length=std::hypot(end.x-frame.position.x,end.y-frame.position.y);
            if(length>0) {
                const auto fraction=std::min(1.,135./length);
                end.x=frame.position.x+(end.x-frame.position.x)*fraction;
                end.y=frame.position.y+(end.y-frame.position.y)*fraction;
                reuse=crossing->water.contains(end)&&clear(frame.position,end);
            }
        }
        if(!reuse) {
            auto points=approach?chapter_three::rowing_path(frame.position,goal,*crossing,clear):std::vector<Vec3>{};
            navigation_path_={std::move(points),spatial->right,spatial->up,spatial->world_to_metres,true,false};
            navigation_path_.valid=navigation_path_.points.size()>=2;
            navigation_crossing_=selected;
            if(++navigation_path_id_==0)++navigation_path_id_;
            navigation_path_reason_=navigation_path_.valid?std::string{}:"A clear water route to this Story destination could not be verified.";
            log("NAV rowing "+frame.target+" points="+std::to_string(navigation_path_.points.size())+
                " from="+coordinates(frame.position)+" goal="+coordinates(goal)+" reason="+navigation_path_reason_);
            if(refresh&&navigation_path_.valid) {
                std::string turns;
                for(const auto& point:navigation_path_.points)turns+=" "+coordinates(point);
                log("NAV rowing waypoints"+turns);
            }
        } else {
            navigation_path_.right=spatial->right;navigation_path_.up=spatial->up;
        }
        if(approach)navigation_activation_arrival_metres_=crossing->landing?
            std::min(.08,approach->arrival_metres):approach->arrival_metres;
        navigation_path_sample_=restamp_after_check(frame);
    }
    frame.path=navigation_path_;frame.path_id=navigation_path_id_;
    frame.path_sample_seconds=navigation_path_sample_;
    frame.route_unavailable_reason=navigation_path_reason_;
    frame.arrival_metres=navigation_activation_arrival_metres_.value_or(.15);
    return frame;
}
bool UnrealReader::raft_exit_commands(UObject* pawn,unsigned commands) {
    const bool change_category=(commands&(PreviousCategory|NextCategory))!=0;
    if(change_category) {
        stop_navigation("");
        story_walk_.reset();
        raft_exit_.reset();
        navigation_category_=navigation_category_==exits_category?story_category:exits_category;
    }
    if(navigation_category_!=exits_category)return false;

    constexpr unsigned previous=Previous|PreviousPageTarget,next=Next|NextPageTarget;
    const bool browse=change_category||(commands&(previous|next|ReviewNavigation));
    const auto hull=getter<Vec3>(pawn,L"K2_GetActorLocation");
    std::vector<StoryCrossing> exits;
    if(hull)for(const auto candidate:chapter_three::raft_exits(raft_map(pawn),*hull)) {
        const auto crossing=chapter_three::crossing(candidate);
        if(crossing&&rowing_target(pawn,*crossing))exits.push_back(candidate);
    }
    if(exits.empty()) {
        raft_exit_.reset();
        speech_.say(tr("No reachable raft exit could be verified."));
        return true;
    }
    const auto found=std::find(exits.begin(),exits.end(),raft_exit_);
    const auto count=exits.size();
    auto index=found==exits.end()?(commands&previous?count-1:0):static_cast<std::size_t>(found-exits.begin());
    if(found!=exits.end()&&(commands&(previous|next)))
        index=(index+(commands&previous?count-1:1))%count;
    if(raft_exit_!=exits[index]) {
        stop_navigation("");
        story_walk_.reset();
        raft_exit_=exits[index];
    }
    if(!browse)return false;
    const auto label=tr(chapter_three::crossing(exits[index])->label);
    speech_.say(tr(target_categories[exits_category])+". "+label+". "+
        trf("{0} of {1}",{std::to_string(index+1),std::to_string(count)}));
    return true;
}
bool region_marker(const NativeMapMarker& marker) {
    return marker.destination&&!marker.side_quest&&destination_region(marker.destination_map);
}
std::vector<NativeMapMarker> region_markers(const std::vector<NativeMapMarker>& markers) {
    // Use a stable revealed landmark for each region. Its own identity and
    // position stay attached to the beacon even when a nearer icon appears.
    std::array<const NativeMapMarker*,world_regions.size()> selected{};
    for(const auto& marker:markers) {
        if(!region_marker(marker))continue;
        auto& best=selected[destination_region(marker.destination_map)];
        if(!best||marker.destination_map<best->destination_map||
            (marker.destination_map==best->destination_map&&marker.id<best->id))best=&marker;
    }
    std::vector<NativeMapMarker> result;
    for(std::size_t i=1;i<selected.size();++i)if(selected[i]) {
        auto& marker=result.emplace_back(*selected[i]);
        marker.label=tr(world_regions[i])+". "+marker.label;
    }
    return result;
}
bool flight_marker_matches(const NativeMapMarker& marker,std::size_t category) {
    if(category==regions_category)return region_marker(marker);
    if(marker.id.starts_with("landing:"))return category==landing_category;
    if(airship_list_category(category))return marker.hidden&&marker.hidden_kind==static_cast<int>(category-exp_spots_category+1);
    if(marker.hidden)return false;
    // oni31 (TheBlindOni): "i liked being able to see all side quests and find them as i was around
    // them". Side Quests lists nearby quest givers again (oni27 had moved them to Quest givers only).
    if(category==side_quests_category)return marker.side_quest;
    if(category==quest_givers_category)return marker.offer;
    if(category==destination_category)return !marker.side_quest&&marker.destination;
    return category==markers_category&&!marker.side_quest&&!marker.destination;
}
void UnrealReader::landing_handoff() {
    static ULONGLONG sampled=0;
    if(GetTickCount64()-sampled<250)return;
    sampled=GetTickCount64();
    // The airship pawn may not be a Playable unit, so take the local controller's pawn.
    UObject* field=nullptr;
    for(auto* controller:find(L"PlayerController"))
        if(get_bool(controller,L"IsLocalPlayerController"))
            if(auto* pawn=get_object(controller,L"K2_GetPawn");valid(pawn)){field=pawn;break;}
    if(!field)return;
    const bool flying=native_airship(field);
    const auto now=GetTickCount64();
    if(flying) {
        haptics::landing(airship_can_land(field));
        handoff_was_flying_=true;
        const auto category=flight_categories[flight_category_];
        const auto& target=flight_targets_[flight_category_];
        if(airship_list_category(category)&&target.starts_with("hidden:")) {
            handoff_target_=target;handoff_category_=category;
        } else handoff_target_.clear();
        handoff_deadline_=0;
        return;
    }
    if(handoff_was_flying_) {
        handoff_was_flying_=false;
        if(!handoff_target_.empty())handoff_deadline_=now+15000;
    }
    if(!handoff_deadline_)return;
    if(now>handoff_deadline_){handoff_deadline_=0;handoff_target_.clear();return;}
    if(!world_map(actor_world(field)))return;
    const auto guard=capture_navigation_guard();
    if(guard.pawn!=field||!guard.foreground||!guard.eligible||!guard.ground)return;
    handoff_deadline_=0;
    // oni14: the place entry itself is usually an entrance the game can't route to from the
    // landing (partial path). Pick the walkable entry of the same list nearest to you instead:
    // a remembered spot or a grind zone. Nothing walkable: stay quiet, the chime still works.
    std::string chosen;
    double nearest=0;
    const auto feet=tracked_actor_position(field);
    for(const auto& marker:navigation_markers(field)) {
        if(!ground_marker_matches(marker,handoff_category_)||!feet)continue;
        if(marker.id==handoff_target_&&handoff_category_==espers_category){chosen=marker.id;break;}
        if(marker.id.starts_with("hidden:place:"))continue;
        const double d=std::hypot(marker.position.x-feet->x,marker.position.y-feet->y);
        if(chosen.empty()||d<nearest){chosen=marker.id;nearest=d;}
    }
    if(chosen.empty()) {
        log("NAV landing handoff none walkable for "+handoff_target_);
        handoff_target_.clear();
        return;
    }
    handoff_target_=chosen;
    stop_navigation("");
    navigation_category_=handoff_category_;
    target_id_=handoff_target_;target_type_.clear();
    if(navigation_selections_.size()>=64)navigation_selections_.clear();
    navigation_selections_[field_selection_context(field)].targets[handoff_category_]=target_id_;
    const auto frame=navigation_frame(field,true,guard.eligible,guard.foreground,guard.physical_input,false);
    const auto update=navigation_.start(NavigationMode::Manual,frame);
    navigation_controller_=false;
    navigation_output(update);
    log("NAV landing handoff "+target_id_+" mode="+std::to_string(static_cast<int>(update.mode)));
    handoff_target_.clear();
}
bool UnrealReader::flight_selection_commands(UObject* pawn,unsigned commands) {
    const bool previous_category=(commands&PreviousCategory)!=0;
    const bool category_changed=previous_category||(commands&NextCategory);
    const bool previous=(commands&(Previous|PreviousPageTarget))!=0;
    const bool next=(commands&(Next|NextPageTarget))!=0;
    if(!category_changed&&!previous&&!next&&!(commands&ReviewNavigation))return false;

    auto markers=flight_category_||category_changed?navigation_markers(pawn):std::vector<NativeMapMarker>{};
    const auto quest=flight_category_||category_changed?capture_tracked_quest(pawn):std::nullopt;
    if(category_changed) {
        stop_navigation("");
        const auto count=flight_categories.size();
        const auto step=previous_category?count-1:1;
        do flight_category_=(flight_category_+step)%count;
        // Keep Destinations next to Story even while the map is loading.
        while(flight_category_&&flight_categories[flight_category_]!=destination_category&&
            !(quest&&flight_categories[flight_category_]==side_quests_category)&&
            std::none_of(markers.begin(),markers.end(),[&](const auto& marker) {
            return flight_marker_matches(marker,flight_categories[flight_category_]);
        }));
    }
    const auto category=flight_categories[flight_category_];
    if(category==story_category) {
        const auto& story=story_.snapshot();
        auto review=tr("Story")+". "+story_status(story);
        if((commands&ReviewNavigation)&&story.flight_destination)
            append_menu_text(review,story.flight_destination->label);
        if(commands&ReviewNavigation)append_menu_text(review,airship_landing_status(pawn));
        speech_.say(review);
        return true;
    }
    if(category==regions_category)markers=region_markers(markers);
    else std::erase_if(markers,[&](const auto& marker){return !flight_marker_matches(marker,category);});
    if(markers.empty()) {
        stop_navigation("");
        flight_targets_[flight_category_].clear();
        const auto detail=quest&&category==side_quests_category?journal_label(*quest)+". ":std::string{};
        const auto reason=category==destination_category?tr("No destinations could be verified on the world map."):
            tr("No visible flight targets.");
        speech_.say(flight_category_label(category)+". "+detail+reason);
        return true;
    }
    const auto spatial=story_spatial_context(pawn);
    if(!spatial) {
        speech_.say(tr("The airship's steering directions could not be read."));
        return true;
    }
    const auto distance=[&](const NativeMapMarker& marker) {
        return std::hypot(marker.position.x-spatial->origin.x,marker.position.y-spatial->origin.y);
    };
    std::sort(markers.begin(),markers.end(),[&](const auto& a,const auto& b) {
        const auto first=distance(a),second=distance(b);
        return first==second?a.id<b.id:first<second;
    });
    auto& target=flight_targets_[flight_category_];
    const auto found=std::find_if(markers.begin(),markers.end(),[&](const auto& marker){return marker.id==target;});
    const auto count=markers.size();
    auto index=found==markers.end()?(previous?count-1:0):static_cast<std::size_t>(found-markers.begin());
    if(found!=markers.end()&&(previous||next))index=(index+(previous?count-1:1))%count;
    const auto& marker=markers[index];
    if(target!=marker.id) {
        stop_navigation("");
        flight_marker_sample_=0;
        target=marker.id;
    }
    auto message=(category_changed||(commands&ReviewNavigation)?flight_category_label(category)+". ":"")+marker.label;
    const Vec3 above{marker.position.x,marker.position.y,spatial->origin.z};
    append_menu_text(message,describe_field_position(above,*spatial));
    append_menu_text(message,trf("{0} of {1}",{std::to_string(index+1),std::to_string(count)}));
    if(commands&ReviewNavigation)append_menu_text(message,airship_landing_status(pawn));
    speech_.say(SpeechEvent{std::move(message),true,SpeechDelivery::LatestSelection});
    return true;
}
NavigationFrame UnrealReader::flight_frame(UObject* pawn,NavigationFrame frame,bool refresh) {
    frame.field_eligible=!frame.world.empty();
    frame.target_available=false;
    const auto category=flight_categories[flight_category_];
    const StoryFlightDestination* destination=nullptr;
    if(category==story_category) {
        const auto& story=story_.snapshot();
        if(story.ready&&story.field_control&&story.flight_destination&&story.world==frame.world&&story.player==frame.player)
            destination=&*story.flight_destination;
        else frame.target_unavailable_reason="The current Story flight destination could not be verified.";
    } else {
        frame.target=flight_targets_[flight_category_];
        const auto now=GetTickCount64();
        if(refresh||flight_marker_player_!=frame.player||now-flight_marker_sample_>=200) {
            flight_marker_.reset();
            flight_marker_player_=frame.player;
            flight_marker_sample_=now;
            if(!frame.target.empty())for(const auto& marker:navigation_markers(pawn,frame.target)) {
                if(marker.id!=frame.target||!flight_marker_matches(marker,category))continue;
                auto arrival=marker.flight_interaction?
                    trf("At {0}. Use the game's interaction control to continue.",{marker.label}):std::string{};
                flight_marker_=StoryFlightDestination{marker.position,marker.id,marker.label,std::move(arrival)};
                break;
            }
        }
        if(flight_marker_&&flight_marker_->id==frame.target)destination=&*flight_marker_;
        else if(category==side_quests_category) {
            const auto quest=capture_tracked_quest(pawn);
            frame.target_unavailable_reason=quest?journal_label(*quest)+". "+tr("No visible flight targets."):
                tr("The map no longer shows this marker.");
        }
        else if(category==destination_category&&frame.target.empty())
            frame.target_unavailable_reason="No destinations could be verified on the world map.";
        else frame.target_unavailable_reason=frame.target.empty()?"Choose a visible flight target.":"The map no longer shows this marker.";
    }
    if(!destination)return frame;
    frame.target_available=true;
    frame.target=destination->id;
    frame.target_label=destination->label;
    const auto spatial=story_spatial_context(pawn);
    if(!spatial) {
        frame.route_unavailable_reason="The airship's steering directions could not be read.";
        return frame;
    }
    frame.position=spatial->origin;
    Vec3 goal{destination->position.x,destination->position.y,frame.position.z};
    // TheBlindOni: a destination you fly to is somewhere to land. Near it, the first ground the
    // game says the airship can land on is the arrival; when the place itself can't take a
    // landing, the beacon tours points in widening rings around it until one can.
    if(category!=story_category&&destination->arrival_message.empty()) {
        const double scale=spatial->world_to_metres;
        if(!flight_landing_||flight_landing_->target!=destination->id) {
            // oni14: aim at the game's landing point for the place when it has one.
            NativeMapMarker lookup;lookup.id=destination->id;lookup.position=destination->position;
            for(const auto& marker:navigation_markers(pawn,destination->id))
                if(marker.id==destination->id){lookup=marker;break;}
            const auto point=game_landing_point(pawn,lookup,scale);
            const auto anchor=point.value_or(destination->position);
            flight_landing_=FlightLanding{destination->id,anchor,landing_search_points(anchor,scale)};
        }
        auto& landing=*flight_landing_;
        const auto can=airship_can_land(pawn);
        const double from_place=std::hypot(frame.position.x-landing.anchor.x,frame.position.y-landing.anchor.y);
        // Close to the place itself, so the beacon has somewhere to lead first (oni4: 240 m
        // counted the start as arrival when you took off nearby).
        // oni10: once the search has started, any ground the game says you can land on counts
        // (oni9 only accepted it within 60 m of the place, so the search went round in circles).
        // oni12: but only near the ring the search has reached (oni11 accepted ground anywhere
        // on the way, 100 to 200 m off, so he landed by Sian instead of the field).
        double reach=60.;
        if(landing.searching&&landing.index<landing.points.size())
            reach=std::max(60.,std::hypot(landing.points[landing.index].x-landing.anchor.x,landing.points[landing.index].y-landing.anchor.y)/scale+25.);
        if(can==true&&(from_place<=reach*scale||
                       (landing.found&&std::hypot(frame.position.x-landing.found->x,frame.position.y-landing.found->y)<=25.*scale&&
                        std::hypot(landing.found->x-landing.anchor.x,landing.found->y-landing.anchor.y)<=245.*scale))) {
            landing.found=frame.position;
            frame.target_available=true;
            frame.target=destination->id;frame.target_label=destination->label;
            frame.path={{frame.position,frame.position},spatial->right,spatial->up,scale,true,false};
            frame.path_id=1;frame.path_sample_seconds=frame.sample_seconds;
            frame.activation_reached=true;
            auto place=destination->label;
            if(!place.empty()&&place.back()=='.')place.pop_back();
            frame.arrival_message=trf("Landing spot near {0}. Landing is available here.",{place});
            if(refresh)log("NAV flight landing "+destination->id+" at="+coordinates(frame.position)+" point="+std::to_string(landing.index));
            return frame;
        }
        // Drifted off a landing spot already found: lead straight back to it.
        if(landing.found) {
            const double back=std::hypot(frame.position.x-landing.found->x,frame.position.y-landing.found->y);
            if(back>8.*scale) {
                goal={landing.found->x,landing.found->y,frame.position.z};
                frame.path={{frame.position,goal},spatial->right,spatial->up,spatial->world_to_metres,true,false};
                frame.path_id=1;frame.path_sample_seconds=frame.sample_seconds;
                if(refresh)log("NAV flight back to landing "+coordinates(*landing.found));
                return frame;
            }
            // Back on it and the game still says no: that ground was a fluke, keep searching.
            landing.found.reset();
        }
        while(landing.index<landing.points.size()&&
              std::hypot(frame.position.x-landing.points[landing.index].x,frame.position.y-landing.points[landing.index].y)<=15.*scale) {
            ++landing.index;
            if(!landing.searching) {
                landing.searching=true;
                auto place=destination->label;
                if(!place.empty()&&place.back()=='.')place.pop_back();
                speech_.say(trf("Can't land right here. Looking for a landing spot near {0}.",{place}));
            }
        }
        if(landing.index>=landing.points.size())landing.index=1;
        goal={landing.points[landing.index].x,landing.points[landing.index].y,frame.position.z};
    }
    frame.path={{frame.position,goal},spatial->right,spatial->up,spatial->world_to_metres,true,false};
    frame.path_id=1;
    frame.path_sample_seconds=frame.sample_seconds;
    frame.arrival_message=destination->arrival_message;
    if(category!=story_category&&!destination->arrival_message.empty()&&std::hypot(goal.x-frame.position.x,goal.y-frame.position.y)<=
        frame.arrival_metres*spatial->world_to_metres) {
        frame.activation_reached=true;
        if(frame.arrival_message.empty()) {
            frame.arrival_message=trf("Above {0}.",{frame.target_label});
            append_menu_text(frame.arrival_message,airship_landing_status(pawn));
        }
    }
    if(refresh)log("NAV flight "+frame.target+" from="+coordinates(frame.position)+" goal="+coordinates(goal));
    return frame;
}

NavigationFrame UnrealReader::navigation_frame(resonance::unreal::UObject* pawn,bool refresh,bool eligible,bool foreground,bool physical_input,bool automatic) {
    NavigationFrame frame;
    frame.use_beacon=beacon_.channels(audio_settings_).any();
    frame.retry_vibration=!frame.use_beacon&&audio_settings_.beacon_output!=BeaconOutput::Audio&&
        audio_settings_.vibration_strength>0;
    frame.sample_seconds=static_cast<double>(GetTickCount64())/1000.;
    frame.foreground=foreground;frame.manual_input=physical_input;
    if(!eligible||!valid(pawn))return frame;
    if(!get_bool(pawn,L"IsPlayerControlled")||!get_bool(pawn,L"IsLocallyControlled"))return frame;
    frame.world=utf8(path(actor_world(pawn)));frame.player=utf8(path(pawn));
    if(!automatic&&native_rowing(pawn))return rowing_frame(pawn,std::move(frame),refresh);
    if(!automatic&&native_airship(pawn))return flight_frame(pawn,std::move(frame),refresh);
    if(!ground_travel(pawn))return frame;
    frame.field_eligible=!frame.world.empty();
    frame.target=target_id_;frame.target_available=false;
    const auto position=controlled_agent_position(pawn);
    if(!position||!finite(*position)){frame.target_unavailable_reason="The player position could not be read.";return frame;}
    frame.position=*position;
    auto* live_target=refresh_navigation_target(pawn);
    frame.target_unavailable_reason=navigation_target_reason_;
    if(!active_target_||active_target_->id!=target_id_||active_target_->world!=frame.world||
       active_target_->player!=frame.player)return frame;
    frame.target_label=active_target_->label;frame.target_available=live_target!=nullptr;
    if(!frame.target_available)return frame;
    if(!refresh&&!navigation_room_door_.empty()&&
       (!story_target(target_id_)||utf8(path(live_target))!=navigation_room_door_)) {
        const auto leg=capture_castle_leg(pawn);
        if(!leg||utf8(path(leg->actor))!=navigation_room_door_) {
            if(story_target(target_id_)) {
                frame.target_available=false;
                frame.target_unavailable_reason="The current castle doorway has changed. Request the route again.";
                return frame;
            }
            refresh=true;
        }
    }
    const bool shrine_bridge=is_story_shrine_bridge_goal(live_target,active_target_->position);
    const bool shrine_crate=shrine_crate_push_goal(live_target,active_target_->position);
    const bool nameless_ruins=nameless_ruins_world(actor_world(pawn));
    frame.interaction_available=!shrine_bridge&&(!navigation_door_approach_||nameless_ruins)&&
        nearby_navigation_target(pawn,live_target)&&navigation_room_door_.empty();
    if(is(live_target,L"/Script/mucha.CPP_MapGimmick_InteractEventTrigger")) {
        if(const auto moogle=capture_mog_tag(pawn,live_target,*position)) {
            frame.mog_tag=true;
            frame.target_label=moogle->snapshot.label;
            frame.interaction_available=moogle->snapshot.interactable;
            active_target_->position=moogle->position;
            // A prompt is only a chance to tag. Discard the previous approach
            // so leaving reach always requires a new path and ground proof.
            if(frame.interaction_available) {
                if(navigation_path_sample_!=0)log("NAV Mog Tag in reach "+frame.target_label);
                navigation_path_sample_=0;
                navigation_path_={};navigation_ground_.reset();
            }
        }
    }
    if(frame.interaction_available)return frame;
    bool aligned_with_activation=false;
    if(navigation_activation_arrival_metres_&&!navigation_path_.points.empty()) {
        const auto& end=navigation_path_.points.back();
        const auto scale=navigation_path_.world_to_metres;
        aligned_with_activation=std::hypot(end.x-position->x,end.y-position->y)<1e-8*scale&&
            std::abs(end.z-position->z)<=.5*scale;
    }
    // The moogle can reverse before the next ordinary quarter-second query.
    // Refresh on significant motion, with a rate limit on game-thread sweeps.
    double refresh_interval=navigation_path_.valid?.25:.5;
    if(frame.mog_tag) {
        const auto& goal=active_target_->position;
        const auto moved=std::hypot(goal.x-navigation_route_goal_.x,goal.y-navigation_route_goal_.y,
                                    goal.z-navigation_route_goal_.z);
        if(!navigation_path_.valid||moved>=.20*navigation_path_.world_to_metres)refresh_interval=.1;
    }
    const bool stale=frame.sample_seconds-navigation_path_sample_>=refresh_interval;
    bool renewed=false;
    if(stale&&!refresh&&!aligned_with_activation&&frame.target_available&&
       (!navigation_capsule_mesh_.empty()||navigation_capsule_room_)&&
       navigation_path_.valid&&(!automatic||navigation_ground_)) {
        const auto scale=navigation_path_.world_to_metres;
        const auto goal=active_target_->position;
        const auto leg=automatic?navigation_.leg():navigation_.manual_leg(*position,scale);
        if(leg&&std::hypot(goal.x-navigation_route_goal_.x,goal.y-navigation_route_goal_.y,
                           goal.z-navigation_route_goal_.z)<=scale*.05) {
            bool endpoint_available=true;
            if(shrine_bridge)endpoint_available=capture_story_shrine_bridge(pawn,live_target,goal).has_value();
            const bool exit=is(live_target,L"/Script/mucha.CPP_MapTransitionTrigger");
            const bool event_trigger=olderion_arsha_trigger(live_target)||wardens_cape_trigger(live_target);
            const bool monster_stop=dragons_maw(actor_world(pawn))&&is(live_target,L"/Script/mucha.CPP_MapUnit_NPC");
            if(monster_stop)endpoint_available=maw_gate(actor_world(pawn),read<int>(live_target,L"m_MapUnitId")==10086).has_value();
            if(navigation_capsule_room_&&!monster_stop&&(exit||event_trigger||is(live_target,L"/Script/mucha.CPP_MapUnit_NPC")||
               is(live_target,L"/Script/mucha.CPP_MapGimmick_SavePoint")||requires_checked_interaction_box(live_target))) {
                const auto box=exit||event_trigger?capture_activation_box(live_target):capture_interaction_box(live_target,pawn);
                auto* component=object(pawn,L"CapsuleComponent");
                const auto radius=getter<float>(component,L"GetScaledCapsuleRadius");
                const auto height=getter<float>(component,L"GetScaledCapsuleHalfHeight");
                const auto approach=box&&radius&&height?
                    activation_approach(*box,{*radius,*height},navigation_path_.points.back(),scale):std::nullopt;
                endpoint_available=approach.has_value();
                if(approach)navigation_activation_arrival_metres_=approach->arrival_metres;
            }
            const auto axes=endpoint_available?walking_input_axes(pawn):std::nullopt;
            if(axes&&renew_capsule_lane(pawn,navigation_capsule_mesh_,*position,*leg,scale,navigation_capsule_room_,!automatic)) {
                renewed=true;
                navigation_path_.right=axes->right;navigation_path_.up=axes->up;
                navigation_path_sample_=restamp_after_check(frame);
            }
        }
    }
    if(refresh||aligned_with_activation||(stale&&!renewed)) {
        // Follow the active actor's current position across the area. Automatic
        // walking additionally needs conservative ordinary-ground proof.
        const auto previous_path_id=navigation_path_id_++;
        std::optional<NativeRoute> current;
        const auto goal=active_target_->position;
        const auto scale=navigation_path_.world_to_metres;
        const bool retain_bypass=!refresh&&!aligned_with_activation&&automatic&&navigation_bypass_rejoin_&&
            !navigation_swept_mesh_.empty()&&std::hypot(goal.x-navigation_route_goal_.x,
                goal.y-navigation_route_goal_.y,goal.z-navigation_route_goal_.z)<=scale*.05;
        if(retain_bypass&&mozul_world_entrance(live_target)) {
            // The road detour still leads to the baked point behind the frame.
            // Replace it once the approach from the current feet is clear.
            if(const auto axes=walking_input_axes(pawn))
                current=mozul_station_approach(pawn,live_target,*position,*axes,scale,true,navigation_path_id_);
        }
        if(retain_bypass&&earth_shrine_entrance(live_target))
            if(const auto axes=walking_input_axes(pawn))
                current=earth_shrine_door_approach(pawn,live_target,*position,*axes,scale,true,navigation_path_id_);
        if(retain_bypass&&!current) {
            // The native solver can still cut the same corner after a detour
            // was found. Recheck that detour from the live feet until rejoin.
            const auto* previous_ground=navigation_ground_?&*navigation_ground_:nullptr;
            auto remaining=navigation_.remaining_bypass(navigation_path_,previous_path_id,*position,navigation_bypass_rejoin_,
                true,previous_ground);
            auto* library=remaining?nav_library(pawn):nullptr;
            auto* mesh=library?swept_default_mesh(pawn,library,*position,navigation_swept_mesh_):nullptr;
            if(mesh) {
                const auto axes=walking_input_axes(pawn);
                const auto policy=capture_ground_policy(pawn,scale);
                if(axes&&policy) {
                    const auto check=[&](WalkingBypass bypass)->std::optional<NativeRoute> {
                        auto& snapshot=bypass.path;
                        snapshot.right=axes->right;snapshot.up=axes->up;
                        std::string reason;
                        auto* world=actor_world(pawn);
                        const auto proof=swept_default_mesh(world,navigation_swept_mesh_)||crystal_tower_spiral(world)||
                            zoldaad_swept_walkway(world)||burning_castle_world(world)?
                            GroundProof::CapsuleSweep:GroundProof::MeshFirst;
                        const auto ground=ordinary_ground_path(pawn,library,mesh,snapshot,navigation_path_id_,
                            policy->budget,reason,bypass.rejoin,proof);
                        if(!ground)return {};
                        if(ground->limit==GroundLimit::Obstruction&&ground->metres<=
                               walking_stop_metres(policy->stop_margin_metres,policy->brake_reserve_metres)+1.5&&
                           is_titan_sealing_stone(live_target)) {
                            // Replan before the live braking margin stops the
                            // walk at the next blocked turn after a detour.
                            auto fresh=route_snapshot(pawn,live_target,goal,true,nullptr,navigation_path_id_,true,nullptr,
                                navigation_category_==side_quests_category);
                            if(fresh&&fresh->ground&&
                               (fresh->ground->reaches_end||fresh->ground->metres>ground->metres+.2)) {
                                log("NAV Sealing Stone route replanned around the obstructed turn");
                                return fresh;
                            }
                        }
                        return NativeRoute{std::move(snapshot),ground,{},navigation_activation_arrival_metres_,
                            false,navigation_room_door_,{},navigation_swept_mesh_,bypass.rejoin,navigation_capsule_room_,
                            navigation_door_approach_};
                    };
                    const auto trimmed_count=remaining->path.points.size();
                    current=check(std::move(*remaining));
                    if(!current) {
                        // The outgoing chord still clips the corner. Keep
                        // steering toward the pivot if its lane is clear.
                        auto approach=navigation_.remaining_bypass(navigation_path_,previous_path_id,*position,
                            navigation_bypass_rejoin_,false);
                        if(approach&&approach->path.points.size()>trimmed_count)current=check(std::move(*approach));
                    }
                }
            }
        }
        if(current)navigation_path_reason_.clear();
        else {
            current=route_snapshot(pawn,live_target,goal,automatic,&navigation_path_reason_,navigation_path_id_,true,nullptr,
                navigation_category_==side_quests_category);
            if(!current&&navigation_path_reason_.empty())
                navigation_path_reason_="A complete native walking route is unavailable.";
            navigation_route_goal_=goal;
        }
        // The synchronous query holds the game thread, so stamp the completed
        // proof here. A slow check must not force another replan before a step.
        restamp_after_check(frame);
        navigation_activation_arrival_metres_=current?current->activation_arrival_metres:std::nullopt;
        navigation_room_door_=current?std::move(current->room_door):std::string{};
        navigation_door_approach_=current&&current->door_approach;
        navigation_capsule_mesh_=current?std::move(current->capsule_mesh):std::wstring{};
        navigation_capsule_room_=current?std::move(current->capsule_room):std::nullopt;
        navigation_swept_mesh_=current?std::move(current->swept_mesh):std::wstring{};
        navigation_bypass_rejoin_=current?current->bypass_rejoin:0;
        navigation_path_={};navigation_ground_.reset();navigation_ground_reason_.clear();navigation_path_sample_=frame.sample_seconds;
        frame.activation_reached=current&&current->activation_reached;
        if(current){navigation_path_=std::move(current->snapshot);navigation_ground_=current->ground;navigation_ground_reason_=std::move(current->ground_reason);}
        log("NAV replan points="+std::to_string(navigation_path_.points.size())+" ordinary_ground="+
            std::to_string(navigation_ground_.has_value())+" path_id="+std::to_string(navigation_path_id_)+
            " from="+coordinates(frame.position)+" target="+coordinates(active_target_->position)+
            " reason="+navigation_path_reason_+" ground_reason="+navigation_ground_reason_);
    }
    if(!navigation_room_door_.empty()) {
        frame.target_label=tr("Door to the hall");
        frame.arrival_message=tr(hall_door_arrival);
        frame.interaction_available=false;
    }
    if(navigation_room_door_.empty()&&(!navigation_capsule_mesh_.empty()||navigation_capsule_room_||
       is(live_target,L"/Script/mucha.CPP_MapUnit_NPC")))
        frame.arrival_message=trf("Reached the verified walking point near {0}.",{frame.target_label});
    if(navigation_activation_arrival_metres_&&is(live_target,L"/Script/mucha.CPP_MapGimmick_Object_Raft"))
        frame.arrival_message=trf("At {0}. Use the game's interaction control to board.",{frame.target_label});
    if(is_siren_tower_lift(live_target))
        frame.arrival_message=trf("At {0}. Step onto the platform to ride it.",{frame.target_label});
    if(navigation_door_approach_) {
        frame.arrival_message=tr("At the door. Start navigation again when it opens.");
        if(nameless_ruins) {
            frame.wait_for_door=true;
            frame.arrival_message=tr(automatic?"Wait for the door to open.":"Walk through the doorway when it opens.");
        }
        if(burning_castle_world(actor_world(pawn))&&is(live_target,L"/Script/mucha.CPP_MapGimmickLadder")) {
            const auto direction=cardinal_motion({1.,0.,0.},walking_input_axes(pawn));
            if(!direction.empty())frame.arrival_message=trf("At the door. Walk {0} through it, then start navigation again.",
                {tr(direction)});
        }
    }
    if(!navigation_door_approach_&&is(live_target,L"/Script/mucha.CPP_MapGimmickLadder")&&
       (story_target(target_id_)||waterfall_ladder_id(live_target)||is_town_ladder(live_target)||is_thunderclap_ladder(live_target)||is_mobliz_ladder(live_target)||
        is_wind_shrine_ladder(live_target)||is_water_dungeon_ladder(live_target)||is_zoldaad_tunnel_ladder(live_target)||
        sanctissimus_pot_ladder(live_target,active_target_->position))) {
        const auto axes=navigation_path_.valid?std::optional<WalkingAxes>{{navigation_path_.right,navigation_path_.up}}:
            walking_input_axes(pawn);
        auto instruction=live_ladder_instruction(live_target,active_target_->position,axes);
        if(sanctissimus_pot_ladder(live_target,active_target_->position))
            if(const auto box=capture_ladder_bottom_box(live_target))
                instruction=live_ladder_instruction(live_target,box->center,axes);
        if(const auto ladder=waterfall_ladder_id(live_target);ladder&&(*ladder==0||*ladder==2)&&active_target_->position.z<1500.)
            instruction=ladder_instruction(false,{1,0,0},axes);
        if(instruction)frame.arrival_message=trf("At {0}. {1}",{frame.target_label,*instruction});
    }
    if(shrine_crate) {
        const auto direction=cardinal_motion({-1,0,0},walking_input_axes(pawn));
        frame.arrival_message=direction.empty()?tr("At the push side of the loose crate. Walk into it toward the row."):
            trf("At the push side of the loose crate. Walk {0} to push it toward the row.",{tr(direction)});
    }
    if(dilmagia_shipyard_gate(live_target))
        frame.arrival_message=tr("At the Shipyard gate. Continue up the road through the sliding door.");
    if(zoldaad_factory_hall_gate(live_target))
        frame.arrival_message=tr("At the factory's sliding door. Continue through it into the bridge hall.");
    if(const bool entering=zoldaad_captain_approach(live_target);entering||zoldaad_captain_exit(live_target)) {
        const auto direction=cardinal_motion({entering?1.:-1.,0,0},walking_input_axes(pawn));
        const auto instruction=direction.empty()?tr("Continue through the sliding door."):
            trf("Walk {0} through the sliding door.",{tr(direction)});
        frame.arrival_message=tr(entering?"At the captain's passage.":"At the sliding door.")+" "+instruction;
    }
    if((frame.activation_reached||((navigation_capsule_room_||olderion_world_entrance(live_target))&&
       navigation_activation_arrival_metres_))&&
       is(live_target,L"/Script/mucha.CPP_MapTransitionTrigger")&&
       read<unsigned char>(live_target,L"m_IsAutoTransition")==0)
        frame.arrival_message=trf("At {0}. Use the game's interaction control to continue.",{frame.target_label});
    if(frame.activation_reached)return frame;
    frame.path=navigation_path_;frame.path_sample_seconds=navigation_path_sample_;
    frame.arrival_metres=navigation_activation_arrival_metres_.value_or(.5);
    frame.path_id=navigation_path_id_;frame.ground=navigation_ground_;frame.walking_path=navigation_ground_.has_value();
    frame.bypass_rejoin=navigation_bypass_rejoin_;
    frame.check_route_turns=automatic&&((navigation_capsule_room_&&(world_map(actor_world(pawn))||
        sanctissimus_pot_ladder(live_target,active_target_->position)||mobliz_world(pawn)||waterfall_world(pawn)||arcane_library_world(pawn)||
        shrine_bridge||shrine_crate||shrine_water_switch(live_target,54)||shrine_water_switch(live_target,53)||
        shrine_water_switch(live_target,52)||shrine_basin_boat(live_target)||
        shrine_tower_ladder_base(live_target,active_target_->position)||
        shrine_lower_ladder_top(live_target,active_target_->position)||shrine_lower_save_point(live_target)||
        olderion_tree_local(live_target)||olderion_bridge_soldier(live_target)||olderion_arsha_trigger(live_target)||
        olderion_harbor_check(live_target)||zoldaad_dungeon_castle_exit(live_target)||
        zoldaad_factory_maze_pedestal(live_target)||zoldaad_factory_upper_ladder(live_target,active_target_->position)||
        zoldaad_factory_west_ladder(live_target,active_target_->position)||zoldaad_factory_west_pedestal(live_target,38)||
        zoldaad_factory_west_pedestal(live_target,52)||
        amore_south_exit(live_target)||gaberada_elder_door_open(live_target)==false||
        path(live_target).starts_with(L"/Game/Map/Town/08Gro/08Gro_01/GD/")||
        path(live_target).starts_with(L"/Game/Map/Dng/08Gro/08Gro_40/GD/")||
        wardens_cape_trigger(live_target)||water_shrine_bridge_exit(live_target)||water_shrine_dry_passage(live_target)||
        burning_castle_world(actor_world(pawn))||kol_village_world(actor_world(pawn))||kolobos_ruins_world(actor_world(pawn))||
        oblivion_palace_world(actor_world(pawn))||nameless_ruins||phantom_train_world(actor_world(pawn))||
        felicitas_world(actor_world(pawn))||zoldaad_slums_timetable(live_target)||siren_tower_passage(live_target)||
        mobliz_service_lift_world(actor_world(pawn))||sian_world(actor_world(pawn))||wind_shrine_world(actor_world(pawn))))||
        swept_default_mesh(actor_world(pawn),navigation_swept_mesh_)||
        (burning_castle_world(actor_world(pawn))&&!navigation_swept_mesh_.empty())||
        ((crystal_tower_spiral(actor_world(pawn))||tower_chamber_return(live_target))&&
            !navigation_swept_mesh_.empty()));
    frame.ground_unavailable_reason=navigation_ground_reason_;
    if(automatic&&frame.path.valid) {
        const auto policy=capture_ground_policy(pawn,frame.path.world_to_metres);
        if(policy) {
            frame.ground_stop_margin_metres=policy->stop_margin_metres;
            frame.ground_brake_reserve_metres=policy->brake_reserve_metres;
        } else {frame.walking_path=false;frame.ground_unavailable_reason="The character's walking and braking state could not be read.";}
    }
    frame.route_unavailable_reason=navigation_path_reason_;
    // oni34 (TheBlindOni): every area target, not only Tablet Shards, gets Buu's direction-only
    // beacon when the game has no walking route to it ("that broke navi for that town").
    const bool area_list=navigation_category_<story_category||navigation_category_==shards_category||
        navigation_category_==quest_givers_category;
    if(!frame.path.valid&&frame.use_beacon&&(tablet_shard_actor(live_target)||area_list)) {
        if(const auto ctx=story_spatial_context(pawn)) {
            const auto p=active_target_->position;
            frame.shard_bearing=NavigationFrame::ShardBearing{
                {p.x-ctx->origin.x,p.y-ctx->origin.y,p.z-ctx->origin.z},ctx->right,ctx->up,ctx->world_to_metres};
        }
    }
    return frame;
}
bool UnrealReader::recheck_floor_turn(UObject* pawn,NavigationFrame& frame,std::size_t next) {
    const bool room=navigation_capsule_room_&&frame.check_route_turns;
    if(next<2||next>=frame.path.points.size()||(!room&&navigation_swept_mesh_.empty()))return false;
    const auto policy=capture_ground_policy(pawn,frame.path.world_to_metres);
    if(!policy)return false;
    auto turn=frame.path;
    turn.points.erase(turn.points.begin(),turn.points.begin()+(next-1));
    turn.points.front()=frame.position;
    const auto next_path_id=navigation_path_id_+1;
    auto bypass_rejoin=frame.bypass_rejoin>=next?frame.bypass_rejoin-next+1:0;
    std::optional<GroundCoverage> checked;
    if(room) {
        // Both original legs can be walkable while the shortcut between
        // them clips a cabinet. Keep the current corner until the real
        // pawn's outgoing chord has floor support and capsule clearance.
        const auto sweep=capture_capsule_sweep(pawn);
        const auto floor=sweep?room_lane(*sweep,*navigation_capsule_room_,frame.position,turn.points[1],
            turn.world_to_metres):std::nullopt;
        if(!floor||std::abs(floor->z-turn.points[1].z)>turn.world_to_metres*.12)return false;
        const RouteLocation end{turn.points.size()-1,1};
        if(const auto length=route_arc_metres(turn,end))
            checked=GroundCoverage{.path_id=next_path_id,.end=end,.end_point=turn.points.back(),
                .metres=*length,.reaches_end=true,.follow_surface=true};
    } else {
        auto* library=nav_library(pawn);
        auto* mesh=library?swept_default_mesh(pawn,library,frame.position,navigation_swept_mesh_):nullptr;
        if(!mesh)return false;
        std::string reason;
        checked=ordinary_ground_path(pawn,library,mesh,turn,next_path_id,policy->budget,reason,bypass_rejoin,GroundProof::SweptTurn);
    }
    if(!checked)return false;
    const auto clearance=horizontal_arc_metres(turn,checked->end);
    if(!clearance||(!checked->reaches_end&&*clearance<=walking_stop_metres(policy->stop_margin_metres,policy->brake_reserve_metres)))
        return false;
    frame.path_sample_seconds=navigation_path_sample_=restamp_after_check(frame);
    frame.path=std::move(turn);navigation_path_=frame.path;
    frame.path_id=navigation_path_id_=next_path_id;
    frame.ground=navigation_ground_=checked;
    frame.ground_stop_margin_metres=policy->stop_margin_metres;
    frame.ground_brake_reserve_metres=policy->brake_reserve_metres;
    frame.bypass_rejoin=navigation_bypass_rejoin_=bypass_rejoin;
    log("NAV swept turn verified from="+coordinates(frame.position)+" waypoint="+coordinates(frame.path.points[1])+
        " path_id="+std::to_string(frame.path_id));
    return true;
}
unsigned UnrealReader::controller_commands() {
    game_thread_=GetCurrentThreadId();
    retry_controller_input();
    const auto status=controller_backend_status();
    if(!status.ready||status.connected!=1) {
        battle_pad_edges_.observe(0,false);
        controller_unavailable_reason_=!status.ready?"Controller input capture is unavailable.":
            status.connected==0?"No active controller was detected.":"More than one controller is active.";
        publish_controller_permission(false,controller_epoch_);controller_modifier_seen_=status.modifier_down;
        publish_battle_controller_permission(false,battle_review_epoch_);
        return 0;
    }
    DWORD foreground{};
    GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    const bool focused=foreground==GetCurrentProcessId();
    const auto pressed=battle_pad_edges_.observe(status.buttons,focused);
    auto* top=focused&&battle_commands_available()&&speech_.ready()?top_widget():nullptr;
    if(top&&top==battle_results_layout_) {
        publish_controller_permission(false,controller_epoch_);
        publish_battle_controller_permission(false,battle_review_epoch_);
        controller_modifier_seen_=status.modifier_down;
        if(pressed&ControllerDpadUp)return ResultUp|ControllerOrigin;
        if(pressed&ControllerDpadDown)return ResultDown|ControllerOrigin;
        return 0;
    }
    if(top&&top==battle_control_layout_) {
        const bool review=battle_review_layout_==top;
        const auto now=GetTickCount64();
        if(review&&now>=battle_binding_checked_) {
            battle_binding_checked_=now+500;
            battle_controller_binding_=battle_review_binding_available(L"Gamepad_LeftThumbstick");
        }
        publish_controller_permission(false,controller_epoch_);
        controller_modifier_seen_=status.modifier_down;
        publish_battle_controller_permission(review&&battle_controller_binding_,battle_review_epoch_);
        unsigned request{};
        for(const auto action:take_battle_controller_actions(battle_review_epoch_)) {
            switch(action) {
            case BattleControllerAction::Opened: request=BattlePanelOpen;break;
            case BattleControllerAction::Closed: request=BattlePanelClose;break;
            case BattleControllerAction::Previous: request=PreviousCategory;break;
            case BattleControllerAction::Next: request=NextCategory;break;
            case BattleControllerAction::Vitals: request=BattleVitals;break;
            case BattleControllerAction::Effects: request=BattleEffects;break;
            case BattleControllerAction::Gauges: request=BattleGauges;break;
            case BattleControllerAction::None: break;
            }
        }
        if(pressed)request|=BattleInputKey;
        if(pressed&ControllerR3)request|=BattleInterrupt;
        return request?request|ControllerOrigin:0;
    }
    publish_battle_controller_permission(false,battle_review_epoch_);
    stage="controller native field permission";
    const auto guard=capture_navigation_guard(true);
    const auto context=guard.pawn?utf8(path(actor_world(guard.pawn)))+"|"+utf8(path(guard.pawn)):std::string{};
    if(context!=controller_context_) {controller_context_=context;++controller_epoch_;}
    bool crossing_ready=!guard.rowing;
    if(guard.rowing) {
        const auto hull=getter<Vec3>(guard.pawn,L"K2_GetActorLocation");
        crossing_ready=hull&&!chapter_three::raft_exits(raft_map(guard.pawn),*hull).empty();
    }
    const bool permitted=guard.eligible&&guard.controller_allowed&&speech_.ready()&&crossing_ready;
    controller_unavailable_reason_=!guard.eligible?guard.reason:!guard.controller_allowed?
        "The modifier has another game binding or its binding could not be read.":!crossing_ready?
        "No current crossing could be verified.":!speech_.ready()?"Speech output is unavailable.":"";
    const bool reserve_field_rb=guard.foreground&&guard.field_surface&&guard.controller_allowed&&speech_.ready()&&
        crossing_ready&&(guard.ground||guard.rowing||guard.flying);
    publish_controller_permission(permitted,controller_epoch_,reserve_field_rb);
    const auto name=controller_modifier()==ControllerModifier::RightShoulder?"RB":
        controller_modifier()==ControllerModifier::RightTrigger?"RT":"LT";
    const auto gate="field="+std::to_string(guard.eligible)+" modifier="+name+" available="+std::to_string(guard.controller_allowed)+" reason="+guard.reason;
    if(gate!=controller_gate_status_){controller_gate_status_=gate;log("CONTROLLER gate "+gate);}
    if(status.modifier_down&&!controller_modifier_seen_&&guard.eligible&&!guard.controller_allowed&&speech_.ready())
        speech_.say(trf("{0} navigation unavailable. Its game binding is assigned to another control or could not be read.",{name}));
    controller_modifier_seen_=status.modifier_down;
    const auto actions=take_controller_actions(controller_epoch_);
    if(!permitted)return 0;
    if(actions.size()>1&&std::find(actions.begin(),actions.end(),ControllerAction::Stop)==actions.end()) {
        speech_.say(tr("Navigation commands arrived together. Release the modifier, then press one command at a time."));return 0;
    }
    unsigned command=0;
    for(const auto action:actions) {
        switch(action) {
        case ControllerAction::Opened:command=ReviewNavigation;break;
        case ControllerAction::PreviousCategory:command=PreviousCategory;break;
        case ControllerAction::NextCategory:command=NextCategory;break;
        case ControllerAction::PreviousTarget:command=Previous;break;
        case ControllerAction::NextTarget:command=Next;break;
        case ControllerAction::Guidance:command=ToggleGuidance;break;
        case ControllerAction::Automatic:command=ToggleAutomatic;break;
        case ControllerAction::Stop:command=StopNavigation;break;
        case ControllerAction::Help:command=Help;break;
        case ControllerAction::None:continue;
        }
        if(command==StopNavigation)break;
    }
    return command?command|ControllerOrigin:0;
}
unsigned UnrealReader::area_browse_commands() {
    if(!area_browse_)return 0;
    auto& browse=*area_browse_;
    if(browse.next>=browse.checks.size())return 0;
    if(navigation_.mode()!=NavigationMode::Off) {
        browse.next=browse.checks.size();browse.request=0;
        browse.route_probes.reset();
        return 0;
    }

    const auto guard=capture_navigation_guard(true);
    if(!guard.foreground||!speech_.ready()||!guard.eligible||!guard.ground||
       browse.revision!=area_browse_revision_||field_selection_context(guard.pawn)!=browse.area) {
        area_browse_.reset();
        return 0;
    }
    if(navigation_category_!=browse.category) {
        browse.next=browse.checks.size();browse.request=0;
        return 0;
    }
    const auto origin=controlled_agent_position(guard.pawn);
    if(!origin||!finite(*origin)||(!same_area_origin(browse.origin,*origin)&&
       !nearby_area_origin(browse.origin,*origin,browse.capsule_radius))) {
        // A new command can browse from the new position. Never restart this
        // pass automatically or replay a selection from the old position.
        browse.next=browse.checks.size();browse.request=0;
        browse.route_probes.reset();
        return 0;
    }

    // Reacquire the actor from the current registries. A collision check can
    // take several slices, and only a completed check updates the buffer.
    const auto started=std::chrono::steady_clock::now();
    stage="verify one area route";
    const auto& id=browse.checks[browse.next];
    const auto target=capture_area_target(guard.pawn,id);
    auto* probes=browse.route_probes.get();
    if(probes) {
        if(probes->refresh(mobliz_lift_poses(guard.pawn)))browse.routes.clear();
        probes->begin_slice();
    }
    const bool reachable=target&&area_target_reachable(guard.pawn,*target,probes);
    const auto elapsed=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-started).count());
    if(probes&&elapsed>=20000&&elapsed>browse.max_us)
        log("NAV area slow check category="+std::to_string(browse.category)+" elapsed_us="+std::to_string(elapsed)+
            " deferred="+std::to_string(probes->deferred()));
    browse.total_us+=elapsed;
    browse.max_us=std::max(browse.max_us,elapsed);
    if(probes&&probes->deferred())return 0;
    ++browse.next;
    ++browse.probes;
    if(target)browse.routes.insert_or_assign(id,AreaRouteVerdict{*origin,target->position,GetTickCount64(),reachable});
    const bool finished=browse.next==browse.checks.size();
    if(finished) {
        log("NAV area checks category="+std::to_string(browse.category)+" probes="+std::to_string(browse.probes)+
            " total_us="+std::to_string(browse.total_us)+" max_frame_us="+std::to_string(browse.max_us));
        browse.probes=browse.total_us=browse.max_us=0;
    }
    // Only an empty list needs a deferred reply. The first usable result is
    // enough to answer it, and the replay cannot start another pass.
    if(!browse.request||(!reachable&&!finished))return 0;
    return std::exchange(browse.request,0u)|AreaSelectionReady;
}
void UnrealReader::movement_tick() {
    game_thread_=GetCurrentThreadId();
    clear_native_walking();
    if(navigation_.mode()==NavigationMode::Off) {
        if(!story_walk_||!story_walk_->recovering_route)return;
        const auto guard=capture_navigation_guard();
        if(!guard.foreground) {
            cancel_auto_walk_trip();
            navigation_speech_stop_pending_="Navigation stopped. Game focus lost.";
            log("NAV cancelled a pending ground retry because game focus was lost");
        } else if(guard.physical_input||controller_walking_state(false).physical_input) {
            cancel_auto_walk_trip();
            navigation_speech_stop_pending_="Automatic walking cancelled by movement.";
            log("NAV cancelled a pending ground retry because the player moved");
        } else if(!guard.eligible) {
            cancel_auto_walk_trip();
            navigation_speech_stop_pending_="Automatic walking stopped. Player control changed.";
            log("NAV cancelled a pending ground retry because field control changed");
        }
        return;
    }
    const auto stop=[this](std::string reason) {
        cancel_auto_walk_trip();
        stop_navigation(std::move(reason),true);
    };
    if(!speech_.ready()) {
        navigation_speech_stop_pending_="Navigation stopped while speech output was unavailable.";
        stop("");log("NAV stopped because speech output became unavailable");return;
    }
    stage="navigation movement guard";
    const auto guard=capture_navigation_guard();
    const bool automatic=navigation_.mode()==NavigationMode::Automatic;
    if(navigation_controller_&&!automatic&&!navigation_controller_available()) {
        stop_navigation("Navigation stopped. Controller unavailable.",true);return;
    }
    if(!guard.foreground){
        navigation_speech_stop_pending_="Navigation stopped. Game focus lost.";
        stop("");log("NAV stopped because game focus was lost");return;
    }
    if(!guard.eligible) {
        if(suspend_auto_walk_trip()||pause_field_guidance())return;
        stop_navigation(trf("Navigation stopped. {0}",{tr(guard.reason)}),true);
        return;
    }
    if(navigation_field_exit_&&navigation_path_sample_==0) {
        const auto current=loaded_travel_location(guard.pawn);
        if(current&&current->area>=0&&travel_arrived(navigation_field_exit_->departure,
                navigation_field_exit_->passage,*current)) {
            log("NAV crossed selected exit map="+std::to_string(current->point.map)+
                " entry="+std::to_string(current->point.entry));
            stop_navigation("",true);
            return;
        }
    }
    if(!(navigation_controller_?guard.controller_allowed:guard.allowed[automatic?AutomaticKey:GuidanceKey])){stop("Navigation stopped. Its control binding is unavailable or assigned to another game control.");return;}
    if(automatic&&guard.physical_input) {
        log("NAV automatic cancelled by a native movement control");
        stop("Automatic walking cancelled by movement.");return;
    }
    if(automatic&&!guard.actuator){stop(trf("Automatic walking unavailable. {0}",{tr(guard.actuator_reason)}));return;}
    const bool resuming_story_beacon=!automatic&&navigation_path_sample_==0;
    if(story_target(target_id_)&&(story_dirty_.exchange(false)||resuming_story_beacon)) {
        // Native progression callbacks revoke stale Story destinations before
        // this engine tick can submit another walking input. Speech stays pending
        // until the normal UI/description capture can establish its priority.
        stage="capture Story input for controller navigation";
        const auto story_capture=capture_story_input(guard.pawn,story_.snapshot());
        if(!automatic&&!story_capture.field_control) {
            pause_field_guidance();
            return;
        }
        const auto update=story_.observe(story_capture,false,speech_.epoch());
        apply_story_update(update);
        if(navigation_.mode()==NavigationMode::Off)return;
    }
    const auto check_controller=[&](bool refresh)->std::optional<ControllerWalkingState> {
        const auto state=controller_walking_state(refresh);
        if(state.read_failed)stop("Automatic walking stopped. Controller state could not be verified.");
        else if(navigation_controller_&&(!state.ready||state.connected!=1))
            stop("Navigation stopped. Controller unavailable.");
        else if(state.physical_input) {
            log("NAV automatic cancelled by left-stick movement");
            stop("Automatic walking cancelled by movement.");
        } else return state;
        return {};
    };
    bool released=false;
    if(automatic&&controller_start_pending_) {
        const auto state=check_controller(false);
        if(!state)return;
        // Keep the walk armed through the original chord. All context and
        // takeover checks above still run while the player releases it.
        if(state->starter_held)return;
        controller_start_pending_=false;
        clear_controller_starter_grace();
        released=true;
    }
    // Resuming through an exit can spend several frames rebuilding the route
    // before the first input can be queued. Give that startup a bounded wait,
    // then measure blockage using the ordinary native movement checks.
    const auto now=GetTickCount64();
    const bool waiting_for_input=automatic&&!navigation_input_path_id_;
    if(waiting_for_input&&!navigation_start_wait_until_)navigation_start_wait_until_=now+4000;
    const bool beginning_movement=released||(waiting_for_input&&now<navigation_start_wait_until_);
    auto frame=navigation_frame(guard.pawn,false,guard.eligible,guard.foreground,guard.physical_input,automatic);
    frame.beginning_movement=beginning_movement;
    // A prompt or braking hold can go several ticks without a walking pulse.
    // A stick takeover during that gap still cancels the chase.
    if(automatic&&frame.mog_tag&&!check_controller(false))return;
    if(!frame.field_eligible){stop("Navigation stopped. Player walking state or location is unavailable.");return;}
    if(frame.target.empty()){stop("Navigation stopped. The selected target has no known position in this area.");return;}
    // The rendered shadow can still describe the previous position on
    // the first frame above a clearing. Sample again after a brief settle.
    if(guard.flying&&!automatic&&frame.activation_reached&&frame.target==target_id_&&
       frame.target_available&&(frame.target.starts_with("landing:")||frame.target.starts_with("side-quest:"))) {
        if(!flight_arrival_since_)flight_arrival_since_=now;
        if(now-flight_arrival_since_<300) {
            beacon_.publish(NavigationMode::Off,{});
            return;
        }
    } else flight_arrival_since_=0;
    if(automatic&&navigation_motion_origin_&&frame.path.valid) {
        const auto origin=*navigation_motion_origin_;
        const auto distance=std::hypot(frame.position.x-origin.x,frame.position.y-origin.y)/frame.path.world_to_metres;
        if(std::isfinite(distance)&&distance>=.1) {
            log("NAV automatic movement observed metres="+std::to_string(distance));
            navigation_motion_origin_.reset();
        }
    }
    const auto previous_leg=navigation_.leg();
    auto update=navigation_.observe(frame);
    const bool checking_floor_turn=update.floor_turn_waypoint!=0;
    if(checking_floor_turn) {
        frame.hold_floor_turn=!recheck_floor_turn(guard.pawn,frame,update.floor_turn_waypoint);
        // A passing recheck stamps its own work; a failed one is still a stall.
        if(frame.hold_floor_turn)restamp_after_check(frame);
        update=navigation_.observe(frame);
    }
    const auto blocked_progress=[&frame](const NavigationBlockedProgress& blocked) {
        return " elapsed="+std::to_string(blocked.seconds)+" moved="+std::to_string(blocked.metres)+
            " stall="+std::to_string(frame.stall_seconds);
    };
    if(update.replan!=NavigationReplan::None) {
        constexpr std::array refresh_reasons{
            "NAV refreshing route",
            "NAV refreshing route after deviation",
            "NAV refreshing route after blocked progress",
            "NAV renewing the verified ground ahead"};
        std::string reason=refresh_reasons[static_cast<std::size_t>(update.replan)];
        if(update.blocked_progress)reason+=blocked_progress(*update.blocked_progress);
        log(reason);
        frame=navigation_frame(guard.pawn,true,guard.eligible,guard.foreground,guard.physical_input,automatic);
        frame.beginning_movement=beginning_movement;
        frame.ground_replanned=true;
        update=navigation_.observe(frame);
    }
    if(update.stopped_auto&&previous_leg) {
        const auto velocity=read<Vec3>(object(guard.pawn,L"CharacterMovement"),L"Velocity",L"StructProperty");
        log("NAV stop sample from="+coordinates(frame.position)+" previous_waypoint="+coordinates(previous_leg->second)+
            " path_id="+std::to_string(frame.path_id)+" points="+std::to_string(frame.path.points.size())+
            (frame.ground?" limit="+std::to_string(static_cast<int>(frame.ground->limit))+
                " penetrating="+std::to_string(frame.ground->penetrating_contact):"")+
            (update.movement_ground_metres?" remaining="+std::to_string(*update.movement_ground_metres):"")+
            " margin="+std::to_string(frame.ground_stop_margin_metres)+
            (update.blocked_progress?" route_blocked"+blocked_progress(*update.blocked_progress):"")+
            (velocity?" speed="+std::to_string(std::hypot(velocity->x,velocity->y,velocity->z)/frame.path.world_to_metres):""));
    }
    if(automatic&&update.mode==NavigationMode::Off) {
        const bool needs_ground_recheck=frame.path.valid&&(update.stopped_for_projection||!frame.ground||
            frame.ground->limit==GroundLimit::Obstruction||frame.ground->limit==GroundLimit::Surface||
            frame.ground->limit==GroundLimit::Projection);
        const auto& last_recovery=story_walk_?story_walk_->recovery_origin:std::nullopt;
        const bool new_recovery_location=!last_recovery||
            std::hypot(frame.position.x-last_recovery->x,frame.position.y-last_recovery->y)>=2.*frame.path.world_to_metres;
        if(update.reached_target) {
            if(story_walk_)story_walk_->at_target=true;
        } else if(update.stopped_auto&&needs_ground_recheck&&frame.foreground&&frame.field_eligible&&
                  !frame.manual_input&&story_walk_&&new_recovery_location) {
            // A prior projection can end at an inset mesh corner.
            // Release movement, let the pawn settle, and plan once from its fresh position.
            story_walk_->recovering_route=true;
            story_walk_->recovery_origin=frame.position;
            story_walk_->retry_at=GetTickCount64()+200;
            update.speech.clear();
            log("STORY WALK refreshing from the current position after lost ground support");
        } else cancel_auto_walk_trip();
    }
    if(guard.flying&&update.mode==NavigationMode::Manual&&update.beacon&&frame.field_eligible&&
       frame.foreground&&!description_busy_&&update.speech.empty()) {
        const auto landing=airship_can_land(guard.pawn);
        if(flight_progress_.observe(frame.sample_seconds,update.beacon->azimuth_degrees,
                                    update.beacon->remaining_metres,landing))
            update.speech.push_back({flight_instruction(frame,landing),false});
    }
    navigation_output(update,true);
    if(!update.movement)return;
    if(update.movement_waypoint&&ordinary_walking(guard.pawn))if(const auto sinkhole=capture_antlion_sinkhole(guard.pawn,frame.position)) {
        const auto capsule=antlion_player_capsule(guard.pawn);
        const auto waypoint=*update.movement_waypoint;
        const auto length=std::hypot(waypoint.x-frame.position.x,waypoint.y-frame.position.y);
        const auto braking=std::max(1.25,frame.ground_stop_margin_metres+.65)*frame.path.world_to_metres;
        const auto fraction=length>braking?braking/length:1.;
        const Vec3 before_stop{frame.position.x+(waypoint.x-frame.position.x)*fraction,
            frame.position.y+(waypoint.y-frame.position.y)*fraction,frame.position.z+(waypoint.z-frame.position.z)*fraction};
        if(!capsule||walking_segment_crosses_activation_box(*sinkhole,*capsule,frame.position,before_stop)) {
            log("NAV paused before Antlion sinkhole from="+coordinates(frame.position));
            const bool announced=std::exchange(antlion_warning_announced_,true);
            stop(announced?tr("Automatic walking paused before quicksand."):
                trf("Automatic walking paused. {0}",{tr(antlion_warning)}));
            return;
        }
    }
    const auto pivot=(frame.bypass_rejoin||frame.check_route_turns)&&previous_leg&&update.movement_waypoint&&!frame.path.points.empty()&&
        (update.movement_waypoint->x!=frame.path.points.back().x||update.movement_waypoint->y!=frame.path.points.back().y);
    std::wstring_view steering_mesh=navigation_capsule_mesh_;
    if(steering_mesh.empty()&&navigation_swept_mesh_.ends_with(L".RecastNavMesh-Default")&&world_map(actor_world(guard.pawn)))
        steering_mesh=navigation_swept_mesh_;
    const auto pulse=update.movement_waypoint?prepare_walking_pulse(guard.pawn,steering_mesh,
        frame.position,*update.movement,*update.movement_waypoint,frame.path.world_to_metres,update.movement_ground_metres,
        pivot?std::wstring_view(navigation_swept_mesh_):std::wstring_view{},navigation_capsule_room_,
        pivot&&navigation_capsule_room_&&frame.check_route_turns):std::nullopt;
    if(!pulse) {
        if(navigation_capsule_room_&&arcane_library_world(guard.pawn)&&chapter_five::library::at_north_gallery_crest(frame.position))
            stop("Automatic walking paused at the north gallery bend. Start the manual beacon to follow the turn.");
        else stop("Automatic walking stopped. Clearance or braking room could not be verified.");
        return;
    }
    if(!pulse->pawn)return;
    const auto controller=check_controller(navigation_input_path_id_!=frame.path_id||checking_floor_turn);
    if(!controller||controller->starter_held)return;
    // Recheck control immediately before queuing a single native walking tick.
    DWORD final_foreground{};GetWindowThreadProcessId(GetForegroundWindow(),&final_foreground);
    // Getters and the synchronous path query do not yield the game thread.
    // Recheck asynchronous focus and walking control. The fresh XInput poll
    // above covers controller changes during the path query.
    if(final_foreground!=GetCurrentProcessId()||player()!=guard.pawn||ground_travel(guard.pawn)!=pulse->travel||!get_bool(guard.pawn,L"IsEnableUnitInput")||
       get_bool(guard.pawn,L"IsPaused",true)||get_bool(guard.pawn,L"IsMoveInputIgnored",true)) {
        if(final_foreground!=GetCurrentProcessId()) {
            navigation_speech_stop_pending_="Navigation stopped. Game focus lost.";
            stop("");log("NAV stopped because game focus was lost before movement");
        } else if(!suspend_auto_walk_trip()&&!pause_field_guidance())stop("Automatic walking stopped. Player control changed.");
        return;
    }
    if(!navigation_input_path_id_) {
        navigation_motion_origin_=frame.position;
        log("NAV automatic input queued for native walking");
    }
    queue_native_walking(*pulse);
    navigation_input_path_id_=frame.path_id;
    if(released)log("NAV controller start released");
}
void UnrealReader::on_event(resonance::unreal::UObject* object,resonance::unreal::UFunction* fn,void* params) {
    if(!game_thread_||GetCurrentThreadId()!=game_thread_||!object||!fn) return;
    const auto name=fn->GetNamePrivate().ToString();
    if(name==L"InputScroll"&&params&&is(object,journal_class)&&
       path(fn)==L"/Game/UI/MainMenu/Journal/Widget/WBP_JournalLayout.WBP_JournalLayout_C:InputScroll"&&fn->GetParmsSize()>=5) {
        auto* axis=fn->FindProperty(FName(L"InAxis",FNAME_Find));
        if(axis&&axis->GetOffset_Internal()==0&&axis->GetSize()==4&&axis->field_class()&&
           axis->field_class()->GetName()==L"FloatProperty") {
            float value{};
            std::memcpy(&value,params,sizeof value);
            if(std::isfinite(value)&&std::abs(value)>.01f) {
                auto* model=blueprint_object(object,journal_class,L"VM_Journal");
                if(const auto quest=read<int>(model,L"FocusQuestId",L"IntProperty");quest&&*quest>0) {
                    journal_scroll_={object,*quest,GetTickCount64()};
                    menu_focus_changed_=true;
                }
            }
        }
    }
    if((name==L"HandleInputDirection"&&fn->GetParmsSize()==32&&
        is(object,L"/Script/mucha.CPP_GameWidgetInputManager"))||
       ((name==L"BP_OnItemFocused"||name==L"BP_OnFocusedItemByIndex")&&
        is(object,L"/Script/EnhancedUI.CPP_WBP_MenuBase"))||
       (name==L"HandleEntriesGenerated"&&fn->GetParmsSize()==4&&
        is(object,L"/Script/mucha.CPP_WBP_ListViewMenuBase"))) menu_focus_changed_=true;
    if(name==L"HandleDisplayDamage")stage="capture battle result "+utf8(path(fn));
    battle_input_.on_event(object,fn,params);
    const bool scenario_update=(((name==L"HandleSaveDataUpdate"||name==L"HandleBeginMap")&&fn->GetParmsSize()==8)||
        (name==L"OnLoadAsset"&&fn->GetParmsSize()==0))&&is(object,L"/Script/mucha.CPP_ScenarioSubsystem");
    const bool quest_update=(name==L"HandleUpdateScenario"||name==L"HandleSaveDataUpdate"||name==L"HandleUpdateSaveData"||
        name==L"HandleUpdateRequest")&&is(object,L"/Script/mucha.CPP_QuestSubsystem");
    if(scenario_update||quest_update) {story_dirty_=true;++area_browse_revision_;}
    if((name==L"SetActorHiddenInGame"||name==L"SetActorEnableCollision")&&fn->GetParmsSize()==1&&
       (is(object,L"/Script/mucha.CPP_MapGimmick")||is(object,L"/Script/mucha.CPP_MapTransitionTrigger")))
        ++area_browse_revision_;
    if(name==L"BP_SetSpeakerName" && params && fn->GetParmsSize()==16 && is(object,L"/Script/mucha.CPP_WBP_TalkWindow")) {
        if(speakers_.size()>32) speakers_.clear();
        speakers_[utf8(path(object))]=clean(reinterpret_cast<FText*>(params)->ToString());
    }
    if(name==L"BP_BeginText" && fn->GetParmsSize()==0 && is(object,L"/Script/mucha.CPP_WBP_TextWindow")) {
        if(lines_.size()>32) lines_.clear();
        ++lines_[utf8(path(object))];
    }
}
bool UnrealReader::suspend_auto_walk_trip() {
    if(navigation_.mode()!=NavigationMode::Automatic)return false;
    if(story_walk_)story_walk_->continuation.interrupt();
    else if(destination_leg_&&destination_leg_->mode==NavigationMode::Automatic)destination_leg_->continuation.interrupt();
    else return false;
    stop_navigation("",true);
    log(story_walk_?"STORY WALK suspended":"TRAVEL automatic leg suspended");
    return true;
}

bool UnrealReader::pause_field_guidance() {
    const auto mode=navigation_.mode();
    if(mode==NavigationMode::Off||navigation_.target()!=target_id_||navigation_crossing_||
       (mode==NavigationMode::Automatic&&(story_target(target_id_)||destination_leg_)))return false;
    if(navigation_path_sample_!=0)log("NAV field guidance paused target="+target_id_);
    navigation_path_={};navigation_path_sample_=0;navigation_ground_.reset();
    navigation_activation_arrival_metres_.reset();
    navigation_door_approach_=false;
    navigation_room_door_.clear();
    navigation_input_path_id_=0;navigation_start_wait_until_=0;navigation_motion_origin_.reset();
    navigation_.pause();
    beacon_.publish(NavigationMode::Off,{});
    return true;
}

void UnrealReader::cancel_auto_walk_trip() {
    story_walk_.reset();
    if(destination_leg_&&destination_leg_->mode==NavigationMode::Automatic) {
        destination_leg_.reset();
        destination_excluded_.clear();
    }
}

std::string automatic_resume_issue(const NavigationGuard& guard,bool controller) {
    if(controller&&!guard.controller_allowed)return "Controller navigation is unavailable.";
    if(!controller&&!guard.allowed[AutomaticKey])return guard.conflicts[AutomaticKey];
    if(!guard.actuator)return trf("Automatic walking unavailable. {0}",{tr(guard.actuator_reason)});
    const auto state=controller_walking_state(true);
    if(state.read_failed||(controller&&(!state.ready||state.connected!=1)))
        return "Start automatic walking when controller input is available.";
    if(guard.physical_input||state.physical_input)return "Automatic walking cancelled by movement.";
    return {};
}

void UnrealReader::follow_destination_leg(UObject* pawn,const TravelLocation& here,
        const TravelPassage& passage,const std::string& target,NavigationMode mode,bool controller,TravelHandoff handoff,
        const TrackedQuest* quest) {
    const auto guard=capture_navigation_guard();
    if(guard.pawn!=pawn||!guard.foreground||!guard.eligible||!guard.ground)return;
    const bool automatic=mode==NavigationMode::Automatic;
    const bool resuming=handoff!=TravelHandoff::Wait;
    if(controller&&!guard.controller_allowed) {
        speech_.say(tr("Controller navigation is unavailable. Start guidance when it is available."));return;
    }
    if(automatic&&!guard.actuator){
        speech_.say(trf("Automatic walking unavailable. {0}",{tr(guard.actuator_reason)}));return;
    }
    if(automatic&&resuming) {
        if(const auto issue=automatic_resume_issue(guard,controller);!issue.empty()) {
            speech_.say(tr(issue));return;
        }
    }
    target_id_=quest?quest->journal_id():target;
    destination_leg_=DestinationLeg{here,passage,mode,controller,{}};
    if(quest) {
        destination_leg_->quest=*quest;
        destination_leg_->quest_exit=target;
    }
    target_type_.clear();
    if(automatic&&controller&&!resuming)controller_automatic_starter_grace();
    const auto route=navigation_frame(pawn,true,guard.eligible,guard.foreground,guard.physical_input,automatic);
    auto update=navigation_.start(mode,route);
    navigation_controller_=update.mode!=NavigationMode::Off&&controller;
    controller_start_pending_=update.mode==NavigationMode::Automatic&&controller&&!resuming;
    const auto name=quest?(quest->destination.empty()?quest->title:quest->destination):
        localized_map_title(destination_map_,current_language());
    if(!update.speech.empty())
        update.speech.front().text=trf("To {0}. {1}",{name,update.speech.front().text});
    navigation_output(update);
    if(update.mode==NavigationMode::Off&&!update.reached_target) {
        destination_leg_.reset();
        destination_excluded_.clear();
        return;
    }
    log((quest?"TRAVEL next quest="+std::to_string(quest->id):"TRAVEL next destination="+std::to_string(destination_map_))+
        " from="+std::to_string(here.point.map)+
        " area="+std::to_string(here.area)+" via="+std::to_string(passage.trigger)+" arrival="+
        std::to_string(passage.arrival.map)+":"+std::to_string(passage.arrival.entry)+
        (automatic?" mode=automatic":" mode=manual")+
        (handoff==TravelHandoff::BattleReturn?" handoff=battle":resuming?" handoff=exit":" handoff=start"));
}

void UnrealReader::destination_commands(UObject* pawn,unsigned commands,bool category_changed,const TrackedQuest* quest,
        TravelHandoff handoff) {
    constexpr unsigned action=Route|ToggleGuidance|ToggleAutomatic;
    constexpr unsigned select=Previous|Next|PreviousCategory|NextCategory;
    const auto current_name=quest?(quest->destination.empty()?quest->title:quest->destination):
        localized_map_title(destination_map_,current_language());
    if(!quest&&commands==static_cast<unsigned>(ReviewNavigation|ControllerOrigin)) {
        speech_.say(current_name.empty()?tr("Destinations."):trf("Destinations. {0}.",{current_name}));
        return;
    }
    if((commands&(ToggleGuidance|ToggleAutomatic))&&destination_leg_) {
        const auto requested=commands&ToggleAutomatic?NavigationMode::Automatic:NavigationMode::Manual;
        if(navigation_.mode()==requested||(!(commands&ControllerOrigin)&&destination_leg_->mode==requested)) {
            if(commands&ControllerOrigin){
                speech_.say(tr(requested==NavigationMode::Manual?"Guidance is already on.":"Automatic walking is already on."));
                return;
            }
            destination_leg_.reset();
            destination_excluded_.clear();
            stop_navigation("");
            speech_.say(tr(requested==NavigationMode::Automatic?"Automatic walking off.":"Guidance off."));
            return;
        }
    }
    const auto here=loaded_travel_location(pawn);
    if(!here){speech_.say(tr("The current area is still loading."));return;}
    const bool browse=!quest&&(category_changed||(commands&(select|ReviewNavigation))!=0);
    if(quest) {
        if(quest->goals.empty()) {
            speech_.say(journal_label(*quest)+". "+tr("The game gives no destination map for this objective."));
            return;
        }
        if(std::find(quest->goals.begin(),quest->goals.end(),here->point.map)!=quest->goals.end()) {
            speech_.say(journal_label(*quest)+". "+tr("You are in the destination area. No local quest marker is visible."));
            return;
        }
        if(handoff==TravelHandoff::Wait&&!destination_leg_)destination_excluded_.clear();
    } else if(!browse&&!current_name.empty()&&area_input_detail::map_title(here->point.map)==area_input_detail::map_title(destination_map_)) {
        speech_.say(trf("You are at {0}.",{current_name}));return;
    }
    const auto crossed=browse?std::span<const TravelPassage>{}:std::span<const TravelPassage>{destination_excluded_};
    const auto options=destination_options(pawn,*here,crossed,quest);
    auto* picked=quest?(options.places.empty()?nullptr:&options.places.front()):destination_choice(options,destination_map_);
    if(browse) {
        if(options.places.empty()){speech_.say(tr("Destinations. No walking destinations are available from here."));return;}
        auto index=picked?static_cast<std::size_t>(picked-options.places.data()):options.places.size();
        if(commands&Next)index=index==options.places.size()?0:(index+1)%options.places.size();
        if(commands&Previous)index=index==0||index==options.places.size()?options.places.size()-1:index-1;
        if(index==options.places.size())index=0;
        picked=&options.places[index];
        if(area_input_detail::map_title(destination_map_)!=area_input_detail::map_title(picked->map)) {
            destination_leg_.reset();
            destination_excluded_.clear();
            stop_navigation("");
        }
        destination_map_=picked->map;
        speech_.say((category_changed?tr("Destinations.")+" ":std::string{})+
            trf(picked->leg_count==1?"{0}. {1} passage. {2}":"{0}. {1} passages. {2}",
                {localized_map_title(picked->map,current_language()),std::to_string(picked->leg_count),
                 trf("{0} of {1}",{std::to_string(index+1),std::to_string(options.places.size())})}));
    }
    if(!(commands&action))return;
    if(!picked) {
        if(quest&&quest->id==22&&!quest->destination.empty()&&options.blocked.empty()) {
            speech_.say(trf("Use the world map to fast travel to {0}.",{quest->destination}));
            return;
        }
        if(quest&&!options.blocked.empty()) {
            speech_.say(journal_label(*quest)+". "+tr("The path ahead is blocked. Try guidance again from another position."));
            return;
        }
        speech_.say(current_name.empty()?tr("Choose a destination first."):
            trf("A walking route to {0} is unavailable from here.",{current_name}));
        return;
    }
    const auto& leg=options.first[picked->first_leg];
    if(commands&Route) {
        const auto path=route_snapshot(pawn,leg.target.actor,leg.target.position,false);
        const auto directions=path?describe_route(path->snapshot):std::nullopt;
        speech_.say(trf("To {0}. Next, {1}. {2}",
            {quest?current_name:localized_map_title(picked->map,current_language()),leg.target.snapshot.label,
             directions?*directions:tr("Use the game's interaction control when available.")}));
    }
    if(commands&(ToggleGuidance|ToggleAutomatic)) {
        const auto mode=(commands&ToggleAutomatic)?NavigationMode::Automatic:NavigationMode::Manual;
        if(quest)destination_excluded_.insert(destination_excluded_.end(),options.blocked.begin(),options.blocked.end());
        follow_destination_leg(pawn,*here,leg.passage,leg.target.snapshot.id,mode,(commands&ControllerOrigin)!=0,handoff,quest);
    }
}

void UnrealReader::arm_quest_exit(UObject* pawn,UObject* actor,const TrackedQuest& quest,
        NavigationMode mode,bool controller) {
    if(!target_id_.starts_with(quest.prefix())||!is(actor,L"/Script/mucha.CPP_MapTransitionTrigger"))return;
    const auto here=loaded_travel_location(pawn);
    const auto exit=capture_story_exit_route(pawn,actor);
    const auto trigger=read<int>(actor,L"m_UniqueId",L"IntProperty");
    if(!here||!exit||exit->actor!=actor||exit->event_only||!exit->destination_point||!trigger||*trigger<0)return;
    destination_leg_=DestinationLeg{*here,{here->point.map,*trigger,{exit->destination_map,*exit->destination_point}},
        mode,controller,{},false,quest};
}

void UnrealReader::observe_destination(UObject* pawn,bool battle) {
    if(!destination_leg_||navigation_category_!=(destination_leg_->quest?side_quests_category:
            destination_leg_->esper_marker?markers_category:destination_category))return;
    DWORD foreground{};GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    if(foreground!=GetCurrentProcessId()||!speech_.ready()) {
        log("TRAVEL destination guidance cleared because game focus or speech output is unavailable");
        destination_leg_.reset();
        destination_excluded_.clear();
        return;
    }
    auto& trip=*destination_leg_;
    if(battle) {
        // Retain the selected manual route while the fight and results own
        // input. Its next cue still requires a fresh route from grounded feet.
        if(trip.mode==NavigationMode::Manual)pause_field_guidance();
        else suspend_auto_walk_trip();
    }
    auto current=!battle&&!description_busy_&&pawn?loaded_travel_location(pawn):std::nullopt;
    if(current&&(current->point!=trip.departure.point||trip.continuation.pending()||
        travel_arrived(trip.departure,trip.passage,*current))) {
        const auto control=capture_navigation_guard();
        if(control.pawn!=pawn||!control.eligible||!control.ground)current.reset();
    }
    const auto handoff=trip.continuation.observe(trip.departure,trip.passage,current,battle);
    if(handoff==TravelHandoff::Wait)return;
    const auto previous=std::exchange(destination_leg_,std::nullopt).value();
    stop_navigation("");
    if(handoff==TravelHandoff::Stopped||handoff==TravelHandoff::DifferentArrival) {
        destination_excluded_.clear();
        speech_.say(tr(handoff==TravelHandoff::Stopped?"Automatic walking stopped. Start it again to continue.":
            "Destination kept. Start guidance to find a route from here."));
        return;
    }
    std::string quest_pin;
    UObject* quest_actor=nullptr;
    if(previous.quest) {
        const auto quest=capture_tracked_quest(pawn);
        if(quest!=previous.quest) {
            destination_excluded_.clear();
            speech_.say(tr("The tracked objective changed. Review Side Quests."));
            return;
        }
        if(previous.controller&&previous.mode==NavigationMode::Manual&&!navigation_controller_available()) {
            speech_.say(tr("Destination kept. Start guidance when controller navigation is available."));
            return;
        }
        const auto prefix=quest->prefix();
        for(const auto& marker:navigation_markers(pawn)) {
            if(!marker.side_quest||!marker.id.starts_with(prefix))continue;
            if(!quest_pin.empty()) {
                destination_excluded_.clear();
                speech_.say(quest->title+". "+tr("Choose a target with Page Up or Page Down, or F6 and F7."));
                return;
            }
            quest_pin=marker.id;
            quest_actor=marker.actor;
        }
        if(quest_pin.empty()) {
            if(handoff==TravelHandoff::Crossed)destination_excluded_.push_back(previous.passage);
            const unsigned command=previous.mode==NavigationMode::Automatic?ToggleAutomatic:ToggleGuidance;
            destination_commands(pawn,command|(previous.controller?ControllerOrigin:0u),false,&*quest,handoff);
            return;
        }
        destination_excluded_.clear();
    }
    if(previous.esper_marker||previous.quest) {
        const auto guard=capture_navigation_guard();
        if(guard.pawn!=pawn||!guard.foreground||!guard.eligible||!guard.ground)return;
        const bool automatic=previous.mode==NavigationMode::Automatic;
        if(automatic) {
            if(const auto issue=automatic_resume_issue(guard,previous.controller);!issue.empty()) {
                speech_.say(tr(issue));return;
            }
        } else if(previous.controller&&(!guard.controller_allowed||!navigation_controller_available())) {
            speech_.say(tr("Destination kept. Start guidance when controller navigation is available."));return;
        }
        target_id_=previous.quest?quest_pin:thunderclap_esper_id_;
        target_type_.clear();
        if(navigation_selections_.size()>=64)navigation_selections_.clear();
        navigation_selections_[field_selection_context(pawn)].targets[navigation_category_]=target_id_;
        const auto frame=navigation_frame(pawn,true,guard.eligible,guard.foreground,guard.physical_input,automatic);
        const auto update=navigation_.start(previous.mode,frame);
        navigation_controller_=update.mode!=NavigationMode::Off&&previous.controller;
        navigation_output(update);
        if(previous.quest&&(update.mode!=NavigationMode::Off||update.reached_target))
            arm_quest_exit(pawn,quest_actor,*previous.quest,previous.mode,previous.controller);
        if(previous.esper_marker&&handoff==TravelHandoff::BattleReturn&&(update.mode!=NavigationMode::Off||update.reached_target))
            destination_leg_=DestinationLeg{*current,previous.passage,previous.mode,previous.controller,{},true};
        log(std::string(previous.quest?"TRAVEL quest marker resumed map=":"TRAVEL Esper marker resumed map=")+std::to_string(current->point.map)+
            " entry="+std::to_string(current->point.entry));
        return;
    }
    const auto name=localized_map_title(destination_map_,current_language());
    if(handoff==TravelHandoff::Crossed) {
        destination_excluded_.push_back(previous.passage);
        log("TRAVEL arrived map="+std::to_string(current->point.map)+" entry="+std::to_string(current->point.entry));
        if(area_input_detail::map_title(current->point.map)==area_input_detail::map_title(destination_map_)) {
            speech_.say(trf("Arrived at {0}.",{name}));
            destination_excluded_.clear();
            return;
        }
    }
    if(previous.controller&&previous.mode==NavigationMode::Manual&&!navigation_controller_available()) {
        speech_.say(tr("Destination kept. Start guidance when controller navigation is available."));
        return;
    }
    const auto options=destination_options(pawn,*current,destination_excluded_);
    const auto* chosen=destination_choice(options,destination_map_);
    if(!chosen){speech_.say(trf("A walking route to {0} is unavailable from here.",{name}));return;}
    const auto& leg=options.first[chosen->first_leg];
    follow_destination_leg(pawn,*current,leg.passage,leg.target.snapshot.id,previous.mode,previous.controller,handoff);
}

void UnrealReader::arm_story_walk(UObject* pawn,bool controller,const NavigationUpdate& started) {
    story_walk_.reset();
    if(started.mode!=NavigationMode::Automatic&&!started.reached_target)return;
    const auto here=loaded_travel_location(pawn);
    const auto& snapshot=story_.snapshot();
    if(!here||here->point.map!=snapshot.map_id)return;
    const auto destinations=story_destinations(snapshot);
    const auto selected=std::find_if(destinations.begin(),destinations.end(),[&](const auto& step) {
        return story_target_id(snapshot,step)==target_id_;
    });
    if(selected==destinations.end())return;
    std::optional<TravelPassage> expected;
    UObject* exit_source=nullptr;
    if(navigation_room_door_.empty()&&!selected->exit_source.empty())
        exit_source=UObjectGlobals::StaticFindObject(selected->exit_source.c_str());
    else {
        // Direct quest goals can refer to a transition actor without the
        // related-exit flag used by filtered goal discovery.
        const auto& gate=navigation_room_door_.empty()?selected->actor_id:navigation_room_door_;
        for(auto* actor:find(L"CPP_MapTransitionTrigger"))if(utf8(path(actor))==gate) {
            exit_source=actor;
            break;
        }
    }
    if(!exit_source&&here->point==TravelPoint{3250,13}&&here->area==12&&snapshot.main_progress==6130) {
        // Holding Up on the Dragon trial's ladder can carry the player
        // straight through the walk-in passage before Story sees the top.
        for(auto* ladder:find(L"CPP_MapGimmickLadder")) {
            if(actor_world(ladder)!=actor_world(pawn)||read<int>(ladder,L"m_UniqueId")!=80||
                utf8(path(ladder))!=selected->actor_id)continue;
            auto* gate=UObjectGlobals::StaticFindObject(
                L"/Game/Map/Dng/08Gro/08Gro_43/GD/Dng_08Gro_43_01_GD.Dng_08Gro_43_01_GD:"
                L"PersistentLevel.BP_MapTransitionTrigger_C_10");
            const auto route=capture_story_exit_route(pawn,gate);
            if(route&&route->destination_map==3250&&route->destination_point==15&&read<int>(gate,L"m_UniqueId")==2)
                exit_source=gate;
            break;
        }
    }
    if(!exit_source&&here->point.map==3040&&here->area==3&&snapshot.main_progress==1190&&
       selected->id.ends_with("|step:kolobos-bridge-ladder")) {
        // The player climbs with the native controls. The top has a separate
        // walk-in transition back to the bridge hall.
        auto* gate=UObjectGlobals::StaticFindObject(
            L"/Game/Map/Dng/03Kol/03Kol_40/GD/Dng_03Kol_40_11_GD.Dng_03Kol_40_11_GD:"
            L"PersistentLevel.BP_MapTransitionTrigger_C_5");
        const auto route=capture_story_exit_route(pawn,gate);
        if(route&&route->destination_map==3040&&route->destination_point==102&&read<int>(gate,L"m_UniqueId")==8)
            exit_source=gate;
    }
    if(const auto route=capture_story_exit_route(pawn,exit_source);route&&route->destination_point&&!route->event_only) {
        const auto trigger=read<int>(route->actor,L"m_UniqueId",L"IntProperty");
        if(trigger&&*trigger>=0)expected=TravelPassage{here->point.map,*trigger,{route->destination_map,*route->destination_point}};
    }
    story_walk_=StoryWalk{*here,expected,selected->id,snapshot.destination_epoch,snapshot.main_progress,
        controller,started.reached_target,{}};
    log("STORY WALK armed map="+std::to_string(snapshot.map_id)+" target="+selected->label+
        (expected?" passage="+std::to_string(expected->trigger):""));
}

void UnrealReader::observe_story_walk(UObject* pawn,bool battle) {
    if(!story_walk_||navigation_category_!=story_category)return;
    DWORD foreground{};GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    // Native scenes can return focus in a different frame from field control.
    // Active movement already cancels on focus loss in movement_tick.
    if(foreground!=GetCurrentProcessId())return;
    if(!speech_.ready()) {
        story_walk_.reset();return;
    }
    if(battle)suspend_auto_walk_trip();
    auto& trip=*story_walk_;
    const auto& snapshot=story_.snapshot();
    auto current=!battle&&!description_busy_&&pawn?loaded_travel_location(pawn):std::nullopt;
    if(current&&(!snapshot.ready||snapshot.map_id!=current->point.map||snapshot.destination_epoch.empty()||
       snapshot.world!=utf8(path(actor_world(pawn)))||snapshot.player!=utf8(path(pawn))))current.reset();
    const bool same_west_stair_route=current&&current->point.map==3020&&trip.progress==1110&&
        trip.departure.area==2&&current->area==3&&trip.epoch.ends_with("|step:grandshelt-castle-ladder");
    const bool recover_route=trip.recovering_route&&!battle&&current&&current->point==trip.departure.point&&
        (current->area==trip.departure.area||same_west_stair_route)&&
        snapshot.destination_epoch==trip.epoch&&snapshot.main_progress==trip.progress;
    if(trip.recovering_route&&!battle&&!recover_route) {
        story_walk_.reset();speech_.say(tr("Automatic walking stopped. A fresh route could not be verified."));return;
    }
    const bool progressed=snapshot.main_progress&&trip.progress&&*snapshot.main_progress>*trip.progress&&
        (trip.at_target||trip.continuation.pending());
    // Sakura's barrier scene moves the pawn into the lower hall while keeping
    // the map manager's original entry point and the same objective progress.
    const bool crossed_tower_entrance=current&&trip.continuation.pending()&&
        trip.selected.ends_with("|step:tower-barrier")&&trip.departure.point.map==3280&&
        trip.departure.area==0&&current->area==3&&trip.progress==8000&&snapshot.main_progress==8000;
    // The bridge encounter drops the party in the ladder room without using a
    // transition gate. The entry point and objective stay the same.
    const bool crossed_kolobos_bridge=current&&trip.continuation.pending()&&trip.departure.point.map==3040&&
        (trip.departure.area==1||trip.departure.area==6)&&current->area==3&&trip.progress==1190&&snapshot.main_progress==1190&&
        trip.selected.ends_with("|step:kolobos-bridge-event")&&snapshot.destination_epoch.ends_with("|step:kolobos-bridge-ladder");
    const bool crossed_lab=current&&trip.continuation.pending()&&trip.departure.point.map==chapter_six_lab::map_id&&
        trip.progress&&trip.progress==snapshot.main_progress&&chapter_six_lab::walk_on_handoff(*trip.progress,
            trip.departure.area,current->area,trip.selected,snapshot.destination_epoch);
    const bool next_step=(trip.at_target||crossed_tower_entrance||crossed_kolobos_bridge||crossed_lab)&&
        current&&current->point==trip.departure.point&&
        !snapshot.next_step.empty()&&snapshot.destination_epoch!=trip.epoch;
    if(current&&(trip.continuation.pending()||progressed||next_step||recover_route||current->point!=trip.departure.point||
       (trip.passage&&travel_arrived(trip.departure,*trip.passage,*current)))) {
        const auto guard=capture_navigation_guard();
        if(guard.pawn!=pawn||!guard.eligible)current.reset();
        else if(recover_route&&guard.physical_input) {
            story_walk_.reset();speech_.say(tr("Automatic walking off."));return;
        } else if(!guard.ground) {
            story_walk_.reset();speech_.say(story_status(snapshot));return;
        } else if(trip.at_target&&trip.passage&&
                  ((trip.departure.point==TravelPoint{3250,13}&&trip.departure.area==12&&trip.passage->trigger==2)||
                   (trip.departure.point.map==3040&&trip.departure.area==3&&trip.passage->trigger==8))&&
                  travel_arrived(trip.departure,*trip.passage,*current)&&
                  (guard.physical_input||controller_walking_state(true).physical_input)) {
            // The same Up input that climbs the ladder can still be held
            // when the passage at the top gives the player control again.
            const auto now=GetTickCount64();
            if(!trip.retry_until)trip.retry_until=now+750;
            if(now<trip.retry_until)return;
        }
    }
    const auto handoff=trip.continuation.observe(trip.departure,trip.passage,current,battle,progressed||next_step||recover_route);
    if(handoff==TravelHandoff::Wait)return;
    const auto now=GetTickCount64();
    if(trip.retry_at>now)return;
    auto previous=std::exchange(story_walk_,std::nullopt).value();
    stop_navigation("");
    if(handoff==TravelHandoff::Stopped||handoff==TravelHandoff::DifferentArrival) {
        speech_.say(tr("Automatic Story walking stopped. Start it again to continue."));return;
    }
    const auto next=continue_story_target(snapshot,previous.selected);
    if(!next) {
        speech_.say(trf("{0} Choose the next Story target to continue walking.",{story_status(snapshot)}));return;
    }
    const auto guard=capture_navigation_guard();
    if(guard.pawn!=pawn||!guard.foreground||!guard.eligible||!guard.ground) {
        story_walk_=std::move(previous);
        return;
    }
    if(const auto issue=automatic_resume_issue(guard,previous.controller);!issue.empty()) {
        speech_.say(tr(issue));return;
    }
    target_id_=story_target_id(snapshot,*next);
    target_type_.clear();
    const auto route=navigation_frame(pawn,true,guard.eligible,guard.foreground,guard.physical_input,true);
    const auto started=navigation_.start(NavigationMode::Automatic,route);
    if(!recover_route&&handoff==TravelHandoff::StoryAdvance&&next->exit&&started.mode!=NavigationMode::Automatic&&
       !started.reached_target) {
        // A native door can report open before its collision has cleared.
        // Let the newly disclosed passage settle and recheck it with live control and collision.
        if(!previous.retry_until) {
            previous.retry_until=now+2400;
            log("STORY WALK waiting for passage clearance target="+next->label);
        }
        if(now<previous.retry_until) {
            previous.retry_at=now+200;
            story_walk_=std::move(previous);
            return;
        }
    }
    navigation_controller_=started.mode==NavigationMode::Automatic&&previous.controller;
    navigation_output(started);
    arm_story_walk(pawn,previous.controller,started);
    if(!story_walk_)return;
    if(recover_route)story_walk_->recovery_origin=previous.recovery_origin;
    const auto area=field_selection_context(pawn);
    if(navigation_selections_.size()>=64&&!navigation_selections_.contains(area))navigation_selections_.clear();
    navigation_selection_context_=area;
    navigation_selections_[area].targets[story_category]=target_id_;
    const auto reason=recover_route?"replan":handoff==TravelHandoff::BattleReturn?"battle":
        handoff==TravelHandoff::Crossed?"exit":"objective";
    log("STORY WALK resumed via="+std::string(reason)+" map="+std::to_string(snapshot.map_id)+" target="+next->label);
}

UnrealReader::UnrealReader(Speech& speech,RouteBeaconOutput& beacon,std::filesystem::path audio_settings_file)
    :speech_(speech),beacon_(beacon),audio_settings_file_(std::move(audio_settings_file)),
     audio_settings_(load_audio_settings(audio_settings_file_)),
     description_history_(audio_settings_file_.parent_path()/L"DescriptionHistory") {
    beacon_.set_settings(audio_settings_);
    haptics::configure(audio_settings_);
    load_found_spots(audio_settings_file_.parent_path()/L"GrindSpotsFound.tsv");
    load_known_zones(audio_settings_file_.parent_path()/L"EncounterZones.tsv");
    load_obtained_espers(audio_settings_file_.parent_path()/L"EspersObtained.txt");
    load_tablet_shards(audio_settings_file_.parent_path()/L"TabletShards.tsv");
    load_obtained_visions(audio_settings_file_.parent_path()/L"VisionsObtained.txt");
    walkmap::folder()=audio_settings_file_.parent_path();
    speech_observer=&notice_speech;
}
UnrealReader::~UnrealReader()=default;

void UnrealReader::refresh_description_save(bool title,bool force) {
    if(title) {
        description_history_.select_save({});
        description_save_confirmed_=false;
        description_save_manager_=description_save_data_=nullptr;
        description_save_stamp_=0;
        next_description_save_probe_=0;
        return;
    }
    const auto now=GetTickCount64();
    if(!force&&now<next_description_save_probe_)return;
    next_description_save_probe_=now+1000;
    if(!valid(description_save_manager_)) {
        description_save_confirmed_=false;
        const auto managers=find(L"CPP_MuchaSaveDataManager");
        if(managers.size()!=1)return;
        description_save_manager_=managers.front();
    }
    auto* data=object(description_save_manager_,L"m_pGameSaveData");
    std::int64_t stamp{};
    if(auto* value=struct_field(data,L"Player",L"SavedDateTime",L"StructProperty",sizeof stamp))
        std::memcpy(&stamp,value,sizeof stamp);
    const bool same_save=data&&data==description_save_data_;
    if(same_save&&stamp==description_save_stamp_&&!description_history_.save().empty()) {
        description_save_confirmed_=true;
        return;
    }
    const auto slot=is(data,L"/Script/mucha.CPP_MuchaGameSaveData") ?
        saved_description_slot(description_save_manager_,stamp) : std::nullopt;
    if(!slot) {
        description_save_confirmed_=false;
        if(!same_save) {
            description_history_.select_save({});
            description_save_data_=data;
            description_save_stamp_=0;
        }
        return;
    }
    const auto key="save-"+std::to_string(*slot)+"-"+std::to_string(stamp);
    if(!same_save||!description_history_.continue_save(key))
        description_history_.select_save(key);
    description_save_data_=data;
    description_save_stamp_=stamp;
    description_save_confirmed_=true;
    log("NARRATION save history bound to slot "+std::to_string(*slot));
}

bool UnrealReader::before_event(unreal::UObject* object,unreal::UFunction* function,void* params) {
    return accessibility_menu_.before_event(object,function,params);
}

void UnrealReader::tick(unsigned commands) {
    // oni29: per-category arrays must match the category lists, or browsing reads past them (crash 2026-12-20).
    static_assert(std::tuple_size_v<decltype(TargetSelection::targets)> ==target_categories.size());
    static_assert(std::tuple_size_v<decltype(flight_targets_)> ==flight_categories.size());
    game_thread_=GetCurrentThreadId();
    stage="capture root and player";
    auto* top=top_widget(); auto* p=player();
    const auto top_path=path(top);
    const bool title=top_path.ends_with(L".WBP_TitleLayout_C")||top_path.find(L".WBP_TitleLayout_C_")!=std::wstring::npos;
    if(p||title||accessibility_menu_.open())
        refresh_description_save(title,accessibility_menu_.open());
    const auto previous_audio=audio_settings_;
    stage="capture Accessibility Options";
    const auto active_save=description_save_confirmed_?std::string(description_history_.save()):std::string{};
    accessibility_menu_.tick(top,audio_settings_,active_save,[this](std::string_view save) {
        const auto expected=std::string(save);
        refresh_description_save(false,true);
        const bool reset=description_save_confirmed_&&description_history_.reset_battle(expected);
        log(reset?"NARRATION battle descriptions reset":"NARRATION battle description reset unavailable");
        return reset;
    });
    if(previous_audio!=audio_settings_) {
        beacon_.set_settings(audio_settings_);
        haptics::configure(audio_settings_);
        if(!save_audio_settings(audio_settings_file_,audio_settings_)) {
            log("OPTIONS accessibility audio settings could not be saved");
            speech_.say(tr("Audio setting applied for this session. Could not save audio settings."),false);
        }
    }
    const bool accessibility_options=accessibility_menu_.open();
    stage="capture battle presentation";
    constexpr unsigned battle_requests=PreviousCategory|NextCategory|BattleHp|BattleMp|BattleGauges|
        BattleBuffs|BattleDebuffs|BattlePanelOpen|BattlePanelClose|BattleVitals|BattleEffects;
    const bool turn_order_request=(commands&BattleTurnOrderReview)&&battle_layout(top)&&unassigned_review_key(L"F11");
    auto battle=battle_input_.capture(top,(commands&battle_requests)!=0,turn_order_request);
    haptics::battle_turn(battle);
    battle_control_layout_=battle.active?top:nullptr;
    const auto battle_status=battle_input_.diagnostic();
    const bool battle_status_changed=battle_status!=battle_status_;
    if(battle_status_changed){battle_status_=battle_status;log("BATTLE "+battle_status);}
    const bool continuing_battle=battle.active&&!battle.context.empty()&&battle_context_==battle.context;
    // TheBlindOni: remember where grind enemies were fought on the world map (airship lists).
    if(battle.active&&!battle.context.empty()) {
        static std::string recorded;
        if(recorded!=battle.context&&std::any_of(battle.units.begin(),battle.units.end(),[](const auto& unit) {
               return unit.side==BattleSide::Enemy&&!unit.name.empty();})) {
            recorded=battle.context;
            if(auto* field=player();field&&world_map(actor_world(field)))
                if(const auto position=tracked_actor_position(field)) {
                    const auto spatial=story_spatial_context(field);
                    const double scale=spatial&&spatial->world_to_metres>0?spatial->world_to_metres:100.;
                    // oni10: which of the game's encounter zones this fight came from.
                    const bool zones_known=!world_encounter_zones(field).empty();
                    const auto zones=zones_known?zones_at(field,*position):std::vector<int>{};
                    std::string ids,names;
                    for(const int id:zones)ids+=(ids.empty()?"":",")+std::to_string(id);
                    for(const auto& unit:battle.units)if(unit.side==BattleSide::Enemy&&!unit.name.empty())
                        names+=(names.empty()?"":", ")+unit.name;
                    log("ZONE battle at="+coordinates(*position)+" zones="+(zones_known?ids:std::string("unknown"))+" enemies="+names);
                    for(const auto& unit:battle.units)
                        if(unit.side==BattleSide::Enemy&&!unit.name.empty())record_found_spot(unit.name,*position,scale,zones,zones_known);
                }
            esper_in_battle().clear();
            for(const auto& unit:battle.units)if(unit.side==BattleSide::Enemy)
                for(const auto* name:esper_names)if(unit.name==name)esper_in_battle()=name;
        }
    }
    if(!battle.active)landing_handoff();
    if(!battle.active) {
        auto* walker=player();
        const auto feet=walker&&!native_airship(walker)?tracked_actor_position(walker):std::optional<Vec3>{};
        haptics::tick(feet,navigation_path_.world_to_metres>0?navigation_path_.world_to_metres:100.);
        if(obtained_pending().exchange(false))haptics::obtained();
    }
    if(!battle.active)
        if(auto* field=player();field&&!native_airship(field)&&ground_travel(field)) {
            if(world_map(actor_world(field))){grind_ground_update(field);log_area_layout(field);}
            else {
                // oni12: in a place the mod hasn't been taught, log why each exit has or lacks a
                // walking route: on entry, then every 30 s as you move through it.
                static std::vector<WorldExit> exits;
                static UObject* exits_world=nullptr;
                static ULONGLONG next_probe=0;
                auto logged=log_area_layout(field);
                if(track_tablet_shards(field)>0)haptics::shard_collected();
                walkmap::grow(field);
                if(!logged.empty()){exits=std::move(logged);exits_world=actor_world(field);next_probe=0;}
                const auto now=GetTickCount64();
                if(exits_world==actor_world(field)&&!exits.empty()&&now>=next_probe) {
                    next_probe=now+30000;
                    const auto feet=tracked_actor_position(field);
                    for(const auto& exit:exits) {
                        if(!valid(exit.actor))continue;
                        std::string reason;
                        const auto route=route_snapshot(field,exit.actor,exit.position,false,&reason,0,false);
                        log("LAYOUT route from="+(feet?coordinates(*feet):std::string("?"))+" to="+utf8(path(exit.actor))+
                            " map="+std::to_string(exit.map_id)+" route="+(route?std::string("yes"):std::string("no"))+
                            (route?" valid="+std::to_string(route->snapshot.valid)+" partial="+std::to_string(route->snapshot.partial)+
                                " reached="+std::to_string(route->activation_reached)+" points="+std::to_string(route->snapshot.points.size()):std::string())+
                            " reason="+reason);
                    }
                }
            }
        }
    auto* review_layout=battle.active&&battle_layout(top)&&!battle.prompt&&
        std::any_of(battle.units.begin(),battle.units.end(),[](const auto& unit){return unit.side==BattleSide::Ally;})?top:nullptr;
    if(battle_review_layout_!=review_layout||(review_layout&&!continuing_battle)) {
        battle_review_layout_=review_layout;
        ++battle_review_epoch_;
        battle_binding_checked_=0;
        publish_battle_controller_permission(false,battle_review_epoch_);
    }
    // Selection position is refreshed before every route use; also clear it
    // while idle whenever its world or controlled player is lost.
    if(active_target_) {
        const auto current_world=p?utf8(path(actor_world(p))):std::string{};
        const auto current_player=p?utf8(path(p)):std::string{};
        if(current_world.empty()||current_world!=active_target_->world||
           current_player!=active_target_->player)active_target_.reset();
    }
    const auto world=p?utf8(path(p->GetOuterPrivate())):std::string{};
    const auto context=world+"|"+utf8(top_path);
    const bool battle_results=battle_result_layout(top);
    battle_results_layout_=battle_results?top:nullptr;
    const bool finishing_battle=battle_results&&!battle_context_.empty()&&!world.empty()&&context_.starts_with(world+"|");
    if(battle.active)battle_context_=battle.context;
    else if(!finishing_battle)battle_context_.clear();
    if(context_!=context) {
        context_=context;
        core_.reset();
        if(!continuing_battle&&!finishing_battle)speech_.stop();
        targets_.clear();
        ++area_browse_revision_;
        if(title) {
            area_browse_.reset();
            cancel_auto_walk_trip();
            destination_leg_.reset();
            destination_excluded_.clear();
            thunderclap_esper_id_.clear();
        }
        if(title||!pause_field_guidance()) {
            target_id_.clear();target_type_.clear();
            if(!suspend_auto_walk_trip())stop_navigation("Navigation stopped. Screen or area changed.");
        }
        log("CONTEXT "+context);
    }
    stage="capture menu";
    auto* instance=p?object(actor_world(p),L"OwningGameInstance"):nullptr;
    const auto menu_scene=main_menu_scene(top);
    const bool main_menu_root=menu_scene==L"UI.MainMenu.Scene.Root"&&!accessibility_options;
    if(!main_menu_root)menu_review_member_=-1;
    const auto gil=main_menu_root?menu_gil(top):std::string{};
    auto menu=accessibility_menu_.snapshot()?accessibility_menu_.snapshot():
        battle.prompt?std::optional<MenuSnapshot>{}:menu_snapshot(top,instance,journal_scroll_,menu_scene,!battle_results);
    const bool result_focus=battle_results&&menu&&menu->ready&&!menu->label.empty();
    if(battle_results&&!menu)
        menu=MenuSnapshot{utf8(path(top)),"","",-1,0,true,false,true};
    stage="capture dialogue";
    Frame frame{accessibility_options?context+"|accessibility-options":context,
        std::move(menu),dialogue_snapshot(top,speakers_,lines_,read_subtitles_)};
    battle.command_visible=battle.active&&(battle.choosing_target||battle.prompt.has_value()||
        (frame.menu&&frame.menu->ready&&!frame.menu->label.empty()));
    const bool was_command_visible=std::exchange(battle_command_visible_,battle.command_visible)&&continuing_battle;
    const bool tutorial=is(top,L"/Script/mucha.CPP_WBP_Tutorial");
    const bool journal=frame.menu&&frame.menu->journal.has_value();
    if(!journal)journal_scroll_={};
    const auto tutorial_review=tutorial&&(commands&(Repeat|Screen))?current_review(frame,{}):std::string{};
    frame.menu_interrupts=!battle_layout(top)&&!battle_results;
    frame.observed_at=GetTickCount64();
    if(!tutorial&&!accessibility_options&&!battle_results&&frame.menu&&frame.menu->ready)
        frame.menu_hints=menu_guides(top,instance,main_menu_root);
    if(accessibility_options)
        frame.introduction=tr("Accessibility Options. Left and right adjust the selected value. Back returns to System Menu.");
    else if(main_menu_root) {
        if(!gil.empty())frame.introduction=tr("Main Menu")+". "+gil;
    }
    else if(is(top,shop_layout)) {
        // Returning from a quantity dialog opens the layout again. Let the
        // selected item speak first and leave the wallet available on F9.
        if(frame.menu&&frame.menu->ready&&!frame.menu->shop_row)frame.introduction=menu_gil(top,true);
    }
    else if(!journal&&!battle_results&&!battle_layout(top)&&frame.menu&&
            !frame.menu->includes_screen_introduction&&frame.menu->id!=utf8(path(top)))
        frame.introduction=widget_text(top,true,frame.dialogue&&frame.dialogue->voice==DialogueVoice::Voiced,true);
    BattleResultFrame result_frame;
    if(battle_results) {
        stage="capture visible battle result page";
        const auto result=battle_input_.result_page(top);
        result_frame={context,result.page,result.staging,widget_lines(top,result_focus,false,false),
            result_focus?current_review(frame,{}):std::string{},GetTickCount64(),result.counting_rewards};
        if(result.diagnostic!=battle_result_status_) {
            battle_result_status_=result.diagnostic;
            log("BATTLE RESULT "+battle_result_status_);
            if(!esper_in_battle().empty()){record_obtained_esper(esper_in_battle());esper_in_battle().clear();}
        }
    } else {
        battle_result_status_.clear();
        battle_result_core_.reset();
    }
    DWORD foreground{};GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    stage="capture current story objective";
    story_dirty_=false;
    stage="capture Story input";
    auto story_capture=capture_story_input(p,story_.snapshot());
    stage="capture active narration clocks";
    const bool in_foreground=foreground==GetCurrentProcessId();
    narration_clocks_=capture_narration_clocks(top,in_foreground,battle.active);
    const auto battle_movie=std::find_if(narration_clocks_.begin(),narration_clocks_.end(),[](const auto& clock) {
        return clock.scene.starts_with("battle:movie:")&&(clock.playing||clock.paused);
    });
    if(battle_movie==narration_clocks_.end())battle_movie_player_.clear();
    else {
        const auto identity=battle_movie->session+"|"+battle_movie->scene;
        if(battle_movie_player_!=identity) {
            battle_movie_player_=identity;
            ++battle_movie_number_;
        }
        battle_movie->session=identity+"|"+std::to_string(battle_movie_number_);
        if(!frame.dialogue)frame.dialogue=vision_finisher_subtitle(top,*battle_movie);
    }
    const bool has_native_scene=std::any_of(narration_clocks_.begin(),narration_clocks_.end(),[](const auto& clock) {
        return clock.valid&&(clock.playing||clock.paused);
    });
    const bool field_ready=is(top,field_layout_class)&&story_capture.field_control&&
        story_capture.map_id>0&&!battle.active&&!frame.menu&&!frame.dialogue&&!has_native_scene;
    if(title) {
        arrival_scene_.clear();
        arrival_at_=0;
    } else if(field_ready) {
        const auto area="area:"+std::to_string(story_capture.map_id);
        if(area!=arrival_scene_) {
            arrival_scene_=area;
            arrival_at_=frame.observed_at;
            ++arrival_number_;
        }
        const auto elapsed=frame.observed_at-arrival_at_;
        if(elapsed<=15000)
            narration_clocks_.push_back({"arrival|"+std::to_string(arrival_number_),arrival_scene_,
                static_cast<double>(elapsed)/1000.,static_cast<double>(frame.observed_at)/1000.,
                1,true,true,false,in_foreground,false});
    }
    description_busy_=description_observer_&&description_observer_(frame);
    if(description_busy_)beacon_.publish(NavigationMode::Off,{});
    if(const auto which=accessibility_menu_.take_sample())haptics::sample(*which);
    if(description_busy_||!accessibility_menu_.practicing())beacon_.cancel_preview();
    else if(const auto direction=accessibility_menu_.preview()) {
        if(audio_settings_.vibration_strength==0)speech_.say(tr("Vibration strength is zero."));
        else if(beacon_.preview(*direction))speech_.say(accessibility_menu_.direction_name());
        else speech_.say(tr("Vibration unavailable. Connect one controller with vibration and try again."));
    }
    const auto proximity_now=std::chrono::steady_clock::now();
    if(proximity_world_!=story_capture.world||proximity_player_!=story_capture.player) {
        proximity_sample_={};
        beacon_.cancel_proximity();
        proximity_world_=story_capture.world;
        proximity_player_=story_capture.player;
    }
    const bool entity_cues=(audio_settings_.npc_enabled&&audio_settings_.npc_volume>0)||
        (audio_settings_.object_enabled&&audio_settings_.object_volume>0);
    const bool wall_cues=audio_settings_.wall_enabled&&audio_settings_.wall_volume>0;
    if((!entity_cues&&!wall_cues)||battle.active||battle_results||(top&&!navigation_field_surface(top))||
       !story_announcement_allowed(frame,foreground==GetCurrentProcessId(),beacon_.proximity_ready(),
           story_capture.field_control,description_busy_)) {
        beacon_.cancel_proximity();
        proximity_sample_={};
    } else if(proximity_now>=proximity_sample_) {
        stage="capture nearby field cues";
        proximity_sample_=proximity_now+std::chrono::milliseconds(120);
        if(const auto spatial=story_spatial_context(p)) {
            std::vector<ActivationBox> passages;
            const auto candidates=capture_field_proximity(p,*spatial,passages);
            auto entities=entity_cues?field_entity_cues(candidates,*spatial):FieldEntityCues{};
            stage="capture nearby walls";
            FieldWallCues walls;
            if(wall_cues)walls=capture_field_walls(p,*spatial,passages);
            haptics::proximity({entities,walls});
            beacon_.publish_proximity({std::move(entities),std::move(walls)});
        } else beacon_.cancel_proximity();
    }
    bool story_can_announce=story_announcement_allowed(frame,foreground==GetCurrentProcessId(),
        speech_.ready(),story_capture.field_control,description_busy_);
    const auto region_now=GetTickCount64();
    if(!p||!world_map(actor_world(p)))regions_={};
    else if(region_now>=next_region_sample_) {
        next_region_sample_=region_now+200;
        const auto island=story_can_announce?current_world_region(p):0u;
        if(regions_.observe(island,region_now))
            speech_.say(trf("Region. {0}.",{tr(world_regions[island])}),false);
    }
    if(story_can_announce) {
        const auto feet=world_map(actor_world(p))&&ordinary_walking(p)?controlled_agent_position(p):std::nullopt;
        const auto sinkhole=feet?capture_antlion_sinkhole(p,*feet):std::nullopt;
        const auto capsule=sinkhole?antlion_player_capsule(p):std::nullopt;
        const auto clearance=capsule?activation_clearance(*sinkhole,*capsule,*feet):std::nullopt;
        if(!clearance||*clearance< -350.)antlion_warning_announced_=false;
        else if(navigation_.mode()!=NavigationMode::Automatic&&!std::exchange(antlion_warning_announced_,true))
            speech_.say(tr(antlion_warning),false);
    }
    if(story_can_announce&&story_.needs_announcement(story_capture,speech_.epoch())) {
        stage="capture story voice readiness";
        const auto voice=capture_narration_input(false);
        story_can_announce=story_announcement_allowed(frame,foreground==GetCurrentProcessId(),speech_.ready(),
            story_capture.field_control,description_busy_,voice.any_talk_voice_busy==NarrationFact::No);
    }
    StoryUpdate story_update;
    const bool manual_story=navigation_.mode()==NavigationMode::Manual&&story_target(target_id_);
    if(manual_story&&(!story_capture.field_control||battle.active||battle_results)) {
        // Encounter entry can withdraw field destinations before the battle
        // layout is visible. Keep the Story snapshot until control returns.
        pause_field_guidance();
    } else {
        story_update=story_.observe(story_capture,story_can_announce,speech_.epoch());
        apply_story_update(story_update);
    }
    if(speech_.ready() && foreground==GetCurrentProcessId()) {
        // Capture still runs while output is unavailable so battle/world end
        // discards stale sessions. Consume current results only for delivery.
        const auto battle_events=battle_input_.drain_events();
        core_.output_epoch(speech_.epoch());
        if(battle_output_epoch_!=speech_.epoch()){
            battle_output_epoch_=speech_.epoch();battle_core_.reset();battle_result_core_.reset();
        }
        if(battle.active&&((commands&(BattleInterrupt|BattleInputKey|battle_requests|Repeat|Screen))||turn_order_request)) {
            speech_.interrupt_battle();
            if(!battle.command_visible&&(!was_command_visible||(commands&BattleInterrupt))) {
                battle_core_.interrupt_action(battle);
                log("BATTLE hit speech interrupted actor="+std::to_string(battle.actor));
            }
        }
        auto spoken_frame=speech_frame(frame,description_busy_);
        if(battle_results)spoken_frame.menu.reset();
        for(const auto& event:core_.observe(spoken_frame)) {
            // A review key can also switch the device whose guides are drawn.
            const bool reviewing_guides=(commands&(Repeat|Screen))&&
                event.delivery==SpeechDelivery::SelectionSupplement&&event.text==frame.menu_hints;
            if(!reviewing_guides&&!(journal&&(commands&(Repeat|Screen)))&&
               (tutorial_review.empty()||event.text!=tutorial_review))speech_.say(event);
        }
        for(const auto& event:battle_core_.observe(battle))speech_.say(event);
        std::string hit_batch;
        const auto say_hits=[&] {
            if(hit_batch.empty())return;
            speech_.say(SpeechEvent{std::exchange(hit_batch,{}),false,SpeechDelivery::OrderedBattle});
        };
        for(const auto& event:battle_core_.events(battle,battle_events)) {
            if(!hit_batch.empty()&&hit_batch.size()+event.text.size()>4096)say_hits();
            if(!hit_batch.empty())hit_batch+=". ";hit_batch+=event.text;
        }
        say_hits();
        if(battle_results) {
            const auto events=battle_result_core_.observe(result_frame);
            if(commands&(ResultUp|ResultDown)) {
                speech_.interrupt_battle();
                const auto line=battle_result_core_.browse((commands&ResultUp)?-1:1);
                speech_.say({line,true,SpeechDelivery::LatestSelection});
            } else for(const auto& event:events)speech_.say(event);
        }
        if(battle_layout(top)&&!battle.active&&battle_status_changed)
            speech_.say(battle.unavailable_reason.empty()?tr("Battle information is not ready."):battle.unavailable_reason,false);
        if(!description_busy_&&!navigation_speech_stop_pending_.empty())
            speech_.say(tr(std::exchange(navigation_speech_stop_pending_,std::string{})),false);
        for(const auto& event:story_update.speech)speech_.say(event.text,event.interrupt);
    }
    const auto now=GetTickCount64();
    if(now-last_diagnostic_>10000) { last_diagnostic_=now; log("CAPTURE top="+utf8(path(top))+" menu="+(frame.menu?frame.menu->label:"unavailable")+" value="+(frame.menu?frame.menu->value:"")+" dialogue="+(frame.dialogue?"visible":"unavailable")+" player="+(p?"present":"unavailable")); }
    if(commands&Help) {
        auto help_story=story_.snapshot();help_story.field_control=story_can_announce;
        const auto keyboard_help=tr("Visions of Grandshelt. F5 repeat. Home and End change target category, including Story for the current main objective and Destinations for travel through connected areas. Page Up and Page Down choose a target in the field; F6 and F7 also choose targets. Delete toggles manual guidance. Shift Delete toggles automatic walking. Moving or opening a menu stops automatic walking. F8 reads a complete native route. F9 reads the current screen, or party, enemies and target information in battle. F10 help. You control interaction and Confirm.")+" ";
        const auto modifier=controller_modifier()==ControllerModifier::RightShoulder?"RB":
            controller_modifier()==ControllerModifier::RightTrigger?"RT":"LT";
        const auto controller_help=trf("Controller. Hold {0} for navigation. D-pad left and right change category; up and down choose a target. Press the left stick for manual guidance, or the right stick for automatic walking. B stops navigation; Y reads help. Release {0} after starting or stopping. Release held controls after a menu, focus or connection change.",{modifier})+" "+
            (controller_unavailable_reason_.empty()?tr("Controller navigation is available."):
                trf("Controller navigation unavailable. {0}",{tr(controller_unavailable_reason_)}))+" ";
        const auto channels=beacon_.channels(audio_settings_);
        const auto beacon_help=tr(channels.vibration?
            "Vibration beacon. One tap for up, a long pulse for sideways, two taps for down. Follow the vibrating grip. Try directions in Accessibility Options.":
            audio_settings_.beacon_output==BeaconOutput::Audio&&audio_settings_.beacon_volume==0?
            "Beacon volume is zero. Manual guidance will speak turns.":channels.audio?
            "The stereo route beacon points toward the next turn and pulses faster as you approach. F8 speaks directions.":
            "Route beacon unavailable. Navigation will speak directions.")+" ";
        const auto travel_help=tr("Story and Destinations auto-walk resume after their exits and battles. Use Interact when prompted.")+" ";
        const auto accessibility_help=tr("Accessibility Options is in the System menu. In battle, Home and End choose an ally to review. H reads HP, M reads MP, L reads gauges, F2 reads buffs, and F3 reads debuffs. Press the left stick in battle for controller status.")+" ";
        const auto battle_help=tr("F11 reads the displayed battle turn order. F4 or right-stick click stops combat announcements. Use the up and down arrows or D-pad to review victory results.")+" ";
        const auto menu_help=tr("In the Main Menu, Home and End choose a party member to review. F1 reads their status, F2 reads HP, and F3 reads MP.")+" ";
        speech_.say(((commands&ControllerOrigin)?std::string{}:keyboard_help)+controller_help+accessibility_help+battle_help+menu_help+travel_help+beacon_help+story_help_status(help_story));
    }
    if(commands&Repeat) {
        const auto review=battle.prompt?battle_core_.review(battle):
            battle_results?battle_result_core_.browse(0):current_review(frame,core_.repeat());
        speech_.say(review.empty()?tr("No captured selection or dialogue"):review);
    }
    if(commands&Screen) {
        auto screen=main_menu_root?tr("Main Menu"):
            (battle.active||battle_layout(top))?
            (battle.active?battle_core_.review(battle):battle.unavailable_reason.empty()?tr("Battle information is unavailable."):battle.unavailable_reason):
            battle_results?battle_result_core_.review():
            tutorial?tutorial_review:
            (accessibility_options||is(top,L"/Script/mucha.CPP_OP_Layout"))?
            (frame.menu&&frame.menu->ready?frame.menu->label+(frame.menu->value.empty()?"":". "+frame.menu->value):tr("Current option is loading")):
            (journal||(frame.menu&&frame.menu->ready&&(frame.menu->shop_row||frame.menu->equipment_review||(frame.menu->details&&!frame.menu->details->empty()))))?
            current_review(frame,{}):widget_text(top,false,false,true);
        if(main_menu_root) {
            append_menu_text(screen,gil);
            if(frame.menu&&frame.menu->ready)append_menu_text(screen,frame.menu->label);
        }
        if(frame.menu&&frame.menu->shop_row)append_menu_text(screen,menu_gil(top));
        append_menu_text(screen,frame.menu_hints);
        if(p&&navigation_field_surface(top)&&!frame.dialogue&&world_map(actor_world(p))) {
            if(const auto island=current_world_region(p))append_menu_text(screen,trf("Region. {0}.",{tr(world_regions[island])}));
        }
        if(native_airship(p)&&navigation_field_surface(top)&&!frame.dialogue) {
            const auto control=capture_navigation_guard(true);
            if(control.eligible)append_menu_text(screen,airship_landing_status(p));
        }
        if(const auto timer=displayed_timer();!timer.empty())screen+=(screen.empty()?"":". ")+timer;
        const bool gear_review=frame.menu&&frame.menu->equipment_review.has_value();
        if(const auto& snapshot=story_.snapshot();!gear_review&&snapshot.field_control&&!snapshot.nearby_clue.empty())
            screen+=(screen.empty()?"":". ")+snapshot.nearby_clue;
        if(const auto& snapshot=story_.snapshot();!gear_review&&snapshot.field_control&&!snapshot.next_step.empty()&&
            (snapshot.crossing||navigation_category_==story_category)) {
            if(screen.empty())screen=story_status(snapshot);
            else screen+=". "+snapshot.next_step;
        }
        speech_.say(screen.empty()?tr("Current screen text is unavailable"):screen);
    }
    if(main_menu_root&&frame.menu&&frame.menu->ready&&foreground==GetCurrentProcessId()&&speech_.ready()) {
        struct MenuReview {unsigned mask;const wchar_t* key;};
        constexpr MenuReview reviews[]={{PreviousCategory,L"Home"},{NextCategory,L"End"},
            {MenuMemberReview,L"F1"},{BattleBuffs,L"F2"},{BattleDebuffs,L"F3"}};
        for(const auto& review:reviews)
            if((commands&review.mask)&&unassigned_review_key(review.key))
                speech_.say(main_menu_member_review(top,menu_review_member_,review.mask));
        commands&=~(PreviousCategory|NextCategory|BattleBuffs|BattleDebuffs);
    }
    if(turn_order_request&&battle.active&&!battle.prompt&&foreground==GetCurrentProcessId()&&speech_.ready())
        speech_.say(battle_core_.turn_order(battle));
    commands&=~(BattleTurnOrderReview|MenuMemberReview);
    if(battle.active&&battle_layout(top)&&!battle.prompt&&(commands&battle_requests)&&
       foreground==GetCurrentProcessId()&&speech_.ready()) {
        if(commands&BattlePanelClose) {
            speech_.say(tr("Battle status closed."));
        } else {
            struct BattleReview {unsigned mask;const wchar_t* key;BattleStatusAction action;};
            constexpr BattleReview reviews[]={
                {BattlePanelOpen|BattleVitals,nullptr,BattleStatusAction::Vitals},
                {PreviousCategory,L"Home",BattleStatusAction::Previous},
                {NextCategory,L"End",BattleStatusAction::Next},
                {BattleHp,L"H",BattleStatusAction::Hp},{BattleMp,L"M",BattleStatusAction::Mp},
                {BattleGauges,L"L",BattleStatusAction::Gauges},{BattleBuffs,L"F2",BattleStatusAction::Buffs},
                {BattleDebuffs,L"F3",BattleStatusAction::Debuffs},{BattleEffects,nullptr,BattleStatusAction::Effects}
            };
            for(const auto& review:reviews) {
                if(!(commands&review.mask))continue;
                if(review.key&&!(commands&ControllerOrigin)&&!battle_review_binding_available(review.key)) {
                    speech_.say(tr("This battle status shortcut is unavailable with the current bindings."));
                    continue;
                }
                auto message=battle_core_.status(battle,review.action);
                if(commands&BattlePanelOpen)
                    message=trf("Battle status. D-pad left and right choose an ally. Up reads HP and MP. Down reads effects. Y reads gauges. Press B or the left stick to close. {0}",{message});
                if(!message.empty())speech_.say(message);
            }
        }
        commands&=~battle_requests;
    }
    if(destination_leg_&&!commands)observe_destination(p,battle.active||battle_results);
    if(story_walk_&&!commands)observe_story_walk(p,battle.active||battle_results);
    if(commands&StopNavigation) {
        area_browse_.reset();
        const bool trip=destination_leg_.has_value();
        const bool story=story_walk_.has_value();
        story_walk_.reset();
        destination_leg_.reset();
        destination_excluded_.clear();
        const bool active=navigation_.mode()!=NavigationMode::Off;
        stop_navigation("");speech_.say(tr(trip?"Destination guidance stopped.":story?"Story guidance stopped.":
            active?"Navigation stopped.":"Navigation is off."));return;
    }
    constexpr unsigned navigation_commands=Previous|Next|Route|PreviousCategory|NextCategory|ToggleGuidance|ToggleAutomatic|PreviousPageTarget|NextPageTarget|ReviewNavigation;
    if(!(commands&navigation_commands))return;
    // Active guidance has its own per-engine-tick guard. An idle reader needs
    // this native capture only for an explicit navigation command.
    const auto guard=capture_navigation_guard();
    if(!speech_.ready()){
        navigation_speech_stop_pending_=navigation_.mode()==NavigationMode::Off?
            "Navigation unavailable while speech output was disconnected.":"Navigation stopped while speech output was unavailable.";
        stop_navigation("");log("NAV command unavailable while speech output is disconnected");return;
    }
    if(!guard.foreground)return;
    // Do not borrow Page keys from scrolling, map zoom or text/key capture.
    // Explicit F8 can still explain why a field route is unavailable.
    if(!guard.eligible) {
        // Page keys retain native scrolling/map zoom outside field control.
        constexpr unsigned explicit_commands=Route|Previous|Next|PreviousCategory|NextCategory|ToggleGuidance|ToggleAutomatic|PreviousPageTarget|NextPageTarget;
        const bool legacy=(commands&(Route|Previous|Next))!=0;
        if(legacy||(guard.field_surface&&(commands&explicit_commands)))speech_.say(trf("Navigation unavailable. {0}",{tr(guard.reason)}));
        return;
    }
    const std::array<std::pair<unsigned,NavigationKey>,6> gestures={{{PreviousCategory,CategoryBack},{NextCategory,CategoryForward},
        {PreviousPageTarget,TargetBack},{NextPageTarget,TargetForward},{ToggleGuidance,GuidanceKey},{ToggleAutomatic,AutomaticKey}}};
    for(const auto& [command,key]:gestures)if(!(commands&ControllerOrigin)&&(commands&command)&&!guard.allowed[key]) {
        commands&=~command;
        speech_.say(guard.conflicts[key].empty()?tr("Navigation key unavailable because it conflicts with a game control."):tr(guard.conflicts[key]));
    }
    if((commands&ControllerOrigin)&&!guard.controller_allowed){speech_.say(tr("Controller navigation unavailable. Its current game binding could not be reserved."));return;}
    if(guard.rowing||guard.flying) {
        if(commands&ToggleAutomatic) {
            speech_.say(tr(guard.flying?"Steer the airship with the left stick. Use manual guidance for the beacon.":
                "Steer the raft with the game's movement controls. Use manual guidance for the selected exit or Story crossing."));
            return;
        }
        if(guard.rowing&&raft_exit_commands(guard.pawn,commands))return;
        if(guard.flying&&flight_selection_commands(guard.pawn,commands))return;
        if(commands&ToggleGuidance&&navigation_.mode()==NavigationMode::Manual) {
            if(commands&ControllerOrigin)speech_.say(tr("Guidance is already on."));
            else navigation_output(navigation_.toggle(NavigationMode::Manual,{}));
            return;
        }
        if(commands&(Route|ToggleGuidance)) {
            auto rowing=navigation_frame(guard.pawn,true,true,guard.foreground,false,false);
            if(commands&Route) {
                const auto directions=describe_route(rowing.path);
                auto message=rowing.activation_reached?rowing.arrival_message:
                    directions?rowing.target_label+". "+*directions:
                    !rowing.target_unavailable_reason.empty()?tr(rowing.target_unavailable_reason):
                    !rowing.route_unavailable_reason.empty()?tr(rowing.route_unavailable_reason):
                    tr("A route for the current Story crossing is unavailable.");
                if(guard.flying&&!rowing.activation_reached) {
                    if(directions) {
                        message=flight_instruction(rowing,airship_can_land(guard.pawn));
                        append_menu_text(message,rowing.target_label);
                    } else append_menu_text(message,airship_landing_status(guard.pawn));
                }
                speech_.say(message);
            }
            if(commands&ToggleGuidance) {
                if(guard.flying) {
                    if(!rowing.target_available) {
                        if(!(commands&Route))speech_.say(tr(rowing.target_unavailable_reason));
                        return;
                    }
                    target_id_=rowing.target;
                    target_type_.clear();
                    navigation_selection_context_.clear();
                }
                auto update=navigation_.toggle(NavigationMode::Manual,rowing);
                if(guard.flying&&update.mode==NavigationMode::Manual) {
                    flight_progress_={};
                    flight_arrival_since_=0;
                    const auto landing=airship_can_land(guard.pawn);
                    if(update.beacon) {
                        flight_progress_.observe(rowing.sample_seconds,update.beacon->azimuth_degrees,
                                                 update.beacon->remaining_metres,landing);
                        if(rowing.use_beacon&&!update.speech.empty())
                            update.speech.front().text=flight_instruction(rowing,landing)+" "+update.speech.front().text;
                    }
                }
                navigation_controller_=update.mode!=NavigationMode::Off&&(commands&ControllerOrigin);
                navigation_output(update);
            }
            return;
        }
        if(commands&navigation_commands) {
            const auto& story=story_.snapshot();
            if(guard.rowing)speech_.say(story.crossing?trf("Story. {0} Use manual guidance for the route.",{story.next_step}):
                tr("Story. No current crossing could be verified."));
        }
        return;
    }
    navigation_crossing_.reset();
    raft_exit_.reset();
    if(commands&PreviousPageTarget)commands|=Previous;
    if(commands&NextPageTarget)commands|=Next;
    if(!(commands&navigation_commands))return;
    if(navigation_category_==destination_category&&!(commands&(PreviousCategory|NextCategory))) {
        destination_commands(guard.pawn,commands,false);
        return;
    }
    const auto area=field_selection_context(guard.pawn);
    if(navigation_selections_.size()>=64&&!navigation_selections_.contains(area))navigation_selections_.clear();
    auto& memory=navigation_selections_.try_emplace(area).first->second;
    const auto& current_story=story_.snapshot();
    const bool active_story=current_story.ready&&!current_story.objective.empty()&&
        current_story.world==utf8(path(actor_world(guard.pawn)))&&current_story.player==utf8(path(guard.pawn));
    if(navigation_selection_context_!=area) {
        navigation_selection_context_=area;
        if(navigation_.mode()==NavigationMode::Off) {
            target_id_=memory.targets[navigation_category_];target_type_.clear();
        }
    }
    if(target_id_.empty())target_id_=memory.targets[navigation_category_];
    const bool category_changed=(commands&(PreviousCategory|NextCategory))!=0;
    // oni21: Quest givers became a marker category too, so any category change reads the markers.
    const bool entering_markers=category_changed;
    const bool need_markers=entering_markers||marker_category(navigation_category_)||navigation_category_==regions_category;
    auto markers=need_markers?
        navigation_markers(guard.pawn):std::vector<NativeMapMarker>{};
    const auto quest=need_markers?capture_tracked_quest(guard.pawn):std::nullopt;
    std::optional<std::vector<AreaTarget>> shard_scan;
    const auto category_available=[&](std::size_t category) {
        if(category==regions_category)return world_map(actor_world(guard.pawn))&&
            std::any_of(markers.begin(),markers.end(),region_marker);
        if(category==shards_category) {
            shard_scan=capture_area_targets(guard.pawn);
            return std::any_of(shard_scan->begin(),shard_scan->end(),[](const auto& t){return t.tablet_shard;});
        }
        if(!marker_category(category))return true;
        if(category==side_quests_category&&quest)return true;
        return std::any_of(markers.begin(),markers.end(),[category](const auto& marker) {
            return ground_marker_matches(marker,category);
        });
    };
    if(commands==static_cast<unsigned>(ReviewNavigation|ControllerOrigin)&&navigation_category_!=story_category&&
       navigation_category_<destination_category) {
        // Leave the game thread free for the next controller gesture.
        speech_.say(tr(target_categories[navigation_category_])+".");
        return;
    }
    std::string stopped;
    const auto stop_for_selection=[&] {
        story_walk_.reset();
        if(destination_leg_&&(destination_leg_->esper_marker||destination_leg_->quest)) {
            destination_leg_.reset();
            destination_excluded_.clear();
        }
        if(navigation_.mode()==NavigationMode::Automatic)stopped=tr("Automatic walking off.")+" ";
        else if(navigation_.mode()==NavigationMode::Manual)stopped=tr("Guidance off.")+" ";
        stop_navigation("");
    };
    if(category_changed) {
        destination_leg_.reset();
        destination_excluded_.clear();
        stop_for_selection();
        const auto step=commands&PreviousCategory?target_categories.size()-1:1;
        do navigation_category_=(navigation_category_+step)%target_categories.size();
        while(!category_available(navigation_category_));
        target_id_=memory.targets[navigation_category_];target_type_.clear();
    } else if(!category_available(navigation_category_)) {
        stop_for_selection();
        memory.targets[navigation_category_].clear();
        navigation_category_=0;
        target_id_=memory.targets[0];target_type_.clear();
        speech_.say(stopped+tr("The map no longer shows this marker."));
        return;
    }
    if(navigation_category_==destination_category) {
        destination_commands(guard.pawn,commands,category_changed);
        return;
    }
    const bool side_quest=navigation_category_==side_quests_category&&quest;
    bool journal_only=false;
    if(side_quest) {
        const auto prefix=quest->prefix();
        const auto belongs=[&](const auto& marker){return marker.side_quest&&marker.id.starts_with(prefix);};
        const auto pin=std::find_if(markers.begin(),markers.end(),belongs);
        journal_only=pin==markers.end();
        // Preserve other visible offers in the category. An old pin (or the
        // Journal row it replaced) must never mask today's tracked objective.
        const bool selected=std::any_of(markers.begin(),markers.end(),[&](const auto& marker){
            return marker.side_quest&&marker.id==target_id_;
        });
        const bool stale_leg=destination_leg_&&destination_leg_->quest&&destination_leg_->quest!=quest;
        if(stale_leg)stop_for_selection();
        if(!selected&&!(journal_only&&target_id_==quest->journal_id())) {
            if(!target_id_.empty())stop_for_selection();
            target_id_=journal_only?quest->journal_id():std::count_if(markers.begin(),markers.end(),belongs)==1?
                pin->id:std::string{};
            target_type_.clear();
            memory.targets[side_quests_category]=target_id_;
        }
    }
    if(active_story&&!current_story.destination_epoch.empty()&&navigation_category_==story_category&&!target_id_.empty()) {
        const auto current=story_destinations(current_story);
        if(std::none_of(current.begin(),current.end(),[&](const auto& step){return story_target_id(current_story,step)==target_id_;})) {
            stop_for_selection();
            target_id_.clear();target_type_.clear();memory.targets[story_category].clear();
        }
    }
    const auto operate_navigation=[&]() {
        if(!(commands&(Route|ToggleGuidance|ToggleAutomatic)))return false;
        if(journal_only&&target_id_==quest->journal_id()) {
            destination_commands(guard.pawn,commands,false,&*quest);
            return true;
        }
        if(navigation_category_==story_category&&!target_id_.empty()) {
            const auto& snapshot=story_.snapshot();
            for(const auto& destination:story_destinations(snapshot))if(story_target_id(snapshot,destination)==target_id_&&
                !story_route_available(snapshot,destination)) {
                if(navigation_.mode()!=NavigationMode::Off)stop_navigation("",true);
                active_target_.reset();
                speech_.say(story_status(snapshot)+" "+tr(destination.unavailable_reason));return true;
            }
        }
        if(target_id_.empty())return false;
        auto* live_target=refresh_navigation_target(guard.pawn);
        if(!active_target_||active_target_->id!=target_id_||
           active_target_->world!=utf8(path(actor_world(guard.pawn)))||
           active_target_->player!=utf8(path(guard.pawn))) {
            stop_navigation("");
            if(!navigation_target_reason_.empty()){speech_.say(trf("{0} The selection is retained; try again.",{tr(navigation_target_reason_)}));return true;}
            target_id_.clear();target_type_.clear();memory.targets[navigation_category_].clear();
            speech_.say(tr("The selected target is no longer available in this area."));return true;
        }
        if(commands&Route) {
            if(nearby_navigation_target(guard.pawn,live_target)&&!is_story_shrine_bridge_goal(live_target,active_target_->position)) {
                speech_.say(trf("At {0}. Interaction available.",{active_target_->label}));
                if(!(commands&(ToggleGuidance|ToggleAutomatic)))return true;
            } else {
                std::string reason;
                const auto path=route_snapshot(guard.pawn,live_target,active_target_->position,false,&reason,0,true,nullptr,side_quest);
                const auto guidance=path?describe_route(path->snapshot):std::optional<std::string>{};
                log("NAV explicit route points="+std::to_string(path?path->snapshot.points.size():0)+" reason="+reason);
                const bool doorway=path&&!path->room_door.empty();
                auto unavailable=reason.empty()?tr("A complete native walking route is unavailable."):tr(reason);
                if(!guidance&&(tablet_shard_actor(live_target)||navigation_category_<story_category||
                   navigation_category_==shards_category||navigation_category_==quest_givers_category)) {
                    if(const auto context=story_spatial_context(guard.pawn)) {
                        const auto bearing=describe_field_position(active_target_->position,*context);
                        if(!bearing.empty())unavailable+=" "+bearing;
                    }
                }
                speech_.say(path&&path->activation_reached?tr(doorway?hall_door_arrival:"At the target's activation area."):
                    guidance?(doorway?trf("First, go to the door to the hall. {0}",{*guidance}):
                        path->chase_approach?trf("Path near the moving moogle. {0}",{*guidance}):
                        path->door_approach?trf("First, go to the door. {0}",{*guidance}):*guidance):
                    unavailable);
            }
        }
        if((commands&ToggleAutomatic)&&dragons_maw_island_exit_target(live_target)&&navigation_.mode()!=NavigationMode::Automatic) {
            // oni25: skip to the island exit. Try the trigger's centre, then a little higher in
            // case the centre sits on the floor; the game's own trigger then changes the map.
            const auto centre=getter<Vec3>(live_target,L"K2_GetActorLocation");
            const auto from=tracked_actor_position(guard.pawn);
            std::optional<bool> moved;
            Vec3 used{};
            if(centre)for(const double lift:{0.,100.,200.}) {
                used=Vec3{centre->x,centre->y,centre->z+lift};
                moved=teleport_actor(guard.pawn,used);
                if(!moved||*moved)break;
            }
            log("NAV island skip from="+(from?coordinates(*from):std::string("?"))+" to="+coordinates(used)+
                " result="+(moved?std::to_string(*moved):std::string("unsupported")));
            stop_navigation("");
            if(moved&&*moved) {
                haptics::cue(haptics::Kind::Landing,{{0,180,.12f},{.15,240,.12f}},.7f,.12f,true,true,200,.7f);
                speech_.say(tr("Skipping to the island exit."));
            } else speech_.say(tr("The island skip didn't work here."));
            return true;
        }
        if(commands&(ToggleGuidance|ToggleAutomatic)) {
            const auto requested=commands&ToggleAutomatic?NavigationMode::Automatic:NavigationMode::Manual;
            if(story_walk_&&requested==NavigationMode::Automatic&&!(commands&ControllerOrigin)) {
                story_walk_.reset();stop_navigation("");speech_.say(tr("Automatic Story walking off."));return true;
            }
            if(navigation_.mode()==requested||(side_quest&&destination_leg_&&destination_leg_->quest&&
                    destination_leg_->mode==requested&&!(commands&ControllerOrigin))) {
                if(commands&ControllerOrigin){speech_.say(tr(requested==NavigationMode::Automatic?"Automatic walking is already on.":"Guidance is already on."));return true;}
                if(destination_leg_&&(destination_leg_->esper_marker||destination_leg_->quest))destination_leg_.reset();
                if(navigation_.mode()==NavigationMode::Off) {
                    speech_.say(tr(requested==NavigationMode::Automatic?"Automatic walking off.":"Guidance off."));
                    return true;
                }
                navigation_output(navigation_.toggle(requested,{}));return true;
            }
            if(destination_leg_&&(destination_leg_->esper_marker||destination_leg_->quest))destination_leg_.reset();
            if(requested==NavigationMode::Automatic&&!guard.actuator) {
                speech_.say(trf("Automatic walking unavailable. {0}",{tr(guard.actuator_reason)}));return true;
            }
            const bool controller_start=requested==NavigationMode::Automatic&&(commands&ControllerOrigin);
            if(controller_start)controller_automatic_starter_grace();
            else clear_controller_starter_grace();
            auto nav=navigation_frame(guard.pawn,true,guard.eligible,guard.foreground,guard.physical_input,
                requested==NavigationMode::Automatic);
            const auto started=navigation_.toggle(requested,nav);
            navigation_controller_=navigation_.mode()!=NavigationMode::Off&&(commands&ControllerOrigin);
            controller_start_pending_=navigation_.mode()==NavigationMode::Automatic&&controller_start;
            navigation_output(started);
            if(navigation_category_==story_category) {
                if(requested==NavigationMode::Automatic)arm_story_walk(guard.pawn,controller_start,started);
                else story_walk_.reset();
            } else if(started.mode!=NavigationMode::Off||
                      (started.reached_target&&(navigation_category_==markers_category||side_quest))) {
                navigation_field_exit_.reset();
                if(side_quest)arm_quest_exit(guard.pawn,live_target,*quest,requested,(commands&ControllerOrigin)!=0);
                else if(is(live_target,L"/Script/mucha.CPP_MapTransitionTrigger")) {
                    const auto here=loaded_travel_location(guard.pawn);
                    const auto exit=capture_story_exit_route(guard.pawn,live_target);
                    const auto trigger=read<int>(live_target,L"m_UniqueId",L"IntProperty");
                    if(here&&exit&&trigger&&*trigger>=0&&!exit->event_only&&exit->destination_point&&
                       target_id_==utf8(path(exit->actor))+exit->route_key)
                        navigation_field_exit_=FieldExit{*here,{here->point.map,*trigger,
                            {exit->destination_map,*exit->destination_point}}};
                    else if(here&&here->point.map==1000&&exit&&trigger==7&&exit->destination_map==3050&&
                            exit->destination_point==1&&thunderclap_high_entrance(live_target)&&
                            navigation_category_==markers_category&&target_id_==thunderclap_esper_id_)
                        destination_leg_=DestinationLeg{*here,{1000,*trigger,{3050,1}},requested,
                            (commands&ControllerOrigin)!=0,{},true};
                }
            }
        }
        return true;
    };
    constexpr unsigned selection_commands=Previous|Next|PreviousCategory|NextCategory;
    if(!(commands&selection_commands)&&operate_navigation())return;
    const bool area_selection_ready=(commands&AreaSelectionReady)!=0;
    bool selected_unreachable=false,unchecked_routes=false;
    AreaCaptureReport report;
    std::vector<Target> current;
    if(navigation_category_==story_category) {
        current=collect_story_targets(guard.pawn,story_.snapshot());
    } else if(marker_category(navigation_category_)||navigation_category_==regions_category) {
        if(navigation_category_==regions_category)markers=region_markers(markers);
        const auto origin=controlled_agent_position(guard.pawn);
        for(const auto& marker:markers) {
            if(!ground_marker_matches(marker,navigation_category_))continue;
            const auto distance=origin?std::hypot(marker.position.x-origin->x,marker.position.y-origin->y):0.;
            current.push_back({{marker.id,marker.label,marker.interactable?tr("Interaction available"):std::string{},
                true,marker.interactable},marker.actor,distance,navigation_category_,path(marker.actor->GetClassPrivate()),marker.position});
        }
        std::sort(current.begin(),current.end(),[](const auto& a,const auto& b) {
            return a.distance==b.distance?a.snapshot.id<b.snapshot.id:a.distance<b.distance;
        });
        if(journal_only)current.insert(current.begin(),Target{
            {quest->journal_id(),journal_label(*quest),{},true,false},nullptr,0.,side_quests_category,{},{}});
    } else {
        stage="capture live area entries";
        const auto origin=controlled_agent_position(guard.pawn);
        const auto area_now=GetTickCount64();
        if(!origin||!finite(*origin)) {
            area_browse_.reset();
            report.unavailable_reason="The player position could not be read.";
        } else {
            if(!area_browse_||area_browse_->area!=area||area_browse_->revision!=area_browse_revision_)
                area_browse_=AreaBrowse{.area=area,.revision=area_browse_revision_};
            auto& browse=*area_browse_;
            if(mobliz_world(guard.pawn)||sian_world(actor_world(guard.pawn))) {
                if(!browse.route_probes||(!same_area_origin(browse.origin,*origin)&&
                   !nearby_area_origin(browse.origin,*origin,browse.capsule_radius))) {
                    browse.route_probes=std::make_unique<AreaRouteProbes>();
                }
                if(browse.route_probes->refresh(mobliz_lift_poses(guard.pawn)))browse.routes.clear();
            } else {
                std::erase_if(browse.routes,[area_now](const auto& result) {
                    return area_now-result.second.sampled>area_route_proof_ms;
                });
            }
            const auto started=std::chrono::steady_clock::now();
            auto entries=shard_scan?std::move(*shard_scan):capture_area_targets(guard.pawn);
            report=area_capture_report();
            const auto radius=getter<float>(object(guard.pawn,L"CapsuleComponent"),L"GetScaledCapsuleRadius").value_or(0.f);
            std::vector<std::string> unchecked;
            std::vector<Target> later;
            bool pickup_in_reach=false;
            for(auto& entry:entries) {
                if(navigation_category_==quest_givers_category) {
                    if(!entry.quest_giver)continue;
                } else if(navigation_category_==shards_category) {
                    if(!entry.tablet_shard)continue;
                } else if(navigation_category_&&entry.category!=navigation_category_)continue;
                // Tag prompts move between every browse check and presentation.
                // List the fresh live identity. F8 and guidance still require
                // a checked path to its current interaction volume.
                const bool moving_prompt=entry.category==1&&entry.type==L"CPP_MapGimmick_InteractEventTrigger";
                // A shard can be visible on another floor or behind a live gate.
                // Keep the pickup selectable. Movement still requires a complete route.
                if(!entry.snapshot.interactable&&!moving_prompt&&!entry.tablet_shard) {
                    const auto check=browse.routes.find(entry.snapshot.id);
                    const bool person=entry.type==L"CPP_MapUnit_NPC";
                    const bool origin_matches=check!=browse.routes.end()&&
                        (same_area_origin(check->second.origin,*origin)||
                         nearby_area_origin(check->second.origin,*origin,radius));
                    // oni32 (TheBlindOni): "that area doesnt seem to load everything". Unproven and
                    // unreachable entries are still listed, after the proven ones; routing to them walks the
                    // game's path as far as it goes.
                    if(!origin_matches) {
                        unchecked.push_back(entry.snapshot.id);
                        later.push_back({std::move(entry.snapshot),entry.actor,entry.distance,entry.category,
                            std::move(entry.type),entry.position});
                        continue;
                    }
                    if(!same_area_position(check->second.position,entry.position)&&
                       !(person&&check->second.reachable&&nearby_area_origin(check->second.position,entry.position,radius))) {
                        unchecked.push_back(entry.snapshot.id);
                        later.push_back({std::move(entry.snapshot),entry.actor,entry.distance,entry.category,
                            std::move(entry.type),entry.position});
                        continue;
                    }
                    if(!check->second.reachable) {
                        later.push_back({std::move(entry.snapshot),entry.actor,entry.distance,entry.category,
                            std::move(entry.type),entry.position});
                        continue;
                    }
                } else if(entry.snapshot.interactable&&entry.type==L"CPP_MapGimmick_FieldItem")pickup_in_reach=true;
                current.push_back({std::move(entry.snapshot),entry.actor,entry.distance,entry.category,
                    std::move(entry.type),entry.position});
            }
            // oni34: one list, nearest first, so the order doesn't jump as background checks finish.
            const auto proven=current.size();
            for(auto& target:later)current.push_back(std::move(target));
            std::stable_sort(current.begin(),current.end(),[](const auto& a,const auto& b){return a.distance<b.distance;});
            std::stable_partition(current.begin(),current.end(),[](const auto& target) {
                return target.snapshot.interactable;
            });
            unchecked_routes=!unchecked.empty();
            if(!area_selection_ready) {
                const auto selection=commands&(Previous|Next);
                // At a native pickup prompt, opening or reviewing Objects has
                // all it needs. Cycling can request other reachable objects.
                if(pickup_in_reach&&!selection)unchecked.clear();
                browse.category=navigation_category_;
                browse.origin=*origin;
                browse.capsule_radius=radius;
                browse.checks=std::move(unchecked);
                browse.next=0;
                browse.request=current.empty()&&!browse.checks.empty()?(selection?selection:ReviewNavigation):0u;
                browse.probes=browse.total_us=browse.max_us=0;
            }
            const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now()-started).count();
            log("NAV area browse category="+std::to_string(navigation_category_)+" reachable="+std::to_string(proven)+
                " listed="+std::to_string(current.size())+
                " pending="+std::to_string(browse.checks.size()-browse.next)+" capture_us="+std::to_string(elapsed));
        }
    }
    if(selected_unreachable&&navigation_.mode()==NavigationMode::Off) {
        target_id_.clear();target_type_.clear();memory.targets[navigation_category_].clear();
    }
    const auto unreadable=navigation_category_<report.unreadable.size()?report.unreadable[navigation_category_]:0;
    const auto issue=!report.unavailable_reason.empty()?report.unavailable_reason:
        unreadable?report.first_issue[navigation_category_]:std::string{};
    const auto issue_key=area+"|"+std::to_string(navigation_category_)+"|"+std::to_string(unreadable)+"|"+issue;
    const auto partial_warning=!issue.empty()&&issue_key!=area_read_status_?
        trf("{0} Some targets could not be read.",{tr(issue)})+" ":std::string{};
    area_read_status_=issue_key;
    targets_.clear();for(const auto& target:current)targets_.push_back(target.snapshot);
    if(current.empty()) {
        if(!area_selection_ready&&area_browse_&&area_browse_->request&&navigation_category_==area_browse_->category) {
            if(!stopped.empty())speech_.say(stopped);
            return;
        }
        if(issue.empty()&&navigation_.mode()==NavigationMode::Off){target_id_.clear();target_type_.clear();}
        speech_.say(stopped+tr(target_categories[navigation_category_])+". "+
            (navigation_category_==story_category?story_status(story_.snapshot()):
                issue.empty()?tr("No reachable targets in this area."):tr(issue)));return;
    }
    auto selected=std::find_if(current.begin(),current.end(),[&](const auto& target){return target.snapshot.id==target_id_;});
    int index=selected==current.end()?-1:static_cast<int>(selected-current.begin());
    const bool only_target=(navigation_category_==3||marker_category(navigation_category_))&&!unchecked_routes&&current.size()==1&&
        (commands&(Route|ToggleGuidance|ToggleAutomatic));
    if(index<0&&!target_id_.empty()&&(commands&ReviewNavigation)&&!category_changed&&!(commands&(Previous|Next))) {
        if(navigation_category_==story_category) {
            const auto live=refresh_navigation_target(guard.pawn);
            if(!live&&!navigation_target_reason_.empty()) {
                stop_navigation("");speech_.say(trf("{0} The selection is retained; try again.",{tr(navigation_target_reason_)}));return;
            }
            if(live&&active_target_) {
                speech_.say(trf("{0} remains selected. Use Page Up or Page Down to choose another target.",{active_target_->label}));return;
            }
        }
        if(navigation_.mode()!=NavigationMode::Off) {
            speech_.say(tr("Waiting for a walking route."));
            return;
        }
    }
    if(index<0&&(category_changed||(commands&ReviewNavigation)||only_target||(navigation_category_==story_category&&!(commands&(Previous|Next)))))index=0;
    if(commands&Next)index=(index+1)%static_cast<int>(current.size());
    if(commands&Previous)index=(index<=0?static_cast<int>(current.size()):index)-1;
    if(index<0){speech_.say(tr("Choose a target with Page Up or Page Down, or F6 and F7."));return;}
    const auto& target=current[static_cast<std::size_t>(index)];
    if(target_id_!=target.snapshot.id)stop_for_selection();
    target_id_=target.snapshot.id;target_type_=target.type;memory.targets[navigation_category_]=target_id_;
    if(target.position)active_target_=KnownTarget{target_id_,utf8(path(actor_world(guard.pawn))),utf8(path(guard.pawn)),
        target.snapshot.label,target.type,*target.position};
    else active_target_.reset();
    if(commands&(Previous|Next|PreviousCategory|NextCategory|ReviewNavigation)) {
        std::string selected_text=describe_target(target.snapshot).value_or(tr("Target unavailable"));
        if(target.story) {
            const auto& snapshot=story_.snapshot();
            if(category_changed||(commands&ReviewNavigation))
                selected_text=story_details_status(snapshot)+(target.snapshot.label==snapshot.objective?"":" "+selected_text);
            if(!target.story_detail.empty())selected_text+=". "+target.story_detail;
            for(const auto& destination:story_destinations(snapshot))if(story_target_id(snapshot,destination)==target_id_&&!destination.position)
                selected_text+=" "+tr(destination.unavailable_reason);
        } else if(target.position) {
            if(const auto spatial=story_spatial_context(guard.pawn)) {
                const auto detail=describe_field_position(*target.position,*spatial);
                if(!detail.empty())selected_text+=". "+detail;
            }
        }
        const auto position=unchecked_routes?std::string{}:". "+trf("{0} of {1}",{std::to_string(index+1),std::to_string(current.size())});
        speech_.say(SpeechEvent{stopped+((category_changed||(commands&ReviewNavigation))?
            tr(target_categories[navigation_category_])+". ":"")+partial_warning+selected_text+position,
            true,SpeechDelivery::LatestSelection});
    }
    operate_navigation();
}
}
