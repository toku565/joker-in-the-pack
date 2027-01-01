#include "JIPRules.h"
#include "JIPSkills.h"
#include "JIPMachines.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <random>
#include <map>
#include <tuple>
#include <numeric>
#include <cstdlib>
#include <climits>
#include <source_location>

using namespace jip;
using S = ESkill;
using M = EMachine;
using Money = int64_t;
using namespace std;

// Source/JokerInThePack 以下。ゲーム固有の定数を集約。
namespace game {
constexpr Money start = 0; // Game/JIPGameMode.h:128
constexpr int capacity = 100; // Game/JIPGameMode.cpp:711, Game/JIPGameMode.h:123
constexpr double walk = 380, suction = 180; // Game/JIPCharacter.h:106,137
constexpr double dig = 200; // Cards/JIPCardField.h:325, JIPCardField.cpp:1314
constexpr double flush = .6; // Game/JIPGameModeMachines.cpp:716-734
constexpr double droneFloor=.35; // Game/JIPMachine.cpp:1434,1506
constexpr int runner = 1; // Game/JIPGameMode.cpp:1110-1130
constexpr int pickGoal = 10, suckGoal = 100; // Game/JIPGameMode.cpp:2474-2522
constexpr Money rewards[] = {1000,1000,4000,8000,5000,5000,6000,10000,5000,10000,6000,25000,20000};
constexpr Money sizes[] = {2000000,20000000,200000000}; // Core/JIPRules.h IsRankedCardCount
}

void check(bool ok,source_location loc=source_location::current()) {
    if (!ok) { cerr<<"invariant failed at "<<loc.line()<<endl; exit(1); }
}

Card product(bool box) {
    ProcessorModel p(EProcessor::SortBander);
    p.SetBoxing(box);
    for (int i=0;i<SetCards;++i) {
        Card loose;
        loose.Back=static_cast<uint8_t>(i%4);
        check(p.Accept(loose));
    }
    p.Step(1.f,SetCards-1.f);
    check(p.OutputCount()==0 && p.StackTotal()==SetCards-1);
    p.Step(1.f,1.f);
    Card item;
    Pack contents;
    check(p.TakeOutput(item,&contents) && contents.size()==SetCards && !p.OutputCount() && !p.StackTotal());
    return item;
}

// 満杯の回収機から直結。各区間を進めてから受け渡し、最後に先頭へ積む。
struct Flow { double rate,first; };
Flow belt(int lv,float boost,int fps,int cm) {
    static map<tuple<int,float,int,int>,Flow> cache;
    auto key=make_tuple(lv,boost,fps,cm);
    if (auto it=cache.find(key);it!=cache.end()) return it->second;
    int parts=static_cast<int>(ceil(cm/ConveyorLengthCm));
    float travel=ConveyorTravelCm(static_cast<float>(cm)/parts);
    float speed=ConveyorSpeedCm(lv)*boost;
    vector<vector<BeltItem>> belts(parts);
    MachineClock timer;
    BeltFeed feed;
    int steps=0,delivered=0,first=0;
    constexpr int warm=10,measure=120;
    for (int frame=0;frame<fps*(warm+measure);++frame) {
        int ticks=timer.Advance(1.f/fps);
        while (ticks-->0) {
            ++steps;
            for (auto& lane:belts) AdvanceBelt(lane,travel,speed);
            for (int i=0;i<parts;++i) {
                auto& lane=belts[i];
                if (lane.empty() || !AtBeltEnd(lane.front(),travel)) continue;
                if (i+1<parts) {
                    if (!CanEnterBelt(belts[i+1],travel,lane.front().Card)) continue;
                    belts[i+1].push_back({lane.front().Card,0.f});
                } else {
                    if (!first) first=steps;
                    if (steps>warm*MachineStepsPerSecond) ++delivered;
                }
                lane.erase(lane.begin());
            }
            if (feed.Step() && CanEnterBelt(belts.front(),travel,Card{})) {
                belts.front().push_back({});
                feed.Loaded(speed,lv);
            }
        }
    }
    check(first && steps==(warm+measure)*MachineStepsPerSecond);
    return cache[key]={double(delivered)/measure,double(first)/MachineStepsPerSecond};
}

Money automatic(int count,int backs) {
    static array<vector<Money>,MaxBacks+1> cache;
    check(backs>0 && backs<=MaxBacks && count>=0);
    auto& row=cache[backs];
    if (row.size()<=static_cast<size_t>(count)) row.resize(count+1);
    auto& value=row[count];
    if (!value && count) {
        SaleModifiers mods;
        mods.bAutomatic=true;
        value=SellCards(vector<Card>(count),backs,mods).TotalCents;
    }
    return value;
}

