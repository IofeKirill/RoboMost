#pragma once
#include "apply.hpp"
#include <sstream>
#include <map>
// Only claim files that match this release. Enumerate the staged groups once
// instead of probing every group on disk for every path in the full plan.
namespace update {
template<class Digest>
std::set<fs::path> buildInventory(const fs::path& index, const fs::path& root, const fs::path& payload,
                    unsigned mask, const std::string &expected, Digest digest,Progress progress={},
                    const std::set<std::string>* only=nullptr) {
    checkPath(index);
    checkPath(root);
    checkPath(payload);
    if(digest(index)!=expected)throw std::runtime_error("Bad patch index");
    std::ifstream input(index,std::ios::binary);
    std::string header,line;
    if(!std::getline(input,header))throw std::runtime_error("Missing header");
    struct Record {std::string hash,path,encoded;};
    std::vector<Record> rows;
    while(std::getline(input,line)){
        std::istringstream s(line);
        std::string any,all,sha,path,record;
        if(!std::getline(s,any,'\t') || !std::getline(s,all,'\t') ||
           !std::getline(s,sha,'\t') || !std::getline(s,path,'\t') || !std::getline(s,record))
            throw std::runtime_error("Malformed index");
        unsigned bits=std::stoul(any),required=std::stoul(all);
        if(bits&&(!(bits&mask)||(required&mask)!=required))continue;
        rows.push_back({std::move(sha),std::move(path),std::move(record)});
    }
    if(!input.eof())throw std::runtime_error("Bad patch index");
    std::map<std::string,fs::path> staged;
    for(const auto& part:components(only?0:mask,root)){
        auto dir=payload/part;
        checkPath(dir);
        for(const auto& entry:fs::recursive_directory_iterator(dir)){
            checkPath(entry.path());
            if(!entry.is_regular_file()) continue;
            const auto rel=entry.path().lexically_relative(dir).generic_u8string();
            if(only && !only->count(rel)) continue;
            if(!staged.emplace(rel,entry.path()).second) throw std::runtime_error("Duplicate staged file");
        }
    }
    const auto target=payload/"core/distribution-manifest.json";
    checkPath(target);
    std::ofstream out(target,std::ios::binary);
    out<<header<<",\"selectedMask\":"<<mask<<",\"files\":[";
    bool first=true,hasExe=false;
    std::set<fs::path> selected;
    size_t n=0;
    for(const auto &row:rows){
        if(progress)progress(n++,rows.size());
        fs::path file=root;
        for(const auto& name:fs::u8path(row.path)){
            if(name.has_root_path()||name=="."||name=="..")throw std::runtime_error("Bad path");
            file/=name;checkPath(file);
        }
        const auto supplied=staged.find(row.path);
        if(supplied!=staged.end()){
            if(digest(supplied->second)!=row.hash)throw std::runtime_error("Corrupt staged file");
            selected.insert(fs::u8path(row.path));
        } else if(!fs::is_regular_file(file)||digest(file)!=row.hash)continue;
        if(row.path=="RoboMost.exe")hasExe=true;
        if(!first)out<<',';
        out<<row.encoded;first=false;
    }
    if(progress)progress(rows.size(),rows.size());
    out<<"]}";out.close();
    if(!hasExe||!out || (only && selected.size()!=only->size()))throw std::runtime_error("Patch inventory");
    selected.insert("distribution-manifest.json");
    return selected;
}
}
