#include "resonance/Core.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace resonance;
void require(bool ok, const char* reason) { if(!ok) throw std::runtime_error(reason); }
int main() {
 try {
    ReaderCore core;
    Frame f{"world/title", MenuSnapshot{"title", "Continue", "", 0,3,true,true,true}, {}};
    auto out=core.observe(f);
    require(out.size()==1 && out[0].text=="Continue. 1 of 3", "first valid selection must speak");
    require(core.observe(f).empty(), "unchanged selection must deduplicate");
    f.menu->label=""; f.menu->index=1;
    require(core.observe(f).empty(), "missing text must remain pending");
    f.menu->label="New game";
    out=core.observe(f);
    require(out.size()==1 && out[0].text=="New game. 2 of 3", "first valid changed selection must retry immediately");
    f.menu->visible=false; f.menu->label="Hidden";
    require(core.observe(f).empty(), "hidden state must not speak");
    f.menu->visible=true; f.menu->ready=false;
    require(core.observe(f).empty(), "opening animation must delay output");
    f.menu->ready=true; f.menu->label="Music"; f.menu->value="50";
    core.observe(f); f.menu->value="60";
    out=core.observe(f);
    require(out.size()==1 && out[0].text.find("60")!=std::string::npos, "changed native value must speak");
    f.context="world/options";
    require(core.observe(f).size()==1, "new scene must clear duplicate state");
    f.menu.reset(); f.dialogue=DialogueSnapshot{"line-1","Terra","Hello",true,true};
    require(core.observe(f).size()==1, "visible dialogue must speak");
    require(core.observe(f).empty(), "unchanged dialogue must deduplicate");
    f.dialogue->id="line-2";
    out=core.observe(f);
    require(out.size()==1 && out[0].text=="Terra: Hello", "new line identity must permit repeated words");
    core.reset(); require(core.repeat().empty(), "reset must clear stale repeat");
    require(!describe_target({"a","Chest","",false,true}), "hidden object must not be exposed");
    require(!describe_target({"a","","Interact",true,true}), "unnamed object must not invent label");
    require(describe_target({"a","Guard","Talk",true,true})=="Guard. Talk", "visible native target and prompt must be preserved");
    PathSnapshot p{{{0,0,0},{-200,0,0},{-200,400,0}}, {1,0,0},{0,1,0},100,true,false};
    require(describe_route(p)=="left 2 metres, then up 4 metres", "L route must preserve native bend and scale");
    p.points.insert(p.points.begin()+1,{0,0,0});
    require(describe_route(p)=="left 2 metres, then up 4 metres", "duplicate points must not create legs");
    p.right={0,1,0}; p.up={-1,0,0};
    require(describe_route(p)=="up 2 metres, then right 4 metres", "camera rotation must rotate directions");
    p.partial=true; require(!describe_route(p), "partial route must not claim arrival"); p.partial=false;
    p.points[1].x=std::numeric_limits<double>::quiet_NaN();
    require(!describe_route(p), "nonfinite path must be rejected");
    p.points={{0,0,0},{0,0,200}};
    require(describe_route(p)=="higher ground 2 metres", "height must not be flattened into screen-up");
    p.world_to_metres=0; require(!describe_route(p), "unknown scale must not fabricate distances");
    SpeechQueue queue;
    queue.push({"old context",false}); queue.push({"new context",true});
    auto next=queue.pop();
    require(next && next->text=="new context" && !queue.pop(), "interrupt must discard pending stale speech");
    for(int i=0;i<100;++i) queue.push({std::to_string(i),false});
    require(queue.size()<=16, "speech backlog must remain bounded");
    queue.clear(); require(!queue.pop(), "scene reset must discard queued text");
    require(!presented_text({"A whole unrevealed line",true,true,false}), "generic screen reading must not expose unrevealed gradual text");
    require(presented_text({"A whole revealed line",true,true,true})=="A whole revealed line", "completed visible gradual text must be available");
    require(!presented_text({"Hidden",false,false,true}), "hidden text must be excluded from screen reading");
    ReaderCore dialog;
    Frame question{"quit", MenuSnapshot{"choices","No","",1,2,true,true,true},{},"Quit the game?"};
    auto opening=dialog.observe(question);
    require(opening.size()==1 && opening[0].text=="Quit the game? No. 2 of 2", "confirmation opening must include its native question");
    question.menu->label="Yes";question.menu->index=0;
    auto change=dialog.observe(question);
    require(change.size()==1 && change[0].text=="Yes. 1 of 2", "selection changes must not repeat opening context");
    Frame purchase{"shop confirmation", MenuSnapshot{"choices","No","Quantity 1",1,2,true,true,true},
        {}, "Purchase the following? Bronze Sword. 350 gil"};
    purchase.menu->speak_value_only_on_change=true;
    auto initial=dialog.observe(purchase);
    require(initial.size()==1 && initial[0].text.find("No. Quantity 1")!=std::string::npos,
        "the shop confirmation must read the initial quantity with its choice");
    purchase.menu->value="Quantity 2";
    auto quantity=dialog.observe(purchase);
    require(quantity.size()==1 && quantity[0].text=="Quantity 2" && quantity[0].interrupt &&
        quantity[0].delivery==SpeechDelivery::MenuSelection,
        "a quantity change on the same choice must replace earlier speech with just the new quantity");
    require(dialog.observe(purchase).empty(), "a stable quantity must stay quiet");
    require(current_review(purchase,{}).find("Quantity 2")!=std::string::npos,
        "review must include the selected quantity");
    purchase.menu->label="Yes";purchase.menu->index=0;purchase.menu->value="Quantity 3";
    auto confirm=dialog.observe(purchase);
    require(confirm.size()==1 && confirm[0].text=="Yes. Quantity 3. 1 of 2",
        "when both change the confirmation choice and quantity must be read together");
    require(presented_children(2,true,1)==std::vector<int>{1}, "only the active switcher page may enter screen reading");
    require(presented_children(2,true,0)==std::vector<int>{0}, "switching pages must replace the visible branch");
    require(presented_children(2,true,-1).empty(), "unknown switcher state must not expose all pages");
    require(presented_children(2,false,-1)==std::vector<int>({0,1}), "ordinary panels must retain both presented children");
    dialog.output_epoch(2);
    require(dialog.observe(question).size()==1, "speech recovery must replay the current capture");
    dialog.output_epoch(2);
    require(dialog.observe(question).empty(), "unchanged backend epoch must retain deduplication");
    OptionObservation language{"Voice Language",{"Japanese","English"},1};
    auto selected_option=option_menu(language,"option",1,11);
    require(selected_option.value=="English", "radio option must announce only the native selected alternative");
    ReaderCore options;Frame settings{"options",selected_option,{}};
    auto selected_speech=options.observe(settings);
    require(selected_speech.size()==1 && selected_speech[0].text=="Voice Language. English. 2 of 11", "option speech must exclude unselected alternatives");
    language.selected=0;settings.menu=option_menu(language,"option",1,11);
    require(options.observe(settings).size()==1, "changing value on the same row must announce immediately");
    OptionObservation borderless{"Display Mode",{"Borderless Window"},0};
    require(option_menu(borderless,"display",0,4).value=="Borderless Window. Only available option", "single available window mode must be explained without fabricating alternatives");
    language.selected=4;
    require(option_menu(language,"language",1,11).value=="Value unavailable", "invalid native selection must not fall back to all possible values");
    language.selected=1;language.popup_open=true;
    require(option_menu(language,"language",1,11).value=="English. Expanded", "opening a combo popup must produce feedback even before its selection changes");
    language.binding_matches=false;
    auto recycled=option_menu(language,"language",2,11);
    require(!recycled.ready, "recycled entry data must wait until it matches the focused native item");
    ReaderCore recycled_reader;Frame virtualized{"options",recycled,{}};
    require(recycled_reader.observe(virtualized).empty(), "old row text must not speak with the new row position");
    language.label="Text Language";language.binding_matches=true;
    virtualized.menu=option_menu(language,"language",2,11);
    require(recycled_reader.observe(virtualized).size()==1, "first matching recycled-row capture must speak immediately");
    ReaderCore details_reader;
    Frame details{"items",MenuSnapshot{"inventory","Potion","x 8",0,2,true,true,true},{}};
    auto item=details_reader.observe(details);
    require(item.size()==1&&item[0].text=="Potion. x 8. 1 of 2", "item focus must speak before delayed help is visible");
    details.menu->details="Restores HP";
    auto help=details_reader.observe(details);
    require(help.size()==1&&help[0].text=="Restores HP"&&!help[0].interrupt&&
        help[0].delivery==SpeechDelivery::SelectionSupplement, "late help must follow the selection without interrupting it");
    require(current_review(details,{})=="Potion. x 8. 1 of 2. Restores HP", "repeat must include the current help");
    require(details_reader.observe(details).empty(), "help must speak once per selection");
    details.menu->details.reset();
    require(details_reader.observe(details).empty(), "a transient unbound detail panel stays quiet");
    details.menu->details="Restores HP";
    require(details_reader.observe(details).empty(), "the same mounted text does not repeat after an animation gap");
    details.menu->details=std::string{};
    require(details_reader.observe(details).empty()&&current_review(details,{})=="Potion. x 8. 1 of 2",
        "hiding the native tooltip clears it from review");
    details.menu->details="Restores HP";
    require(details_reader.observe(details).size()==1, "opening the native tooltip again rereads it");
    queue.push(item[0]);queue.push(help[0]);
    require(queue.size()==1&&queue.front()->text=="Potion. x 8. 1 of 2. Restores HP", "pending focus and help must combine");
    queue.pop();queue.push(help[0]);
    queue.push({"Ether",true,SpeechDelivery::LatestSelection});
    require(queue.size()==1&&queue.front()->text=="Ether", "new focus must replace pending help for the previous item");
    details.menu->index=1;details.menu->label="Ether";details.menu->details="Restores MP";
    details.menu_hints="Toggle Tooltip, Y";
    auto latest=details_reader.observe(details);
    require(latest.size()==1&&latest[0].text=="Ether. x 8. 2 of 2. Restores MP. Toggle Tooltip, Y", "current help and new guides must travel with current focus");
    details.menu->index=0;details.menu->label="Potion";details.menu->details="Restores HP";
    latest=details_reader.observe(details);
    require(latest.size()==1&&latest[0].text=="Potion. x 8. 1 of 2. Restores HP", "unchanged guides must stay quiet while browsing");
    ReaderCore journal;
    Frame quest{"quests",MenuSnapshot{"quest","Chapter 1","",0,2,true,true,true},{}};
    quest.menu->journal=JournalPassage{"Earlier passage",0,0};
    quest.observed_at=100;
    auto first=journal.observe(quest);
    require(first.size()==1&&first[0].text=="Chapter 1. 1 of 2", "chapter title speaks immediately");
    quest.menu->journal=JournalPassage{"Opening passage",80,0};
    quest.observed_at=300;
    require(journal.observe(quest).empty(), "automatic positioning waits for the first visible passage");
    quest.observed_at=500;
    auto opened=journal.observe(quest);
    require(opened.size()==1&&opened[0].text=="Opening passage"&&!opened[0].interrupt,
        "opening the journal reads the settled passage without cutting off its title");
    quest.menu->journal=JournalPassage{"Automatic shift",90,0};quest.observed_at=600;
    require(journal.observe(quest).empty(), "automatic motion must stay quiet after opening");
    quest.observed_at=820;
    require(journal.observe(quest).empty(), "settled automatic motion must stay quiet too");
    quest.menu_hints="Scroll, Page Up or Page Down";
    quest.menu->journal=JournalPassage{"Passing passage",140,900};quest.observed_at=950;
    require(journal.observe(quest).empty(), "scrolling reads after the native pane settles");
    quest.menu->journal=JournalPassage{"Next visible passage",200,970};quest.observed_at=1020;
    require(journal.observe(quest).empty(), "intermediate scroll passages must not queue up");
    quest.observed_at=1280;
    auto passage=journal.observe(quest);
    require(passage.size()==1&&passage[0].text=="Next visible passage"&&passage[0].interrupt,
        "a deliberate scroll can replace earlier text with the current passage");
    require(journal.observe(quest).empty(), "a completed scroll must speak once");
    require(current_review(quest,{})=="Chapter 1. 1 of 2. Next visible passage",
        "review reads the current text without a scroll measurement");
    quest.menu->label="Chapter 2";quest.menu->index=1;quest.menu->journal=JournalPassage{"Different quest",0,970};
    quest.observed_at=1320;journal.observe(quest);
    quest.observed_at=1600;
    auto other=journal.observe(quest);
    require(other.size()==1&&other[0].text=="Different quest"&&!other[0].interrupt,
        "a scroll request from earlier focus must not interrupt the new quest");
    std::cout<<"All reader, route and speech queue behavior checks passed\n";
 } catch(const std::exception& e) { std::cerr<<"FAIL: "<<e.what()<<'\n'; return 1; }
}
