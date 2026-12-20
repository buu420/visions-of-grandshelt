// TheBlindOni (oni17): see include/resonance/DualSenseHaptics.hpp.
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <propsys.h>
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
const PROPERTYKEY friendly_name_key{{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};
const GUID float_subformat{0x00000003,0x0000,0x0010,{0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71}};
std::string narrow(const wchar_t* text) {
    if(!text)return {};
    const int size=WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr);
    std::string out(size>0?size-1:0,'\0');
    if(size>1)WideCharToMultiByte(CP_UTF8,0,text,-1,out.data(),size,nullptr,nullptr);
    return out;
}
struct Voice { double start, end, frequency, phase{}, phase2{}; float left, right; double roughness; };
}

struct DualSenseHaptics::Impl {
    std::mutex lock;
    std::vector<HapticNote> pending;
    std::vector<Voice> voices;
    std::atomic<bool> open{false}, stop{false};
    std::atomic<float> strength{.7f};
    std::string name;
    std::jthread worker;
    double clock{};   // seconds of audio written

    IMMDevice* find_device() {
        IMMDeviceEnumerator* enumerator=nullptr;
        if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&enumerator))))return nullptr;
        IMMDeviceCollection* devices=nullptr;
        IMMDevice* found=nullptr;
        if(SUCCEEDED(enumerator->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&devices))) {
            UINT count=0;devices->GetCount(&count);
            for(UINT i=0;i<count&&!found;++i) {
                IMMDevice* device=nullptr;
                if(FAILED(devices->Item(i,&device)))continue;
                IPropertyStore* store=nullptr;
                bool match=false;
                if(SUCCEEDED(device->OpenPropertyStore(STGM_READ,&store))) {
                    PROPVARIANT value;PropVariantInit(&value);
                    if(SUCCEEDED(store->GetValue(friendly_name_key,&value))&&value.vt==VT_LPWSTR) {
                        const std::wstring text=value.pwszVal;
                        match=text.find(L"DualSense")!=std::wstring::npos||text.find(L"Wireless Controller")!=std::wstring::npos;
                        if(match)name=narrow(value.pwszVal);
                    }
                    PropVariantClear(&value);
                    store->Release();
                }
                if(match)found=device;else device->Release();
            }
            devices->Release();
        }
        enumerator->Release();
        return found;
    }

    void fill(float* out,UINT32 frames,int channels,int rate) {
        {
            std::lock_guard guard(lock);
            for(const auto& note:pending)
                voices.push_back({clock+note.delay_seconds,clock+note.delay_seconds+note.seconds,note.frequency,0,0,
                                  std::clamp(note.left,0.f,1.f),std::clamp(note.right,0.f,1.f),std::clamp(note.roughness,0.,1.)});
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
                // Firm start (touch needs a clear onset), then an even fall to silence; no clicks.
                double env=std::min(1.,age/.003)*std::min(1.,left/.008);
                env*=age<.015?1.25:1.-.35*(age/length);
                v.phase+=two_pi*v.frequency*step;
                double s=std::sin(v.phase);
                if(v.roughness>0){v.phase2+=two_pi*(v.frequency+9.)*step;s=(1-v.roughness*.5)*s+v.roughness*.5*std::sin(v.phase2);}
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
        CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        bool announced_missing=false;
        while(!token.stop_requested()) {
            IMMDevice* device=find_device();
            if(!device) {
                if(!announced_missing){announced_missing=true;log("HAPTIC DualSense sound device not found (USB needed for fine haptics)");}
                for(int i=0;i<50&&!token.stop_requested();++i)Sleep(100);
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
                ok=mix->nChannels>=4&&is_float;
                log("HAPTIC device \""+name+"\" channels="+std::to_string(mix->nChannels)+" rate="+std::to_string(mix->nSamplesPerSec)+
                    " float="+std::to_string(is_float));
            }
            ok=ok&&SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,200000,0,mix,nullptr))&&
               SUCCEEDED(client->SetEventHandle(event));
            IAudioRenderClient* render=nullptr;
            UINT32 buffer=0;
            ok=ok&&SUCCEEDED(client->GetBufferSize(&buffer))&&
               SUCCEEDED(client->GetService(__uuidof(IAudioRenderClient),reinterpret_cast<void**>(&render)))&&
               SUCCEEDED(client->Start());
            if(ok) {
                open=true;
                log("HAPTIC DualSense fine haptics ready");
                const int channels=mix->nChannels,rate=static_cast<int>(mix->nSamplesPerSec);
                while(!token.stop_requested()) {
                    if(WaitForSingleObject(event,500)!=WAIT_OBJECT_0)continue;
                    UINT32 padding=0;
                    if(FAILED(client->GetCurrentPadding(&padding)))break;   // unplugged
                    const UINT32 frames=buffer-padding;
                    if(!frames)continue;
                    BYTE* data=nullptr;
                    if(FAILED(render->GetBuffer(frames,&data)))break;
                    fill(reinterpret_cast<float*>(data),frames,channels,rate);
                    render->ReleaseBuffer(frames,0);
                }
                client->Stop();
                open=false;
                log("HAPTIC DualSense fine haptics closed");
            } else log("HAPTIC DualSense device could not be opened");
            if(render)render->Release();
            if(mix)CoTaskMemFree(mix);
            if(client)client->Release();
            CloseHandle(event);
            device->Release();
            announced_missing=false;
            for(int i=0;i<30&&!token.stop_requested();++i)Sleep(100);
        }
        CoUninitialize();
    }
};

DualSenseHaptics& DualSenseHaptics::instance() {static DualSenseHaptics value;return value;}
void DualSenseHaptics::start() {
    if(impl_)return;
    impl_=new Impl;
    impl_->worker=std::jthread([this](std::stop_token token){impl_->run(token);});
}
bool DualSenseHaptics::available() const {return impl_&&impl_->open.load();}
std::string DualSenseHaptics::device_name() const {return impl_?impl_->name:std::string{};}
void DualSenseHaptics::set_strength(float gain) {if(impl_)impl_->strength=std::clamp(gain,0.f,1.f);}
void DualSenseHaptics::play(const std::vector<HapticNote>& notes) {
    if(!available())return;
    std::lock_guard guard(impl_->lock);
    impl_->pending.insert(impl_->pending.end(),notes.begin(),notes.end());
}
DualSenseHaptics::~DualSenseHaptics() {
    if(impl_){impl_->worker.request_stop();if(impl_->worker.joinable())impl_->worker.join();delete impl_;}
}
}
