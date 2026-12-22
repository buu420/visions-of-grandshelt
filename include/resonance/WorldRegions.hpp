#pragma once
#include <array>
#include <cstdint>

namespace resonance {
// Match eMapIslandType on the world map. Zero also covers sea, travel modes
// and unrecognized identifiers. Never choose a region by nearest destination.
inline constexpr std::array<const char*,11> world_regions{
    "", "Grandshelt", "Lanzelt", "Kolobos", "Dirnado", "Olderion",
    "Zoldaad", "Mysidia", "Gronoa", "Pharm", "Land of the Crystals"};
constexpr unsigned destination_region(int map) {
    // Island membership of the destination map. The destination itself must
    // first pass the current, revealed world landmark and entrance checks.
    switch(map) {
    case 10001: case 10020: case 10216: case 10218: case 10236: case 10237: case 2000:
    case 2010: case 2011: case 2012: case 2013: case 2014: case 2015: case 2016:
    case 2017: case 3000: case 3001: case 3020:
        return 1; // Grandshelt
    case 10051: case 10203: case 10208: case 10223: case 10228: case 2020: case 2030:
    case 2031: case 3030: case 3031:
        return 2; // Lanzelt
    case 10201: case 10221: case 2040: case 3040:
        return 3; // Kolobos
    case 10052: case 10202: case 10206: case 10207: case 10222: case 10226: case 10227:
    case 2050: case 2060: case 2061: case 3050: case 3060: case 3061: case 3062:
    case 3070: case 3290:
        return 4; // Dirnado
    case 10053: case 10054: case 10059: case 10200: case 10205: case 10209: case 10220:
    case 10225: case 10229: case 11000: case 2070: case 2080: case 2081: case 2090:
    case 3080: case 3090: case 3091: case 3100: case 3110: case 3111:
        return 5; // Olderion
    case 10030: case 10031: case 10055: case 10056: case 10210: case 10211: case 10212:
    case 10230: case 10231: case 10232: case 2100: case 2101: case 2102: case 2110:
    case 2111: case 2112: case 2113: case 2114: case 2120: case 3120: case 3121:
    case 3130: case 3131: case 3140: case 3150: case 3160:
        return 6; // Zoldaad
    case 10057: case 10058: case 10213: case 10214: case 10215: case 10233: case 10234:
    case 10235: case 2130: case 2140: case 3170: case 3180: case 3190: case 3200:
    case 3210: case 3211: case 3212: case 3213:
        return 7; // Mysidia
    case 10060: case 10062: case 10063: case 10064: case 2150: case 2160: case 3220:
    case 3230: case 3240: case 3250:
        return 8; // Gronoa
    case 10061: case 10065: case 10066: case 2170: case 2180: case 2190: case 3010:
    case 3260: case 3270: case 3271: case 3272:
        return 9; // Pharm
    case 3280: case 3281:
        return 10; // Land of the Crystals
    default:return 0;
    }
}
struct RegionAnnouncements {
    unsigned last{},pending{};
    std::uint64_t since{};
    bool observe(unsigned island,std::uint64_t now) {
        if(!island||island>=world_regions.size()){pending=0;return false;}
        if(pending!=island){pending=island;since=now;return false;}
        if(last==island||now-since<400)return false;
        last=island;
        return true;
    }
};
}
