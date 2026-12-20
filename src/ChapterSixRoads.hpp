#pragma once
#include "resonance/Core.hpp"
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace resonance::chapter_six_roads {
// Feet measured with the walking capsule on the Gronoa world map, Steam
// 27109489. These are bends to try. The reader checks every leg against
// the current floor, obstacles and the destination's active entrance.
inline constexpr std::array mountain{
    Vec3{18890,-14815,582.95},Vec3{18800,-16615,776.36},Vec3{18665,-16885,766.67},
    Vec3{18530,-17020,766.33},Vec3{18395,-17290,786.49},Vec3{18306,-17669,789.03}};
inline constexpr std::array lab{
    Vec3{19615,-13435,592.36},Vec3{19755,-13295,572.86},Vec3{19965,-12420,617.13},
    Vec3{19755,-11755,755.25},Vec3{19755,-11685,784.28},Vec3{20245,-11265,934.31},
    Vec3{20665,-11195,1064.66},Vec3{20735,-11090,1065.49},Vec3{20770,-10810,1067.54},
    Vec3{20700,-10565,1067.31},Vec3{20490,-10390,1063.56},Vec3{20105,-10495,1059.99},
    Vec3{19895,-10635,1072.28},Vec3{19821,-10787,1071.78}};
inline constexpr std::array lab_hillside{
    Vec3{19425.24,-13024.92,685.99},Vec3{19915.24,-12499.92,580.49},Vec3{19950.24,-12499.92,594.24}};

inline constexpr std::array duggle{
    Vec3{15540,-19137,1366.06},Vec3{15876,-19281,1490.76},Vec3{15972,-19185,1513.51},
    Vec3{15732,-18609,1530.78},Vec3{15588,-18465,1545.19}};
inline constexpr std::array pass{
    Vec3{16076,-18613,1525.74}};
inline constexpr std::array fork{
    Vec3{15012,-18177,1505.94},Vec3{14868,-18273,1434.63},Vec3{14532,-18609,1384.17},
    Vec3{14532,-18753,1384.17}};
inline constexpr std::array gronoa{
    Vec3{14244,-18993,1384.19},Vec3{13668,-19089,1384.19},Vec3{12372,-19905,1617.21},
    Vec3{12094.47,-20216.27,1621.14}};
inline constexpr std::array east_ramp{
    Vec3{14322,-18921,1384.19},Vec3{14070,-18963,1384.19},Vec3{13944,-18921,1384.19},
    Vec3{13860,-18753,1384.38}};
inline constexpr std::array underpass{
    Vec3{12218.14,-19093.08,1266.69},Vec3{12308.14,-19138.08,1289.37},Vec3{12713.14,-19003.08,1389.39},
    Vec3{13658.14,-18778.08,1384.84}};
// The shrine entrance is recessed. When the wall blocks a diagonal
// departure, clear the threshold before turning toward the crossing.
inline constexpr std::array shrine{
    Vec3{12155,-20170,1623.68},Vec3{12560,-19700,1605.49}};
inline constexpr std::array west{
    Vec3{11900.15,-19592.84,1607.72},Vec3{12340.15,-19592.84,1608.11}};
inline constexpr std::array west_slope{
    Vec3{12012.84,-19492.98,1597.3},Vec3{12362.84,-19592.98,1606.5}};
inline constexpr std::array south_slope{
    Vec3{12953.27,-19178.8,1525.39},Vec3{13833.27,-18658.8,1401.53}};
inline constexpr std::array south{
    Vec3{13220.32,-19672.41,1532.12},Vec3{13364.32,-19168.41,1421.06}};
inline constexpr std::array steps{
    Vec3{12226,-20094,1620.76},Vec3{12991,-19284,1524.82}};
inline constexpr std::array crossing{
    Vec3{13910,-18600,1438.67},Vec3{13960,-18450,1502.33},Vec3{13910,-18400,1524.72},
    Vec3{13510,-18400,1543.47},Vec3{13110,-18450,1543.07},Vec3{12610,-18200,1538.89},
    Vec3{12110,-17750,1539.57},Vec3{11560,-17750,1539.56},Vec3{11460,-17650,1539.24},
    Vec3{11310,-17100,1409.08},Vec3{11574.47,-16899.63,1352.28}};

// On the floor below the bridge the only usable approach is back up
// the eastern ramp. On the deck, try joining the crossing directly.
inline std::vector<Vec3> shrine_road(Vec3 start,bool sanctissimus) {
    std::vector<Vec3> road;
    const auto append=[&](std::span<const Vec3> section) {
        road.insert(road.end(),section.begin(),section.end());
    };
    if(!sanctissimus||start.x>=14200.) {
        if(start.x>16000.&&start.y>-18900.)append(pass);
        else append(duggle);
        append(fork);
        if(!sanctissimus) {
            append(gronoa);
            return road;
        }
        append(east_ramp);
    } else if(start.x<13100.&&start.z<1360.)append(underpass);
    else if(start.y<-19000.) {
        if(start.x<11700.)append(west);
        else if(start.x<12300.&&start.y>-19600.)append(west_slope);
        else if(start.x>=13000.)append(south);
        else if(start.y>-19600.)append(south_slope);
        else if(start.x>12170.)append(steps);
        else append(shrine);
    }
    append(crossing);
    return road;
}

// The broken sword is below the ridge. A direct heading from the
// pass cuts across a cliff. Descend to the underpass, then follow the
// lower path back east to the near face of the check prompt.
inline std::vector<Vec3> sword_road(Vec3 start) {
    constexpr std::array from_pass{
        Vec3{16146.6,-18596.74,1526.76},Vec3{14946.6,-18164.74,1483.83},Vec3{14562.6,-18644.74,1384.69},
        Vec3{14466.6,-18836.74,1384.17},Vec3{14178.6,-18980.74,1384.19},Vec3{13314.6,-19028.74,1399.15},
        Vec3{13218.6,-18932.74,1389.68},Vec3{12450.6,-18980.74,1368.34},Vec3{12306.6,-19124.74,1291.33},
        Vec3{12258.6,-19124.74,1277.83},Vec3{12210.6,-19076.74,1264.42}};
    constexpr std::array from_ridge{
        Vec3{14815.76,-18281.27,1416.2},Vec3{14479.76,-18809.27,1384.17},Vec3{14287.76,-18953.27,1384.19},
        Vec3{13711.76,-18953.27,1385.09},Vec3{13615.76,-18905.27,1384.84},Vec3{12463.76,-18953.27,1378.57},
        Vec3{12271.76,-19145.27,1277.95},Vec3{12223.76,-19097.27,1269.37}};
    constexpr std::array from_town{
        Vec3{15539,-19129,1364.98},Vec3{15821,-19270,1472.57},Vec3{15915,-19270,1502.64},
        Vec3{15962,-18894,1520.85},Vec3{15445,-18283,1540.78},Vec3{14975,-18189,1490.5},
        Vec3{14787,-18330,1396.36},Vec3{14458,-18847,1384.17},Vec3{14129,-18988,1384.19},
        Vec3{13471,-18894,1388.79},Vec3{12390,-19035,1336.96},Vec3{12296,-19129,1287.35},
        Vec3{12249,-19129,1274.9}};
    constexpr std::array from_shrine{
        Vec3{13246.47,-18968.27,1400.53},Vec3{13150.47,-18920.27,1389.66},Vec3{12382.47,-19064.27,1328.01},
        Vec3{12286.47,-19160.27,1279.31},Vec3{12238.47,-19112.27,1274.27}};
    constexpr std::array from_crossing{
        Vec3{11334.47,-17091.63,1407.13},Vec3{11334.47,-17331.63,1471.24},Vec3{11478.47,-17667.63,1539.52},
        Vec3{11718.47,-17811.63,1539.56},Vec3{11958.47,-17811.63,1539.57},Vec3{12246.47,-17859.63,1543.47},
        Vec3{12870.47,-18435.63,1539.05},Vec3{13878.47,-18387.63,1534.34},Vec3{13926.47,-18435.63,1501.78},
        Vec3{13926.47,-18531.63,1466.26},Vec3{13830.47,-18675.63,1394.98},Vec3{13638.47,-18771.63,1384.19},
        Vec3{12342.47,-19107.63,1305.97},Vec3{12294.47,-19155.63,1282.21},Vec3{12198.47,-19059.63,1264.12}};
    constexpr std::array lower{
        Vec3{12202,-19035,1264.12},Vec3{12422,-18155,1263.84},Vec3{12554,-18023,1263.72},
        Vec3{12774,-17979,1263.84},Vec3{12862,-18023,1263.84},Vec3{13522,-18023,1263.02},
        Vec3{13830,-17759,1262.93},Vec3{15502,-17671,1259.38},Vec3{16030,-17363,1261.11},
        Vec3{16685,-17116,1289.5}};
    std::span<const Vec3> approach;
    // The town trail rises above the ridge threshold before it bends
    // back west. Keep the climb through its bend, and the last hairpin
    // until the pawn has actually descended to the underpass.
    if(start.x>=14900.&&start.x<=16050.&&start.y<-18200.)approach=from_town;
    else if(start.x>=12230.&&start.x<=13250.&&start.y<-18750.&&start.z>1270.)approach=from_shrine;
    else if(start.z>1310.||start.x<12000.) {
        if(start.x>16000.)approach=from_pass;
        else if(start.x>=14200.)approach=from_ridge;
        else if(start.y<-19100.)approach=from_shrine;
        else approach=from_crossing;
    }
    std::vector<Vec3> road;
    if(start.z>1500.&&start.x>15930.&&start.y>-18050.&&start.y<-17450.) {
        // The short spur above the blade opens to the west. The passage
        // underneath it uses the same map coordinates on a different floor.
        road={{16017,-17665,1541.39},{15950,-17750,1538.37}};
        approach=from_ridge;
    }
    road.insert(road.end(),approach.begin(),approach.end());
    road.insert(road.end(),lower.begin(),lower.end());
    if(start.z<1300.&&std::hypot(start.x-15934.,start.y+17436.)<120.)
        road.insert(road.end()-2,Vec3{15900,-17400,1261.11});
    return road;
}
} // namespace resonance::chapter_six_roads
