#include "session.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>

namespace {
std::string shortText(std::string s,float width,float scale)
{
    if(uiTextWidth(s,scale)<=width)return s;
    while(!s.empty()&&uiTextWidth(s+"..",scale)>width)
    {size_t last=s.size()-1;while(last>0&&((unsigned char)s[last]&0xc0)==0x80)last--;s.erase(last);}
    return s+"..";
}
}

void Session::guidebookCommandFields()
{
    auto& g=guidebook;std::vector<std::string> words;std::string word;bool quoted=false;
    for(char c:g.command)
    {if(c=='"'){quoted=!quoted;continue;}if(!quoted&&(isspace((unsigned char)c)||c==',')){if(!word.empty()){words.push_back(word);word.clear();}}else word+=c;}
    if(!word.empty())words.push_back(word);if(words.empty())return;
    if(words.size()>13){g.commandResult="Use Edit for commands with more than twelve arguments.";return;}
    g.commandHead=words.front();g.arguments.assign(words.begin()+1,words.end());
    auto targetEnd=g.commandHead.find("->");
    if(targetEnd!=std::string::npos&&g.commandHead.substr(0,targetEnd).find(' ')!=std::string::npos)
        g.commandHead="\""+g.commandHead.substr(0,targetEnd)+"\""+g.commandHead.substr(targetEnd);
    std::string op=g.commandHead;auto arrow=op.find("->");if(arrow!=std::string::npos)op.erase(0,arrow+2);
    std::transform(op.begin(),op.end(),op.begin(),[](unsigned char c){return (char)tolower(c);});
    int required=scriptConsoleRequiredArgs(op);
    if(op=="coc"||op=="centeroncell")required=1;
    if(op=="coe"||op=="centeronexterior")required=2;
    if(required>=0&&required<=12)g.arguments.resize(std::max(g.arguments.size(),(size_t)required));
    g.numericArguments=scriptConsoleNumericArgs(op);g.argumentLabels.clear();
    for(size_t i=0;i<g.arguments.size();i++)
    {
        std::string value=g.arguments[i],label="Argument "+std::to_string(i+1);
        if(op=="additem"||op=="removeitem"||op=="getitemcount")label=i==0?"Item ID":"Count";
        else if(op=="journal"||op=="setjournalindex")label=i==0?"Quest ID":"Stage";
        else if(op=="coc"||op=="centeroncell")label="Cell name";
        else if(op=="setpos"||op=="setangle")label=i==0?"Axis (x, y, z)":"Value";
        if(value.find_first_of("<>{}[]")!=std::string::npos)value.clear();
        if((g.numericArguments&(1U<<i))&&!value.empty())
        {char* end=nullptr;double number=strtod(value.c_str(),&end);if(!end||*end||!std::isfinite(number))value.clear();}
        g.arguments[i]=value;g.argumentLabels.push_back(label);
    }
    g.commandForm=true;g.argumentPage=0;g.commandTarget=0;g.commandDefaultHead=g.commandHead;guidebookComposeCommand();
}

void Session::guidebookComposeCommand()
{
    auto& g=guidebook;g.command=g.commandHead;g.commandResult.clear();
    for(size_t i=0;i<g.arguments.size();i++)
    {
        auto value=g.arguments[i];
        if(value.empty()){g.command+=" <argument"+std::to_string(i+1)+">";continue;}
        // The engine's console parser handles quoted IDs/cell names. Literal
        // quotation marks are rejected rather than constructing a second command.
        if(value.find_first_of("\r\n\"")!=std::string::npos){g.command+=" <invalid argument>";continue;}
        bool number=!value.empty();char* end=nullptr;double numeric=strtod(value.c_str(),&end);number=end&&*end==0&&std::isfinite(numeric);
        if((g.numericArguments&(1U<<i))&&!number){g.command+=" <invalid number>";continue;}
        g.command+=" "+(number?value:"\""+value+"\"");
    }
}

void Session::openGuidebook()
{
    std::string folder="romfs:/guidebook";
    FILE* f=fopen((folder+"/index.tsv").c_str(),"rb");
    if(f)fclose(f);else
    {
        folder=std::string(dataDir)+"/guidebook";
        f=fopen((folder+"/index.tsv").c_str(),"rb");
        if(f)fclose(f);else folder="sdmc:/3ds/mw3ds/guidebook";
    }
    std::string state=autosavePath();state=state.substr(0,state.find_last_of('/'))+"/guidebook-bookmarks.txt";
    guidebook.configure(folder,state);
    closeScreen();openScreen(SCR_GUIDEBOOK);guideImageZoom=0;guideImageX=guideImageY=0;
}