struct World {
    RunSetup setup;
    PileConfig cfg;
    PileModel pile;
    vector<Card> sample;
    map<int,vector<Money>> lots;
    World(Money size,EDifficulty diff,uint64_t seed=0) {
        setup.Seed=seed;
        setup.TotalCards=size;
        setup.Difficulty=diff;
        cfg=MakePileConfig(setup);
        pile.Build(cfg);
        // 共通山から通常の手売り用に層を抽出。ジョーカー探索は別計算。
        for (int i=0;i<pile.NumCells();++i)
            for (int j=0;j<min<Money>(128,pile.CellCount(i));++j) {
                Card c=pile.GenerateCard(i,j);
                if (!c.IsJoker()) sample.push_back(c);
            }
        check(!sample.empty() && pile.Jokers().size()==NumJokerTypes);
    }
    Money lot(int n,unsigned draw) {
        auto& values=lots[n];
        if (values.empty()) {
            mt19937 gen(7901+n);
            vector<Card> batch(n);
            for (int i=0;i<96;++i) {
                for (auto& c:batch) c=sample[gen()%sample.size()];
                values.push_back(SellCards(batch,cfg.NumBacks,{}).TotalCents);
            }
        }
        return values[draw%values.size()];
    }
};

enum Style { First, Fast, Auto, Manual, Stream };
constexpr const char* styles[]={"first","fast","auto","manual","stream"};
struct Profile { double paceLo,paceHi,search,detour; int lines; };
constexpr Profile profiles[]={{.8,1.45,.28,.09,2},{.48,.8,.47,.02,3},{.65,1,.24,.04,4},
                              {.65,1.15,.23,.05,0},{1,1.8,.4,.32,2}};
struct Case {
    string name;
    bool band=false,box=false,room=false,bat=false;
    double route=1, supply=1, hunt=1, aim=1;
    int fps=60;
    int extra=0;
};
enum Mark { Sale, Five, Vac, Collect, Deliver, Joker, Sort, Drone, Band, Box, All, Ten, Empty, Range, Room, Count };
constexpr const char* labels[]={"sale","five","vac","collector","auto","joker","sort","drone","band","box","all","ten","empty","range","room"};
struct Result {
    array<int,Count> time{};
    array<Money,12> minutes{};
    int buys=0, found=0, longGaps=0, quiet=0, longest=0;
    Money gross=0, machine=0;
    map<string,int> waits;
};
struct Order {
    S skill=S::None;
    M machine=M::Count;
    int level=0;
    Money cost=0;
    string name;
};
vector<Order> plan(Style style,const Case& test,double length) {
    SkillTree tree;
    int owned[NumMachines]{};
    vector<Order> out;
    auto buy=[&](S id) {
        if (tree.Check(id,INT64_MAX)!=EBuyCheck::Ok) return false;
        Money cost=tree.Buy(id,INT64_MAX);
        int lv=tree.Level(id);
        // 比較時も購入順を固定。探知範囲は丸め前に基礎価格を変更。
        if (id==S::BatRange && test.bat) {
            const auto& def=GetSkill(id);
            double first=static_cast<double>(SkillTree{}.NextPrice(id))/4;
            cost=100*llround(first*pow(static_cast<double>(def.PriceGrowth),lv-1)/100);
        }
        if (id==S::SortBander && !test.band) cost*=4;   // 2027-01-01 に $20,000 → $5,000 へ変更済み。比較の base は変更前
        if (id==S::BoxPacker && test.box) cost/=5;
        if (id==S::RoomExpand && test.room) cost/=5;
        out.push_back({id,M::Count,lv,cost,string(GetSkill(id).Name)+"-"+to_string(lv)});
        if (id==S::Collector) tree.SetLevel(static_cast<int>(S::Conveyor),1);
        return true;
    };
    auto build=[&](M id) {
        Money price=MachineCostCents(id,owned[static_cast<int>(id)]++,0);
        if (id==M::Conveyor || id==M::DroneBase || id==M::Sorter || id==M::SortBander || id==M::Packer)
            price+=ConveyorCostCents(static_cast<float>(id==M::Conveyor || id==M::DroneBase ? length:150));
        out.push_back({S::None,id,0,price,GetMachineDef(id).NameEn});
    };
    auto line=[&]() { build(M::Collector); build(M::Generator); build(M::Conveyor); };
    auto maxOut=[&](S id) { while (buy(id)) {} };
    buy(S::Stack4); buy(S::Stack5); buy(S::Vacuum);
    if (style!=Manual) {
        buy(S::Collector); build(M::Collector); buy(S::Generator); build(M::Generator); build(M::Conveyor);
        if (style==Auto) { line(); buy(S::ConveyorSpeed); }
    }
    if (test.name.starts_with("rushBand")) {
        check(buy(S::Sorter) && buy(S::SortBander));
        build(M::SortBander);
    }
    if (style==Fast || style==Stream) { buy(S::LeafBlower); buy(S::BatPlush); buy(S::BatRange); }
    buy(S::Haggler); buy(S::Pocket); buy(S::Pocket); buy(S::MoveSpeed);
    if (style!=Manual) {
        if (style==Auto) { buy(S::Drone); build(M::DroneBase); }
        if (buy(S::Sorter)) build(M::Sorter);
        for (int j=0;j<3;++j) buy(S::SorterSpeed);
        buy(S::ConveyorSpeed);
    }
    maxOut(S::Haggler); maxOut(S::Pocket);
    buy(S::LeafBlower); buy(S::BatPlush); buy(S::LeafBlower); buy(S::BatRange);
    if (style!=Manual) {
        for (int j=style==Auto?2:1;j<profiles[style].lines+test.extra;++j) line();
        if (style!=Auto) { buy(S::Drone); build(M::DroneBase); }
        buy(S::ConveyorSpeed); buy(S::SorterSpeed);
    }
    buy(S::VacuumPower); buy(S::CardHolder); buy(S::LeafBlower);
    if (style!=Manual) {
        if (buy(S::SortBander)) build(M::SortBander);
        maxOut(S::ConveyorSpeed);
    }
    maxOut(S::MoveSpeed); buy(S::BatRange); buy(S::BatEars);
    if (style!=Manual) { buy(S::BoxPacker); build(M::Packer); }
    // 残りは現行価格での最安順に固定。手売りは機械を開放しても建設しない。
    for (;;) {
        S next=S::None;
        Money best=INT64_MAX;
        for (int i=0;i<NumSkills;++i) {
            S id=static_cast<S>(i);
            if (id!=S::Conveyor && tree.Check(id,INT64_MAX)==EBuyCheck::Ok && tree.NextPrice(id)<best) {
                best=tree.NextPrice(id); next=id;
            }
        }
        if (next==S::None) break;
        check(buy(next));
    }
    for (int i=0;i<NumSkills;++i) {
        S id=static_cast<S>(i);
        if (GetSkill(id).Tier>0) check(tree.Level(id)==GetSkill(id).MaxLevel);
    }
    return out;
}

