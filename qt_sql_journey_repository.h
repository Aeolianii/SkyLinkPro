#ifndef QT_SQL_JOURNEY_REPOSITORY_H
#define QT_SQL_JOURNEY_REPOSITORY_H

#include "journey_repository.h"

#include <QSqlDatabase>

class QtSqlJourneyRepository : public JourneyRepository {
public:
    QtSqlJourneyRepository();
    ~QtSqlJourneyRepository() override;

    bool begin(QString& error) override;
    bool rollback(QString& error) override;
    bool commit(QString& error) override;
    bool findByRequestId(int userId, const QString& requestId,
                         JourneySummary& existing, QString& error) override;
    bool lockFlights(const QList<int>& flightIds,
                     QList<FlightLeg>& legs, QString& error) override;
    bool deductBalance(int userId, double amount, QString& error) override;
    bool insertJourney(const BookingRequest& request, double total,
                       int& journeyId, QString& journeyNumber,
                       QString& error) override;
    bool insertSegment(int journeyId, int segmentOrder,
                       const FlightLeg& leg, QString& error) override;
    bool loadJourneyForUpdate(int journeyId, JourneySummary& journey,
                              QString& error) override;
    bool markJourneyAndSegments(int journeyId, const QString& status,
                                QString& error) override;
    bool creditBalance(int userId, double amount, QString& error) override;
    bool replaceJourneySegments(int journeyId, const QList<FlightLeg>& newLegs,
                                double newTotal, QString& error) override;

private:
    QSqlDatabase m_db;
    bool m_inTransaction = false;

    bool ensureOpen(QString& error);
};

#endif