void Session::drawGuidebookTop()
{
    UiSystemText font;
    uiRect(0,0,400,240,C2D_Color32(24,19,14,255));
    uiRect(0,0,400,28,C2D_Color32(45,34,23,255));
    uiText(14,5,.53f,col::header,"Mobile Guidebook");
    uiTextRight(386,9,.34f,col::textDim,"UESP · OFFLINE");
    uiText(14,35,.48f,col::header,shortText(guidebook.title,372,.48f));
    if(guidebook.commandPreview)
    {
        const std::string details=guidebook.commandResult.empty()?"COMMAND PREVIEW\n\n"+guidebook.command+"\n\nUse Edit to fill in arguments. Run sends one line to the MWScript console. Opening a documentation link never runs it.":"CONSOLE RESULT\n\n"+guidebook.commandResult;
        auto lines=uiWrap(details,366,.48f);
        for(size_t i=0;i<lines.size()&&i<10;i++)uiText(16,64+i*15,.48f,col::text,lines[i]);
        uiFrame(8,30,384,204);return;
    }
    bool imageShown=false;
    if(!guidebook.image.empty())
    {
        int w=guidebook.imageWidth,h=guidebook.imageHeight;
        if(w>0&&h>0)
        {
            float fit=std::min(372.0f/w,154.0f/h),zoom=fit*(1<<guideImageZoom);
            float dw=w*zoom,dh=h*zoom;
            float px=14+(372-dw)/2+guideImageX,py=61+(154-dh)/2+guideImageY;
            C2D_Flush();C3D_SetScissor(GPU_SCISSOR_NORMAL,25,14,179,386);
            imageShown=uiTransientArt(guidebook.root+"/images/"+guidebook.image.substr(0,2)+"/"+guidebook.image+".t3x",w,h,px,py,dw,dh);
            C2D_Flush();C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
            uiText(14,218,.32f,col::textDim,shortText(guidebook.imageCaption,372,.32f));
        }
    }
    if(!imageShown)
    {
        auto lines=uiWrap(guidebook.text.substr(0,900),372,.48f);
        for(size_t i=0;i<lines.size()&&i<9;i++)uiText(14,62+i*16,.48f,col::text,lines[i]);
        if(!guidebook.image.empty())uiText(14,215,.34f,col::textDim,"Image not downloaded yet; article remains readable.");
        else uiText(14,215,.34f,col::textDim,"Read and follow links on the touch screen below.");
    }
    uiFrame(8,30,384,204);
}

