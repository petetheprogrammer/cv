#pragma once
#include <QString>
namespace apollo::licensing {
inline constexpr auto technicalProfilePolicy = "apollo-profile/2";
inline bool profileSharingAllowed(bool serverAccepted, const QString& serverPolicy, bool locallyWithdrawn) {
    return serverAccepted && serverPolicy == technicalProfilePolicy && !locallyWithdrawn;
}
// Withdrawal is deliberate, unlike telemetry errors. It blocks new leases but
// does not rewrite the expiry of an already-issued authorization.
inline bool acceptanceRequired(int status, const QString& error) {
    return status == 403 && error == "profile_acceptance_required";
}
inline bool invalidatesLease(int status, const QString& error) {
    return (status == 401 || status == 403) && !acceptanceRequired(status,error);
}
}