struct Run {
    World& w;
    Style style;
    Case test;
    mt19937 rng;
    Profile profile;
    double pace,accuracy,uptime,length,searchEfficiency;
    vector<Order> orders;
    size_t next=0;
    SkillTree tree;
    BuffState buff;
    vector<int> found;
    vector<JokerSlot> targets;
    Result result;
    Money cash=game::start, sales=0, autoSales=0, bonus=0, prizes=0, spent=0;
    Money remaining, removed=0, stock=0, idleStock=0;
    double looseJunk=0,packJunk=0;
    int now=0, lastBuy=0, lastGain=0, mission=0, held=0, picked=0, sucked=0;
    int huntLeft=0;
    int lines=0, generators=0, ready=0, trip=0, pause=0;
    bool drone=false;
    M processing=M::Count;
    double looseRate=0,packedRate=0,frac=0,packed=0,clockSec=0,scan=0,excavation=0;
    Money packValue=0,previous=0;
    bool replay=false;
    double uniform(double a,double b) { return a+(b-a)*(rng()/4294967296.); }
    Run(World& world,Style kind,const Case& scenario,unsigned seed):
        w(world),style(kind),test(scenario),rng(seed),profile(profiles[kind]),
        pace(uniform(profile.paceLo,profile.paceHi)),accuracy(uniform(.42,.86)),
        uptime(uniform(.50,.94)),length(kind==Fast?180:round(uniform(3,7))*100),
        searchEfficiency(uniform(.08,.36)),orders(plan(kind,test,length)),
        targets(w.pile.Jokers()),remaining(w.cfg.TotalCards) {
        shuffle(targets.begin(),targets.end(),rng);
        pause=static_cast<int>(uniform(8,36)*pace);
        if (style==Fast) {
            pause=1;
            uptime=uniform(.90,1.);
            replay=test.name=="bot";
            if (replay) uptime=1;
        }
        if (style==Manual) missionLimit=7;
    }
    int missionLimit=13;
    int lv(S id) const { return tree.Level(id); }
    void mark(Mark id) { if (!result.time[id]) result.time[id]=now; }
    void reward(int index) {
        if (mission!=index || mission>=missionLimit) return;
        cash+=game::rewards[mission]; prizes+=game::rewards[mission++];
        lastGain=now;
    }
    Money income(Money base) const { // Game/JIPGameMode.cpp:719-726
        return llround(static_cast<double>(base)*buff.AllIncome*GetDifficulty(w.setup.Difficulty).RewardMultiplier);
    }
    Money sell(Money base) const {
        return income(llround(static_cast<double>(base)*tree.SellPrice()));
    }
    void rates() {
        if (!lines) return;
        double boost=buff.MachineSpeed;
        double limit=belt(lv(S::ConveyorSpeed),buff.MachineSpeed,test.fps,static_cast<int>(length)).rate;
        // 同じ給電範囲。各機器が同時に働くときの配分を使う。
        vector<PowerNode> network(generators,PowerNode{0,0,true,GeneratorOutputKw,0,true});
        auto add=[&](M id) {
            network.push_back({0,0,false,0,GetMachineDef(id).LoadKw,false,id==M::Conveyor});
            return network.size()-1;
        };
        for (int i=0;i<lines;++i) { add(M::Collector); add(M::Conveyor); }
        auto baseIndex=drone?add(M::DroneBase):0;
        auto sortIndex=processing!=M::Count?add(processing):0;
        auto power=SolvePower(network).Factor;
        double availability=min(1.,uptime*test.supply*CollectorRadiusCm(lv(S::CollectorRange))/CollectorRadiusCm(0));
        double one=min(limit,CollectorCardsPerSec(lv(S::CollectorSpeed))*boost*power[generators])*availability;
        looseRate=one*lines;
        packedRate=0;
        if (drone) {
            int range=lv(S::DroneRange),cap=lv(S::DroneCap);
            double amount=min(DroneCapacity(cap),DroneBoxCapacity(lv(S::DroneBox)));
            double cycle=amount/DroneCardsPerSec(cap)+2*(length+DroneCruiseCm)/DroneSpeedCm(range)+2;
            looseRate+=min(limit,amount*max<double>(power[baseIndex],game::droneFloor)/cycle)*min(1.,uptime*test.supply);
        }
        if (processing!=M::Count) {
            looseRate-=one;
            double throughput=min(one,SorterCardsPerSec(lv(S::SorterSpeed))*boost*power[sortIndex]);
            if (processing==M::Sorter) looseRate+=throughput;
            else {
                packedRate=throughput;
                SaleModifiers mods;
                mods.bAutomatic=true;
                mods.PackedSet=buff.PackedSetPrice;
                static const Card bandItem=product(false),boxItem=product(true);
                packValue=SellCards({processing==M::Packer?boxItem:bandItem},w.cfg.NumBacks,mods).TotalCents;
            }
        }
    }
    // 偽ジョーカーは通過しても売上や束の枚数に入らない。
    Money regular(Money count,double& carry) const {
        carry+=static_cast<double>(count)*w.cfg.FakeJokerRate;
        auto junk=static_cast<Money>(carry);
        carry-=static_cast<double>(junk);
        return count-junk;
    }
    void factory() {
        if (!lines || now<ready || remaining==0) return;
        clockSec+=1;
        while (clockSec>=game::flush && remaining>0) {
            clockSec-=game::flush;
            frac+=looseRate*game::flush;
            Money n=min(remaining,static_cast<Money>(frac));
            frac-=static_cast<double>(n);
            remaining-=n;
            packed+=packedRate*game::flush;
            Money input=min(remaining,static_cast<Money>(packed));
            packed-=static_cast<double>(input);
            remaining-=input;
            Money cards=regular(input,packJunk);
            stock+=cards;
            Money sets=stock/SetCards;
            stock%=SetCards;
            check(remaining>=0);
            removed+=n+(input-cards)+sets*SetCards;
            if (!n && !sets) continue;
            Money base=automatic(static_cast<int>(regular(n,looseJunk)),w.cfg.NumBacks);
            Money received=sell(base+sets*packValue);
            cash+=received; autoSales+=received;
            if (!result.time[Deliver]) { mark(Deliver); reward(11); }
        }
    }
    void findOne(size_t index) {
        found.push_back(targets[index].JokerId);
        targets.erase(targets.begin()+static_cast<ptrdiff_t>(index));
        buff=ComputeBuffs(found);
        rates();
        mark(Joker); reward(12);
        lastGain=now;
        if (targets.empty()) mark(Ten);
    }
    void purchase(const Order& o) {
        cash-=o.cost; spent+=o.cost;
        int gap=now-lastBuy;
        if (gap>=600) {
            ++result.longGaps;
            result.waits[o.name]=gap;
            if (now-lastGain>=600) ++result.quiet;
        }
        result.longest=max(result.longest,gap);
        lastBuy=lastGain=now;
        if (o.skill!=S::None) {
            check(tree.Buy(o.skill,INT64_MAX)>=0 && lv(o.skill)==o.level);
            switch(o.skill) {
            case S::BatRange: mark(Range); break;
            case S::RoomExpand: if (o.level==GetSkill(o.skill).MaxLevel) mark(Room); break;
            case S::Stack4: reward(2); break;
            case S::Stack5: mark(Five); reward(3); break;
            case S::Vacuum: mark(Vac); reward(4); break;
            case S::Collector: tree.SetLevel(static_cast<int>(S::Conveyor),1); reward(6); break;
            case S::Generator: reward(8); break;
            default: break;
            }
        } else {
            switch(o.machine) {
            case M::Collector: mark(Collect); reward(7); break;
            case M::Generator: ++generators; reward(9); break;
            case M::Conveyor:
                if (!lines++) ready=now+static_cast<int>(ceil(belt(lv(S::ConveyorSpeed),buff.MachineSpeed,test.fps,static_cast<int>(length)).first));
                reward(10); break;
            case M::DroneBase: drone=true; mark(Drone); break;
            case M::Sorter: processing=o.machine; mark(Sort); break;
            case M::SortBander: processing=o.machine; mark(Band); break;
            case M::Packer:
                idleStock+=stock; stock=0; packed=0; // 旧機の端数はそのまま
                processing=o.machine; mark(Box); break;
            default: break;
            }
        }
        rates();
        if (++next==orders.size()) mark(All);
    }
    void snapshot() {
        result.buys=static_cast<int>(next);
        result.found=static_cast<int>(found.size());
        result.gross=sales+autoSales+bonus+prizes;
        result.machine=autoSales;
    }
    CardStack hand{3};
    void pick() {
        hand.SetCapacity(tree.StackSize());
        int count=max(1,static_cast<int>(tree.PickRate()*min(1.,accuracy/pace)));
        if (style==Fast) count=8;
        while (count-- && remaining && (result.time[Sale] ? held+tree.StackSize()<=game::capacity : picked<game::pickGoal)) {
            Card c=w.sample[rng()%w.sample.size()];
            --remaining;
            if (!remaining) mark(Empty);
            if (c.IsFakeJoker()) { ++held; continue; }
            if (++picked==game::pickGoal) reward(0);
            auto res=hand.Push(c,buff.HandBonus);
            Money gain=income(res.BonusCents);
            bonus+=gain; cash+=gain;
            held+=static_cast<int>(res.ToHeld.size());
        }
    }
    void search() {
        // 探索面積と掘り返しを分離。深さは実際の固定山の配置から取る。
        double width=w.cfg.CellSize*w.cfg.CellsX;
        double radius=tree.Has(S::BatPlush)?tree.BatRange():25.;
        double sweep=game::walk*tree.MoveSpeed()*buff.MoveSpeed*radius*searchEfficiency*test.hunt;
        const auto& slot=targets.back();
        double depth=static_cast<double>(slot.Depth)*static_cast<double>(remaining)/static_cast<double>(w.cfg.TotalCards);
        double passes=1+depth/(radius*w.cfg.CardsPerCellPerCm);
        if (scan<width*width*passes) {
            scan+=sweep*uniform(.35,1.65);
            return;
        }
        double skill=tree.Has(S::BatEars)?1.:.32;
        excavation+=game::dig*tree.BlowerPower()*tree.DigSpeedPassive()*buff.DigSpeed*accuracy*skill*test.hunt;
        if (excavation>=depth*uniform(1.8,2.2)) {
            findOne(targets.size()-1);
            scan=excavation=0;
        }
    }
    Result play() {
        enum Action { Free, Buy, Guide, Back, Sell };
        Action action=Free;
        for (now=1;now<=72*3600;++now) {
            if (now%60==1 && now>1 && now<=721) {
                Money gross=sales+autoSales+bonus+prizes;
                result.minutes[now/60-1]=gross-previous;
                previous=gross;
                if (replay && now==721) break;
            }
            if (now==3601) snapshot();
            factory();
            if (!remaining) mark(Empty);
            if (pause>0) { --pause; continue; }
            if (action==Buy) purchase(orders[next]);
            if (action==Guide) {
                auto it=find_if(targets.begin(),targets.end(),[](const auto& slot){return slot.JokerId==game::runner;});
                check(it!=targets.end());
                findOne(static_cast<size_t>(it-targets.begin()));
            }
            if (action==Sell) {
                Money value=sell(w.lot(held,rng()));
                cash+=value; sales+=value; removed+=held; held=0;
                mark(Sale); reward(1);
                action=Back; pause=trip; continue;
            }
            action=Free;
            if (targets.empty() && next==orders.size() && w.cfg.TotalCards!=game::sizes[0]) break;
            if (huntLeft>0 && !targets.empty() && remaining) { --huntLeft; search(); continue; }
            if (!held && !replay && (style!=Fast || mission==13) && uniform(0,1)<profile.detour) {
                pause=static_cast<int>(uniform(5,42)*pace); continue;
            }
            if (mission==12) {
                action=Guide; pause=style==Fast?1:static_cast<int>(uniform(8,40)*pace); continue;
            }
            if (style==Fast && mission==11) continue;
            if (!held && (!replay || !tree.Has(S::LeafBlower)) && next<orders.size() && cash>=orders[next].cost && result.time[Sale] &&
                (mission!=5 || style==Manual)) {
                action=Buy;
                pause=static_cast<int>(pace*(orders[next].skill==S::None?uniform(16,65):uniform(2,9)));
                if (style==Fast && (mission<13 || !tree.Has(S::LeafBlower)))
                    pause=orders[next].machine==M::Collector?1:0;
                continue;
            }
            if (!replay && (style!=Fast || tree.Has(S::BatRange)) && remaining && !held && !targets.empty() && tree.BlowerLevel() &&
                (next==orders.size() || uniform(0,1)<profile.search)) {
                huntLeft=static_cast<int>(uniform(8,24)); search();
                continue;
            }
            if (!remaining && !held) break;
            if (!tree.Has(S::Vacuum)) {
                pick();
                if (remaining && (result.time[Sale] ? held+tree.StackSize()<=game::capacity : picked<game::pickGoal)) continue;
            }
            else {
                int cap=static_cast<int>(lround(round(game::capacity*buff.HeldCapacity*tree.CarryMultiplier())*buff.VacuumCapacity));
                int count=max(1,static_cast<int>(game::suction*tree.VacuumRateMul()*min(1.,accuracy*test.aim)));
                int got=static_cast<int>(min<Money>(remaining,min(cap-held,count)));
                remaining-=got; held+=got; sucked+=got;
                if (!remaining) mark(Empty);
                if (sucked>=game::suckGoal) reward(5);
                if (held<cap && remaining) continue;
            }
            {
                trip=static_cast<int>(ceil((length+w.cfg.CellsX*w.cfg.CellSize*.2)*test.route*pace/
                    (game::walk*tree.MoveSpeed()*buff.MoveSpeed)+uniform(1,3)*pace));
                action=Sell; pause=trip+static_cast<int>(pace*uniform(1,4));
                if (style==Fast) {
                    // トレー脇で往復。最初の手売りと設置中は帰路を省く。
                    trip=mission==13?1:0;
                    pause=mission==13?(rng()%10<4?1:0):static_cast<int>(mission==3);
                    if (mission==13 && test.route>1) trip+=2;
                }
            }
        }
        if (replay) check(previous==sales+autoSales+bonus+prizes);
        if (now<=3600) snapshot();
        check(mission==missionLimit || (style==Manual && mission==6));
        if (!result.time[Vac] || (!result.time[Deliver] && style!=Manual))
            cerr<<style<<" "<<now<<" "<<mission<<" "<<cash<<" "<<next<<" "<<held<<" "<<picked<<" "<<sucked<<endl;
        check(result.time[Vac] && (style==Manual || result.time[Deliver]));
        check(cash==game::start+sales+autoSales+bonus+prizes-spent && cash>=0);
        check(remaining>=0 && remaining+stock+idleStock+held+static_cast<Money>(hand.Cards().size())+removed==w.cfg.TotalCards);
        check(prizes==accumulate(game::rewards,game::rewards+mission,Money{}));
        return result;
    }
};

