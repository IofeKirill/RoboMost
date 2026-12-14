#pragma once
#include "apply.hpp"
namespace update {
// Reserved exit codes 64...95 ask NSIS for the missing component groups.
// The second pass redetects the installation and validates it from scratch.
constexpr unsigned allGroups=95;
inline unsigned requestGroups(unsigned mask,const fs::path& root){
    unsigned flags=64;
    for(const auto& name:components(mask,root)){
        if(name=="spatial")flags|=1;
        if(name=="zm")flags|=2;
        if(name=="legacy")flags|=4;
        if(name=="arm")flags|=8;
        if(name=="host")flags|=16;
    }
    return flags;
}
}
