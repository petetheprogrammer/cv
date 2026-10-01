#include "titan/controller_input.h"
#include <cstdlib>
#include <iostream>
using namespace apollo;
namespace {
int checks{};
void check(bool okay,const char* message){++checks;if(!okay){std::cerr<<message<<'\n';std::exit(1);}}
core::ControllerState sample(std::uint64_t sequence,bool held){
    core::ControllerState result; result.connected=true; result.sequence=sequence;
    if(held)result.buttons=1u<<static_cast<unsigned>(core::Button::West);
    return result;
}
}
int main(){
    titan::ControllerInputTracker tracker;
    check(!tracker.snapshot(1).connected,"No input means disconnected");
    tracker.update(sample(1,false),1'000'000'000);
    auto state=tracker.snapshot(1'001'000'000);
    check(state.connected&&!state.squareHeld&&!state.pressNs&&!state.pressGeneration,"Released sample is fresh and has no press");
    tracker.update(sample(2,true),1'010'000'000);
    state=tracker.snapshot(1'011'000'000);
    check(state.squareHeld&&state.pressGeneration==1&&state.pressNs==1'010'000'000,"Physical Square rise starts a timed generation");
    tracker.update(sample(3,true),1'020'000'000);
    state=tracker.snapshot(1'021'000'000);
    check(state.pressGeneration==1&&state.pressNs==1'010'000'000,"Held heartbeat preserves press identity");
    // Two transitions between downstream observations must not merge two shots.
    tracker.update(sample(4,false),1'030'000'000);
    tracker.update(sample(5,true),1'040'000'000);
    state=tracker.snapshot(1'041'000'000);
    check(state.squareHeld&&state.pressGeneration==2&&state.pressNs==1'040'000'000,"Release/repress before a GUI poll still changes generation");
    tracker.update(sample(5,true),1'050'000'000);
    check(tracker.snapshot(1'051'000'000).receivedNs==1'040'000'000,"Duplicate samples cannot renew freshness");
    check(tracker.snapshot(1'114'999'999).connected,"Fresh through the final nanosecond of the lease");
    state=tracker.snapshot(1'115'000'000);
    check(!state.connected&&!state.squareHeld&&!state.receivedNs&&!state.pressNs&&state.pressGeneration==2,"Expired input becomes neutral, retaining generation");
    tracker.update(sample(6,true),1'120'000'000);
    check(tracker.snapshot(1'121'000'000).pressGeneration==3,"Held recovery after a gap requires new tracking");
    tracker.clear();
    state=tracker.snapshot(1'122'000'000);
    check(!state.connected&&state.pressGeneration==3,"Disconnect preserves monotonically increasing generation");
    tracker.update(sample(1,true),1'130'000'000);
    state=tracker.snapshot(1'131'000'000);
    check(state.pressGeneration==4&&state.sequence==1,"Native reconnect can reset source sequence without reusing hold identity");
    check(!tracker.snapshot(1'129'999'999).connected,"Future receive timestamps are not fresh");
    tracker.update(sample(2,true),1'120'000'000);
    check(!tracker.snapshot(1'131'000'000).connected,"Backward native time clears held state");
    auto other=sample(3,false);other.buttons=1u<<static_cast<unsigned>(core::Button::South);
    tracker.update(other,1'140'000'000);
    check(!tracker.snapshot(1'141'000'000).squareHeld,"Cross never substitutes for physical Square");
    other.connected=false;tracker.update(other,1'142'000'000);
    check(!tracker.snapshot(1'143'000'000).connected,"Disconnected input clears state");
    // Windows uptime (ControllerState timestamp) and QPC receive time can have
    // different origins. Box editing must use the fresh physical snapshot.
    titan::ControllerInputTracker sticks;
    auto moved=sample(1,false);
    moved.timestampNs=100'000'000'000;
    moved.sticks={1.f,-.5f,.25f,-1.f};
    constexpr std::uint64_t received=101'332'000'000;
    sticks.update(moved,received);
    auto axes=sticks.snapshot(received+1'000'000);
    check(axes.connected && axes.sticks==moved.sticks && axes.sequence==moved.sequence,
        "Fresh left/right stick axes travel with the QPC snapshot despite a different monitor clock origin");
    auto replacement=sample(2,false);replacement.sticks={-.5f,.5f,-1.f,1.f};
    sticks.update(replacement,received+10'000'000);
    check(sticks.snapshot(received+11'000'000).sticks==replacement.sticks,"Latest report replaces all physical axes together");
    sticks.update(moved,received+20'000'000);
    check(sticks.snapshot(received+21'000'000).sticks==replacement.sticks,"Older reports cannot rewind axes or renew freshness");
    axes=sticks.snapshot(received+85'000'000);
    check(!axes.connected && axes.sticks==std::array<float,4>{},"Stale stick input becomes neutral at the 75 ms boundary");
    check(sticks.snapshot(received).sticks==std::array<float,4>{},"Future-dated input cannot move an editing box");
    sticks.clear();
    check(sticks.snapshot(received+30'000'000).sticks==std::array<float,4>{},"Disconnect clears held stick movement");
    auto centered=sample(1,false);
    sticks.update(centered,received+40'000'000);
    check(sticks.snapshot(received+41'000'000).connected && sticks.snapshot(received+41'000'000).sticks==centered.sticks,
        "Reconnect starts with the actual new axes rather than the previous hold");
    std::cout<<"PASS: "<<checks<<" native physical-input tracking checks.\n";
}
