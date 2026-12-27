// Adapted from TheBlindOni's walk map in PR #10. Only explore when a
// selected route actually failed. Keep a small in-memory graph for that
// selection and recheck the whole proposed walk against the current capsule.
namespace walkmap {
constexpr double cell=75.,max_rise=60.,same_floor=45.;
constexpr std::size_t max_nodes=4096;
constexpr ActivationBox everywhere{{0.,0.,0.},{90000.,90000.,20000.},0.};
struct Node { Vec3 p; std::vector<int> links; int next_dir{}; };
struct Map {

    std::vector<Node> nodes;
    std::map<std::pair<int,int>,std::vector<int>> grid;
    std::deque<int> open;
    UObject *world{}, *pawn{}, *target{};
    ULONGLONG touched{},started{};
};
Map& state() {static Map value;return value;}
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

    return i;
}
void link(Map& m,int a,int b) {
    if(a==b)return;
    auto& la=m.nodes[a].links;
    if(std::find(la.begin(),la.end(),b)!=la.end())return;
    la.push_back(b);m.nodes[b].links.push_back(a);
}
void grow(UObject* pawn,UObject* target) {
    auto& m=state();
    auto* world=actor_world(pawn);
    const auto now=GetTickCount64();
    if(world!=m.world||m.pawn!=pawn||m.target!=target||now-m.touched>2000) {
        m=Map{};
        m.world=world;m.pawn=pawn;m.target=target;m.started=now;
    }
    m.touched=now;
    const auto feet=controlled_agent_position(pawn);
    if(!feet||!finite(*feet))return;
    // Seed wherever you stand that isn't mapped yet (a new area, or past a passage).
    if(find(m,*feet,same_floor)<0&&m.nodes.size()<max_nodes) {
        bool mapped=false;
        for(int dx=-1;dx<=1&&!mapped;++dx)for(int dy=-1;dy<=1&&!mapped;++dy)
            mapped=find(m,{feet->x+dx*cell,feet->y+dy*cell,feet->z},same_floor)>=0;
        if(!mapped){add(m,*feet);log("WALKMAP seed "+coordinates(*feet));}
    }
    if(m.open.empty())return;
    const auto sweep=capture_capsule_sweep(pawn);
    if(!sweep)return;
    const auto spatial=story_spatial_context(pawn);
    const double scale=spatial&&spatial->world_to_metres>0?spatial->world_to_metres:100.;
    constexpr std::array<std::pair<int,int>,8> dirs{{{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}}};
    const auto started=std::chrono::steady_clock::now();
    while(!m.open.empty()&&std::chrono::steady_clock::now()-started<std::chrono::microseconds(1000)) {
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
}
// Allow a short, bounded search while the player can still cancel. Never
// leave auto-walk armed indefinitely in front of an inaccessible object.
bool pending(UObject* pawn,UObject* target) {
    const auto& m=state();
    return m.pawn==pawn&&m.target==target&&m.world==actor_world(pawn)&&!m.open.empty()&&
           GetTickCount64()-m.started<3000;
}
// A route across the walking map to the target, proven with the live capsule.
std::optional<NativeRoute> route(UObject* pawn,UObject* target,Vec3 destination,bool ground_check,std::uint64_t path_id,
        std::string* reason) {
    auto& m=state();
    if(m.nodes.empty()||m.pawn!=pawn||m.world!=actor_world(pawn)||m.target!=target)return {};
    const auto start=controlled_agent_position(pawn);
    const auto axes=walking_input_axes(pawn);
    const auto sweep=capture_capsule_sweep(pawn);
    if(!start||!finite(*start)||!axes||!sweep)return {};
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
    const bool interaction=box&&(exit||tablet_shard_actor(target)||requires_checked_interaction_box(target));
    const WalkingCapsule body{sweep->radius,sweep->half_height};
    const auto is_goal=[&](const Vec3& p) {
        // The nearest point within a few metres may be behind the chest
        // or under the ledge. Keep searching up to an actual usable face.
        if(interaction)return activation_approach(*box,body,p,scale).has_value();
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

        return {};
    }
    std::vector<Vec3> lane;
    for(int n=reached;n>=0;n=from[n])lane.push_back(m.nodes[n].p);
    if(lane.size()>128)return {};
    std::reverse(lane.begin(),lane.end());
    // Straighten: from each point, the farthest point up to 12 steps on that can be walked to directly.
    std::vector<Vec3> turns;
    std::size_t i=0,checks=20;
    while(i+1<lane.size()) {
        std::size_t j=std::min(lane.size()-1,i+12);
        while(j>i+1&&checks) {
            --checks;
            std::size_t probes=90;
            const auto floor=room_lane(*sweep,everywhere,lane[i],lane[j],scale,&probes);
            if(floor&&std::abs(floor->z-lane[j].z)<scale*.3)break;
            --j;
        }
        turns.push_back(lane[j]);
        i=j;
    }
    if(turns.empty())turns.push_back(lane.back());
    std::optional<NativeRoute> route;
    if(exit)route=verified_trigger_turns(pawn,target,*start,everywhere,turns,*axes,scale,ground_check,path_id,1600,"walk map",true,12.);
    else if(interaction)route=verified_interaction_turns(pawn,target,*start,everywhere,turns,*axes,scale,ground_check,
        path_id,"walk map",true,12.,3200);
    else route=verified_talk_walk(pawn,target,*start,everywhere,turns,*axes,scale,ground_check,path_id,"walk map");
    log("WALKMAP route to "+utf8(path(target))+" lane="+std::to_string(lane.size())+" turns="+std::to_string(turns.size())+
        " verified="+std::to_string(route.has_value()));
    if(route&&reason)reason->clear();
    return route;
}
}
