// TheBlindOni (oni17): see include/resonance/DualSenseHaptics.hpp.
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <propsys.h>
#include <setupapi.h>
#include <optional>
#include <string_view>
#include <condition_variable>
#include "resonance/DualSenseHaptics.hpp"
#include "resonance/Speech.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace resonance {
namespace {
constexpr double two_pi=6.283185307179586;
// Defined here so no extra system library is needed at link time.
// PKEY_Device_ContainerId links the audio endpoint to the physical USB
// device, independently of the localized name of the sound interface.
constexpr GUID container_group{0x8c7ed206,0x3f8a,0x4827,{0xb3,0xab,0xae,0x9e,0x1f,0xae,0xfc,0x6c}};
constexpr PROPERTYKEY container_key{container_group,2};
constexpr DEVPROPKEY device_key{container_group,2};
// The USB device an audio endpoint belongs to, such as "{1}.USB\\VID_054C&PID_0CE6&MI_00\\...".
constexpr PROPERTYKEY endpoint_path_key{{0xb3f8fa53,0x0004,0x438e,{0x90,0x03,0x51,0xa4,0x6e,0x13,0x9b,0xfc}},2};
bool dualsense_path(std::wstring_view path) {
    return path.find(L"USB\\VID_054C&PID_0CE6")!=path.npos||path.find(L"USB\\VID_054C&PID_0DF2")!=path.npos;
}
std::optional<GUID> usb_controller() {
    const auto devices=SetupDiGetClassDevsW(nullptr,L"USB",nullptr,DIGCF_PRESENT|DIGCF_ALLCLASSES);
    if(devices==INVALID_HANDLE_VALUE)return {};
    std::optional<GUID> result;
    SP_DEVINFO_DATA info{};
    info.cbSize=sizeof(info);
    for(DWORD i=0;SetupDiEnumDeviceInfo(devices,i,&info);++i) {
        wchar_t id[256]{};
        if(!SetupDiGetDeviceInstanceIdW(devices,&info,id,256,nullptr))continue;
        const std::wstring_view path(id);
        if(!path.starts_with(L"USB\\VID_054C&PID_0CE6")&&!path.starts_with(L"USB\\VID_054C&PID_0DF2"))continue;
        // Windows gives the controller and each of its interfaces (&MI_xx) the same container id.
        // Wine gives one only to the interface with the buttons, so ask them all.
        GUID guid{};
        DEVPROPTYPE type{};
        if(!SetupDiGetDevicePropertyW(devices,&info,&device_key,&type,reinterpret_cast<BYTE*>(&guid),
              sizeof(guid),nullptr,0)||type!=DEVPROP_TYPE_GUID||guid==GUID{})continue;
        if(result&&*result!=guid) { // two controllers: do not guess
            result.reset();
            break;
        }
        result=guid;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return result;
}
const GUID float_subformat{0x00000003,0x0000,0x0010,{0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71}};
struct Voice {
    double start, end, frequency, phase{}, phase2{}; float left, right; double roughness;
    HapticShape shape{HapticShape::Tap}; double glide_to{};
    double x1{},x2{},y1{},y2{}; unsigned seed{0x9e3779b9u};   // Air: band-pass filter state and noise
};
}

struct DualSenseHaptics::Impl {
    std::mutex lock;
    std::vector<HapticNote> pending;
    std::vector<Voice> voices;
    std::atomic<bool> open{false}, enabled{false};
    std::condition_variable wake;
    bool clear{};
    ULONGLONG posted{};
    std::atomic<float> strength{.7f};
    double clock{}; // seconds of audio written
    std::jthread worker;

