#include "chaos/prioritize.hpp"

#include "chaos/util.hpp"

#include <algorithm>

namespace chaos {
namespace {

constexpr std::size_t top_n = 25;

}  // namespace

const char* priority_mode_str(PriorityMode mode) {
    switch (mode) {
    case PriorityMode::Nearly:
        return "nearly";
    case PriorityMode::Scaffolded:
        return "scaffolded";
    case PriorityMode::Biggest:
        return "biggest";
    case PriorityMode::Smallest:
        return "smallest";
    }
    return "nearly";
}

std::optional<PriorityMode> parse_priority_mode(std::string_view text) {
    const std::string lower = ascii_lower(text);
    if (lower == "nearly" || lower == "near" || lower == "near-miss") {
        return PriorityMode::Nearly;
    }
    if (lower == "scaffolded" || lower == "scaffold" || lower == "sim") {
        return PriorityMode::Scaffolded;
    }
    if (lower == "biggest" || lower == "bytes" || lower == "size") {
        return PriorityMode::Biggest;
    }
    if (lower == "smallest" || lower == "small" || lower == "tiny") {
        return PriorityMode::Smallest;
    }
    return std::nullopt;
}

const char* priority_mode_label(PriorityMode mode) {
    switch (mode) {
    case PriorityMode::Nearly:
        return "Nearly done";
    case PriorityMode::Scaffolded:
        return "Best scaffolded";
    case PriorityMode::Biggest:
        return "Biggest bytes";
    case PriorityMode::Smallest:
        return "Smallest functions";
    }
    return "Nearly done";
}

PriorityMode cycle_priority_mode(PriorityMode mode) {
    switch (mode) {
    case PriorityMode::Nearly:
        return PriorityMode::Scaffolded;
    case PriorityMode::Scaffolded:
        return PriorityMode::Biggest;
    case PriorityMode::Biggest:
        return PriorityMode::Smallest;
    case PriorityMode::Smallest:
        return PriorityMode::Nearly;
    }
    return PriorityMode::Nearly;
}

std::vector<const ChaosFunction*> priority_rows(const std::vector<ChaosFunction>& functions,
                                                const std::unordered_map<std::string, std::string>& locked_by, PriorityMode mode) {
    std::vector<const ChaosFunction*> rows;
    for (const auto& function : functions) {
        if (!function.matched && locked_by.find(function.id) == locked_by.end()) {
            rows.push_back(&function);
        }
    }
    if (mode == PriorityMode::Nearly) {
        rows.erase(std::remove_if(rows.begin(), rows.end(),
                                  [](const ChaosFunction* function) {
                                      const bool material = function->cat && function->cat->find("materialization") != std::string::npos;
                                      return !function->div || material;
                                  }),
                   rows.end());
        std::sort(rows.begin(), rows.end(), [](const ChaosFunction* lhs, const ChaosFunction* rhs) {
            if (lhs->div != rhs->div) {
                return lhs->div < rhs->div;
            }
            if (lhs->size != rhs->size) {
                return lhs->size < rhs->size;
            }
            return lhs->name < rhs->name;
        });
    } else if (mode == PriorityMode::Scaffolded) {
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const ChaosFunction* function) { return !function->sim || function->floor; }),
                   rows.end());
        std::sort(rows.begin(), rows.end(), [](const ChaosFunction* lhs, const ChaosFunction* rhs) {
            const double left = lhs->sim.value_or(0);
            const double right = rhs->sim.value_or(0);
            if (left != right) {
                return left > right;
            }
            return lhs->name < rhs->name;
        });
    } else if (mode == PriorityMode::Biggest) {
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const ChaosFunction* function) { return function->floor.has_value(); }), rows.end());
        std::sort(rows.begin(), rows.end(), [](const ChaosFunction* lhs, const ChaosFunction* rhs) {
            if (lhs->size != rhs->size) {
                return lhs->size > rhs->size;
            }
            return lhs->name < rhs->name;
        });
    } else {
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const ChaosFunction* function) { return function->floor.has_value(); }), rows.end());
        std::sort(rows.begin(), rows.end(), [](const ChaosFunction* lhs, const ChaosFunction* rhs) {
            if (lhs->size != rhs->size) {
                return lhs->size < rhs->size;
            }
            return lhs->name < rhs->name;
        });
    }
    if (rows.size() > top_n) {
        rows.resize(top_n);
    }
    return rows;
}

}  // namespace chaos
