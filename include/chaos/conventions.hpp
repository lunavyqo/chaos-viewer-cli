#pragma once

#include "chaos/schema.hpp"

#include <optional>
#include <string>
#include <vector>

namespace chaos {

enum class Convention { Default, Experimental };

[[nodiscard]] Convention cycle_convention(Convention value);
[[nodiscard]] const char* convention_label(Convention value);
[[nodiscard]] const char* convention_short(Convention value);
[[nodiscard]] std::optional<Convention> parse_convention(std::string_view text);

enum class ProvenanceStatusKind { NotMatched, OptionalMissing, RequiredMissing, Present, Incomplete };

struct ProvenanceStatus {
    ProvenanceStatusKind kind = ProvenanceStatusKind::NotMatched;
    const MatchProvenance* provenance = nullptr;
};

struct Tracking {
    [[nodiscard]] static std::string function_key(Convention convention, const ChaosFunction& function);
    [[nodiscard]] static std::string function_label(Convention convention, const ChaosFunction& function);
    [[nodiscard]] static bool same_function(Convention convention, const ChaosFunction& lhs, const ChaosFunction& rhs);
    [[nodiscard]] static const MatchProvenance* match_provenance(Convention convention, const ChaosFunction& function);
    [[nodiscard]] static bool requires_match_provenance(Convention convention);
    [[nodiscard]] static ProvenanceStatus provenance_status(Convention convention, const ChaosFunction& function);
    [[nodiscard]] static std::vector<std::string> provenance_detail_lines(Convention convention, const ChaosFunction& function);
};

}  // namespace chaos
