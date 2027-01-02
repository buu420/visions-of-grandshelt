// Selected approach lanes measured in the copied game. These turns are
// candidates only. The actor, live prompt and every link must still check out.
std::optional<NativeRoute> pickup_walk(UObject* pawn,UObject* target,Vec3 feet,WalkingAxes axes,double scale,
        bool check,std::uint64_t path_id,bool quest,bool diagnostic) {
    auto* world=actor_world(pawn);
    if(!world||actor_world(target)!=world)return {};
    const auto level=path(world);
    const auto id=read<int>(target,L"m_UniqueId").value_or(-1);
    const bool maw_monster=id<0&&dragons_maw(world)&&is(target,L"/Script/mucha.CPP_MapUnit_NPC");
    if(id<0&&!maw_monster)return {};
    const auto map=[&](int m){return travel_catalog::matches_world(m,level);};
    const auto gate=[&](int n){return n==id&&is(target,L"/Script/mucha.CPP_MapTransitionTrigger");};
    const auto npc=[&](int n){return quest&&n==id&&is(target,L"/Script/mucha.CPP_MapUnit_NPC");};
    const auto chest=[&](int n){return id==n&&is(target,L"/Script/mucha.CPP_MapGimmick_TreasureBox");};
    const auto shard=[&](int n){return id==n&&tablet_shard_actor(target);};
    const auto ladder=[&](int n){return id==n&&is(target,L"/Script/mucha.CPP_MapGimmickLadder");};
    const auto prompt=[&](int n){return id==n&&(is(target,L"/Script/mucha.CPP_MapGimmick_Object_DoorBase")||
        is(target,L"/Script/mucha.CPP_MapGimmick_CallSwitch")||is(target,L"/Script/mucha.CPP_MapGimmick_Elevator_Interact"));};
    const auto walk=[&](std::span<const Vec3> turns,int door=0,bool close_join=false)->std::optional<NativeRoute> {
        if(turns.empty())return {};
        const auto name=diagnostic?"selected approach":"";
        const auto end=turns.back();
        Vec3 lo=end,hi=end;
        for(const auto p:turns) {
            lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
            hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
        }
        const ActivationBox bounds{{(lo.x+hi.x)/2,(lo.y+hi.y)/2,(lo.z+hi.z)/2},
            {(hi.x-lo.x)/2+1000.,(hi.y-lo.y)/2+1000.,(hi.z-lo.z)/2+180.},0.};
        if(!inside_box(bounds,feet))return {};
        if(door) {
            const auto base=L"/Game/Map/Town/01Gra/01Gra_21/GD/Town_01Gra_21_01_GD.Town_01Gra_21_01_GD:"
                L"PersistentLevel.BP_MapGimmick_TriggerDoor_C_";
            auto* swing=UObjectGlobals::StaticFindObject((std::wstring(base)+std::to_wstring(door)).c_str());
            const auto trigger=capture_swing_door_trigger(pawn,swing);
            const auto sweep=trigger?capture_capsule_sweep(pawn):std::nullopt;
            if(!sweep)return {};
            const auto reach=activation_approach(*trigger,{sweep->radius,sweep->half_height},end,scale);
            if(!reach)return {};
            auto route=verified_walking_turns(*sweep,bounds,feet,turns,axes,scale,check,path_id,
                reach->arrival_metres,3100,name,!close_join,close_join?7.5:13.);
            if(route)route->door_approach=true;
            return route;
        }
        // A full traverse from the entrance of the Maw exceeds 450 m.
        // Keep that larger sweep budget limited to a selected cave route.
        const bool cave=dragons_maw(world);
        if(gate(id))return verified_trigger_turns(pawn,target,feet,bounds,turns,axes,scale,check,path_id,cave?8200:3800,name,true,12.);
        if(auto result=verified_interaction_turns(pawn,target,feet,bounds,turns,axes,scale,check,path_id,name,!close_join,close_join?7.5:12.,cave?8200:3600))
            return result;
        return verified_talk_walk(pawn,target,feet,bounds,turns,axes,scale,check,path_id,name);
    };
    // Neither end of the Colosseum aisle has usable baked walking
    // polygons. Follow the lower arcade around the outside of the stairs.
    if(map(2016)&&shard(2)) {
        // Approach the centre of the prompt's near face. The wall at
        // the far end of this lane stops the player at x = 25694.
        constexpr Vec3 turns[]{
            {25300,-3860,2},{24600,-4450,2},{24520,-4740,2},{24520,-5800,2},
            {24330,-6380,2},{24200,-6750,2},{24200,-7780,2},{24600,-8340,2},
            {24600,-9440,2},{24800,-9740,2},{24880,-10100,2},{25200,-10550,2},
            {25500,-10610,2},{25684,-10567,2}};
        if(auto route=walk(turns))return route;
    }
    if(map(3212)&&shard(4)&&feet.y<-29000.) {
        // The memory path loops around three sides of the clearing.
        constexpr Vec3 turns[]{
            {3300,-31490,2},{3300,-33600,2},{3300,-36000,2},{3050,-36400,2},
            {2660,-36490,2},{210,-36490,2},{-2400,-36490,2},{-2820,-36270,2},
            {-2820,-34500,2},{-2820,-32240,2},{-2470,-31970,2},{-700,-31970,2},
            {200,-31900,2},{540,-31813,2}};
        if(auto route=walk(turns))return route;
    }
    if(map(3080)&&gate(0)) {
        // Line up with the passage before turning. A diagonal approach
        // skims the entrance wall and leaves too little braking room.
        constexpr Vec3 turns[]{
            {230,0,2},{870,0,2},{1430,560,2},{2040,930,2},{2040,2050,2},{2650,2050,2}};
        if(auto route=walk(turns,0,true))return route;
    }
    if(map(3160)&&id==16&&is(target,L"/Script/mucha.CPP_MapGimmick_Trigger_DoorBase")) {
        constexpr Vec3 stairs[]{
            {28300,5750,402},{28300,3850,402},{28300,2200,402},{28300,650,402},
            {28630,340,402},{28740,340,402},{29455,340,809},{30115,340,1182},
            {30335,340,1182},{30390,395,1182},{30390,1715,1182},{30170,1935,1182},
            {30170,3145,1182},{30225,3200,1182}};
        const auto trigger=capture_swing_door_trigger(pawn,target);
        const auto sweep=trigger?capture_capsule_sweep(pawn):std::nullopt;
        if(sweep) {
            constexpr ActivationBox hall{{29300,3100,800},{1900,4050,650},0};
            if(const auto end=activation_approach(*trigger,{sweep->radius,sweep->half_height},stairs[std::size(stairs)-1],scale))
                if(auto route=verified_walking_turns(*sweep,hall,feet,stairs,axes,scale,check,path_id,
                        end->arrival_metres,3200,"Castle right doorway",true,12.)) {
                    route->door_approach=true;
                    return route;
                }
            if(diagnostic)log("NAV Castle right doorway center="+coordinates(trigger->center)+" half="+coordinates(trigger->half_extent));
        }
    }
    if(map(3220)&&(prompt(41)||prompt(42))) {
        const auto side=id==41?-1.:1.;
        const Vec3 hall[]{{480,0,32},{1020,540*side,5},{1500,1020*side,28},{1512,1064*side,31}};
        if(auto route=walk(hall))return route;
    }
    if(map(3070)&&prompt(68)&&feet.y>39500.&&feet.z>1800.&&feet.z<2600.) {
        // Pass the alcove on the south bend, then stay on the centre of
        // the falling ramp until the west lift is level with the player.
        constexpr Vec3 west[]{{13683,40110,2402},{13683,40580,2404},{13630,41100,2404},{12910,41800,2404},{12100,42480,2404},
            {11550,42940,2404},{10729,42940,2402},{10129,42940,2201},{9529,42940,2002},
            {8570,42940,2002},{8050,42550,2002},{8000,41980,2002},{8000,41330,2003}};
        if(auto route=walk(west))return route;
    }
    if(map(3160)&&shard(11)&&feet.x>=30360.) {
        constexpr Vec3 room[]{{30680,3200,1182},{30680,3670,1182},{30430,3790,1182}};
        if(auto route=walk(room))return route;
    }
    if(map(10030)&&id==0&&is(target,L"/Script/mucha.CPP_MapUnit_NPC")&&
       read<int>(target,L"m_MapUnitId")==10087&&path(target)==
           L"/Game/Map/Dng/06Zol/06Zol_46/EV/Dng_06Zol_46_01_EV.Dng_06Zol_46_01_EV:PersistentLevel.BP_MapUnit_NPC_C_1") {
        // Infernal Hollow has no baked route. The approach to the active
        // Ashasaur runs straight down the passage, then turns at the rock.
        constexpr Vec3 passage[]{
            {750.,-50.,2.},{1800.,-50.,2.},{2850.,-50.,2.},{3900.,-50.,2.},
            {4950.,-50.,2.},{6000.,-50.,2.},{6288.,-50.,2.},{6288.,-290.,2.}};
        if(auto route=walk(passage))return route;
    }
    if(map(2170)&&inside_box(sian_streets,feet)) {
        if(shard(4)&&feet.x>870.&&feet.x<1370.&&feet.y<-1375.&&feet.y>-1970.) {
            // The path north from the corner clips the nearby resident.
            // Step out along the wall before turning towards the bridge.
            constexpr Vec3 square[]{
                {1105.,-1764.,2.},{1055.,-1760.,2.},{990.,-1700.,2.},
                {325.,-1160.,2.},{325.,-890.,2.},{325.,320.,2.},{325.,1220.,2.},
                {835.,1700.,2.},{-255.,1625.,144.},{-735.,1625.,2.},{-890.,2065.,2.}};
            if(auto route=walk(square))return route;
        }
        if(chest(7)) {
            // The back yard is one wall away from the street. Reach it
            // through the narrow alley on the opposite side of the house.
            constexpr Vec3 alley[]{
                {2240.,2880.,2.},{1860.,2470.,2.},{1740.,1800.,2.},{1780.,1180.,2.},
                {2760.,1180.,2.},{2760.,2590.,2.},{2775.,2765.,2.}};
            if(feet.x>1100.&&feet.y>1250.)
                if(auto route=walk(alley))return route;
            constexpr Vec3 bridge[]{
                {-2100.,0.,2.},{-2040.,1050.,2.},{-1200.,1510.,2.},{-675.,1625.,2.},
                {-255.,1625.,144.},{175.,1625.,2.},{1200.,1625.,2.},
                alley[3],alley[4],alley[5],alley[6]};
            if(auto route=walk(bridge))return route;
        }
        if(prompt(11)||gate(6)) {
            Vec3 inn[]{
                {-2090.,0.,2.},{-1970.,-1020.,2.},{-1440.,-1647.,2.},{-675.,-1650.,2.},
                {-257.,-1650.,144.},{215.,-1650.,2.},{730.,-1580.,2.},{1050.,-1400.,2.},
                {1285.,-1170.,2.},{1515.,-1170.,2.},{1515.,-1870.,202.},{1520.,-1995.,202.},
                {gate(6)?1790.:1666.,-2000.,202.}};
            if(auto route=walk(inn))return route;
            // The sliding panel blocks the transfer volume until the
            // player opens the door. Stop on the street side of the panel.
            auto* door=UObjectGlobals::StaticFindObject(L"/Game/Map/Town/09Pha/09Pha_01/GD/"
                L"Town_09Pha_01_01_GD.Town_09Pha_01_01_GD:PersistentLevel.BP_MapGimmick_Object_Door_Single_Slid_006_C_2");
            if(door&&actor_world(door)==world&&read<int>(door,L"m_UniqueId")==11&&
               is(door,L"/Script/mucha.CPP_MapGimmick_Object_DoorBase")&&feet.x<1710.) {
                inn[std::size(inn)-1]={1666.,-2000.,202.};
                if(auto sweep=capture_capsule_sweep(pawn)) {
                    auto route=verified_walking_turns(*sweep,sian_streets,feet,inn,axes,scale,check,path_id,
                        .055,3600,diagnostic?"inn entrance":"",true,12.);
                    if(route)route->door_approach=true;
                    return route;
                }
            }
        }
    }
    if(map(3050)) {
        const bool save=id==12&&is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint");
        if((save||ladder(1))&&feet.z<1800.&&feet.x>6600.) {
            // The shard is on a different ledge. Come up the winding slope
            // to the main-trail save point or the bottom of the lowered rope.
            const Vec3 lane[]{
                {7330.,2585.,1202.},{7385.,1540.,1202.},{7880.,1120.,1202.},
                {8080.,-380.,1202.},{8080.,-1150.,1584.},{8260.,-1275.,1602.},
                {8750.,-1290.,1602.},{8780.,-860.,1602.},
                save?Vec3{8780.,-686.,1602.}:Vec3{9064.,-800.,1602.}};
            if(auto route=walk(lane))return route;
        }
        // Holding Up past the dismount can leave the player against the
        // chest. Back out along its side before turning across the ledge.
        if((ladder(2)||shard(21))&&feet.x>9200.&&feet.y<-560.&&feet.z>1950.&&feet.z<2100.) {
            constexpr ActivationBox landing{{9550.,-300.,2002.},{780.,1020.,95.},0.};
            const Vec3 around[]{{9520.,-910.,2002.},{9505.,-650.,2002.},{9505.,-400.,2002.},
                ladder(2)?Vec3{9855.2,-400.,2002.}:Vec3{9600.,285.,2002.}};
            const auto box=ladder(2)?capture_ladder_bottom_box(target):capture_interaction_box(target,pawn);
            const auto sweep=box?capture_capsule_sweep(pawn):std::nullopt;
            if(sweep) {
                const auto reach=activation_approach(*box,{sweep->radius,sweep->half_height},around[3],scale);
                if(reach)if(auto route=verified_walking_turns(*sweep,landing,feet,around,axes,scale,check,path_id,
                    reach->arrival_metres,1600,diagnostic?"middle ledge":"",false,1.1))return route;
            }
        }
        if(shard(21)||chest(26)) {
            const Vec3 ledge[]{
                {1050.,-995.,1202.},{3500.,-990.,1202.},{4440.,-990.,1602.},
                {5140.,-990.,1602.},{6070.,-990.,2002.},{6500.,40.,2002.},
                {8260.,40.,2002.},{9340.,40.,2002.},
                chest(26)?Vec3{9380.,-670.,2002.}:Vec3{9450.,170.,2002.},
                chest(26)?Vec3{9610.,-735.,2002.}:Vec3{9600.,285.,2002.}};
            if(auto route=walk(ledge))return route;
        }
    }
    if(map(3260)) {
        // The rock above the Reizan ladder leaves about 30 cm of lateral
        // clearance for the capsule. The baked corner cuts across that rock.
        // Reuse the same surveyed turns in reverse on the way to the exit.
        constexpr std::array trail{
            Vec3{-5,4720,2},Vec3{-5,2580,2},Vec3{-5,1020,502},Vec3{-1610,1020,502},
            Vec3{-1880,700,502},Vec3{-3160,700,1002}};
        constexpr std::array bend{
            Vec3{-3150,-426,1002},Vec3{-3550,-426,1002},Vec3{-3550,900,502}};
        constexpr std::array ledge{Vec3{-3900,900,502},Vec3{-3900,200,502}};
        constexpr std::array upper{
            Vec3{-3190,1590,1002},Vec3{-4150,1590,1002},Vec3{-4150,3440,1002},
            Vec3{-5700,3440,1002},Vec3{-7380,3440,1002}};
        std::vector<Vec3> lane;
        const auto append=[&](const auto& part){lane.insert(lane.end(),part.begin(),part.end());};
        if(ladder(2)||shard(7)) {
            append(trail);append(bend);
            if(shard(7)) {
                lane.push_back({-3650,1185,502});
                if(auto route=walk(lane))return route;
            } else if(const auto top=ladder_component_position(target,L"m_TopLandingPoint");
                     top&&std::hypot(top->x+3960.,top->y-200.,top->z-500.)<20.&&feet.z>-80.) {
                append(ledge);
                lane.push_back(*top);
                constexpr ActivationBox bounds{{-2070,2520,515},{2460,3200,650},0.};
                if(const auto sweep=capture_capsule_sweep(pawn))
                    if(auto route=verified_walking_turns(*sweep,bounds,feet,lane,axes,scale,check,path_id,
                       .18,3500,diagnostic?"Reizan ladder":"",true,12.))return route;
            }
        }
        if(chest(11)||shard(8)||chest(9)) {
            append(trail);append(upper);
            if(shard(8)) {
                lane.pop_back();
                lane.push_back({-6920,3655,1002});
            } else {
                lane.push_back({-8500,3440,1002});
                lane.push_back(chest(11)?Vec3{-8524,3260,1002}:Vec3{-8500,5660,1002});
            }
            if(auto route=walk(lane))return route;
        }
        if(gate(15)&&feet.z>-80.) {
            const auto reverse=[&](const auto& part){lane.insert(lane.end(),part.rbegin(),part.rend());};
            if(feet.x<-3300&&feet.z<650.&&feet.y<1450.)reverse(ledge);
            if(feet.y<550.||!lane.empty())reverse(bend);
            else if(feet.x<-3030.&&feet.y>900.)reverse(upper);
            reverse(trail);
            lane.push_back({35,5650,2});
            if(auto route=walk(lane))return route;
        }
    }
    if(map(2110)&&gate(1)) {
        constexpr std::array lane{
            Vec3{-350.,100.,2.},Vec3{495.,100.,2.},Vec3{1275.,100.,2.},Vec3{1860.,-485.,2.},
            Vec3{2380.,-1005.,2.},Vec3{2965.,-1005.,2.},Vec3{3550.,-1005.,2.},Vec3{3875.,-1330.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2017)&&npc(1)) {
        constexpr std::array lane{
            Vec3{775.,0.,2.},Vec3{1580.,0.,2.},Vec3{2385.,0.,2.},Vec3{2960.,575.,2.},
            Vec3{3190.,575.,2.},Vec3{3305.,690.,2.},Vec3{4110.,690.,2.},Vec3{4915.,690.,2.},
            Vec3{5030.,805.,2.},Vec3{5490.,345.,2.},Vec3{6180.,345.,2.},Vec3{6870.,345.,2.},
            Vec3{6985.,230.,2.},Vec3{7675.,230.,2.},Vec3{8365.,230.,2.},Vec3{9055.,230.,2.},
            Vec3{9745.,230.,2.},Vec3{9860.,115.,2.},Vec3{10665.,115.,282.},Vec3{10895.,-115.,282.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2017)&&gate(14)) {
        constexpr std::array lane{
            Vec3{775.,0.,2.},Vec3{1580.,0.,2.},Vec3{2385.,0.,2.},Vec3{2960.,575.,2.},
            Vec3{3190.,575.,2.},Vec3{3305.,690.,2.},Vec3{4110.,690.,2.},Vec3{4915.,690.,2.},
            Vec3{5030.,805.,2.},Vec3{5490.,345.,2.},Vec3{6180.,345.,2.},Vec3{6870.,345.,2.},
            Vec3{6985.,230.,2.},Vec3{7675.,230.,2.},Vec3{8365.,230.,2.},Vec3{9055.,230.,2.},
            Vec3{9745.,230.,2.},Vec3{9860.,115.,2.},Vec3{9975.,115.,10.},Vec3{10550.,115.,278.},
            Vec3{11240.,115.,282.},Vec3{11815.,115.,282.},Vec3{12275.,115.,450.},Vec3{12390.,0.,450.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2012)&&npc(17)) {
        constexpr std::array lane{
            Vec3{-14700.,0.,402.},Vec3{-14700.,-510.,402.},Vec3{-14530.,-680.,402.},Vec3{-14530.,-1275.,402.},
            Vec3{-14530.,-1870.,402.},Vec3{-14530.,-2975.,402.},Vec3{-14530.,-4080.,402.},Vec3{-14530.,-5185.,402.},
            Vec3{-13850.,-5865.,402.},Vec3{-13850.,-6035.,402.},Vec3{-13595.,-6290.,402.},Vec3{-13510.,-6460.,402.},
            Vec3{-13510.,-6715.,402.},Vec3{-13425.,-6800.,402.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2012)&&npc(16)&&feet.z>1050.&&feet.y<-2450.) {
        constexpr std::array lane{
            Vec3{-12478.,-3200.,1182.},Vec3{-12000.,-3200.,1182.},Vec3{-11440.,-3200.,1182.},Vec3{-11440.,-3020.,1182.}
        };
        if(auto route=walk(lane))return route;
    }
    const bool upper_clue=map(2012)&&quest&&id==6&&field_gimmick_event(target)=="ChrEv_0470_002_03";
    // A moving NPC can block either aisle. Try the far side of the tables
    // before returning to the door and keep the capsule sweeps on every turn.
    if(upper_clue&&feet.z>1050.&&feet.y>5150.) {
        constexpr std::array lane{
            Vec3{-13283.,5600.,1182.},Vec3{-12908.,5600.,1182.},Vec3{-12833.,5730.,1182.},Vec3{-12833.,6180.,1182.},
            Vec3{-12160.,6180.,1182.},Vec3{-11675.,6275.,1182.},Vec3{-11033.,6275.,1182.}
        };
        if(auto route=walk(lane))return route;
    }
    if(upper_clue&&feet.z>1050.&&feet.y>5150.) {
        constexpr std::array lane{
            Vec3{-13283.,5600.,1182.},Vec3{-12908.,5600.,1182.},Vec3{-12833.,5750.,1182.},Vec3{-12833.,6130.,1182.},
            Vec3{-12158.,6130.,1182.},Vec3{-11700.,5900.,1182.},Vec3{-10958.,5900.,1182.},Vec3{-10958.,6250.,1182.}
        };
        if(auto route=walk(lane))return route;
    }
    if(upper_clue&&feet.z>1050.&&feet.y>5150.) {
        constexpr std::array lane{
            Vec3{-13283.,5600.,1182.},Vec3{-12608.,5600.,1182.},Vec3{-12008.,5600.,1182.},Vec3{-11033.,5600.,1182.},
            Vec3{-11033.,5960.,1182.},Vec3{-11033.,6250.,1182.}
        };
        if(auto route=walk(lane))return route;
    }
    if(upper_clue&&feet.z>1050.&&feet.y>5150.) {
        constexpr std::array lane{
            Vec3{-13283.,5600.,1182.},Vec3{-12908.,5600.,1182.},Vec3{-12608.,5600.,1182.},Vec3{-12308.,5600.,1182.},
            Vec3{-12008.,5600.,1182.},Vec3{-11633.,5975.,1182.},Vec3{-11333.,6275.,1182.},Vec3{-11033.,6275.,1182.}
        };
        if(auto route=walk(lane))return route;
    }
    if(upper_clue&&feet.z>1050.&&feet.y>4600.&&feet.y<5480.) {
        constexpr std::array lane{
            Vec3{-13325.,5240.,1182.},Vec3{-13325.,5500.,1182.},Vec3{-13280.,5600.,1182.}
        };
        if(auto route=walk(lane,3))return route;
    }
    if(map(2012)&&npc(16)) {
        constexpr std::array lane{
            Vec3{-14420.,336.,402.},Vec3{-13901.,336.,433.},Vec3{-13142.,336.,792.},Vec3{-12610.,336.,792.},
            Vec3{-12610.,-484.,814.},Vec3{-12610.,-947.,1080.},Vec3{-12610.,-1276.,1182.},Vec3{-12800.,-2100.,1182.},
            Vec3{-12800.,-3200.,1182.},Vec3{-12478.,-3200.,1182.}
        };
        if(auto route=walk(lane,5))return route;
    }
    if(upper_clue) {
        constexpr std::array lane{
            Vec3{-14700.,0.,402.},Vec3{-13985.,0.,402.},Vec3{-13490.,0.,669.},Vec3{-13270.,220.,791.},
            Vec3{-13105.,385.,792.},Vec3{-13105.,1155.,1182.},Vec3{-13105.,1870.,1182.},Vec3{-13105.,2585.,1182.},
            Vec3{-12940.,2750.,1182.},Vec3{-12940.,3355.,1182.},Vec3{-12940.,3960.,1182.},Vec3{-13325.,4345.,1182.},
            Vec3{-13325.,5005.,1182.},Vec3{-13280.,5600.,1182.}
        };
        if(auto route=walk(lane,3))return route;
    }
    if(map(2012)&&(npc(16)||npc(17)||upper_clue)) {
        const auto clue=upper_clue?shield::Clue::Note:npc(16)?shield::Clue::Guard:shield::Clue::Soldier;
        const auto from=shield::wing(feet);
        const bool leaving=from!=clue&&shield::indoors(feet,from);
        for(int i=0;i<(leaving?2:1);++i) {
            // Join close to the player. Trying to skip an entire staircase
            // wastes the sweep budget on walls before the real first turn.
            if(auto route=walk(shield::castle(feet,clue,i!=0),shield::door(clue),true))return route;
        }
        if(leaving)for(bool other:{false,true}) {
            const auto lane=shield::leave_room(from,other);
            if(auto route=walk(lane,shield::door(from),true);route&&!route->activation_reached)return route;
        }
    }
    if(map(3040)&&gate(1)) {
        constexpr std::array lane{
            Vec3{0.,0.,2.},Vec3{810.,0.,2.},Vec3{1530.,0.,2.},Vec3{2340.,0.,2.},
            Vec3{3060.,0.,2.},Vec3{4050.,0.,-325.},Vec3{4320.,-270.,-398.},Vec3{4320.,-900.,-398.},
            Vec3{4320.,-1710.,-138.},Vec3{4950.,-2340.,9.},Vec3{5580.,-2340.,219.},Vec3{6120.,-2340.,399.},
            Vec3{6210.,-2250.,402.},Vec3{6210.,-1980.,402.},Vec3{5670.,-1440.,402.},Vec3{5670.,-630.,402.},
            Vec3{5670.,180.,402.},Vec3{5670.,990.,402.},Vec3{5670.,1710.,402.},Vec3{5040.,2340.,402.},
            Vec3{4140.,2340.,402.},Vec3{3510.,2340.,195.},Vec3{3240.,2610.,105.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3040)&&gate(6)) {
        constexpr std::array lane{
            Vec3{4800.,10330.,-398.},Vec3{4800.,9970.,-398.},Vec3{5070.,9700.,-398.},Vec3{5070.,8880.,-398.},
            Vec3{5250.,8700.,-398.},Vec3{5800.,8700.,-241.},Vec3{6390.,8700.,-44.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3040)&&quest&&id==16&&is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint")) {
        constexpr std::array lane{
            Vec3{4300.,2600.,402.},Vec3{4740.,2600.,402.},Vec3{5125.,2215.,402.},Vec3{5125.,1500.,402.},
            Vec3{5125.,760.,402.},Vec3{5125.,20.,402.},Vec3{5125.,-660.,402.},Vec3{5125.,-1030.,402.},
            Vec3{5675.,-1580.,402.},Vec3{6225.,-2130.,402.},Vec3{6225.,-2240.,402.},Vec3{6170.,-2295.,402.},
            Vec3{5555.,-2295.,211.},Vec3{4905.,-2295.,2.},Vec3{4850.,-2240.,2.},Vec3{4850.,-2130.,1.},
            Vec3{4850.,-1510.,-205.},Vec3{4850.,-920.,-398.},Vec3{4850.,-865.,-398.},Vec3{4300.,-315.,-398.},
            Vec3{4245.,-260.,-390.},Vec3{3640.,-260.,-194.},Vec3{3035.,-260.,2.},Vec3{2320.,-260.,2.},
            Vec3{1605.,-260.,2.},Vec3{1385.,-480.,2.}
        };
        if(auto route=walk(lane,0,true))return route;
    }
    if(map(3040)&&gate(12)) {
        constexpr std::array lane{
            Vec3{10550.,0.,-1598.},Vec3{9870.,0.,-1598.},Vec3{9190.,0.,-1598.},Vec3{8510.,0.,-1598.},
            Vec3{7760.,0.,-1598.},Vec3{7760.,305.,-1598.},Vec3{7760.,885.,-1413.},Vec3{7760.,1405.,-1240.},
            Vec3{7810.,1455.,-1223.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3040)&&npc(0)) {
        // The repaired plank is parallel to the collapsed bridge. Line up
        // before the narrow span. Approach the talk box between the knights.
        constexpr std::array plank{
            Vec3{5300.,8700.,-398.},Vec3{4920.,8940.,-398.},Vec3{4800.,9290.,-398.},Vec3{4800.,9940.,-398.},
            Vec3{4800.,10340.,-398.},Vec3{4800.,11040.,-398.},Vec3{4800.,11225.,-398.},Vec3{5210.,11490.,-398.},
            Vec3{5660.,11940.,-398.},Vec3{6110.,12390.,-398.},Vec3{6460.,12720.,-398.},
            Vec3{7150.,12720.,-398.},Vec3{7710.,12720.,-398.},Vec3{7950.,12720.,-398.},Vec3{8010.,12740.,-398.}
        };
        if(feet.x>8120.) {
            constexpr std::array far_bank{
                Vec3{11400.,12400.,-398.},Vec3{11400.,12840.,-398.},Vec3{11015.,13225.,-398.},
                Vec3{10300.,13225.,-398.},Vec3{9600.,13225.,-398.},Vec3{8900.,13225.,-398.},Vec3{8595.,13225.,-398.},
                Vec3{8100.,12730.,-398.},Vec3{8010.,12740.,-398.}
            };
            if(auto route=walk(far_bank,0,true))return route;
        }
        if(auto route=walk(plank,0,true))return route;
        constexpr std::array lane{
            Vec3{5300.,8700.,-398.},Vec3{5300.,8970.,-398.},Vec3{5210.,9060.,-398.},Vec3{5210.,9690.,-398.},
            Vec3{5210.,10320.,-398.},Vec3{5210.,10950.,-399.},Vec3{5210.,11490.,-398.},Vec3{5660.,11940.,-398.},
            Vec3{6110.,12390.,-398.},Vec3{6830.,12390.,-398.},Vec3{7460.,12390.,-398.},Vec3{7820.,12750.,-398.},
            Vec3{8000.,12660.,-398.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3031)&&npc(0)) {
        constexpr std::array lane{
            Vec3{750.,0.,2.},Vec3{1730.,0.,2.},Vec3{2710.,0.,2.},Vec3{3690.,0.,2.},
            Vec3{4530.,0.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&shard(25)) {
        constexpr std::array lane{
            Vec3{30205.,46800.,502.},Vec3{29840.,46800.,536.},Vec3{29650.,46610.,536.},Vec3{29600.,46406.,502.},
            Vec3{29602.,46050.,502.},Vec3{29602.,45954.,502.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&gate(8)) {
        // Approach the raised sill from the foyer, avoiding its high lip
        // on the shard side. Do not try to climb the drop in reverse.
        constexpr std::array lane{
            Vec3{29602,45954,502},Vec3{29602,46406,502},Vec3{29737,46406,502},
            Vec3{30205,46800,502},Vec3{30030,46800,532},Vec3{29680,46800,536}};
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&shard(25)) {
        constexpr std::array lane{
            Vec3{30205.,46800.,502.},Vec3{29737.,46406.,502.},Vec3{29602.,46406.,502.},Vec3{29602.,45954.,502.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&shard(26)) {
        constexpr std::array lane{
            Vec3{31622.,47176.,12202.},Vec3{31698.,47100.,12202.},Vec3{31698.,46492.,12202.},Vec3{31698.,45960.,12202.},
            Vec3{31242.,45504.,12202.},Vec3{30786.,45048.,12202.},Vec3{30254.,44820.,12202.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&chest(7)) {
        constexpr std::array lane{
            Vec3{31290.,46490.,5902.},Vec3{31290.,45730.,5902.},Vec3{30910.,45350.,5902.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&chest(27)) {
        constexpr std::array lane{
            Vec3{31622.,47176.,12202.},Vec3{31622.,47708.,12202.},Vec3{30938.,48392.,12202.},Vec3{30330.,48924.,12202.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&chest(28)) {
        constexpr std::array lane{
            Vec3{30682.,48124.,5902.},Vec3{30910.,48124.,5902.},Vec3{30986.,48048.,5902.},Vec3{31138.,48200.,5902.},
            Vec3{30606.,48656.,6241.},Vec3{30226.,48808.,6465.},Vec3{29998.,48808.,6585.},Vec3{29922.,48884.,6634.},
            Vec3{29314.,48884.,6967.},Vec3{28706.,48884.,7272.},Vec3{28098.,48276.,7702.},Vec3{28098.,48124.,7702.},
            Vec3{28174.,48048.,7702.},Vec3{28402.,48048.,7702.},Vec3{28858.,48352.,7702.},Vec3{29314.,48428.,7702.},
            Vec3{29390.,48504.,7702.},Vec3{30226.,48504.,7702.},Vec3{30986.,48504.,7702.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&chest(29)) {
        constexpr std::array lane{
            Vec3{30449.,48287.,2302.},Vec3{30677.,48135.,2302.},Vec3{31057.,47679.,2302.},Vec3{31513.,47223.,2302.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&chest(30)) {
        constexpr std::array lane{
            Vec3{29005.,45191.,2302.},Vec3{28625.,45191.,2302.},Vec3{28169.,45647.,2302.},Vec3{27789.,46027.,2302.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3190)&&ladder(6)) {
        constexpr std::array lane{
            Vec3{31025.,46715.,11302.},Vec3{31025.,46791.,11302.},Vec3{31405.,47171.,11302.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2170)&&shard(4)) {
        constexpr std::array lane{
            Vec3{-2300.,0.,2.},Vec3{-2110.,0.,2.},Vec3{-2015.,95.,2.},Vec3{-2015.,1140.,2.},
            Vec3{-1445.,1710.,2.},Vec3{-970.,2185.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2102)&&shard(1)) {
        constexpr std::array lane{
            Vec3{-250.,-1850.,3.},Vec3{-250.,-900.,3.},Vec3{-250.,-45.,3.},Vec3{-250.,810.,3.},
            Vec3{-250.,1665.,3.},Vec3{-155.,1760.,3.},Vec3{320.,1760.,3.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2120)&&ladder(7)) {
        constexpr std::array lane{
            Vec3{2800.,1600.,202.},Vec3{2325.,1600.,202.},Vec3{2040.,1315.,187.},Vec3{2040.,935.,2.},
            Vec3{1945.,840.,2.},Vec3{1660.,840.,2.},Vec3{1280.,460.,2.},Vec3{1280.,365.,2.},
            Vec3{1660.,-15.,202.},Vec3{2610.,-110.,202.},Vec3{2895.,-395.,202.},Vec3{2895.,-1060.,202.},
            Vec3{2895.,-1630.,202.},Vec3{2515.,-1630.,202.},Vec3{2515.,-1725.,202.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2120)&&shard(11)) {
        constexpr std::array lane{
            Vec3{2640.,-1720.,807.},Vec3{2735.,-1815.,807.},Vec3{2640.,-1910.,807.},Vec3{2355.,-1910.,807.},
            Vec3{2260.,-2005.,807.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2040)&&ladder(2)) {
        constexpr std::array lane{
            Vec3{-4800.,-600.,2.},Vec3{-4800.,-795.,2.},Vec3{-4475.,-1120.,2.},Vec3{-4475.,-1315.,2.},
            Vec3{-3955.,-1835.,2.},Vec3{-3175.,-1835.,2.},Vec3{-2395.,-1835.,5.},Vec3{-2330.,-1770.,5.},
            Vec3{-1875.,-1770.,5.},Vec3{-1615.,-2030.,2.},Vec3{-1615.,-2680.,2.},Vec3{-1615.,-3330.,2.},
            Vec3{-1680.,-3395.,2.},Vec3{-2330.,-3395.,2.},Vec3{-2915.,-3395.,2.},Vec3{-3045.,-3525.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2040)&&shard(8)) {
        constexpr std::array lane{
            Vec3{-2770.,-3500.,902.},Vec3{-2770.,-3825.,902.},Vec3{-2705.,-3890.,902.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(2040)&&(shard(9)||gate(2))) {
        constexpr std::array lane{
            Vec3{-4800.,-600.,2.},Vec3{-4345.,-600.,2.},Vec3{-3695.,50.,2.},Vec3{-2980.,50.,10.},
            Vec3{-2265.,50.,10.},Vec3{-1875.,505.,2.},Vec3{-1745.,505.,2.}
        };
        if(shard(9)) {
            if(auto route=walk(lane))return route;
        } else {
            std::vector<Vec3> back(lane.rbegin(),lane.rend());
            back.push_back({-5230,-600,2});
            if(auto route=walk(back))return route;
        }
    }
    if(map(3060)&&prompt(12)) {
        constexpr std::array lane{
            Vec3{2526,10700,1602},Vec3{3366,10700,1602},Vec3{3506,10560,1602},Vec3{3506,9580,1602},
            Vec3{3926,9160,1602},Vec3{3926,8880,1602},Vec3{2806,7760,1602},Vec3{2730,7750,1602}};
        if(auto route=walk(lane))return route;
    }
    if(map(3060)&&id==29&&is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint")) {
        constexpr std::array lane{
            Vec3{4560,13260,1602},Vec3{4560,14100,1602},Vec3{4280,14380,1602},Vec3{4280,14660,1602},
            Vec3{4000,14940,1602},Vec3{3860,14800,1602},Vec3{3860,13260,839},Vec3{3860,13120,802},
            Vec3{4420,12560,802},Vec3{5540,12560,802},Vec3{6100,12000,802},Vec3{6800,12000,802},
            Vec3{6800,11720,802},Vec3{6940,11580,802}};
        if(auto route=walk(lane))return route;
    }
    if(map(3100)&&ladder(2)&&feet.z>950.) {
        // The shard and the ladder are on opposite sides of the ravine.
        constexpr std::array lane{
            Vec3{1240,-7885,1217},Vec3{1435,-8080,1217},Vec3{1435,-6325,1217},Vec3{1240,-6130,1217},
            Vec3{1045,-6130,1217},Vec3{980,-6065,1217},Vec3{980,-5870,1217},Vec3{955,-5775,1217},
            Vec3{890,-5710,1217},Vec3{890,-5125,1217},Vec3{800,-4995,1217},Vec3{500,-4995,1217},
            Vec3{435,-5060,1217},Vec3{435,-7075,1217},Vec3{370,-7140,1217},Vec3{370,-8960,1217},
            Vec3{305,-9025,1217}};
        // The bottom box is a storey below this landing. Validate the
        // standing point the game uses for climbing down.
        const auto top=ladder_component_position(target,L"m_TopLandingPoint");
        constexpr ActivationBox ledge{{890,-7030,1217},{930,2260,110},0.};
        if(top&&std::hypot(top->x-282.,top->y+9000.,top->z-1200.)<30.)
            if(const auto sweep=capture_capsule_sweep(pawn))
                if(auto route=verified_walking_turns(*sweep,ledge,feet,lane,axes,scale,check,path_id,
                   .16,3900,diagnostic?"Waterfall Way ladder":"",true,12.))return route;
    }
    if(map(3180)&&gate(2)) {
        constexpr std::array lane{
            Vec3{2295,-26930,510},Vec3{2555,-26670,678},Vec3{3335,-25890,682},Vec3{3335,-24980,682},
            Vec3{3205,-24850,682},Vec3{3140,-24850,682},Vec3{3075,-24785,682},Vec3{2880,-24785,682},
            Vec3{2685,-24590,682},Vec3{2555,-24590,678},Vec3{2165,-24590,425},Vec3{2100,-24590,422},
            Vec3{1970,-24720,422},Vec3{1580,-25110,182},Vec3{1515,-25175,162},Vec3{1450,-25240,162},
            Vec3{1385,-25240,162},Vec3{1320,-25240,136},Vec3{995,-25240,-75},Vec3{930,-25240,-98},
            Vec3{280,-25240,-98}};
        if(auto route=walk(lane))return route;
    }
    if(map(3060)&&gate(0)) {
        constexpr std::array lane{
            Vec3{0.,0.,2.},Vec3{980.,0.,2.},Vec3{1540.,-560.,2.},Vec3{1540.,-1260.,2.},
            Vec3{1540.,-1960.,2.},Vec3{1540.,-2660.,2.},Vec3{1540.,-3220.,2.},Vec3{2240.,-3920.,2.},
            Vec3{2800.,-4480.,2.},Vec3{3640.,-4480.,2.},Vec3{3920.,-4760.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3060)&&prompt(11)) {
        constexpr std::array lane{
            Vec3{-2000.,12000.,2.},Vec3{-1440.,12000.,2.},Vec3{-880.,12000.,2.},Vec3{-320.,12000.,2.},
            Vec3{240.,12000.,2.},Vec3{660.,12420.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3070)&&prompt(55)) {
        constexpr std::array lane{
            Vec3{0.,37000.,2.},Vec3{780.,37000.,2.},Vec3{1495.,37000.,2.},Vec3{2210.,37000.,2.},
            Vec3{2925.,37000.,2.},Vec3{3575.,37000.,212.},Vec3{4160.,37000.,404.},Vec3{4810.,37000.,617.},
            Vec3{5395.,37000.,804.},Vec3{6175.,37000.,804.},Vec3{6695.,37520.,806.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&ladder(0)) {
        constexpr std::array lane{
            Vec3{-410.,0.,2.},Vec3{290.,0.,2.},Vec3{990.,0.,2.},Vec3{1550.,560.,2.},
            Vec3{2110.,560.,2.},Vec3{2250.,700.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&gate(16)) {
        constexpr std::array lane{
            Vec3{-410.,0.,2.},Vec3{290.,0.,2.},Vec3{850.,0.,2.},Vec3{1130.,-280.,2.},
            Vec3{1130.,-980.,2.},Vec3{1270.,-1120.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&gate(0)) {
        constexpr std::array lane{
            Vec3{-410.,0.,2.},Vec3{290.,0.,2.},Vec3{850.,0.,2.},Vec3{1410.,560.,2.},
            Vec3{1970.,1120.,2.},Vec3{1970.,1820.,2.},Vec3{2110.,1960.,2.},Vec3{2670.,1960.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&gate(1)) {
        constexpr std::array lane{
            Vec3{-100.,-4200.,2.},Vec3{40.,-4340.,2.},Vec3{320.,-4340.,2.},Vec3{880.,-4900.,2.},
            Vec3{1580.,-4900.,-259.},Vec3{2280.,-4900.,-536.},Vec3{2980.,-4900.,-699.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&ladder(1)) {
        constexpr std::array lane{
            Vec3{850.,-9750.,102.},Vec3{990.,-9750.,102.},Vec3{990.,-8910.,102.},Vec3{1130.,-8770.,102.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3100)&&gate(12)) {
        constexpr std::array lane{
            Vec3{15.,5480.,2.},Vec3{925.,5480.,2.},Vec3{1510.,6065.,2.},Vec3{2030.,6585.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3100)&&(shard(11)||gate(13))) {
        constexpr std::array lane{
            Vec3{-830.,11010.,2.},Vec3{-230.,11010.,182.},Vec3{-230.,12100.,502.},Vec3{-215.,12505.,502.},
            Vec3{-750.,12505.,402.},Vec3{-750.,13295.,402.},Vec3{-380.,13295.,502.},Vec3{-380.,13525.,502.},
            Vec3{-615.,13525.,502.},Vec3{-615.,13720.,502.},Vec3{-460.,13915.,502.},Vec3{-200.,13915.,502.}
        };
        if(shard(11)) {
            if(auto route=walk(lane))return route;
        } else {
            std::vector<Vec3> back(lane.rbegin(),lane.rend());
            back.push_back({-845,9860,2});
            if(auto route=walk(back))return route;
        }
    }
    if(map(3100)&&(shard(12)||gate(16))) {
        constexpr std::array lane{
            Vec3{-795.,-3425.,2.},Vec3{-795.,-4010.,2.},Vec3{-795.,-4595.,2.},Vec3{-730.,-4790.,2.},
            Vec3{-730.,-5700.,2.},Vec3{-860.,-5830.,2.},Vec3{-860.,-6285.,2.},Vec3{-730.,-6415.,2.},
            Vec3{-730.,-7065.,2.},Vec3{-1185.,-7520.,2.}
        };
        if(shard(12)) {
            if(auto route=walk(lane))return route;
        } else {
            std::vector<Vec3> back(lane.rbegin(),lane.rend());
            back.push_back({-805,-3256,2});
            if(auto route=walk(back))return route;
        }
    }
    if(map(3110)&&gate(9)) {
        constexpr std::array lane{
            Vec3{0.,22700.,2.},Vec3{700.,22700.,9.},Vec3{980.,22700.,102.},Vec3{1680.,22700.,102.},
            Vec3{2240.,22700.,102.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3140)&&prompt(18)) {
        constexpr std::array lane{
            Vec3{-10600.,14392.,-1382.},Vec3{-10600.,13547.,-1398.},Vec3{-10665.,13352.,-1398.},Vec3{-10665.,12767.,-1398.},
            Vec3{-10470.,12572.,-1398.},Vec3{-9495.,12572.,-1398.},Vec3{-8585.,12572.,-1398.},Vec3{-7675.,12572.,-1398.},
            Vec3{-6765.,12572.,-1398.},Vec3{-6440.,12897.,-1398.},Vec3{-5595.,12897.,-1398.},Vec3{-4750.,12897.,-1398.},
            Vec3{-4295.,13352.,-1398.},Vec3{-3450.,13352.,-996.},Vec3{-2670.,13352.,-998.},Vec3{-1955.,13352.,-998.},
            Vec3{-1825.,13222.,-998.},Vec3{-1825.,12377.,-998.},Vec3{-1825.,11597.,-998.},Vec3{-1825.,10752.,-998.},
            Vec3{-1825.,9972.,-998.},Vec3{-2020.,9777.,-998.},Vec3{-2150.,8867.,-968.},Vec3{-2150.,8347.,-1198.},
            Vec3{-2215.,8282.,-1198.},Vec3{-2800.,8282.,-1198.},Vec3{-3190.,7892.,-1198.},Vec3{-3905.,7892.,-1198.},
            Vec3{-3970.,7827.,-1198.},Vec3{-4425.,7827.,-1198.},Vec3{-4490.,7762.,-1198.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3140)&&shard(11)) {
        constexpr std::array lane{
            Vec3{-4695.,7745.,-1168.},Vec3{-4760.,7810.,-1172.},Vec3{-5215.,7810.,-1398.},Vec3{-5410.,7940.,-1398.},
            Vec3{-6515.,7940.,-1398.},Vec3{-6775.,8200.,-1398.},Vec3{-7100.,8200.,-1398.},Vec3{-7100.,8590.,-1398.},
            Vec3{-7165.,8655.,-1398.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3180)&&(shard(13)||gate(10))) {
        constexpr std::array lane{
            Vec3{439.,185.,102.},Vec3{439.,-790.,102.},Vec3{439.,-1700.,102.},Vec3{439.,-2610.,102.},
            Vec3{439.,-3520.,102.},Vec3{179.,-3845.,102.},Vec3{179.,-4170.,102.}
        };
        if(shard(13)) {
            if(auto route=walk(lane))return route;
        } else {
            std::vector<Vec3> back(lane.rbegin(),lane.rend());
            back.push_back({408,490,102});
            if(auto route=walk(back))return route;
        }
    }
    if(map(3180)&&gate(8)) {
        constexpr std::array lane{
            Vec3{439.,185.,102.},Vec3{1154.,-465.,102.},Vec3{1414.,-465.,237.},Vec3{1544.,-595.,314.}
        };
        if(auto route=walk(lane))return route;
    }
    // Both ends of a shrine lift aisle can be off the navigation mesh.
    // Cross the opening in the railing, then give one checked straight
    // leg to the pickup instead of a string of one-metre instructions.
    if(map(3250)&&(shard(84)||chest(86))) {
        const bool medal=shard(84);
        const double z=medal?1652.15:2152.15;
        const double far_y=medal?102590.:103650.;
        const double near_y=medal?101350.:101850.;
        const double end_y=medal?100746.:100184.;
        const ActivationBox landing{{-175.,(far_y+end_y)*.5,z},{520.,(far_y-end_y)*.5+275.,95.},0.};
        const auto opening=std::abs(feet.y-near_y)<std::abs(feet.y-far_y)?near_y:far_y;
        const std::array aisle{Vec3{45.,opening,z},Vec3{45.,end_y,z}};
        const auto turns=std::span<const Vec3>(aisle).subspan(feet.x<-120.?0:1);
        if(auto route=verified_interaction_turns(pawn,target,feet,landing,turns,axes,scale,check,path_id,
                diagnostic?"Sanctissimus pickup aisle":""))return route;
    }
    if(map(3250)&&prompt(87)) {
        constexpr std::array lane{
            Vec3{-360.,16060.,2.},Vec3{355.,16060.,2.},Vec3{1070.,16060.,2.},Vec3{1460.,16450.,2.},
            Vec3{1460.,16645.,2.},Vec3{1785.,16970.,2.},Vec3{2695.,16970.,402.},Vec3{2760.,16905.,402.},
            Vec3{2760.,16710.,492.},Vec3{3020.,16450.,602.},Vec3{3150.,16320.,602.},Vec3{3280.,16320.,602.},
            Vec3{3540.,16060.,602.}
        };
        if(auto route=walk(lane))return route;
    }
    if(dragons_maw(world)) {
        using enum maw_trail::Stop;
        if(maw_monster) {
            const auto unit=read<int>(target,L"m_MapUnitId");
            if(unit!=10085&&unit!=10086)return {};
            const bool upper=unit==10086;
            const auto barrier=maw_gate(world,upper);
            const auto sweep=barrier?capture_capsule_sweep(pawn):std::nullopt;
            if(!sweep)return {};
            auto lane=maw_trail::turns(feet,upper?UpperMonster:LowerMonster);
            if(lane.empty())return {};
            lane.back().y=barrier->center.y-barrier->half_extent.y-sweep->radius-1.;
            constexpr ActivationBox cave{{0,-6000,0},{6500,13000,1800},0};
            return verified_walking_turns(*sweep,cave,feet,lane,axes,scale,check,path_id,.025,5200,
                diagnostic?"monster approach":"",true,12.);
        }
        const bool save=is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint");
        const auto stop=[&]()->std::optional<maw_trail::Stop> {
            if(chest(6))return Chest6;
            if(chest(2))return Chest2;
            if(chest(1))return Chest1;
            if(chest(5))return Chest5;
            if(chest(12))return Chest12;
            if(chest(10))return Chest10;
            if(chest(0))return Chest0;
            if(save&&id==3)return LowerSave;
            if(save&&id==13)return UpperSave;
            if(shard(4))return Shard;
            if(gate(0))return Entrance;
            if(gate(1))return Island;
            return {};
        }();
        if(stop)if(auto route=walk(maw_trail::turns(feet,*stop)))return route;
    }
    if(map(3271)) {
        using enum forest_path::Stop;
        const bool save=is(target,L"/Script/mucha.CPP_MapGimmick_SavePoint");
        const auto stop=[&]()->std::optional<forest_path::Stop> {
            if(chest(3))return SouthChest;
            if(chest(4))return NorthChest;
            if(save&&id==0)return SouthSave;
            if(save&&id==5)return NorthSave;
            if(shard(1))return NorthShard;
            if(shard(2))return SouthShard;
            if(gate(0))return ToNorth;
            if(gate(1))return Entrance;
            if(gate(2))return NorthExit;
            if(gate(3))return ToSouth;
            return {};
        }();
        if(stop)if(auto route=walk(forest_path::turns(feet,*stop)))return route;
    }
    if(map(3280)&&gate(5)) {
        constexpr std::array lane{
            Vec3{-3199.,-171172.,2902.},Vec3{-2549.,-171172.,2902.},Vec3{-1899.,-171172.,2902.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3060)&&(shard(79)||prompt(73)||prompt(14))) {
        constexpr std::array lane{
            Vec3{1200.,12000.,1603.},Vec3{1060.,12140.,1603.},Vec3{780.,12140.,1611.},Vec3{500.,12420.,1602.},
            Vec3{500.,13260.,1602.},Vec3{640.,13400.,1602.},Vec3{640.,13680.,1602.},Vec3{1060.,14100.,1602.},
            Vec3{1060.,14520.,1602.},Vec3{1480.,14940.,1602.},Vec3{1480.,15640.,1602.},Vec3{1620.,15780.,1602.},
            Vec3{2460.,15780.,1602.},Vec3{3160.,15780.,1602.},Vec3{3860.,15080.,1602.},Vec3{3860.,14800.,1602.},
            Vec3{4000.,14940.,1602.},Vec3{4280.,14660.,1602.},Vec3{4280.,14380.,1602.},Vec3{4560.,14100.,1602.},
            Vec3{4560.,13260.,1602.}
        };
        if(shard(79)) {
            if(auto route=walk(lane))return route;
        } else {
            std::vector<Vec3> back(lane.rbegin(),lane.rend());
            if(prompt(14)) {
                back.pop_back();
                back.pop_back();
                back.push_back({757,12383,1602});
            }
            if(auto route=walk(back))return route;
        }
    }
    if(map(3060)&&(shard(78)||ladder(59))) {
        constexpr std::array lane{
            Vec3{2326.,10700.,802.},Vec3{2326.,10000.,802.},Vec3{2326.,9440.,802.},Vec3{2186.,9300.,802.}
        };
        if(shard(78)) {
            if(auto route=walk(lane))return route;
        } else {
            std::vector<Vec3> back(lane.rbegin(),lane.rend());
            if(auto route=walk(back))return route;
        }
    }
    if(map(3060)&&gate(4)) {
        constexpr std::array lane{
            Vec3{-2000.,12000.,2.},Vec3{-2700.,12000.,2.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&shard(39)) {
        constexpr std::array lane{
            Vec3{2550.,1480.,802.},Vec3{2550.,1340.,802.},Vec3{2690.,1200.,802.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3080)&&shard(40)) {
        constexpr std::array lane{
            Vec3{1685.,-8800.,1107.},Vec3{1685.,-9360.,1107.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3100)&&shard(13)) {
        constexpr std::array lane{
            Vec3{1695.,-8405.,1217.},Vec3{1565.,-8405.,1217.},Vec3{1435.,-8275.,1217.},Vec3{1435.,-8080.,1217.},
            Vec3{1240.,-7885.,1217.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3180)&&shard(14)) {
        constexpr std::array lane{
            Vec3{3335.,-25500.,682.},Vec3{3335.,-25890.,682.},Vec3{2555.,-26670.,678.},Vec3{2295.,-26930.,510.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3240)&&shard(10)) {
        constexpr std::array lane{
            Vec3{-1610.,-1900.,-1538.},Vec3{-1480.,-1835.,-1545.},Vec3{-1480.,-1575.,-1529.},Vec3{-1610.,-1445.,-1538.},
            Vec3{-2260.,-1445.,-1548.},Vec3{-2910.,-1445.,-1534.}
        };
        if(auto route=walk(lane))return route;
    }
    if(map(3280)&&shard(126)) {
        constexpr std::array lane{
            Vec3{15651.,-55310.,2482.},Vec3{14741.,-55310.,2482.},Vec3{13896.,-55310.,2482.},Vec3{13311.,-55310.,2104.},
            Vec3{12726.,-55310.,1717.},Vec3{11881.,-55310.,1689.},Vec3{11296.,-55310.,1299.},Vec3{10776.,-55310.,951.},
            Vec3{10646.,-55440.,903.},Vec3{10646.,-56155.,902.},Vec3{10646.,-56805.,932.},Vec3{10646.,-57455.,922.},
            Vec3{10646.,-58105.,932.},Vec3{10126.,-58625.,922.},Vec3{9606.,-59145.,902.},Vec3{9086.,-59665.,902.},
            Vec3{8631.,-60120.,902.},Vec3{8306.,-60315.,904.},Vec3{7266.,-60315.,904.},Vec3{7006.,-60575.,904.},
            Vec3{7006.,-61225.,904.},Vec3{7006.,-61875.,904.},Vec3{7006.,-62525.,904.},Vec3{7006.,-63110.,904.},
            Vec3{7006.,-63760.,904.},Vec3{7006.,-64410.,904.},Vec3{7006.,-65060.,904.},Vec3{7006.,-65645.,904.},
            Vec3{6746.,-65905.,904.},Vec3{6096.,-65905.,904.},Vec3{5511.,-65905.,904.},Vec3{5381.,-65775.,904.},
            Vec3{5381.,-64995.,904.},Vec3{5381.,-64215.,904.},Vec3{5381.,-63435.,904.},Vec3{5381.,-62655.,904.},
            Vec3{5381.,-61875.,904.},Vec3{5381.,-61095.,904.},Vec3{5381.,-60315.,904.},Vec3{5381.,-59600.,904.},
            Vec3{5121.,-59340.,904.},Vec3{4081.,-59340.,904.},Vec3{3041.,-59340.,904.},Vec3{3041.,-60120.,904.},
            Vec3{3041.,-60835.,904.},Vec3{3041.,-61550.,904.},Vec3{3041.,-62265.,904.},Vec3{3106.,-62330.,904.},
            Vec3{3756.,-62330.,904.},Vec3{4341.,-62330.,904.},Vec3{4471.,-62460.,904.}
        };
        if(auto route=walk(lane))return route;
    }
    return {};
}
