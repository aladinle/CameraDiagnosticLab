#include "workbench/camera_devices.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace workbench;
void require(bool ok,const char* reason) {if(!ok)throw std::runtime_error(reason);}
template<class F> void rejected(F f) {bool threw=false;try {f();}catch(const std::runtime_error&){threw=true;}require(threw,"Unsafe mapping accepted");}
int main() {
    try {
        // All catalogs/providers below are labeled synthetic fixtures; no hardware discovery in CTest.
        CameraSelection selection;
        CameraCatalog fixture{{{0,"Same model","synthetic:A"},{1,"Same model","synthetic:B"},{2,"Third","synthetic:C"}},true,{}};
        selection.refresh(fixture);
        require(selection.select("synthetic:A",true) && selection.select("synthetic:B",true),"Identical names with distinct identities selectable");
        require(selection.select("synthetic:A",true) && selection.selected().size()==2,"Duplicate selection must be idempotent");
        require(!selection.select("synthetic:C",true),"Selection bound");
        require(selection.set_preview("synthetic:B") && !selection.set_preview("synthetic:C"),"Preview must be selected");
        auto reordered=fixture;reordered.devices[0].index=1;reordered.devices[1].index=0;
        require(selection.refresh(reordered)==0 && selection.find("synthetic:A")->index==1 && selection.preview()=="synthetic:B","Selections follow identity after index reorder");
        rejected([&]{require_camera_mapping(reordered,0,"synthetic:A");});
        require_camera_mapping(reordered,1,"synthetic:A");
        require_camera_identity("synthetic:A","synthetic:A");
        require_camera_identity("",""); // Legacy numeric selection explicitly has no identity guarantee.
        rejected([]{require_camera_identity("synthetic:A","");});
        rejected([]{require_camera_identity("synthetic:A","synthetic:B");});
        CameraCatalog missing{{{0,"Same model","synthetic:B"}},true,{}};
        require(selection.refresh(missing)==1 && selection.selected().size()==1 && selection.preview()=="synthetic:B","Missing device removed without selecting another identity");
        auto ambiguous=fixture;ambiguous.devices[1].identity="synthetic:A";
        require(selection.refresh(ambiguous)==1 && selection.selected().empty(),"Stale selection removed on identity ambiguity");
        require(!selection.select("synthetic:A",true),"Duplicate identity not selectable");
        rejected([&]{require_camera_mapping(ambiguous,0,"synthetic:A");});
        ambiguous=fixture;ambiguous.devices[1].index=0;
        require(!selectable_camera(ambiguous,ambiguous.devices[0]),"Duplicate index disabled");
        ambiguous=fixture;ambiguous.devices[0].identity.clear();
        require(!selectable_camera(ambiguous,ambiguous.devices[0]),"Unknown identity disabled");
        require(!selection.select("unknown",true),"Unknown selection rejected");
        selection.refresh(fixture);selection.select("synthetic:A",true);
        auto failed=fixture;failed.complete=false;failed.error="SIMULATED enumeration interrupted";
        require(selection.refresh(failed)==1 && !selection.select("synthetic:A",true),"Incomplete/error snapshot cannot reuse old mapping");
        require(!selection.find("synthetic:A"),"Failed enumeration invalidates preview");
        selection.refresh(fixture);selection.select("synthetic:A",true);selection.select("synthetic:B",true);
        require(selection.select("synthetic:A",false) && selection.preview()=="synthetic:B","Deselect current preview safely");
        require(selection.refresh({{},true,{}})==1 && selection.preview().empty(),"Empty catalog");
        CameraCatalog oversized;oversized.complete=true;oversized.devices.resize(CameraCatalog::capacity+1);
        selection.refresh(oversized);require(!selection.catalog().complete && selection.catalog().devices.size()==CameraCatalog::capacity,"Catalog bound");
        std::promise<void> release;auto gate=release.get_future().share();
        CameraDiscovery discovery([gate,fixture]{gate.wait();return fixture;});
        const bool first=discovery.refresh(),duplicate=discovery.refresh(),busy=discovery.busy();
        CameraCatalog result;const bool premature=discovery.poll(result);release.set_value();
        require(first && !duplicate && busy && !premature,"One background enumeration, nonblocking poll");
        const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while(!discovery.poll(result) && std::chrono::steady_clock::now()<end)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(!discovery.busy() && result.complete && result.devices.size()==3,"Async catalog delivery");
        CameraDiscovery failure([]()->CameraCatalog{throw std::runtime_error("SIMULATED provider failure");});
        failure.refresh();
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while(!failure.poll(result) && std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(!failure.busy() && !result.complete && result.devices.empty() && !result.error.empty(),"Async error clears stale catalog");
        std::cout<<"PASS: synthetic camera catalogs: identity selection/reorder/duplicates/disconnect/bounds and async failure\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
