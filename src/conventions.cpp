#include "chaos/conventions.hpp"

#include "chaos/util.hpp"

namespace chaos {

Convention cycle_convention(Convention value) {
    return value == Convention::Default ? Convention::Experimental : Convention::Default;
}

const char* convention_label(Convention value) { return value == Convention::Default ? "default" : "experimental"; }

const char* convention_short(Convention value) { return value == Convention::Default ? "def" : "exp"; }

std::optional<Convention> parse_convention(std::string_view text) {
    const std::string lower = ascii_lower(trim_copy(text));
    if (lower == "default" || lower == "def" || lower == "classic" || lower == "sm64ds") {
        return Convention::Default;
    }
    if (lower == "experimental" || lower == "exp" || lower == "experiment") {
        return Convention::Experimental;
    }
    return std::nullopt;
}

std::string Tracking::function_key(Convention, const ChaosFunction& function) { return function.id; }

std::string Tracking::function_label(Convention, const ChaosFunction& function) { return function.module + " · " + function.name; }

bool Tracking::same_function(Convention convention, const ChaosFunction& lhs, const ChaosFunction& rhs) {
    return function_key(convention, lhs) == function_key(convention, rhs);
}

const MatchProvenance* Tracking::match_provenance(Convention, const ChaosFunction& function) {
    return function.match_provenance ? &*function.match_provenance : nullptr;
}

bool Tracking::requires_match_provenance(Convention) { return true; }

ProvenanceStatus Tracking::provenance_status(Convention, const ChaosFunction& function) {
    ProvenanceStatus status;
    if (!function.matched) {
        status.kind = ProvenanceStatusKind::NotMatched;
        return status;
    }
    if (!function.match_provenance) {
        status.kind = ProvenanceStatusKind::RequiredMissing;
        return status;
    }
    status.provenance = &*function.match_provenance;
    status.kind = function.match_provenance->is_complete() ? ProvenanceStatusKind::Present : ProvenanceStatusKind::Incomplete;
    return status;
}

std::vector<std::string> Tracking::provenance_detail_lines(Convention convention, const ChaosFunction& function) {
    const auto status = provenance_status(convention, function);
    if (status.kind == ProvenanceStatusKind::Present && status.provenance != nullptr) {
        return {"matched via: " + status.provenance->summary()};
    }
    if (status.kind == ProvenanceStatusKind::RequiredMissing) {
        return {"matched via: ⚠ MISSING (requires human or AI provenance)"};
    }
    if (status.kind == ProvenanceStatusKind::Incomplete && status.provenance != nullptr) {
        return {"matched via: ⚠ INCOMPLETE · " + status.provenance->summary() + "  (AI needs model + reasoning + harness)"};
    }
    return {};
}

}  // namespace chaos
