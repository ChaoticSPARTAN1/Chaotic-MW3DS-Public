#include "guidebook.h"
#include "cJSON.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
std::string read(const std::string& path,size_t limit=196608)
{
    FILE* f=fopen(path.c_str(),"rb");if(!f)return {};
    fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
    if(n<0||(size_t)n>limit){fclose(f);return {};}
    std::string s(n,'\0');bool ok=fread(s.data(),1,n,f)==(size_t)n;fclose(f);return ok?s:std::string();
}
std::string str(cJSON* obj,const char* key){auto v=cJSON_GetObjectItemCaseSensitive(obj,key);return cJSON_IsString(v)?v->valuestring:"";}
int num(cJSON* obj,const char* key,int fallback=0){auto v=cJSON_GetObjectItemCaseSensitive(obj,key);return cJSON_IsNumber(v)?v->valueint:fallback;}
std::string pagePath(const Guidebook& g,int id,const std::string& tail)
{char name[80];snprintf(name,sizeof(name),"/pages/%02x/%d%s",id%64,id,tail.c_str());return g.root+name;}
void addLink(Guidebook& g,const std::string& label,const std::string& target)
{size_t at=g.text.size();g.text+=label;g.links.push_back({at,g.text.size(),(int)g.targets.size()});g.targets.push_back(target);}
}

