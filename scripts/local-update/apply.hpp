#pragma once
#include <filesystem>
#include <functional>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <set>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#endif

namespace update {
namespace fs = std::filesystem;
using Progress = std::function<void(size_t, size_t)>;
inline void checkPath(const fs::path& path) {
#ifdef _WIN32
    DWORD attributes=GetFileAttributesW(path.c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Linked destination");
#else
    if(fs::is_symlink(path)) throw std::runtime_error("Linked destination");
#endif
}
inline std::vector<std::string> components(unsigned mask, const fs::path& root) {
    std::vector<std::string> names{"core"};
    if(mask & (8|2048)) names.emplace_back("spatial");
    if(mask & (128|256|512|2048)) {
        if(!fs::exists(root/"toolchains/e6/bin/arm-none-eabi-gcc.exe")) names.emplace_back("arm");
        if(!fs::exists(root/"toolchains/desktop/bin/g++.exe")) names.emplace_back("host");
        if(!fs::exists(root/"runtime/zmrobo/e6c/sdk/JMLib.c")) names.emplace_back("legacy");
        names.emplace_back("zm");
    }
    return names;
}
struct File {
    fs::path source, relative;
    bool saved=false, installed=false;
};
inline void apply(const fs::path& root, const fs::path& payload, unsigned mask,
                  const fs::path& backup, const std::function<bool()>& validate,
                  Progress progress={}, const std::set<fs::path>* filter=nullptr) {
    checkPath(root);
    std::vector<File> files;
    for(const auto& part:components(mask,root)){
        const auto group=payload/part;
        checkPath(group);
        for(auto& entry:fs::recursive_directory_iterator(group)){
            checkPath(entry.path());
            if(!entry.is_regular_file()) continue;
            const auto rel=entry.path().lexically_relative(group);
            if(filter && !filter->count(rel)) continue;
            auto dst=root;
            for(const auto& name:rel){
                if(name==".." || name=="." || name.has_root_path()) throw std::runtime_error("Invalid name");
                dst/=name;
                checkPath(dst);
            }
            if(fs::exists(dst)&&!fs::is_regular_file(dst)) throw std::runtime_error("Expected file");
            files.push_back({entry.path(),rel});
        }
    }
    std::sort(files.begin(),files.end(),[](auto& a,auto& b){
        return a.relative.native()<b.relative.native();
    });
    for(size_t i=1;i<files.size();++i)
        if(files[i].relative==files[i-1].relative) throw std::runtime_error("Duplicate file");
    if(filter && files.size()!=filter->size()) throw std::runtime_error("Incomplete patch");
    checkPath(backup);
    if(!fs::create_directory(backup)) throw std::runtime_error("Backup directory exists");
    const auto temp=backup/".incoming";
    try {
        size_t count=0;
        if(progress)progress(0,files.size());
        for(auto& file:files){
            const auto dest=root/file.relative, old=backup/file.relative;
            fs::create_directories(dest.parent_path());
            fs::copy_file(file.source,temp);
            if(fs::file_size(temp)!=fs::file_size(file.source)) throw std::runtime_error("Short copy");
            if(fs::exists(dest)){
                fs::create_directories(old.parent_path());
                fs::rename(dest,old);
                file.saved=true;
            }
            fs::rename(temp,dest);
            file.installed=true;
            if(progress)progress(++count,files.size());
        }
        if(!validate()) throw std::runtime_error("Startup check failed");
    } catch(...) {
        std::error_code ec;
        for(auto i=files.rbegin();i!=files.rend();++i){
            const auto dest=root/i->relative;
            if(i->installed) fs::remove(dest,ec);
            if(i->saved && !fs::exists(dest,ec)) fs::rename(backup/i->relative,dest,ec);
        }
        fs::remove(temp,ec);
        throw;
    }
}
}
