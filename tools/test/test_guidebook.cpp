#include "guidebook.h"
#include <cassert>
#include <cstdio>

// Uses the generated real article pack; writes only a caller-supplied temporary
// bookmark file. Navigation, fragments and command preview never need game state.
int main(int argc,char** argv)
{
    assert(argc==3);Guidebook g;assert(g.configure(argv[1],argv[2]));
    assert(g.entries.size()>10000);assert(g.id==0&&g.cursor==0);
    int console=g.find("Morrowind:Console"),quests=g.find("Morrowind:Quests");
    assert(console>0&&quests>0);assert(g.open(console));
    g.view.scroll.scroll=137;assert(g.open(quests));g.move(-1);
    assert(g.id==console&&g.restoreScroll&&g.scrollAfter==137);
    g.move(1);assert(g.id==quests);
    g.search("Balmora");assert(g.id==-1&&!g.links.empty());
    auto searchTarget=g.targets.front();assert(g.follow(searchTarget));
    g.move(-1);assert(g.id==-1&&g.query=="Balmora");
    assert(g.open(console));assert(g.parts>0);
    g.part=0;g.view.scroll.scroll=211;g.toggleBookmark();assert(g.saved.size()==1);
    g.bookmarks();assert(g.id==-2&&g.targets.size()==1);assert(g.follow(g.targets.front()));
    assert(g.id==console&&g.restoreScroll&&g.scrollAfter==211);
    assert(g.follow("command:player->AddItem \"gold_001\" 10"));
    assert(g.commandPreview&&g.command=="player->AddItem \"gold_001\" 10");
    g.commandTarget=1;assert(g.follow("command:GetLevel"));assert(g.commandTarget==0);
    // Item aliases must land on table entries, including legacy .27 headings.
    assert(g.open(g.find("Morrowind:Iron Sparksword")));assert(g.pendingByte>=0);
    assert(g.open(g.find("Bloodmoon:Haakon's Lucky Break")));assert(g.pendingByte>=0);
    assert(g.follow("guide:questitems"));assert(g.id==-6);
    assert(g.follow("Morrowind:Andasreth Propylon Index"));assert(g.pendingByte>=0);
    g.move(-1);assert(g.id==-6);
    for(const char* name:{"Andasreth","Berandas","Falasmaryon","Falensarano","Hlormaren","Indoranyon","Marandus","Rotheran","Telasero","Valenvaryon"})
        assert(g.open(g.find("Morrowind:"+std::string(name)+" Propylon Index"))&&g.pendingByte>=0);
    assert(g.open(g.find("Morrowind:Master Index (quest)")));
    const std::string journal="command:Journal \"MS_Master_Index\" 50";
    bool journalFound=false;for(const auto& target:g.targets)journalFound|=target==journal;
    assert(journalFound&&g.follow(journal));
    assert(g.commandPreview&&g.command=="Journal \"MS_Master_Index\" 50");
    assert(g.open(console));g.contents();assert(g.id==-4&&!g.targets.empty());
    assert(g.follow(g.targets.front()));assert(g.id==console&&g.pendingByte>=0);
    assert(g.follow("Morrowind:Console#Definitely_missing_source_section"));
    assert(g.status.find("Source section missing")!=std::string::npos);
    assert(g.follow("credits:074a86a23361cc9c8a8b7f89"));assert(g.id==-5&&!g.targets.empty());
    // This class deliberately has no command execution callback.
    assert(!g.follow("image:../../outside"));assert(!g.follow("OtherGame:Missing"));
    assert(!g.open(-2));assert(!g.open(2147483647));
    assert(Guidebook::normalize("Morrowind_Mod:AddItem")=="tes3mod:additem");
    g.scale=.58f;g.saveState();Guidebook restored;assert(restored.configure(argv[1],argv[2]));
    assert(restored.saved.size()==1&&restored.scale>.57f&&restored.scale<.59f);
    for(int i=0;i<80;i++)restored.home();assert(restored.history.size()==64);
    std::puts("Guidebook navigation, history, bookmarks, search, state and command-preview checks PASS");
    return 0;
}