std::string Guidebook::normalize(std::string value)
{
    std::replace(value.begin(),value.end(),'_',' ');
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return (char)std::tolower(c);});
    if(value.rfind("morrowind mod:",0)==0)value="tes3mod:"+value.substr(14);
    if(value.rfind("morrowindmod:",0)==0)value="tes3mod:"+value.substr(13);
    return value;
}
int Guidebook::find(const std::string& value)const
{auto at=byTitle.find(normalize(value));return at==byTitle.end()?0:at->second;}
void Guidebook::resetView(){revision++;view=UiLinkText();pendingByte=-1;restoreScroll=false;commandPreview=false;image.clear();imageCaption.clear();imageWidth=imageHeight=0;}
bool Guidebook::configure(const std::string& folder,const std::string& state)
{
    if(root==folder&&loaded)return true;
    root=folder;statePath=state;entries.clear();byTitle.clear();history.clear();saved.clear();cursor=-1;
    FILE* f=fopen((root+"/index.tsv").c_str(),"rb");
    if(f){char line[2048];while(entries.size()<40000&&fgets(line,sizeof(line),f))
    {
        char* a=strchr(line,'\t');if(!a)continue;*a++=0;
        char* b=strchr(a,'\t');if(!b)continue;*b++=0;
        char* c=strchr(b,'\t');if(!c)continue;*c++=0;
        Entry e;e.id=atoi(line);e.title=a;e.parts=atoi(b);e.ns=atoi(c);
        if(char* d=strchr(c,'\t'))
        {
            char* anchor=strchr(d+1,'\t');e.canonical=atoi(d+1);
            if(anchor){e.anchor=anchor+1;while(!e.anchor.empty()&&(e.anchor.back()=='\n'||e.anchor.back()=='\r'))e.anchor.pop_back();}
        }
        if(e.id<=0||e.title.empty())continue;
        byTitle[normalize(e.title)]=e.id;entries.push_back(e);
    }fclose(f);}
    loaded=!entries.empty();
    f=fopen(statePath.c_str(),"rb");
    if(f){char line[96];while(saved.size()<128&&fgets(line,sizeof(line),f))
    {float font=0;if(sscanf(line,"font %f",&font)==1&&std::isfinite(font))scale=std::max(.40f,std::min(.62f,font));
     Location l;if(sscanf(line,"%d %d %f",&l.id,&l.part,&l.scroll)==3&&l.id>0&&l.part>=0&&std::isfinite(l.scroll))saved.push_back(l);}fclose(f);}
    home();return loaded;
}
void Guidebook::remember()
{
    if(cursor>=0&&cursor<(int)history.size()&&history[cursor].id==id&&history[cursor].part==part)history[cursor].scroll=view.scroll.scroll;
}
void Guidebook::home(bool record)
{
    if(record)remember();id=0;part=0;parts=1;title="Mobile Guidebook";status.clear();resetView();text="MORROWIND · TRIBUNAL · BLOODMOON\n\n";links.clear();targets.clear();
    if(!loaded){text+="Guidebook content is not installed.\nInstall the offline guidebook pack in:\n"+root+"\n\nThe game stays paused. Use Menu to return.";return;}
    const char* names[]={"guide:questitems","Morrowind:Propylon Indices","Morrowind:Morrowind","Tribunal:Tribunal","Bloodmoon:Bloodmoon","Morrowind:Quests","Morrowind:Items","Morrowind:People","Morrowind:Places","Morrowind:Console","Tes3Mod:Scripting","Tes3Mod:Alphabetical Function List","Morrowind:Plugins"};
    const char* labels[]={"Quest item locations","Propylon Indices - all 10 locations","Morrowind - Main Guide","Tribunal - Expansion Guide","Bloodmoon - Expansion Guide","Quests & Walkthroughs","Items & Equipment","People & Creatures","Cities & Places","Console Commands","Scripting Reference","All Script Functions","Official Plugins"};
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){addLink(*this,labels[i],names[i]);text+="\n\n";}
    text+="Find searches "+std::to_string(entries.size())+" article titles.\nTouch a link to follow it. L/R: history. B: back.\nUse the rail to scroll. -/+: reading size.\n\nText: UESP contributors, CC BY-SA 2.5.\nEvery article includes its revision, source and author history. Image rights are recorded separately.";
    if(record){history.resize(cursor+1);history.push_back({0,0,0});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
bool Guidebook::open(int pageId,int fragment,const std::string& anchor,bool record)
{
    auto entry=std::find_if(entries.begin(),entries.end(),[pageId](const Entry& e){return e.id==pageId;});
    if(entry==entries.end()){status="That link is outside this guidebook's scope.";return false;}
    if(entry->canonical>0)
    {
        if(entry->canonical==pageId){status="Invalid article redirect.";return false;}
        return open(entry->canonical,fragment,anchor.empty()?entry->anchor:anchor,record);
    }
    if(record)remember();
    int byte=-1;bool missingAnchor=false;
    if(!anchor.empty())
    {
        auto raw=read(pagePath(*this,pageId,"-nav.json"));auto doc=cJSON_Parse(raw.c_str());
        auto dest=cJSON_GetObjectItemCaseSensitive(doc,anchor.c_str());
        if(!dest){std::string underscored=anchor;std::replace(underscored.begin(),underscored.end(),' ','_');dest=cJSON_GetObjectItemCaseSensitive(doc,underscored.c_str());}
        if(dest){fragment=num(dest,"part");byte=num(dest,"offset");}else missingAnchor=true;cJSON_Delete(doc);
    }
    fragment=std::max(0,std::min(fragment,std::max(0,entry->parts-1)));
    auto raw=read(pagePath(*this,pageId,"-"+std::to_string(fragment)+".json"));
    cJSON* doc=cJSON_Parse(raw.c_str());
    if(!doc){status=entry->parts==0?"This article has not been downloaded yet.":"This article fragment is missing or too large.";return false;}
    resetView();id=pageId;part=fragment;parts=std::max(1,num(doc,"parts",entry->parts));title=entry->title;text=str(doc,"text");source=str(doc,"source");historyUrl=str(doc,"history");links.clear();targets.clear();status.clear();
    auto list=cJSON_GetObjectItemCaseSensitive(doc,"links");cJSON* link=nullptr;
    cJSON_ArrayForEach(link,list)
    {
        int a=num(link,"begin",-1),b=num(link,"end",-1);
        if(a<0||b<=a||b>(int)text.size()||links.size()>=8192)continue;
        links.push_back({(size_t)a,(size_t)b,(int)targets.size()});targets.push_back(str(link,"target"));
    }
    cJSON_Delete(doc);pendingByte=byte;
    if(missingAnchor)status="Source section missing; showing the article instead.";
    if(record){history.resize(cursor+1);history.push_back({id,part,0});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
    return true;
}
bool Guidebook::follow(const std::string& target)
{
    if(target=="guide:questitems"){questItems();return true;}
    if(target.rfind("credits:",0)==0){imageCredits(target.substr(8));return true;}
    if(target.rfind("bookmark:",0)==0)
    {
        int index=atoi(target.c_str()+9);if(index<0||index>=(int)saved.size())return false;
        auto loc=saved[index];if(!open(loc.id,loc.part))return false;
        restoreScroll=true;scrollAfter=loc.scroll;return true;
    }
    if(target.rfind("command:",0)==0){command=target.substr(8,240);commandPreview=true;commandForm=false;commandTarget=0;commandResult.clear();return true;}
    if(target.rfind("image:",0)==0)
    {
        std::string key=target.substr(6);
        if(key.size()!=24||key.find_first_not_of("0123456789abcdef")!=std::string::npos)return false;
        image=key;imageCaption="Image: "+key;
        auto data=read(root+"/images/"+key.substr(0,2)+"/"+key+".json",16384);
        auto meta=cJSON_Parse(data.c_str());imageWidth=num(meta,"width");imageHeight=num(meta,"height");
        if(meta)imageCaption=str(meta,"title")+" · "+str(meta,"license");cJSON_Delete(meta);
        status="Image opens on the top screen. X: zoom; C-pad: pan.";return true;
    }
    if(target.rfind("external:",0)==0){externalLink(target.substr(9));return true;}
    auto hash=target.find('#');auto name=target.substr(0,hash);
    int dest=name.empty()?id:find(name);
    if(!dest){status="Outside the offline scope: "+target;return false;}
    return open(dest,0,hash==std::string::npos?"":target.substr(hash+1));
}
void Guidebook::move(int delta)
{
    int to=cursor+delta;if(to<0||to>=(int)history.size())return;
    remember();Location location=history[to];cursor=to;
    if(location.id==0)home(false);else if(location.id==-1)search(location.value,false);
    else if(location.id==-2)bookmarks(false);else if(location.id==-3)externalLink(location.value,false);
    else if(location.id==-4)contents(atoi(location.value.c_str()),false);else if(location.id==-5)imageCredits(location.value,false);else if(location.id==-6)questItems(false);else open(location.id,location.part,"",false);
    scrollAfter=location.scroll;restoreScroll=true;
}
void Guidebook::search(const std::string& value,bool record)
{
    if(record)remember();resetView();title="Find articles";query=value;id=-1;text="Search: "+value+"\n\n";links.clear();targets.clear();parts=1;part=0;
    auto needle=normalize(value);int total=0;
    for(auto& e:entries)if(normalize(e.title).find(needle)!=std::string::npos)
    {if(total++<150){addLink(*this,e.title,e.title);text+="\n\n";}}
    status=std::to_string(total)+" matches"+(total>150?". Refine your search to show more.":"");
    if(record){history.resize(cursor+1);history.push_back({-1,0,0,value});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
void Guidebook::bookmarks(bool record)
{
    if(record)remember();resetView();title="Saved pages";id=-2;text="Your saved articles\n\n";links.clear();targets.clear();parts=1;part=0;
    for(size_t i=0;i<saved.size();i++)for(auto& e:entries)if(e.id==saved[i].id){addLink(*this,e.title,"bookmark:"+std::to_string(i));text+="\n\n";break;}
    if(saved.empty())text+="Open an article and tap Save.\nBookmarks are kept separately from game saves.";
    if(record){history.resize(cursor+1);history.push_back({-2,0,0});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
void Guidebook::questItems(bool record)
{
    if(record)remember();resetView();id=-6;part=0;parts=1;title="Quest item locations";text="PROPYLON INDICES\n\n";links.clear();targets.clear();status.clear();
    addLink(*this,"All ten locations, directions and map","Morrowind:Propylon Indices");text+="\n\n";
    const char* indices[]={"Andasreth","Berandas","Falasmaryon","Falensarano","Hlormaren","Indoranyon","Marandus","Rotheran","Telasero","Valenvaryon"};
    for(const char* name:indices){addLink(*this,name,"Morrowind:"+std::string(name)+" Propylon Index");text+="\n\n";}
    addLink(*this,"Master Index quest and plugin details","Morrowind:Master Index (quest)");text+="\n\n";
    addLink(*this,"Propylon travel and chamber connections","Morrowind:Propylon Chamber");text+="\n\nQUEST ITEM REFERENCES\n\n";
    const char* games[]={"Morrowind","Tribunal","Bloodmoon"};
    for(const char* game:games){addLink(*this,std::string(game)+" quest items",std::string(game)+":Quest Items");text+="\n\n";}
    text+="Follow item and location links for the original UESP directions. Locations and plugin-dependent differences are preserved in the articles.";
    if(record){history.resize(cursor+1);history.push_back({-6,0,0});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
void Guidebook::toggleBookmark()
{
    if(id<=0)return;auto at=std::find_if(saved.begin(),saved.end(),[this](const Location& l){return l.id==id;});
    if(at!=saved.end()){saved.erase(at);status="Bookmark removed.";}
    else if(saved.size()<128){saved.push_back({id,part,view.scroll.scroll});status="Article saved.";}
    else status="The 128 saved-page slots are full.";
    saveState();
}
void Guidebook::contents(int pageId,bool record)
{
    if(pageId<=0)pageId=id;if(pageId<=0)return;
    auto entry=std::find_if(entries.begin(),entries.end(),[pageId](const Entry& e){return e.id==pageId;});
    if(entry==entries.end())return;
    auto raw=read(pagePath(*this,pageId,"-contents.json"));auto doc=cJSON_Parse(raw.c_str());
    if(record)remember();resetView();id=-4;part=0;parts=1;title="On this page";text=entry->title+"\n\n";links.clear();targets.clear();
    cJSON* section=nullptr;cJSON_ArrayForEach(section,doc)
    {addLink(*this,str(section,"label"),entry->title+"#"+str(section,"anchor"));text+="\n\n";}
    cJSON_Delete(doc);if(links.empty())text+="This article has no section headings.";
    if(record){history.resize(cursor+1);history.push_back({-4,0,0,std::to_string(pageId)});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
void Guidebook::externalLink(const std::string& url,bool record)
{
    if(record)remember();resetView();id=-3;part=0;parts=1;title="Source link";
    text="This address is outside the downloaded guide.\n\n"+url+"\n\nOpen it on your PC to see the original page, author history or license.\n\nBack returns to your article; Home opens the guide's main page.";
    links.clear();targets.clear();status.clear();
    if(record){history.resize(cursor+1);history.push_back({-3,0,0,url});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
void Guidebook::saveState()const
{FILE* f=fopen(statePath.c_str(),"wb");if(!f)return;fprintf(f,"font %.2f\n",scale);for(auto& l:saved)fprintf(f,"%d %d %.0f\n",l.id,l.part,l.scroll);fclose(f);}

void Guidebook::imageCredits(const std::string& key,bool record)
{
    if(key.size()!=24||key.find_first_not_of("0123456789abcdef")!=std::string::npos)return;
    auto raw=read(root+"/images/"+key.substr(0,2)+"/"+key+".json",16384);auto doc=cJSON_Parse(raw.c_str());
    if(record)remember();resetView();id=-5;part=0;parts=1;title="Image credits";text.clear();links.clear();targets.clear();
    if(doc)
    {
        text=str(doc,"title")+"\n\nAuthor / credit: "+str(doc,"author")+"\n\nLicense / terms: "+str(doc,"license")+"\n\n"+str(doc,"scope")+"\n\n";
        addLink(*this,"Source image description","external:"+str(doc,"source"));text+="\n\n";
        std::string license=str(doc,"licenseUrl");if(!license.empty())addLink(*this,"License details","external:"+license);
    }
    else text="This image is not in the local media pack. Its source rights metadata has not been installed.";
    cJSON_Delete(doc);if(record){history.resize(cursor+1);history.push_back({-5,0,0,key});if(history.size()>64)history.erase(history.begin());cursor=(int)history.size()-1;}
}