void Session::drawGuidebook()
{
    UiSystemText font;
    auto& g=guidebook;const UiInput& in=uiIn();
    uiRect(0,0,320,240,C2D_Color32(27,22,17,255));
    auto leave=[&](){g.remember();g.saveState();uiTransientArtFree();closeScreen();openScreen(SCR_GAMEMENU);};
    if(uiButton(3,3,36,25,"<")||(in.down&KEY_L)){g.move(-1);return;}
    if(uiButton(42,3,36,25,">")||(in.down&KEY_R)){g.move(1);return;}
    if(uiButton(81,3,64,25,"Home")){g.home();return;}
    if(uiButton(148,3,68,25,"Find")||(in.down&KEY_Y)){wantText=TEXT_GUIDE_SEARCH;return;}
    if(uiButton(219,3,98,25,"Menu")){leave();return;}
    if(in.down&KEY_B){if(g.commandPreview)g.commandPreview=false;else if(g.cursor>0)g.move(-1);else leave();return;}
    uiText(9,33,.37f,col::header,shortText(g.title,231,.37f));
    if(uiButton(246,31,67,20,"Index",false,g.id>0)){g.contents();return;}
    if(g.commandPreview)
    {
        uiPanel(5,52,310,148);uiText(13,59,.45f,col::header,"Console command");
        if(uiButton(202,55,103,22,g.commandTarget==1?"Player":g.commandTarget==2?"Aimed":"As written"))
        {
            if(!g.commandForm)guidebookCommandFields();
            if(g.commandForm)
            {
                int next=(g.commandTarget+1)%3;
                bool aimed=lastWorldTarget>=0&&lastWorldTarget<(int)w.refs.size()&&w.active(lastWorldTarget);
                if(next==2&&!aimed)next=0;
                std::string op=g.commandHead;auto arrow=op.find("->");if(arrow!=std::string::npos)op.erase(0,arrow+2);
                g.commandHead=next==1?"player->"+op:next==2?"\""+w.refs[lastWorldTarget].id+"\"->"+op:g.commandDefaultHead;
                g.commandTarget=next;guidebookComposeCommand();
            }
            return;
        }
        if(g.commandForm)
        {
            int first=g.argumentPage*3;
            for(int i=first;i<(int)g.arguments.size()&&i<first+3;i++)
            {
                float y=83+(i-first)*23;
                uiText(13,y+4,.34f,col::header,shortText(g.argumentLabels[i],111,.34f));
                if(uiButton(127,y,178,22,shortText(g.arguments[i].empty()?"Tap to fill":g.arguments[i],165,.38f)))
                {g.editArgument=i;wantText=TEXT_GUIDE_ARGUMENT;return;}
            }
            if(g.arguments.empty())uiText(14,97,.40f,col::text,"This command has no required arguments.");
            if(g.arguments.size()>3&&uiButton(239,148,66,21,"More"))g.argumentPage=(g.argumentPage+1)%((g.arguments.size()+2)/3);
        }
        else {UiScroll preview;uiTextBox(preview,10,81,298,66,g.command,.48f,false);}
        uiText(13,153,.34f,col::textDim,"Fill arguments; then tap Run.");
        if(uiButton(10,172,70,27,g.commandForm?"Preview":"Fields")){if(g.commandForm)g.commandForm=false;else guidebookCommandFields();return;}
        if(uiButton(85,172,70,27,"Edit")){wantText=TEXT_GUIDE_COMMAND;return;}
        if(uiButton(160,172,70,27,"Run"))
        {
            if(g.command.size()>240)g.commandResult="Command exceeds 240 characters. Edit its arguments.";
            else if(g.command.empty()||g.command.find_first_of("\r\n")!=std::string::npos||g.command.find_first_of("<{}[]")!=std::string::npos)
                g.commandResult="Fill in placeholders; run one console line at a time.";
            else
            {
                int oldMode=consoleLuaMode;consoleLuaMode=0;
                g.commandResult=executeConsoleCapture(g.command);
                consoleLuaMode=oldMode;
                if(g.commandResult.empty())g.commandResult="Command submitted. Check the console for details.";
            }
        }
        if(uiButton(235,172,73,27,"Cancel"))g.commandPreview=false;
        uiText(9,208,.34f,col::text,shortText(g.commandResult,300,.34f));return;
    }
    const float areaY=51,areaH=141,areaW=290;
    bool reset=g.view.revision!=g.revision;
    int hit=uiLinkTextBox(g.view,g.revision,4,areaY,areaW,areaH,g.text,g.links,g.scale,true,true);
    if(reset)
    {
        if(g.pendingByte>=0)
        {for(auto& word:g.view.words)if((int)word.offset>=g.pendingByte){g.view.scroll.scroll=word.y;break;}g.pendingByte=-1;}
        if(g.restoreScroll){g.view.scroll.scroll=g.scrollAfter;g.restoreScroll=false;}
    }
    float maxScroll=std::max(0.0f,g.view.height-areaH);
    if(!in.touching)guideRailDrag=false;
    if(in.touching&&in.touchX>=296&&in.touchX<320&&in.touchY>=areaY&&in.touchY<areaY+areaH)guideRailDrag=true;
    if(guideRailDrag&&in.touching)g.view.scroll.scroll=std::max(0.0f,std::min(maxScroll,(in.touchY-areaY)/areaH*maxScroll));
    uiRect(301,areaY,8,areaH,col::panelLight);uiFrame(297,areaY,18,areaH);
    float thumb=std::max(17.0f,areaH*areaH/std::max(areaH,g.view.height));
    float ty=areaY+(maxScroll>0?g.view.scroll.scroll/maxScroll*(areaH-thumb):0);
    uiRect(300,ty,10,thumb,col::header);
    if(hit>=0&&hit<(int)g.targets.size())
    {g.follow(g.targets[hit]);guideImageZoom=0;guideImageX=guideImageY=0;return;}
    if(uiButton(4,198,43,25,"Prev",false,g.id>0&&g.part>0)){g.open(g.id,g.part-1);return;}
    if(uiButton(50,198,43,25,"Next",false,g.id>0&&g.part+1<g.parts)){g.open(g.id,g.part+1);return;}
    if(uiButton(96,198,26,25,"-")){g.scale=std::max(.40f,g.scale-.04f);g.revision++;g.saveState();}
    if(uiButton(125,198,26,25,"+")){g.scale=std::min(.62f,g.scale+.04f);g.revision++;g.saveState();}
    if(uiButton(154,198,66,25,"Save",false,g.id>0))g.toggleBookmark();
    if(uiButton(223,198,91,25,"Saved")){g.bookmarks();return;}
    if(!g.image.empty()&&(in.down&KEY_X)){guideImageZoom=(guideImageZoom+1)%4;guideImageX=guideImageY=0;}
    if(!g.image.empty()&&guideImageZoom>0)
    {
        if(in.held&KEY_CPAD_LEFT)guideImageX+=4;if(in.held&KEY_CPAD_RIGHT)guideImageX-=4;
        if(in.held&KEY_CPAD_UP)guideImageY+=4;if(in.held&KEY_CPAD_DOWN)guideImageY-=4;
        if(g.imageWidth>0&&g.imageHeight>0)
        {
            float z=std::min(372.0f/g.imageWidth,154.0f/g.imageHeight)*(1<<guideImageZoom);
            float mx=std::max(0.0f,(g.imageWidth*z-372)/2),my=std::max(0.0f,(g.imageHeight*z-154)/2);
            guideImageX=std::max(-mx,std::min(mx,guideImageX));guideImageY=std::max(-my,std::min(my,guideImageY));
        }
    }
    std::string footer=g.status.empty()?"Part "+std::to_string(g.part+1)+"/"+std::to_string(g.parts)+" · X: image zoom · C-pad: pan":g.status;
    uiText(8,226,.32f,col::textDim,shortText(footer,304,.32f));
}