    IMMDevice* find_device(const std::optional<GUID>& controller) {
        IMMDeviceEnumerator* enumerator=nullptr;
        if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&enumerator))))return nullptr;
        IMMDeviceCollection* devices=nullptr;
        IMMDevice* found=nullptr;
        // Under Proton the controller can be missing from the game's device list while its sound device is there.
        // Then the endpoint's own USB id decides, if exactly one endpoint has it.
        IMMDevice* by_path=nullptr;
        int path_matches=0;
        if(SUCCEEDED(enumerator->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&devices))) {
            UINT count=0;devices->GetCount(&count);
            for(UINT i=0;i<count&&!found;++i) {
                IMMDevice* device=nullptr;
                if(FAILED(devices->Item(i,&device)))continue;
                IPropertyStore* store=nullptr;
                bool match=false,path_match=false;
                if(SUCCEEDED(device->OpenPropertyStore(STGM_READ,&store))) {
                    PROPVARIANT value;PropVariantInit(&value);
                    if(controller&&SUCCEEDED(store->GetValue(container_key,&value))&&value.vt==VT_CLSID&&value.puuid)
                        match=(*value.puuid==*controller);
                    PropVariantClear(&value);
                    if(SUCCEEDED(store->GetValue(endpoint_path_key,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)
                        path_match=dualsense_path(value.pwszVal);
                    PropVariantClear(&value);
                    store->Release();
                }
                if(match)found=device;
                else if(path_match&&++path_matches==1)by_path=device;
                else device->Release();
            }
            devices->Release();
        }
        if(!found&&path_matches==1)found=by_path;
        else if(by_path)by_path->Release();
        enumerator->Release();
        return found;
    }

    void fill(float* out,UINT32 frames,int channels,int rate) {
        {
            std::lock_guard guard(lock);
            if(clear) { voices.clear(); clear=false; }
            if(GetTickCount64()-posted>160)pending.clear();
            for(const auto& note:pending)
                voices.push_back({clock+note.delay_seconds,clock+note.delay_seconds+note.seconds,note.frequency,0,0,
                                  std::clamp(note.left,0.f,1.f),std::clamp(note.right,0.f,1.f),std::clamp(note.roughness,0.,1.),
                                  note.shape,note.glide_to,0,0,0,0,0x9e3779b9u^static_cast<unsigned>(voices.size()*2654435761u+clock*1000)});
            pending.clear();
        }
        const float gain=strength.load();
        const double step=1./rate;
        for(UINT32 f=0;f<frames;++f) {
            const double t=clock+f*step;
            double l=0,r=0;
            for(auto& v:voices) {
                if(t<v.start||t>=v.end)continue;
                const double age=t-v.start,left=v.end-t,length=v.end-v.start;
                const double frequency=v.glide_to>0?v.frequency+(v.glide_to-v.frequency)*(age/length):v.frequency;
                const double release=std::min(1.,left/.008);
                double env=1,s=0;
                switch(v.shape) {
                case HapticShape::Tap:
                    // Firm start (touch needs a clear onset), then an even fall to silence; no clicks.
                    env=std::min(1.,age/.003)*release*(age<.015?1.25:1.-.35*(age/length));
                    break;
                case HapticShape::Knock:env=std::min(1.,age/.003)*std::exp(-age/std::max(.004,length/3.))*release*1.3;break;
                case HapticShape::Grain:env=std::min(1.,age/.001)*std::exp(-age/std::max(.002,length/2.5))*release*1.2;break;
                case HapticShape::Ring:env=std::min(1.,age/.002)*std::exp(-age/std::max(.02,length/2.))*release;break;
                case HapticShape::Swell:{const double x=std::sin(3.141592653589793*age/length);env=x*x;break;}
                case HapticShape::Air:env=std::pow(std::sin(3.141592653589793*age/length),1.5);break;
                }
                if(v.shape==HapticShape::Air) {
                    // White noise through a band-pass 25 Hz wide: Haptic Vision's "narrow noise feels like moving air".
                    v.seed^=v.seed<<13;v.seed^=v.seed>>17;v.seed^=v.seed<<5;
                    const double noise=(v.seed&0xffff)/32767.5-1.;
                    const double w=two_pi*frequency*step,alpha=std::sin(w)*25./(2.*frequency);
                    const double a0=1+alpha,b0=alpha/a0,b2=-alpha/a0,a1=-2*std::cos(w)/a0,a2=(1-alpha)/a0;
                    const double y=b0*noise+b2*v.x2-a1*v.y1-a2*v.y2;
                    v.x2=v.x1;v.x1=noise;v.y2=v.y1;v.y1=y;
                    s=y*20.;
                } else {
                    v.phase+=two_pi*frequency*step;
                    s=std::sin(v.phase);
                    if(v.shape==HapticShape::Ring){v.phase2+=two_pi*(frequency+16.)*step;s=.5*s+.5*std::sin(v.phase2);}
                    else if(v.roughness>0){v.phase2+=two_pi*(frequency+9.)*step;s=(1-v.roughness*.5)*s+v.roughness*.5*std::sin(v.phase2);}
                }
                l+=s*env*v.left;r+=s*env*v.right;
            }
            // Gentle limit so overlapping cues never clip the motors.
            l=std::tanh(l*gain*1.4);r=std::tanh(r*gain*1.4);
            float* frame=out+static_cast<size_t>(f)*channels;
            for(int c=0;c<channels;++c)frame[c]=0.f;
            frame[2]=static_cast<float>(l);frame[3]=static_cast<float>(r);
        }
        clock+=frames*step;
        std::erase_if(voices,[&](const Voice& v){return v.end<clock;});
    }

    void run(std::stop_token token) {
        if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return;
        bool announced_missing=false;
        while(!token.stop_requested()) {
            {
                std::unique_lock guard(lock);
                wake.wait(guard,[&]{return enabled.load()||token.stop_requested();});
                if(token.stop_requested())break;
            }
            const auto controller=usb_controller();
            IMMDevice* device=find_device(controller);
            if(!device) {
                if(!announced_missing){announced_missing=true;log("HAPTIC DualSense sound device not found (USB needed for fine haptics)");}
                for(int i=0;i<40&&enabled&&!token.stop_requested();++i)Sleep(100);
                continue;
            }
            IAudioClient* client=nullptr;
            WAVEFORMATEX* mix=nullptr;
            HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
            bool ok=SUCCEEDED(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(&client)))&&
                    SUCCEEDED(client->GetMixFormat(&mix));
            bool is_float=false;
            if(ok) {
                is_float=mix->wFormatTag==WAVE_FORMAT_IEEE_FLOAT||(mix->wFormatTag==WAVE_FORMAT_EXTENSIBLE&&
                    reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->SubFormat==float_subformat);
                ok=mix->nChannels==4&&mix->wBitsPerSample==32&&mix->nBlockAlign==16&&mix->nSamplesPerSec>=8000&&is_float;
            }
            ok=ok&&event&&SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,200000,0,mix,nullptr))&&
               SUCCEEDED(client->SetEventHandle(event));
            IAudioRenderClient* render=nullptr;
            UINT32 buffer=0;
            ok=ok&&SUCCEEDED(client->GetBufferSize(&buffer))&&
               SUCCEEDED(client->GetService(__uuidof(IAudioRenderClient),reinterpret_cast<void**>(&render)))&&
               SUCCEEDED(client->Start());
            if(ok) {
                // Require the first successful render before advertising availability.

                const int channels=mix->nChannels,rate=static_cast<int>(mix->nSamplesPerSec);
                while(enabled&&!token.stop_requested()) {
                    if(WaitForSingleObject(event,250)!=WAIT_OBJECT_0||!enabled)break;
                    UINT32 padding=0;
                    if(FAILED(client->GetCurrentPadding(&padding)))break;   // unplugged
                    const UINT32 frames=buffer-padding;
                    if(!frames)continue;
                    BYTE* data=nullptr;
                    if(FAILED(render->GetBuffer(frames,&data)))break;
                    fill(reinterpret_cast<float*>(data),frames,channels,rate);
                    if(FAILED(render->ReleaseBuffer(frames,0)))break;
                    if(!open.exchange(true))log("HAPTIC DualSense fine haptics ready");
                }
                {
                    std::lock_guard guard(lock);
                    open=false;
                    pending.clear();
                    voices.clear();
                }
                client->Stop();
                log("HAPTIC DualSense fine haptics closed");
            } else log("HAPTIC DualSense device could not be opened");
            if(render)render->Release();
            if(mix)CoTaskMemFree(mix);
            if(client)client->Release();
            if(event)CloseHandle(event);
            device->Release();
            announced_missing=false;
            for(int i=0;i<25&&enabled&&!token.stop_requested();++i)Sleep(100);
        }
        CoUninitialize();
    }
};

