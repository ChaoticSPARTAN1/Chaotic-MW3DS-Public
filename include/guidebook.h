#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include "ui.h"

// A data-only offline document browser. Article content can never execute code
// by navigating: command links open an editable preview handled by Session.
struct Guidebook
{
    struct Entry { int id=0, parts=0, ns=0, canonical=0; std::string title,anchor; };
    struct Location { int id=0, part=0; float scroll=0; std::string value; };
    std::string root, statePath, title="Mobile Guidebook", text, status, query;
    std::string command, commandResult, image, imageCaption, source, historyUrl;
    std::string commandHead, commandDefaultHead;
    std::vector<std::string> arguments, argumentLabels;
    int editArgument=-1, argumentPage=0, commandTarget=0;
    unsigned numericArguments=0;
    bool commandForm=false;
    int imageWidth=0, imageHeight=0;
    std::vector<Entry> entries;
    std::unordered_map<std::string,int> byTitle;
    std::vector<std::string> targets;
    std::vector<UiLink> links;
    std::vector<Location> history, saved;
    int cursor=-1, id=0, part=0, parts=1, pendingByte=-1;
    bool loaded=false, commandPreview=false, restoreScroll=false;
    float scrollAfter=0, scale=.46f;
    long revision=0;
    UiLinkText view;
    bool configure(const std::string& folder, const std::string& state);
    void home(bool record=true);
    bool open(int pageId,int fragment=0,const std::string& anchor="",bool record=true);
    bool follow(const std::string& target);
    void move(int delta);
    void remember();
    void search(const std::string& value,bool record=true);
    void bookmarks(bool record=true);
    void contents(int page=0,bool record=true);
    void questItems(bool record=true);
    void externalLink(const std::string& url,bool record=true);
    void imageCredits(const std::string& key,bool record=true);
    void toggleBookmark();
    void saveState() const;
    void resetView();
    int find(const std::string& value) const;
    static std::string normalize(std::string value);
};
