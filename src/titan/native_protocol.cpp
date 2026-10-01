#include "native_protocol.h"
#include <bit>

namespace apollo::titan {
void NativeInputDecoder::reset() noexcept { nextFragment_=0; startedNs_=0; payload_.fill(0); }

std::optional<core::ControllerState> NativeInputDecoder::accept(std::span<const std::uint8_t> report, std::uint64_t nowNs) {
    if(report.size()!=64) { reset(); return {}; }
    if(report[0]!=static_cast<std::uint8_t>(stream_)) return {}; // Never mix input/output assemblies.
    if(report[1]!=0 || report[2]!=172 || report[3]>2) { reset(); return {}; }
    const unsigned fragment=report[3];
    if(fragment==0) { reset(); startedNs_=nowNs; }
    if(fragment!=nextFragment_ || nowNs<startedNs_ || nowNs-startedNs_>5'000'000) { reset(); return {}; }
    const unsigned offset=fragment*60;
    std::copy_n(report.begin()+4,std::min<unsigned>(60,172-offset),payload_.begin()+offset);
    if(++nextFragment_!=3) return {};
    std::array<double,25> values{};
    for(unsigned i=0;i<values.size();++i) {
        const auto p=payload_.data()+4*i;
        const auto word=(std::uint32_t{p[0]}<<24)|(std::uint32_t{p[1]}<<16)|(std::uint32_t{p[2]}<<8)|p[3];
        values[i]=std::bit_cast<std::int32_t>(word)/65536.0;
        // Actual endpoint scaling slightly exceeds +/-100 (100.00095 observed).
        // Accept that small quantization error, reject incompatible/malformed data.
        if(values[i] < (i<21?-0.01:-100.01) || values[i]>100.01) { reset(); return {}; }
    }
    core::ControllerState state{};
    // GPC button order independently corroborated by physical controls and the
    // public PlayStation designators; indices below are zero based.
    constexpr std::array<unsigned,16> buttons{15,14,16,13,6,3,17,2,8,5,9,10,11,12,0,1};
    for(unsigned i=0;i<buttons.size();++i) if(values[buttons[i]]>0) state.buttons|=1u<<i;
    constexpr std::array<unsigned,4> sticks{23,24,21,22};
    for(unsigned i=0;i<sticks.size();++i) state.sticks[i]=static_cast<float>(std::clamp(values[sticks[i]]/100.0,-1.0,1.0));
    state.triggers={static_cast<float>(std::clamp(values[7]/100.0,0.0,1.0)),static_cast<float>(std::clamp(values[4]/100.0,0.0,1.0))};
    state.sequence=++sequence_; state.timestampNs=nowNs; state.connected=true;
    reset();
    return state;
}
} // namespace apollo::titan
