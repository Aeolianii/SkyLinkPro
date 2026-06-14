#ifndef JOURNEY_SEARCH_SERVICE_H
#define JOURNEY_SEARCH_SERVICE_H

#include "journey_models.h"

class JourneySearchService {
public:
    static QList<JourneyPlan> search(
        const QList<FlightLeg>& candidates,
        const QString& originCity,
        const QString& destinationCity,
        const QDateTime& now,
        bool allowTransfers,
        JourneySortMode sortMode,
        int maxResults = 30);

    static bool validateLegs(
        const QList<FlightLeg>& legs,
        const QDateTime& now,
        QString* error = nullptr);

    static void scoreAndSort(QList<JourneyPlan>& plans, JourneySortMode mode);
};

#endif
