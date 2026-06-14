#ifndef JOURNEY_BOOKING_SERVICE_H
#define JOURNEY_BOOKING_SERVICE_H

#include "journey_models.h"

class JourneyRepository;

class JourneyBookingService {
public:
    static OperationResult book(const BookingRequest& request,
                                JourneyRepository& repository,
                                const QDateTime& now);
    static OperationResult refundJourney(int journeyId, int userId,
                                         JourneyRepository& repository,
                                         const QDateTime& now);
    static OperationResult rescheduleJourney(int journeyId, int userId,
                                             const QList<int>& newFlightIds,
                                             JourneyRepository& repository,
                                             const QDateTime& now);
};

#endif
