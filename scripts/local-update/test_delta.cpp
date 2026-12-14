#include "apply.hpp"
#include "delta.hpp"
#include "version.h"
#include "groups.hpp"
#include "inventory.hpp"
#include "compatibility.hpp"
#include <cassert>
#include <chrono>
#include <openssl/evp.h>
#include <memory>
#include <iomanip>
#include <array>
using namespace update;
static std::string digest(const fs::path& f){
    std::ifstream input(f,std::ios::binary);
    std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> hash(EVP_MD_CTX_new(),EVP_MD_CTX_free);
    EVP_DigestInit_ex(hash.get(),EVP_sha256(),nullptr);
    std::array<char,65536> bytes;
    while(input){input.read(bytes.data(),bytes.size());EVP_DigestUpdate(hash.get(),bytes.data(),input.gcount());}
    unsigned char result[32];EVP_DigestFinal_ex(hash.get(),result,nullptr);
    std::ostringstream s;
    for(auto byte:result)s<<std::hex<<std::setfill('0')<<std::setw(2)<<int(byte);
    return s.str();
}
static void write(const fs::path& path,const std::string& data){
    fs::create_directories(path.parent_path());
    assert(!fs::exists(path));
    std::ofstream out(path,std::ios::binary);
    out<<data;
    out.close();
    assert(out);
}
int main(int argc,char **argv){
    assert(argc==7);
    const auto index=fs::absolute(argv[1]);
    const auto root=fs::absolute(argv[2]);
    const auto payload=fs::absolute(argv[3]);
    const unsigned mask=std::stoul(argv[4]);
    std::string mode(argv[5]);
    const bool refresh=mode.rfind("refresh-",0)==0;
    if(refresh)mode.erase(0,8);
    const auto changes=selectedChanges(mask,refresh);
    const auto expected=fs::absolute(argv[6]);
    const auto backup=root/"backup";
    const auto start=std::chrono::steady_clock::now();
    if(mode=="groups"){
        assert(requestGroups(64,root)==64 && requestGroups(1024,root)==64);
        assert(requestGroups(13312,root)==64 && requestGroups(14336,root)==95 && requestGroups(8,root)==65);
        assert(requestGroups(128,root)==94 && requestGroups(32760,root)==95);
        write(root/"toolchains/e6/bin/arm-none-eabi-gcc.exe","existing");
        assert(requestGroups(128,root)==86);
        write(root/"toolchains/desktop/bin/g++.exe","existing");
        write(root/"runtime/zmrobo/e6c/sdk/JMLib.c","existing");
        assert(requestGroups(128,root)==66 && requestGroups(32760,root)==67);
        std::cout<<"group selection OK\n";
        return 0;
    }
    const auto now=[&](){return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now()-start).count();};
    std::set<fs::path> inputs;
    const auto reader=[&](const fs::path& f){
        inputs.insert(f);
        return digest(f);
    };
    if(mode=="cumulative" || mode=="reindex" || mode=="reindex-fail" || mode=="corrupt"){
        assert(validSelection(mask) && !validSelection(0) && !validSelection(32761) && !validSelection(32768));
        assert(!cumulativeBaseline("") && !cumulativeBaseline(std::string(64,'a')) && !cumulativeBaseline(NEW_SHA));
        const auto installed=digest(root/"RoboMost.exe");
        const bool recent=installed==executableChange()->before;
        assert(recent==(mode=="reindex" || mode=="reindex-fail"));
        std::set<std::string> only;
        if(recent){
            assert(deltaInventory(index,root,mask,INDEX_SHA,digest).empty());
            verifyInstalledDelta(root,false,digest,{},mask,false,true);
            for(const auto& item:changes)only.insert(item.path);
        }else assert(cumulativeBaseline(installed));
        if(mode=="corrupt"){
            try{buildInventory(index,root,payload,mask,INDEX_SHA,digest);assert(false);}
            catch(const std::runtime_error& e){assert(std::string(e.what())=="Corrupt staged file");}
            assert(!fs::exists(backup));return 0;
        }
        const auto files=buildInventory(index,root,payload,mask,INDEX_SHA,digest,{},recent?&only:nullptr);
        assert(readInventory(payload/"core"/ownership)==readInventory(expected));
        bool invoked=false;
        try{
            apply(root,payload,recent?0:mask,backup,[&](){
                verifyInstalledDelta(root,true,digest,{},mask);
                assert(digest(root/"RoboMost.exe")==NEW_SHA);
                assert(readInventory(root/ownership)==readInventory(expected));
                invoked=true;
                return mode!="reindex-fail";
            },{},&files);
            assert(mode!="reindex-fail");
        }catch(const std::runtime_error& e){
            assert(mode=="reindex-fail" && std::string(e.what())=="Startup check failed");
            assert(digest(root/"RoboMost.exe")==installed);
        }
        assert(invoked);
        std::cout<<mode<<" "<<mask<<" files "<<files.size()<<" in "<<now()<<" ms\n";
        return 0;
    }
    if(mode=="invalid-index"){
        try {deltaInventory(index,root,mask,INDEX_SHA,reader,refresh);assert(false);}
        catch(const std::runtime_error&){std::cout<<"modified index rejected\n";return 0;}
    }
    const auto inventory=deltaInventory(index,root,mask,INDEX_SHA,reader,refresh);
    if(mode=="fallback"){
        assert(inventory.empty());
        std::cout<<"full route selected\n";return 0;
    }
    assert(inputs.size()==1 && inputs.count(index));
    assert(!inventory.empty() && inventory==readInventory(expected));
    if(mode=="inventory"){
        std::cout<<"matched "<<mask<<"\n";return 0;
    }
    assert(!fs::exists(backup));
    if(mode=="edited"){
        try {verifyInstalledDelta(root,false,reader,{},mask,refresh);assert(false);}
        catch(const ModifiedFile&){std::cout<<"modified or missing local file rejected\n";return 0;}
    }
    size_t seen=0,total=0;
    verifyInstalledDelta(root,false,reader,[&](size_t n,size_t count){assert(n==seen+1);seen=n;total=count;},mask,refresh);
    assert(seen==changes.size() && total==seen && inputs.size()==1+size_t(std::count_if(changes.begin(),changes.end(),[](const auto& c){return !c.before.empty();})));
    auto checked=now();
    bool ran=false, caught=false;
    const bool success=mode=="apply";
    seen=0;
    try {
        applyDelta(root,payload,backup,inventory,reader,[&](){
            ran=true;
            for(const auto& item:changes){
                if(item.before.empty())assert(!fs::exists(backup/item.path));
                else assert(digest(backup/item.path)==item.before);
            }
            assert(readInventory(root/ownership)==inventory);
            return success;
        },[&](size_t n,size_t count){assert(n<=count&&n>=seen);seen=n;total=count;},mask);
    } catch (const std::runtime_error& e) {
        caught=true;
        if(mode=="rollback")assert(std::string(e.what())=="Startup check failed");
        if(mode=="bad-source")assert(std::string(e.what())=="Invalid staged file");
    }
    assert(caught==!success);
    assert(ran==(mode=="rollback"||success));
    if(ran) assert(seen==changes.size()+1 && seen==total);
    if(mode=="bad-source")assert(!fs::exists(backup));
    const auto elapsed=now();
    verifyInstalledDelta(root,success,digest,{},mask,refresh);
    std::cout<<mode<<" "<<changes.size()<<" changed files, index + preflight "<<checked<<" ms, end-to-end file transaction "<<elapsed<<" ms\n";
}
