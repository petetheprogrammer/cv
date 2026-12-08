#include "script_output.h"

namespace apollo::remote {
void ScriptOutput::setProfile(Profile profile) {
    if(profile==profile_) return;
    cancel();profile_=profile;receiver_.reset(profile);input_.clear();holds_.clear();physical_={};received_=lastNow_=0;
}
void ScriptOutput::cancel() {
    if(pending_) {++feedback_.dropped;pending_.reset();}
    cancelCross();
    receiver_.cancel();
}
bool ScriptOutput::tapCross(std::uint64_t now) {
    if(now<crossUntilNs_ || !input_.snapshot(now).connected)return false;
    crossUntilNs_=now+45'000'000;
    return true;
}
void ScriptOutput::cancelCross() {crossUntilNs_=0;}
void ScriptOutput::suspendSwing() {
    if(pending_) {++feedback_.dropped;pending_.reset();}
    receiver_.suspendSwing();
}
void ScriptOutput::disconnected() {cancel();receiver_.reset(profile_);physical_={};received_=lastNow_=0;input_.clear();holds_.clear();}
void ScriptOutput::physical(core::ControllerState input,std::uint64_t received,std::uint64_t now) {
    if(lastNow_ && (now<lastNow_ || now-lastNow_>=25'000'000)) disconnected();
    lastNow_=now;
    if(!input.connected || !core::validState(input) || !received || now<received || now-received>=75'000'000) {disconnected();return;}
    if(input.sequence==physical_.sequence) return;
    physical_=input;received_=received;
    // Preserve actual edge times: polling an unchanged HID report must not
    // extend freshness or fabricate a new physical hold generation.
    input_.update(input,received);holds_.update(input,received);
}
bool ScriptOutput::matches(const Pending& p,std::uint64_t now) const {
    const auto physical=input_.snapshot(now);
    return p.expiry>now && now>=p.queued && physical.connected &&
        (!p.press || (physical.squareHeld && physical.pressGeneration==*p.press)) &&
        (!p.aim || holds_.matches(*p.aim,now)) && (!p.recoil || holds_.matches(*p.recoil,now));
}
bool ScriptOutput::submit(std::span<const std::uint8_t> packet,std::uint64_t expiry,std::uint64_t now,
    std::optional<std::uint64_t> press,std::optional<titan::AimHold> aim,std::optional<titan::AimHold> recoil) {
    const auto expected=profile_==Profile::Swing?36:profile_==Profile::Aim?32:profile_==Profile::Green?24:0;
    if(packet.size()!=expected || !expected) {++feedback_.dropped;return false;}
    Pending pending{{packet.begin(),packet.end()},expiry,now,press,aim,recoil};
    // Validate checksum/type before occupying the output queue.
    if(!matches(pending,now) || !agePacket(pending.bytes,0)) {++feedback_.dropped;return false;}
    if(pending_) ++feedback_.dropped;
    pending_=std::move(pending);++feedback_.queued;return true;
}
core::ControllerState ScriptOutput::tick(std::uint64_t now) {
    if(pending_) {
        if(!matches(*pending_,now) || !agePacket(pending_->bytes,now-pending_->queued)) {
            // Expiring a newer measurement cannot shorten a previously
            // committed full swing. Physical freshness is still checked below.
            ++feedback_.dropped;
            if(profile_==Profile::Swing && pending_->bytes[5]==8) receiver_.cancel();
            else receiver_.suspendSwing();
        } else if(receiver_.submit(pending_->bytes)) {
            ++feedback_.sent;feedback_.lastSentNs=now;
        } else {++feedback_.dropped;receiver_.cancel();}
        pending_.reset();
    }
    auto output=receiver_.tick(physical_,now,received_);
    if(!output.connected || physical_.pressed(core::Button::South) || now>=crossUntilNs_)cancelCross();
    if(crossUntilNs_)output.buttons|=1u<<static_cast<unsigned>(core::Button::South);
    return output;
}
}