void verify() {
    vector<Card> cards(52);
    check(SellCards({Card{}},4,{}).TotalCents==10);
    check(SellCards(cards,4,{}).TotalCents==1200);
    cards.front().Back=1;
    check(SellCards(cards,4,{}).TotalCents==600);
    check(SellCards({product(false)},4,{}).TotalCents==780);
    check(SellCards({product(true)},4,{}).TotalCents==1080);
    check(accumulate(begin(game::rewards),end(game::rewards),Money{})==106000);
    check(MachineCostCents(M::Collector,1,0)==17300);
    check(belt(0,1,60,300).rate==7.5);
    for (int i=0;i<=MaxMachineSkillLevel;++i)
        for (int cm:{180,300,400,500,600,700})
            for (float boost:{1.f,1.2f})
                for (int fps:{30,120})
                    check(belt(i,boost,fps,cm).rate==belt(i,boost,60,cm).rate);
    MachineClock stalled;
    check(stalled.Advance(1.f)==MaxMachineSteps);
    SaleModifiers machine;
    machine.bAutomatic=true;
    check(SellCards(cards,4,machine).TotalCents==520);
    check(automatic(52,4)==520 && automatic(104,4)==1040);
    auto grid=SolvePower({{0,0,true,10,0,true},{100,0,false,0,4,false},{200,0,false,0,8,false},
                          {4000,0,true,10,0,true},{4100,0,false,0,4,false}});
    check(abs(grid.Factor[1]-10.f/12)<1.e-6f && grid.Factor[2]==grid.Factor[1] && grid.Factor[4]==1.f);
    // 共通の負荷を通じてつながる2台。遠い発電機は参加しない。
    auto shared=SolvePower({{0,0,true,10,0,true},{2600,0,true,10,0,true},{1300,0,false,0,8,false},
                            {-500,0,false,0,8,false},{3100,0,false,0,8,false},{6000,0,true,10,0,true}});
    check(abs(shared.Factor[2]-20.f/24)<1.e-6f && shared.Factor[3]==shared.Factor[4] && !shared.DrawKw[5]);
    check(SkillTree{}.NextPrice(S::SortBander)==500000);
    cout<<"checks OK\n";
}

