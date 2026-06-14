#include "journey_booking_service.h"

#include "journey_repository.h"
#include "journey_search_service.h"

#include <QHash>

namespace {
OperationResult failWithRollback(JourneyRepository& repository, QString error) {
    QString rollbackError;
    repository.rollback(rollbackError);
    OperationResult result;
    result.error = error.isEmpty() ? rollbackError : error;
    return result;
}

bool orderLockedLegs(const QList<int>& flightIds, const QList<FlightLeg>& locked,
                     QList<FlightLeg>& ordered, QString& error) {
    QHash<int, FlightLeg> byId;
    for (const FlightLeg& leg : locked) {
        byId.insert(leg.id, leg);
    }
    for (int id : flightIds) {
        if (!byId.contains(id)) {
            error = "Selected flight no longer exists";
            return false;
        }
        ordered.append(byId.value(id));
    }
    return ordered.size() == flightIds.size();
}
}

OperationResult JourneyBookingService::book(const BookingRequest& request,
                                            JourneyRepository& repository,
                                            const QDateTime& now) {
    OperationResult result;
    if (request.flightIds.isEmpty() || request.flightIds.size() > 3) {
        result.error = "Journey must contain one to three segments";
        return result;
    }

    QString error;
    if (!repository.begin(error)) {
        result.error = error.isEmpty() ? "Transaction start failed" : error;
        return result;
    }

    JourneySummary existing;
    error.clear();
    if (repository.findByRequestId(request.userId, request.requestId, existing, error)) {
        if (!repository.commit(error)) {
            return failWithRollback(repository,
                                    error.isEmpty() ? "Commit failed" : error);
        }
        result.ok = true;
        result.journeyId = existing.id;
        result.journeyNumber = existing.journeyNumber;
        return result;
    }
    if (!error.isEmpty()) {
        return failWithRollback(repository, error);
    }

    QList<FlightLeg> locked;
    if (!repository.lockFlights(request.flightIds, locked, error)) {
        return failWithRollback(repository, error);
    }
    QList<FlightLeg> ordered;
    if (!orderLockedLegs(request.flightIds, locked, ordered, error)) {
        return failWithRollback(repository, error);
    }
    if (!JourneySearchService::validateLegs(ordered, now, &error)) {
        return failWithRollback(repository, error);
    }

    double latestTotal = 0.0;
    for (const FlightLeg& leg : ordered) latestTotal += leg.price;
    if (!repository.deductBalance(request.userId, latestTotal, error)) {
        return failWithRollback(repository, error);
    }

    if (!repository.insertJourney(request, latestTotal, result.journeyId,
                                  result.journeyNumber, error)) {
        return failWithRollback(repository, error);
    }
    for (int index = 0; index < ordered.size(); ++index) {
        if (!repository.insertSegment(result.journeyId, index + 1,
                                      ordered[index], error)) {
            return failWithRollback(repository, error);
        }
    }

    if (!repository.commit(error)) {
        return failWithRollback(repository,
                                error.isEmpty() ? "Commit failed" : error);
    }
    result.ok = true;
    result.chargedAmount = latestTotal;
    return result;
}

OperationResult JourneyBookingService::refundJourney(
    int journeyId, int userId, JourneyRepository& repository,
    const QDateTime& now) {
    OperationResult result;
    QString error;
    if (!repository.begin(error)) {
        result.error = error.isEmpty() ? "Transaction start failed" : error;
        return result;
    }

    JourneySummary journey;
    if (!repository.loadJourneyForUpdate(journeyId, journey, error)) {
        return failWithRollback(repository,
                                error.isEmpty() ? "Journey not found" : error);
    }
    if (journey.userId != userId) {
        return failWithRollback(repository, "Journey does not belong to user");
    }
    if (journey.status == "Refunded" || journey.status == "Replaced") {
        return failWithRollback(repository, "Journey cannot be refunded");
    }
    if (journey.legs.isEmpty() || journey.legs.first().departure <= now) {
        return failWithRollback(repository, "Journey has already departed");
    }

    if (!repository.markJourneyAndSegments(journeyId, "Refunded", error)) {
        return failWithRollback(repository, error);
    }
    const double refundAmount = journey.totalPrice * 0.9;
    if (!repository.creditBalance(userId, refundAmount, error)) {
        return failWithRollback(repository, error);
    }
    if (!repository.commit(error)) {
        return failWithRollback(repository,
                                error.isEmpty() ? "Commit failed" : error);
    }
    result.ok = true;
    result.journeyId = journeyId;
    result.journeyNumber = journey.journeyNumber;
    return result;
}

OperationResult JourneyBookingService::rescheduleJourney(
    int journeyId, int userId, const QList<int>& newFlightIds,
    JourneyRepository& repository, const QDateTime& now) {
    OperationResult result;
    if (newFlightIds.isEmpty() || newFlightIds.size() > 3) {
        result.error = "Journey must contain one to three segments";
        return result;
    }

    QString error;
    if (!repository.begin(error)) {
        result.error = error.isEmpty() ? "Transaction start failed" : error;
        return result;
    }

    JourneySummary oldJourney;
    if (!repository.loadJourneyForUpdate(journeyId, oldJourney, error)) {
        return failWithRollback(repository,
                                error.isEmpty() ? "Journey not found" : error);
    }
    if (oldJourney.userId != userId) {
        return failWithRollback(repository, "Journey does not belong to user");
    }
    if (oldJourney.status == "Refunded" || oldJourney.status == "Replaced" ||
        oldJourney.rescheduleCount >= 1) {
        return failWithRollback(repository, "Journey cannot be rescheduled");
    }

    QList<FlightLeg> locked;
    if (!repository.lockFlights(newFlightIds, locked, error)) {
        return failWithRollback(repository, error);
    }
    QList<FlightLeg> ordered;
    if (!orderLockedLegs(newFlightIds, locked, ordered, error) ||
        !JourneySearchService::validateLegs(ordered, now, &error)) {
        return failWithRollback(repository, error);
    }
    if (oldJourney.legs.isEmpty() ||
        ordered.first().origin.id != oldJourney.legs.first().origin.id ||
        ordered.last().destination.id != oldJourney.legs.last().destination.id) {
        return failWithRollback(repository,
                                "Replacement journey must keep the same endpoints");
    }

    double newTotal = 0.0;
    for (const FlightLeg& leg : ordered) newTotal += leg.price;
    const double difference = newTotal - oldJourney.totalPrice;
    if (difference > 0 &&
        !repository.deductBalance(userId, difference, error)) {
        return failWithRollback(repository, error);
    }
    if (difference < 0 &&
        !repository.creditBalance(userId, -difference, error)) {
        return failWithRollback(repository, error);
    }
    if (!repository.replaceJourneySegments(journeyId, ordered, newTotal, error)) {
        return failWithRollback(repository, error);
    }
    if (!repository.commit(error)) {
        return failWithRollback(repository,
                                error.isEmpty() ? "Commit failed" : error);
    }

    result.ok = true;
    result.journeyId = journeyId;
    result.journeyNumber = oldJourney.journeyNumber;
    result.chargedAmount = qMax(0.0, difference);
    return result;
}
