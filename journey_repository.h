#ifndef JOURNEY_REPOSITORY_H
#define JOURNEY_REPOSITORY_H

#include "journey_models.h"

class JourneyRepository {
public:
    virtual ~JourneyRepository() = default;

    virtual bool begin(QString& error) = 0;
    virtual bool rollback(QString& error) = 0;
    virtual bool commit(QString& error) = 0;
    virtual bool findByRequestId(int userId, const QString& requestId,
                                 JourneySummary& existing, QString& error) = 0;
    virtual bool lockFlights(const QList<int>& flightIds,
                             QList<FlightLeg>& legs, QString& error) = 0;
    virtual bool deductBalance(int userId, double amount, QString& error) = 0;
    virtual bool insertJourney(const BookingRequest& request, double total,
                               int& journeyId, QString& journeyNumber,
                               QString& error) = 0;
    virtual bool insertSegment(int journeyId, int segmentOrder,
                               const FlightLeg& leg, QString& error) = 0;
    virtual bool loadJourneyForUpdate(int journeyId, JourneySummary& journey,
                                      QString& error) = 0;
    virtual bool markJourneyAndSegments(int journeyId, const QString& status,
                                        QString& error) = 0;
    virtual bool creditBalance(int userId, double amount, QString& error) = 0;
    virtual bool replaceJourneySegments(int journeyId,
                                        const QList<FlightLeg>& newLegs,
                                        double newTotal, QString& error) = 0;
};

#endif