DualSenseHaptics::DualSenseHaptics():impl_(std::make_unique<Impl>()) {}
DualSenseHaptics::~DualSenseHaptics() {
    if(impl_->worker.joinable()) {
        {
            std::lock_guard guard(impl_->lock);
            impl_->worker.request_stop();
        }
        impl_->wake.notify_one();
        impl_->worker.join();
    }
}
void DualSenseHaptics::configure(bool enabled,int strength) {
    std::lock_guard guard(impl_->lock);
    impl_->strength=std::clamp(strength,0,100)/100.f;
    impl_->enabled=enabled&&strength>0;
    impl_->clear=true;
    impl_->pending.clear();
    if(impl_->enabled&&!impl_->worker.joinable()) {
        try {impl_->worker=std::jthread([this](std::stop_token token){impl_->run(token);});}
        catch(...) {impl_->enabled=false;}
    }
    impl_->wake.notify_one();
}
bool DualSenseHaptics::available() const {return impl_->enabled&&impl_->open;}
bool DualSenseHaptics::play(std::span<const HapticNote> notes) {
    std::lock_guard guard(impl_->lock);
    if(!available()||notes.empty()||notes.size()>8)return false;
    impl_->clear=true;
    impl_->posted=GetTickCount64();
    impl_->pending.assign(notes.begin(),notes.end());
    return true;
}
void DualSenseHaptics::cancel() {
    std::lock_guard guard(impl_->lock);
    impl_->clear=true;
    impl_->pending.clear();
}
}
