// Exercise the real speech worker with Wine detection forced only in this test binary.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "resonance/Speech.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
using namespace resonance;
using namespace std::chrono_literals;

namespace {
void require(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
template<class F> void wait_for(F condition) {
    const auto end=std::chrono::steady_clock::now()+3s;
    while(!condition()) {
        require(std::chrono::steady_clock::now()<end,"timed out waiting for bridge selection");
        std::this_thread::sleep_for(10ms);
    }
}
}

int main(int argc,char** argv) {
    try {
        require(argc==2,"test backend directory missing");
        const std::filesystem::path folder=argv[1];
        auto dll=LoadLibraryW((folder/L"prism.dll").c_str());
        require(dll!=nullptr,"test backend must load");
        auto setup=reinterpret_cast<void(*)(unsigned,unsigned)>(GetProcAddress(dll,"test_bridges"));
        auto read=reinterpret_cast<void(*)(char*,size_t)>(GetProcAddress(dll,"test_attempts"));
        auto best=reinterpret_cast<unsigned(*)()>(GetProcAddress(dll,"test_best_calls"));
        auto live=reinterpret_cast<unsigned(*)()>(GetProcAddress(dll,"test_live_bridges"));
        auto fail=reinterpret_cast<void(*)()>(GetProcAddress(dll,"test_fail_next"));
        require(setup&&read&&best&&live&&fail,"test backend control exports missing");
        auto attempts=[&]{char text[128]{};read(text,sizeof text);return std::string(text);};
        // Bits 1, 2 and 4 represent Orca, Speech Dispatcher and Spiel.
        setup(0,7);
        {
            Speech speech(folder);
            wait_for([&]{return attempts()=="ODS"&&live()==0;});
            require(!speech.ready()&&best()==0,"no usable bridges must leave speech waiting");
            setup(7,7);
            wait_for([&]{return speech.ready();});
            require(attempts()=="O"&&live()==1,"Orca must be preferred");
            const auto epoch=speech.epoch();
            fail();speech.say("simulate a disconnected screen reader");
            wait_for([&]{return !speech.ready()&&live()==0;});
            setup(6,7);
            wait_for([&]{return speech.ready()&&speech.epoch()>epoch;});
            require(attempts()=="OD"&&live()==1,"skip unsupported Orca and recover with Speech Dispatcher");
        }
        setup(7,4);
        {
            Speech speech(folder);
            wait_for([&]{return speech.ready();});
            require(attempts()=="ODS"&&live()==1,"free failed initializations before using Spiel");
        }
        require(best()==0&&live()==0,"Wine must never use the Windows fallback or leak a bridge");
        FreeLibrary(dll);
        std::cout<<"Proton bridge selection, retry, recovery and release passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
