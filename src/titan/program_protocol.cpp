#include "program_protocol.h"
#include <algorithm>

namespace apollo::titan {
std::optional<ProgramImage> inspectProgramImage(std::span<const std::uint8_t> bytes) {
    if(bytes.size()<13 || bytes.size()>8192 || bytes[0]!=0x10) return {};
    const auto entry=(std::size_t{bytes[1]}<<8)|bytes[2];
    if(entry<7 || entry>=bytes.size()) return {};
    std::size_t end=7;
    while(end<entry && bytes[end]) ++end;
    if(end==entry || end+3>=entry) return {};
    end+=3;
    while(end<entry && bytes[end]) ++end;
    if(end==entry) return {};
    ++end;
    // Reuse the strict directory text parser for title, version and author.
    std::vector<std::uint8_t> directory{1,1,0};
    directory.insert(directory.end(),bytes.begin()+3,bytes.begin()+end);
    for(std::uint8_t n=2;n<=9;++n) directory.insert(directory.end(),{n,0,0});
    const auto parsed=parseSlotDirectory(directory);
    if(!parsed) return {};
    ProgramImage image; image.metadata=(*parsed)[0]; image.metadata.number=0;
    image.metadataBytes.assign(bytes.begin()+3,bytes.begin()+end);
    return image;
}
std::optional<std::vector<GcvHidReport>> buildProgramReports(int slot, std::span<const std::uint8_t> bytes) {
    if(slot<1 || slot>3 || !inspectProgramImage(bytes)) return {};
    std::vector<std::uint8_t> payload{static_cast<std::uint8_t>(slot)};
    payload.insert(payload.end(),bytes.begin(),bytes.end());
    std::vector<GcvHidReport> reports((payload.size()+59)/60);
    for(std::size_t n=0;n<reports.size();++n) {
        auto& report=reports[n]; report.fill(0);
        report[1]=0x30; report[2]=static_cast<std::uint8_t>(payload.size()>>8);
        report[3]=static_cast<std::uint8_t>(payload.size()); report[4]=static_cast<std::uint8_t>(n);
        std::copy_n(payload.begin()+n*60,std::min<std::size_t>(60,payload.size()-n*60),report.begin()+5);
    }
    return reports;
}
}
