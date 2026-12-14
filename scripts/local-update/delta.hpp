#pragma once
#include "apply.hpp"
#include <map>
#include <set>
#include <sstream>
namespace update {
struct Change {std::string path,before,after,oldRow,newRow; unsigned any=0,all=0;};
#include "delta.h"
// The first local physics patch has the same desktop executable and a
// different 3D mat renderer. Accept only its exact, compiled-in inventory.
inline std::vector<Change> selectedChanges(unsigned mask, bool refresh=false) {
    std::vector<Change> changes;
    for(const auto& item:delta)
        if((!item.any || (item.any & mask)) && (mask & item.all)==item.all)
            changes.push_back(item);
    if (refresh) {
        bool known=false;
        for(auto& c:changes) {
            c.before=c.after;
            c.oldRow=c.newRow;
            if(c.path=="resources/simulator3d/app.js") {
                c.before="1ecf5131a1cecc72a5eb7d0d9ca97a367faa0475e1f42e673957b8fcda8a03fa";
                c.oldRow=R"({"path":"resources/simulator3d/app.js","size":4013012,"sha256":"1ecf5131a1cecc72a5eb7d0d9ca97a367faa0475e1f42e673957b8fcda8a03fa","module":"spatial"})";
                known=c.before!=c.after;
            }
        }
        if(!known) throw std::runtime_error("No renderer update for this selection");
    }
    return changes;
}
inline const Change *executableChange(){
    for(const auto &c:delta) if(c.path=="RoboMost.exe") return &c;
    return nullptr;
}
inline const char* ownership="distribution-manifest.json";
inline std::string readInventory(const fs::path& path) {
    checkPath(path);
    std::error_code ec;
    auto size=fs::file_size(path,ec);
    if(ec || !size || size>32*1024*1024) return {};
    std::string bytes(static_cast<size_t>(size),0);
    std::ifstream input(path,std::ios::binary);
    if(!input.read(bytes.data(),static_cast<std::streamsize>(bytes.size())) || input.peek()!=EOF)
        return {};
    return bytes;
}
// Older cumulative updates omit absent or modified files from the inventory.
// Accept an ordered subset of the trusted baseline only. Keep omissions for
// untouched files and add entries only for the files we are about to verify.
template<class Digest>
std::string deltaInventory(const fs::path& index,const fs::path& root,unsigned mask,
                           const std::string& expected,Digest digest,bool refresh=false) {
    if(!executableChange()) return {};
    const auto old=readInventory(root/ownership);
    if(old.empty()) return {};
    checkPath(index);
    if(digest(index)!=expected) throw std::runtime_error("Bad patch index");
    std::ifstream input(index,std::ios::binary);
    std::string header;
    if(!std::getline(input,header)) throw std::runtime_error("Bad header");
    header+=",\"selectedMask\":"+std::to_string(mask)+",\"files\":[";
    const auto ps=psStart+std::to_string(mask)+psEnd;
    size_t pos=0;
    if(old.compare(0,header.size(),header)==0) pos=header.size();
    else if(old.compare(0,ps.size(),ps)==0) pos=ps.size();
    else return {};
    const auto match=[&](const std::string& text){
        if(old.compare(pos,text.size(),text)!=0) return false;
        pos+=text.size();
        return true;
    };
    std::string line, result=header;
    result.reserve(old.size()+512);
    const auto changes=selectedChanges(mask,refresh);
    size_t found=0;
    bool consumed=false, written=false, hasExe=false;
    while(std::getline(input,line)){
        const auto a=line.find('\t'),b=line.find('\t',a+1),c=line.find('\t',b+1),d=line.find('\t',c+1);
        if(d==line.npos || !(a<b && b<c && c<d)) throw std::runtime_error("Bad row");
        unsigned any=std::stoul(line.substr(0,a)),all=std::stoul(line.substr(a+1,b-a-1));
        if(any && (!(mask&any)||(mask&all)!=all)) continue;
        const auto record=line.substr(d+1);
        const Change* replacement=nullptr;
        for(const auto& item:changes) if(line.compare(c+1,d-c-1,item.path)==0) {
            if(item.newRow!=record) throw std::runtime_error("Mismatched delta");
            replacement=&item;
            ++found;
            break;
        }
        const auto& prior=replacement?replacement->oldRow:record;
        const auto start=pos+(consumed?1:0);
        const bool present=!prior.empty() && (!consumed || (pos<old.size() && old[pos]==',')) &&
                           old.compare(start,prior.size(),prior)==0;
        if(present){
            consumed=true;
            pos=start+prior.size();
            if(replacement && replacement->path=="RoboMost.exe") hasExe=true;
        }
        if(present || replacement){
            if(written)result+=',';
            result+=record;
            written=true;
        }
    }
    if(!input.eof() || !hasExe || found!=changes.size() || !match("]}") || pos!=old.size()) return {};
    return result+"]}";
}
inline fs::path checkedFile(const fs::path& base,const std::string& name){
    auto path=base;
    checkPath(path);
    for(const auto& part:fs::u8path(name)) {
        if(part.has_root_path() || part==".." || part==".") throw std::runtime_error("Bad name");
        path/=part;
        checkPath(path);
    }
    return path;
}
struct ModifiedFile : std::runtime_error { ModifiedFile():std::runtime_error("Unexpected local file"){} };
template<class Digest>
void verifyInstalledDelta(const fs::path& root,bool current,Digest digest,Progress progress={},unsigned mask=~0u,bool refresh=false,bool restoreMissing=false) {
    const auto changes=selectedChanges(mask,refresh);
    size_t n=0;
    for(const auto& item:changes){
        auto path=checkedFile(root,item.path);
        // Restore only package-owned, absent assets. Never overwrite an
        // edited file or substitute the executable used to identify a build.
        if(!current && (restoreMissing || item.before.empty()) && item.path!="RoboMost.exe" && !fs::exists(path)){
            if(progress)progress(++n,changes.size());
            continue;
        }
        if(!fs::is_regular_file(path))throw ModifiedFile();
        const auto actual=digest(path);
        // An older renderer was shipped with the same verified desktop binary.
        const bool earlyRenderer=!current && item.path=="resources/simulator3d/app.js" &&
             item.before=="b0a3c216615ada517212db73891337f42a50dc78f7cbc74f44bdfebca57b0033" &&
             actual=="1ecf5131a1cecc72a5eb7d0d9ca97a367faa0475e1f42e673957b8fcda8a03fa";
        if(!earlyRenderer && actual!=(current || item.before.empty()?item.after:item.before))
            throw ModifiedFile();
        if(progress)progress(++n,changes.size());
    }
}
template<class Digest,class Validate>
void applyDelta(const fs::path& root,const fs::path& payload,const fs::path& backup,
                const std::string& inventory,Digest digest,Validate validate,Progress progress={},unsigned mask=~0u) {
    const auto changes=selectedChanges(mask);
    if(inventory.empty() || !executableChange()) throw std::runtime_error("No trusted delta");
    const auto core=payload/"core";
    std::set<fs::path> names;
    for(const auto& item:changes){
        auto source=checkedFile(core,item.path);
        if(!fs::is_regular_file(source) || digest(source)!=item.after)
            throw std::runtime_error("Invalid staged file");
        names.insert(fs::u8path(item.path));
    }
    const auto target=checkedFile(core,ownership);
    if(fs::exists(target)) throw std::runtime_error("Unexpected staged inventory");
    std::ofstream out(target,std::ios::binary);
    out.write(inventory.data(),inventory.size());
    out.close();
    if(!out) throw std::runtime_error("Unable to stage inventory");
    names.insert(ownership);
    apply(root,payload,0,backup,[&](){
        verifyInstalledDelta(root,true,digest,{},mask);
        return readInventory(root/ownership)==inventory && validate();
    },progress,&names);
}
} // namespace update
