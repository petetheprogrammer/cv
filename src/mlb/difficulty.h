#pragma once
#include <QString>
#include <algorithm>
#include <array>
#include <optional>
namespace apollo::mlb {
enum class Difficulty { AllStar, HallOfFame, Legend };
struct DifficultyPolicy {
    Difficulty difficulty;
    const char* id;
    const char* name;
    double scale;
    double fitErrorMs()const{return 30*scale;}
    double stabilitySpreadMs()const{return 25*scale;}
    double contactShiftMs()const{return 65*scale;}
    double lateAllowanceMs(int requested)const{return std::min(17,requested)*scale;}
};
// Owner-supplied provisional relative tolerances, NOT measured game timing
// windows. Arrival time always comes from the observed ball trajectory.
inline constexpr std::array<DifficultyPolicy,3> difficultyPolicies{{
    {Difficulty::AllStar,"all-star","All-Star",1.0},
    {Difficulty::HallOfFame,"hall-of-fame","Hall of Fame",.835},
    {Difficulty::Legend,"legend","Legend",.67}
}};
inline std::optional<Difficulty> readDifficulty(const QString& id){
    for(const auto& p:difficultyPolicies)if(id==QLatin1String(p.id))return p.difficulty;return {};
}
inline const DifficultyPolicy& difficultyPolicy(Difficulty difficulty){
    for(const auto& p:difficultyPolicies)if(p.difficulty==difficulty)return p;return difficultyPolicies[0];
}
}