int quant(vector<int> v,int percent=50) {
    if (v.empty()) return -1;
    sort(v.begin(),v.end());
    return v[(v.size()*percent+99)/100-1];
}

int main(int argc,char** argv) {
    verify();
    int runs=argc>1?stoi(argv[1]):50;
    check(runs>=1 && runs<=10000);
    ofstream table("milestones.md"),stats("summary.csv"),gaps("gaps.csv"),bench("bench.txt");
    check(table && stats && gaps && bench);
    table<<"# 到達時間（分）\n\n各条件 "<<runs<<" 回。中央値 [P10–P90]、末尾 / は到達数（全員なら省略）。未到達は +∞ として順位に含め、— で表示。全員未到達は ×。"
         <<"初見・急ぎ・自動化・手売り・寄り道の順。Normal 以外は参考値。※山切れは200万枚のみ最後まで追跡。それ以外は全スキルと10枚発見で打ち切り。\n";
    stats<<"case,sizeM,diff,style,buys60,jokers60,gross60USD,auto60USD,gaps,quiet,maxGapMin,band60,box60,all180,range1min,ten60";
    for (auto label:labels) stats<<","<<label<<"10,"<<label<<"50,"<<label<<"90,"<<label<<"N";
    stats<<"\n";
    gaps<<"case,sizeM,diff,style,target,runs,medianMin,p90Min\n";
    const vector<Case> proposals={{"band",true},{"box",false,true},{"room",false,false,true},
        {"bat",false,false,false,true},{"early",true,false,false,true},{"late",false,true,true},
        {"joint",true,true,true},{"all",true,true,true,true}};
    auto prices=proposals;
    prices.insert(prices.begin(),Case{"base"});
    for (const auto& c:prices) {
        Money total=0;
        for (auto& o:plan(First,c,400)) {
            if (o.skill==S::None) continue;
            total+=o.cost;
            if (c.name=="base" || (c.name=="bat" && o.skill==S::BatRange)) bench<<c.name<<" "<<o.name<<" "<<o.cost/100<<"\n";
        }
        bench<<c.name<<" skills "<<total/100<<"\n";
    }
    for (int i=0;i<=MaxMachineSkillLevel;++i)
        bench<<"belt "<<i<<" "<<belt(i,1,60,300).rate<<" collector "<<CollectorCardsPerSec(i)<<"\n";
    for (int fps:{30,60,120}) {
        bench<<"fps "<<fps;
        for (int lv=0;lv<=MaxMachineSkillLevel;++lv) bench<<" "<<belt(lv,1,fps,300).rate;
        bench<<"\n";
    }
    for (int lv:{0,3,4,10}) {
        double rate=min<double>(SorterCardsPerSec(lv),belt(5,1,60,300).rate);
        for (bool box:{false,true}) {
            Money delta=SellCards({product(box)},4,{}).TotalCents-
                (box?SellCards({product(false)},4,{}).TotalCents:automatic(SetCards,4));
            Money cost=SkillTree{}.NextPrice(box?S::BoxPacker:S::SortBander)*(box?1:4);   // 帯掛けは変更前の値段から比べる
            Money build=MachineCostCents(box?M::Packer:M::SortBander,0,0)+ConveyorCostCents(150);
            bench<<"lv "<<lv<<" box "<<box<<" rate "<<rate<<" deltaC "<<delta<<" ROImin ";
            for (Money price:{cost,cost/(box?5:4)})
                bench<<(price==cost?"":" ")<<static_cast<double>(price+build)*SetCards/(static_cast<double>(delta)*rate*60);
            bench<<"\n";
        }
    }
    bench<<"seconds";
    for (auto label:labels) bench<<" "<<label;
    bench<<"\n";
    for (string name:{"bot","base"}) {
        World world(game::sizes[1],EDifficulty::Normal,name=="bot"?12345:0);
        vector<int> minutes[12],marks[Count],total12;
        for (int i=0;i<runs;++i) {
            auto result=Run(world,Fast,Case{name},18313u+static_cast<unsigned>(i)).play();
            total12.push_back(static_cast<int>(accumulate(result.minutes.begin(),result.minutes.end(),Money{})));
            for (int j=0;j<12;++j) minutes[j].push_back(static_cast<int>(result.minutes[j]));
            for (int j=0;j<Count;++j) marks[j].push_back(result.time[j]);
        }
        bench<<name<<" seconds";
        for (auto& v:marks) bench<<" "<<quant(v);
        bench<<"\n"<<name<<" total12Cents "<<quant(total12)<<"\n"<<name<<" minuteCents";
        for (auto& v:minutes) bench<<" "<<quant(v);
        bench<<"\n";
    }
    for (Money size:game::sizes) for (int d=0;d<4;++d) {
        World world(size,static_cast<EDifficulty>(d));
        string diff=GetDifficulty(world.setup.Difficulty).Name;
        cout<<size<<" "<<diff<<endl;
        table<<"\n## "<<size/10000<<"万 "<<diff<<"\n\n|型|初納品|手5|掃除機|回収機|自動納品|初J|仕分け|ドローン|帯|箱|全スキル|10/10|山切れ※|探知1|部屋3|\n|---|";
        for (int j=0;j<Count;++j) table<<"---|";
        table<<"\n";
        if (d==1) {
            for (int n:{100,175,700,1750}) {
                Money total=0;
                for (unsigned i=0;i<96;++i) total+=world.lot(n,i);
                bench<<size<<" lot "<<n<<" cents/card "<<static_cast<double>(total)/(96*n)<<"\n";
            }
        }
        vector<Case> cases={{"base"}};
        if (d==1) {
            cases.insert(cases.end(),proposals.begin(),proposals.end());
            if (size==game::sizes[1]) {
                for (string name: {"walk2","thin","huntSlow","huntFast","fps30","aimHalf","more","rushBand"}) {
                    Case c{name};
                    if (name=="walk2") c.route=2;
                    if (name=="thin") c.supply=.4;
                    if (name=="huntSlow") c.hunt=.5;
                    if (name=="huntFast") c.hunt=2;
                    if (name=="fps30") c.fps=30;
                    if (name=="aimHalf") c.aim=.5;
                    if (name=="more") c.extra=2;
                    cases.push_back(c); c.name+="+band"; c.band=true; cases.push_back(c);
                }
            }
        }
        for (const auto& c:cases) for (int k=0;k<5;++k) {
            if (c.name!="base" && k!=First && k!=Auto && k!=Fast) continue;
            vector<int> times[Count],metrics[7];
            map<string,vector<int>> waits;
            int b60=0,x60=0,a180=0,range1=0,ten60=0;
            for (int i=0;i<runs;++i) {
                auto r=Run(world,static_cast<Style>(k),c,18313u+static_cast<unsigned>(i)).play();
                for (int j=0;j<Count;++j) times[j].push_back(r.time[j]?r.time[j]:INT_MAX);
                metrics[0].push_back(r.buys); metrics[1].push_back(r.found);
                metrics[2].push_back(static_cast<int>(r.gross/100)); metrics[3].push_back(static_cast<int>(r.machine/100));
                metrics[4].push_back(r.longGaps); metrics[5].push_back(r.quiet); metrics[6].push_back(r.longest);
                for (auto& [name,seconds]:r.waits) waits[name].push_back(seconds);
                b60+=r.time[Band]>0 && r.time[Band]<=3600;
                x60+=r.time[Box]>0 && r.time[Box]<=3600;
                range1+=r.time[Range]>0 && r.time[Range]<=60;
                ten60+=r.time[Ten]>0 && r.time[Ten]<=3600;
                a180+=r.time[All]>0 && r.time[All]<=10800;
            }
            string key=c.name+","+to_string(size/1000000)+","+diff+","+styles[k];
            for (auto& [name,v]:waits) gaps<<key<<","<<name<<","<<v.size()<<","<<quant(v)/60.<<","<<quant(v,90)/60.<<"\n";
            stats<<key;
            for (int j=0;j<7;++j) stats<<","<<quant(metrics[j])/(j==6?60.:1.);
            stats<<","<<b60<<","<<x60<<","<<a180<<","<<range1<<","<<ten60;
            if (c.name=="base") table<<"|"<<styles[k]<<"|";
            for (auto& v:times) {
                int n=static_cast<int>(count_if(v.begin(),v.end(),[](int t){return t!=INT_MAX;}));
                for (int p:{10,50,90}) {
                    stats<<",";
                    if (quant(v,p)!=INT_MAX) stats<<fixed<<setprecision(2)<<quant(v,p)/60.;
                }
                stats<<","<<n;
                if (c.name!="base") continue;
                auto show=[&](int p) {
                    int t=quant(v,p);
                    if (t==INT_MAX) table<<"—";
                    else table<<fixed<<setprecision(1)<<t/60.;
                };
                if (!n) table<<"×";
                else {
                    show(50); table<<" ["; show(10); table<<"–"; show(90); table<<"]";
                    if (n<runs) table<<"/"<<n;
                }
                table<<"|";
            }
            stats<<"\n";
            if (c.name=="base") table<<"\n";
        }
    }
    table.close(); stats.close(); gaps.close(); bench.close();
    check(table.good() && stats.good() && gaps.good() && bench.good());
}
