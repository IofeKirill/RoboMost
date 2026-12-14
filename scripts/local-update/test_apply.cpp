#include "apply.hpp"
#include <cassert>
#include <chrono>
using namespace update;
static void write(const fs::path& f,const std::string& data){
    fs::create_directories(f.parent_path());
    std::ofstream out(f,std::ios::binary);out<<data;assert(out);
}
static std::string read(const fs::path& f){
    std::ifstream in(f,std::ios::binary);assert(in);
    return {std::istreambuf_iterator<char>(in),{}};
}
int main(int argc,char** argv){
    assert(argc==2);
    const auto payload=fs::absolute(argv[1]);
    const auto base=fs::temp_directory_path()/("RoboMost-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(base));
    for(unsigned mask:{64u,256u,32760u,512u}){
        auto dir=base/fs::u8path("Пример 1");
        auto backup=dir/"backup";
        const bool full=mask==32760,fail=mask==512;
        write(dir/"RoboMost.exe","orig");
        write(dir/"docs/User.txt","keep");
        write(dir/"resources/blocks/ev3-diagram.js","previous");
        if(full||fail){
            write(dir/"runtime/zmrobo/e6c/sdk/JMLib.c","original SDK");
            write(dir/"toolchains/e6/bin/arm-none-eabi-gcc.exe","existing arm");
            write(dir/"toolchains/desktop/bin/g++.exe","existing host");
        }
        auto parts=components(mask,dir);
        bool ran=false, caught=false;
        try{
            apply(dir,payload,mask,backup,[&](){
                ran=true;
                assert(read(dir/"RoboMost.exe")==read(payload/"core/RoboMost.exe"));
                assert(read(dir/"resources/blocks/ev3-diagram.js")==read(payload/"core/resources/blocks/ev3-diagram.js"));
                assert(fs::exists(dir/"runtime/zmrobo3d/simulator3d/extension.js")==full);
                assert(fs::exists(dir/"runtime/zmrobo/e6c/boards/M6/board.o")==(mask!=64));
                assert(fs::exists(dir/"toolchains/desktop/bin/g++.exe")==(mask!=64));
                assert(fs::exists(dir/"toolchains/e6/bin/arm-none-eabi-gcc.exe")==(mask!=64));
                if(full)assert(read(dir/"toolchains/desktop/bin/g++.exe")=="existing host");
                assert(read(backup/"RoboMost.exe")=="orig");
                assert(read(backup/"resources/blocks/ev3-diagram.js")=="previous");
                return !fail;
            });
        }catch(std::exception& e){caught=true;std::cout<<e.what()<<'\n';}
        assert(ran&&caught==fail);
        assert(read(dir/"docs/User.txt")=="keep");
        if(fail){
            assert(read(dir/"RoboMost.exe")=="orig"&&read(dir/"resources/blocks/ev3-diagram.js")=="previous");
            assert(!fs::exists(dir/"runtime/zmrobo/e6c/boards/M6/board.o"));
        }else for(const auto& part:parts)for(const auto& f:fs::recursive_directory_iterator(payload/part))
            if(f.is_regular_file())assert(read(f.path())==read(dir/f.path().lexically_relative(payload/part)));
        std::cout<<"OK mask "<<mask<<std::endl;
        fs::remove_all(dir);
    }
#ifndef _WIN32
    fs::create_directories(base/"root");fs::create_directories(base/"outside");
    fs::create_directory_symlink(base/"outside",base/"root/resources");
    bool caught=false;
    try{apply(base/"root",payload,64,base/"root/bak",[]{return true;});}catch(std::exception&){caught=true;}
    assert(caught && fs::is_empty(base/"outside") && !fs::exists(base/"root/RoboMost.exe"));
    std::cout<<"OK linked destination"<<std::endl;
#endif
    fs::remove_all(base);
}
