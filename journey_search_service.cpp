#include "journey_search_service.h"

#include <QSet>
#include <algorithm>
#include <queue>
#include <vector>

namespace {
constexpr int kMaxLegs = 3;
constexpr qint64 kMinTransferSeconds = 2 * 60 * 60;
constexpr qint64 kMaxTransferSeconds = 24 * 60 * 60;
constexpr qint64 kMaxJourneySeconds = 48 * 60 * 60;

bool isCancelled(const FlightLeg& leg) {
    return leg.status.compare("CANCELLED", Qt::CaseInsensitive) == 0;
}

JourneyPlan makePlan(const QList<FlightLeg>& legs) {
    JourneyPlan plan;
    plan.legs = legs;
    plan.transferCount = qMax(0, legs.size() - 1);
    for (const FlightLeg& leg : legs) {
        plan.totalPrice += leg.price;
    }
    if (!legs.isEmpty()) {
        plan.totalDurationMinutes =
            legs.first().departure.secsTo(legs.last().arrival) / 60;
    }
    return plan;
}

struct SearchState {
    QList<FlightLeg> legs;
    QSet<int> visitedAirportIds;
    double totalPrice = 0.0;
};

struct MoreExpensive {
    bool operator()(const SearchState& left, const SearchState& right) const {
        return left.totalPrice > right.totalPrice;
    }
};
}

QList<JourneyPlan> JourneySearchService::search(
    const QList<FlightLeg>& candidates,
    const QString& originCity,
    const QString& destinationCity,
    const QDateTime& now,
    bool allowTransfers,
    JourneySortMode sortMode,
    int maxResults) {
    std::priority_queue<SearchState, std::vector<SearchState>, MoreExpensive> pending;
    QList<JourneyPlan> results;
    const int maxLegs = allowTransfers ? kMaxLegs : 1;

    for (const FlightLeg& leg : candidates) {
        if (leg.origin.city != originCity || isCancelled(leg) || leg.departure <= now) {
            continue;
        }
        if (!validateLegs(QList<FlightLeg>{leg}, now)) {
            continue;
        }
        SearchState state;
        state.legs.append(leg);
        state.visitedAirportIds.insert(leg.origin.id);
        state.visitedAirportIds.insert(leg.destination.id);
        state.totalPrice = leg.price;
        pending.push(state);
    }

    while (!pending.empty()) {
        SearchState state = pending.top();
        pending.pop();
        const FlightLeg& last = state.legs.last();

        if (last.destination.city == destinationCity) {
            results.append(makePlan(state.legs));
            continue;
        }
        if (state.legs.size() >= maxLegs) {
            continue;
        }

        for (const FlightLeg& next : candidates) {
            if (next.origin.id != last.destination.id ||
                state.visitedAirportIds.contains(next.destination.id) ||
                isCancelled(next) || next.departure <= now) {
                continue;
            }

            QList<FlightLeg> expandedLegs = state.legs;
            expandedLegs.append(next);
            if (!validateLegs(expandedLegs, now)) {
                continue;
            }

            SearchState expanded = state;
            expanded.legs = expandedLegs;
            expanded.visitedAirportIds.insert(next.destination.id);
            expanded.totalPrice += next.price;
            pending.push(expanded);
        }
    }

    scoreAndSort(results, sortMode);
    if (maxResults >= 0 && results.size() > maxResults) {
        results.erase(results.begin() + maxResults, results.end());
    }
    return results;
}

bool JourneySearchService::validateLegs(
    const QList<FlightLeg>& legs,
    const QDateTime& now,
    QString* error) {
    auto fail = [error](const QString& message) {
        if (error) *error = message;
        return false;
    };

    if (legs.isEmpty() || legs.size() > kMaxLegs) {
        return fail("Journey must contain one to three segments");
    }

    QSet<int> visited;
    visited.insert(legs.first().origin.id);
    for (int index = 0; index < legs.size(); ++index) {
        const FlightLeg& leg = legs[index];
        if (isCancelled(leg)) {
            return fail("Flight is cancelled");
        }
        if (leg.departure <= now) {
            return fail("Flight has already departed");
        }
        if (leg.arrival <= leg.departure) {
            return fail("Flight arrival must follow departure");
        }
        if (visited.contains(leg.destination.id)) {
            return fail("Journey revisits an airport");
        }
        visited.insert(leg.destination.id);

        if (index == 0) continue;
        const FlightLeg& previous = legs[index - 1];
        if (previous.destination.id != leg.origin.id) {
            return fail("Transfer airports do not match");
        }
        const qint64 waitSeconds = previous.arrival.secsTo(leg.departure);
        const qint64 airportMinimum =
            qMax(120, previous.destination.minTransferMinutes) * 60LL;
        if (waitSeconds < qMax(kMinTransferSeconds, airportMinimum)) {
            return fail("Transfer wait is too short");
        }
        if (waitSeconds > kMaxTransferSeconds) {
            return fail("Transfer wait is too long");
        }
    }

    if (legs.first().departure.secsTo(legs.last().arrival) > kMaxJourneySeconds) {
        return fail("Journey duration exceeds 48 hours");
    }
    if (error) error->clear();
    return true;
}

void JourneySearchService::scoreAndSort(
    QList<JourneyPlan>& plans,
    JourneySortMode mode) {
    if (plans.isEmpty()) return;

    double lowestPrice = plans.first().totalPrice;
    qint64 shortestDuration = plans.first().totalDurationMinutes;
    for (const JourneyPlan& plan : plans) {
        if (plan.totalPrice > 0) lowestPrice = qMin(lowestPrice, plan.totalPrice);
        if (plan.totalDurationMinutes > 0) {
            shortestDuration = qMin(shortestDuration, plan.totalDurationMinutes);
        }
    }
    if (lowestPrice <= 0) lowestPrice = 1;
    if (shortestDuration <= 0) shortestDuration = 1;

    for (JourneyPlan& plan : plans) {
        const double priceFactor = plan.totalPrice / lowestPrice;
        const double durationFactor =
            static_cast<double>(plan.totalDurationMinutes) / shortestDuration;
        plan.recommendationScore =
            priceFactor * 0.55 + durationFactor * 0.45 +
            plan.transferCount * 0.25;
    }

    std::sort(plans.begin(), plans.end(), [mode](const JourneyPlan& left,
                                                 const JourneyPlan& right) {
        if (mode == JourneySortMode::LowestPrice) {
            if (left.totalPrice != right.totalPrice) {
                return left.totalPrice < right.totalPrice;
            }
            return left.totalDurationMinutes < right.totalDurationMinutes;
        }
        if (mode == JourneySortMode::ShortestDuration) {
            if (left.totalDurationMinutes != right.totalDurationMinutes) {
                return left.totalDurationMinutes < right.totalDurationMinutes;
            }
            return left.totalPrice < right.totalPrice;
        }
        return left.recommendationScore < right.recommendationScore;
    });
}
