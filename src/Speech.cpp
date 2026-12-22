#define WIN32_LEAN_AND_MEAN
#include <atomic>
#include <windows.h>
#include <objbase.h>
#pragma warning(push)
#pragma warning(disable:4309) // Upstream enum uses a 64-bit feature bit under MSVC.
#include <prism.h>
#pragma warning(pop)
#include "resonance/Speech.hpp"
#include <algorithm>
#include <fstream>
#include <chrono>
#include <cstdio>
namespace resonance {
std::atomic<void(*)(const std::string&)> speech_observer{nullptr};

namespace {
std::mutex log_mutex; bool log_dated=false; std::filesystem::path log_path;
// Never destroyed, so a line logged during process exit cannot reach a dead stream.
std::ofstream& log_stream=*new std::ofstream;
}
// Each launch keeps the last log as <name>.previous.log and starts a new file.
// If the last log cannot be renamed, the new session is appended to it instead.
void set_log_path(const std::filesystem::path& path) {
    std::lock_guard lock(log_mutex);
    log_stream.close();
    log_path=path;
    auto previous=path;
    previous.replace_extension(L".previous"+path.extension().wstring());
    std::error_code not_renamed;
    std::filesystem::rename(path,previous,not_renamed);
    log_stream.open(path,(not_renamed?std::ios::app:std::ios::trunc)|std::ios::binary);
    log_dated=false;
}
// The first line of a new log (the START line) carries the local date and time.
// While the file cannot be opened, each line retries in append mode, as before.
void log(const std::string& message) {
    std::lock_guard lock(log_mutex);
    if(!log_stream.is_open()&&!log_path.empty()) log_stream.open(log_path,std::ios::app|std::ios::binary);
    if(!log_stream.is_open()) return;
    log_stream<<GetTickCount64()<<' ';
    if(!log_dated) {
        SYSTEMTIME now{};GetLocalTime(&now);
        char stamp[24];
        std::snprintf(stamp,sizeof stamp,"%04d-%02d-%02d %02d:%02d:%02d ",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
        log_stream<<stamp;log_dated=true;
    }
    log_stream<<message<<'\n'<<std::flush;
}
Speech::Speech(std::filesystem::path folder):folder_(std::move(folder)),thread_([this]{run();}) {}
Speech::~Speech() {
    { std::lock_guard lock(mutex_); quit_=true; queue_.clear(); }
    cv_.notify_one(); if(thread_.joinable()) thread_.join();
}
void Speech::say(std::string text,bool interrupt) {
    say(SpeechEvent{std::move(text),interrupt});
}
void Speech::say(SpeechEvent event) {
    if(event.text.empty())return;
    {
        std::lock_guard lock(mutex_);
        queue_.push(std::move(event));
        if(description_.queued&&!queue_.contains(SpeechDelivery::Description))
            description_.active=description_.queued=false;
    }
    cv_.notify_one();
}
void Speech::stop() {
    {
        std::lock_guard lock(mutex_);
        queue_.clear();
        description_.active=description_.queued=false;
        stop_=true;
    }
    cv_.notify_one();
}
void Speech::interrupt_battle() {
    {
        std::lock_guard lock(mutex_);
        queue_.discard(SpeechDelivery::OrderedBattle);
        battle_stop_=true;
    }
    cv_.notify_one();
}
void Speech::describe(const NarrationAction& action) {
    using Kind=NarrationActionKind;
    {
        std::lock_guard lock(mutex_);
        // A partially spoken line cannot resume at a reliable word boundary.
        if(action.kind==Kind::Resume)return;
        const bool play=action.kind==Kind::Play;
        if(play&&(action.text.empty()||!ready_))return;
        if(!play&&(!description_.active||description_.scene!=action.scene||
                   description_.cue_id!=action.cue_id))return;
        description_stop_|=description_.active&&!description_.queued;
        queue_.discard(SpeechDelivery::Description);
        if(play) {
            description_={description_.generation+1,action.scene,action.cue_id};
            description_.active=description_.queued=true;
            queue_.push({action.text,false,SpeechDelivery::Description});
        } else description_.active=description_.queued=false;
    }
    cv_.notify_one();
}
NarrationPlaybackStatus Speech::description_status() const {
    std::lock_guard lock(mutex_);
    return description_;
}
namespace {
// Wine and Proton export wine_get_version from ntdll; Windows does not.
bool running_under_wine() {
#ifdef RESONANCE_TEST_WINE
    return true;
#else
    const HMODULE ntdll=GetModuleHandleW(L"ntdll.dll");
    return ntdll&&GetProcAddress(ntdll,"wine_get_version");
#endif
}
}
void Speech::run() {
    const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    auto module=LoadLibraryExW((folder_/L"prism.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!module) { log("ERROR Prism load failed, Win32="+std::to_string(GetLastError())); }
    else {
#define RESOLVE(name) auto name##_fn=reinterpret_cast<decltype(&name)>(GetProcAddress(module,#name))
        RESOLVE(prism_config_init); RESOLVE(prism_init); RESOLVE(prism_shutdown);
        RESOLVE(prism_registry_acquire_best); RESOLVE(prism_backend_name);
        RESOLVE(prism_backend_initialize); RESOLVE(prism_backend_speak);
        RESOLVE(prism_backend_stop); RESOLVE(prism_backend_free); RESOLVE(prism_backend_is_speaking);
        RESOLVE(prism_registry_acquire); RESOLVE(prism_backend_get_features);
        if(!prism_config_init_fn||!prism_init_fn||!prism_shutdown_fn||!prism_registry_acquire_best_fn||!prism_backend_name_fn||!prism_backend_initialize_fn||!prism_backend_speak_fn||!prism_backend_stop_fn||!prism_backend_free_fn) {
            log("ERROR Prism ABI exports missing");
        } else {
            auto config=prism_config_init_fn();
            auto* context=prism_init_fn(&config);
            PrismBackend* backend=nullptr;
            // Under Wine, acquire_best can choose UIA or Wine's SAPI, which accept text
            // but which no Linux screen reader hears. Only Prism's Wine bridges reach the
            // desktop, so use those in Prism's own order, or report none and keep retrying.
            const bool wine=running_under_wine();
            if(wine) log(prism_registry_acquire_fn&&prism_backend_get_features_fn?
                "Wine detected: speech uses Prism's Linux bridges":"ERROR Wine detected, but this Prism cannot choose a Linux bridge");
            const auto acquire=[&]()->PrismBackend* {
                if(!wine) return prism_registry_acquire_best_fn(context);
                if(!prism_registry_acquire_fn||!prism_backend_get_features_fn) return nullptr;
                for(const PrismBackendId id:{PRISM_BACKEND_ORCA,PRISM_BACKEND_SPEECH_DISPATCHER,PRISM_BACKEND_SPIEL}) {
                    auto* candidate=prism_registry_acquire_fn(context,id);
                    if(!candidate) continue;
                    // Unlike acquire_best, a backend taken by id must be opened here.
                    if(prism_backend_get_features_fn(candidate)&PRISM_BACKEND_IS_SUPPORTED_AT_RUNTIME) {
                        const auto opened=prism_backend_initialize_fn(candidate);
                        if(opened==PRISM_OK||opened==PRISM_ERROR_ALREADY_INITIALIZED) return candidate;
                    }
                    prism_backend_free_fn(candidate);
                }
                return nullptr;
            };
            // acquire_best already initializes its backend (Prism FrozenRegistry::acquire_best).
            if(!context) log("ERROR Prism context initialization failed");
            else {
                std::unique_lock lock(mutex_);
                bool unavailable_reported=false;
                enum class OrderedPlayback { None, Submitted, Speaking };
                OrderedPlayback ordered=OrderedPlayback::None;
                auto last_delivery=SpeechDelivery::Normal;
                auto ordered_submitted=std::chrono::steady_clock::time_point{};
                auto description_deadline=std::chrono::steady_clock::time_point{};
                bool description_spoke=false,description_submitted=false;
                bool can_query_playback=false;
                constexpr auto probe_interval=std::chrono::milliseconds(25);
                constexpr auto startup_probe_window=std::chrono::milliseconds(250);
                const auto stopping=[&]{return stop_||battle_stop_||description_stop_;};
                const auto work_ready=[&]{return quit_||stopping()||queue_.size()!=0;};
                while(!quit_) {
                    if(!backend) {
                        lock.unlock();backend=acquire();lock.lock();
                        if(quit_) break;
                        if(!backend) {
                            ready_=false;
                            if(!unavailable_reported) {log("ERROR Prism has no available speech backend; retrying");unavailable_reported=true;}
                            cv_.wait_for(lock,std::chrono::seconds(1),[&]{return quit_;});
                            continue;
                        }
                        unavailable_reported=false;
                        ordered=OrderedPlayback::None;
                        last_delivery=SpeechDelivery::Normal;
                        can_query_playback=prism_backend_is_speaking_fn!=nullptr;
                        if(epoch_.load()!=0) queue_.clear();
                        epoch_.fetch_add(1);ready_=true;
                        log(std::string("Prism ready: ")+prism_backend_name_fn(backend)+" output_epoch="+std::to_string(epoch_.load()));
                    }
                    // Watch for the start of queued hit speech without postponing a
                    // selection when the backend cannot establish playback.
                    const auto age=std::chrono::steady_clock::now()-ordered_submitted;
                    if((description_.active&&!description_.queued)||
                       (can_query_playback&&(ordered==OrderedPlayback::Speaking||
                       (ordered==OrderedPlayback::Submitted&&age<startup_probe_window)))) {
                        cv_.wait_for(lock,probe_interval,work_ready);
                    } else cv_.wait(lock,work_ready);
                    if(quit_) break;
                    const bool cut=stop_||(battle_stop_&&ordered!=OrderedPlayback::None)||
                        (description_stop_&&description_submitted);
                    stop_=battle_stop_=description_stop_=false;
                    if(cut) {
                        ordered=OrderedPlayback::None;
                        description_submitted=false;
                        if(!description_.queued)description_.active=false;
                        last_delivery=SpeechDelivery::Normal;
                        lock.unlock();
                        const auto e=prism_backend_stop_fn(backend);
                        if(e!=PRISM_OK&&e!=PRISM_ERROR_NOT_SPEAKING)log("Prism stop="+std::to_string(e));
                        lock.lock();
                        if(quit_||stopping())continue;
                    }
                    const auto describing=description_.active&&!description_.queued;
                    bool speaking=false,playback_known=false;
                    if(can_query_playback&&(ordered!=OrderedPlayback::None||describing)) {
                        lock.unlock();
                        const auto status=prism_backend_is_speaking_fn(backend,&speaking);
                        lock.lock();
                        if(quit_||stopping())continue;
                        if(status!=PRISM_OK)can_query_playback=false;
                        else {
                            playback_known=true;
                            if(ordered!=OrderedPlayback::None) {
                                if(speaking)ordered=OrderedPlayback::Speaking;
                                else if(ordered==OrderedPlayback::Speaking)ordered=OrderedPlayback::None;
                            }
                        }
                    }
                    if(describing&&description_.active&&!description_.queued) {
                        description_spoke|=playback_known&&speaking;
                        if((playback_known&&!speaking&&description_spoke)||
                           (!(playback_known&&speaking)&&std::chrono::steady_clock::now()>=description_deadline)) {
                            description_.active=false;
                            description_.completed=true;
                            description_submitted=false;
                        }
                    }
                    const auto* pending=queue_.front();
                    if(pending&&(pending->delivery==SpeechDelivery::LatestSelection||
                       pending->delivery==SpeechDelivery::SelectionSupplement)&&
                       can_query_playback&&ordered==OrderedPlayback::Speaking) {
                        // Keep the selection in the app queue while known hit
                        // speech plays so new focus can replace it here.
                        cv_.wait_for(lock,probe_interval,[&] {
                            const auto* next=queue_.front();
                            return quit_||stopping()||!next||(next->delivery!=SpeechDelivery::LatestSelection&&
                                next->delivery!=SpeechDelivery::SelectionSupplement);
                        });
                        continue;
                    }
                    auto event=queue_.pop();
                    if(!event)continue;
                    bool interrupt=event->interrupt;
                    if(event->delivery==SpeechDelivery::LatestSelection) {
                        // Prism interruption cancels the entire backend queue.
                        // Replace prior selection speech only after protecting hits.
                        interrupt=ordered==OrderedPlayback::None&&
                            (last_delivery==SpeechDelivery::LatestSelection||
                             (interrupt&&last_delivery!=SpeechDelivery::OrderedBattle));
                    } else if(event->delivery==SpeechDelivery::OrderedBattle)interrupt=false;
                    if(interrupt) {
                        description_submitted=false;
                        if(!description_.queued)description_.active=false;
                    }
                    if(event->delivery==SpeechDelivery::Description) {
                        description_.queued=false;
                        description_spoke=false;
                        description_submitted=true;
                        const auto characters=std::count_if(event->text.begin(),event->text.end(),
                            [](unsigned char byte){return (byte&0xc0)!=0x80;});
                        // Some Prism backends cannot report utterance completion.
                        const auto estimate=std::clamp<long long>(450+85*characters,1600,15000);
                        description_deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(estimate);
                    }
                    lock.unlock();
                    const auto result=prism_backend_speak_fn(backend,event->text.c_str(),interrupt);
                    log("SPEECH result="+std::to_string(result)+" "+event->text);
                    if(auto* observer=speech_observer.load())observer(event->text);
                    lock.lock();
                    if(interrupt)ordered=OrderedPlayback::None;
                    if(event->delivery==SpeechDelivery::OrderedBattle&&result==PRISM_OK) {
                        ordered=OrderedPlayback::Submitted;
                        ordered_submitted=std::chrono::steady_clock::now();
                    }
                    last_delivery=event->delivery==SpeechDelivery::SelectionSupplement?
                        SpeechDelivery::LatestSelection:event->delivery;
                    if(result!=PRISM_OK) {
                        ready_=false;queue_.clear();
                        description_.active=description_.queued=false;
                        description_submitted=false;
                        lock.unlock();prism_backend_free_fn(backend);backend=nullptr;lock.lock();
                        // A new output epoch makes the observer replay the CURRENT
                        // native capture after reconnection, instead of stale queued text.
                        cv_.wait_for(lock,std::chrono::seconds(1),[&]{return quit_;});
                    }
                }
                lock.unlock();
                if(backend) {const auto ignored=prism_backend_stop_fn(backend);(void)ignored;}
                ready_=false;
            }
            if(backend) prism_backend_free_fn(backend);
            if(context) prism_shutdown_fn(context);
        }
        FreeLibrary(module);
    }
    if(SUCCEEDED(com)) CoUninitialize();
}
}
