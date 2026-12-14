#include "compatibility.hpp"
#include "delta.hpp"
#include "groups.hpp"
#include <cassert>
#include <iostream>

using namespace update;
int main(int argc,char** argv){
    assert((argc==2 || (argc==3 && (std::string(argv[2])=="--timing" || std::string(argv[2])=="--local65"))) && !validSelection(0));
    const auto empty=fs::absolute(argv[1]);
    assert(!fs::exists(empty));
    unsigned count=0;
    for(unsigned mask=1;mask<65536;mask++){
        if(mask&~32760u){assert(!validSelection(mask));continue;}
        assert(validSelection(mask));
        const bool timing=argc==3;
        const bool spatial=mask&(8|2048);
        const bool zm=mask&(128|256|512|2048);
        std::set<std::string> expected={"RoboMost.exe"};
        if(!timing) {
            expected.insert({"resources/i18n/be.json","resources/i18n/en.json",
                "resources/i18n/kk.json","resources/i18n/zh-Hans.json","resources/i18n/web-catalog.js"});
            if(spatial)expected.insert("runtime/zmrobo3d/simulator/catalog/assembly-profiles/maze-central.json");
            if((mask&8)&&(mask&128))expected.insert("resources/simulator3d/maze-central/robot.json");
        }else{
            if(spatial)expected.insert({"runtime/zmrobo3d/simulator/robot_worker.py"});
            if(zm)expected.insert({"runtime/zmrobo/e6c/simulator.py"});
        }
        if(timing && std::string(argv[2])=="--local65"){
            if((mask&8)&&(mask&128))expected.insert({"resources/simulator3d/big-travel-e6/robot.glb",
                    "resources/simulator3d/robot-previews/big-travel-e6.png"});
            if(zm)expected.insert("runtime/zmrobo/simulator/runner.py");
            if(spatial)expected.insert({"runtime/zmrobo3d/simulator/runner.py","runtime/zmrobo3d/simulator/multi_runner.py"});
        }
        if(spatial)expected.insert("resources/simulator3d/app.js");
        if(zm)expected.insert("runtime/zmrobo/simulator/robot_worker.py");
        if(spatial || (mask&1024))expected.insert("runtime/zmrobo3d/simulator3d/media/physics.cjs");
        auto verify=[&](bool refresh){
            std::set<std::string> actual;
            for(const auto& item:selectedChanges(mask,refresh))
                assert(actual.insert(item.path).second);
            assert(expected==actual);
        };
        verify(false);
        if(spatial && !timing)verify(true);
        assert(requestGroups(mask,empty)==(64u|(spatial?1:0)|(zm?30:0)));
        ++count;
    }
    assert(count==4095);
    std::cout<<count<<" nonempty bit combinations: OK\n";
}
