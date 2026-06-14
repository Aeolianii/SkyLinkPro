#ifndef FLIGHT_SERVICE_H
#define FLIGHT_SERVICE_H

#include <QString>
#include <QList>
#include <QDateTime>
#include <QVariantMap>
#include <QRandomGenerator>
#include "db_conn.h"
#include "journey_models.h"

class FlightService {
public:
    static QList<JourneyPlan> searchJourneys(
        const QString& fromCity, const QString& toCity, const QDate& date,
        bool allowTransfers, JourneySortMode sortMode);
    static OperationResult bookJourney(const BookingRequest& request);
    static QList<JourneySummary> getUserJourneys(int userId);
    static OperationResult refundJourney(int journeyId, int userId);
    static OperationResult rescheduleJourney(int journeyId, int userId,
                                             const QList<int>& newFlightIds);

    static QList<QVariantMap> getHotRecommendations();
    static bool verifyPassword(int userId, const QString& password);
    static int findUserByName(const QString& username);
    static QList<QVariantMap> getFlightStatus(const QString& keyword);
};

#endif // FLIGHT_SERVICE_H
