#ifndef JOURNEY_MODELS_H
#define JOURNEY_MODELS_H

#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

enum class JourneySortMode { Recommended, LowestPrice, ShortestDuration };

struct Airport {
    int id = 0;
    QString code;
    QString name;
    QString city;
    int minTransferMinutes = 120;
};

struct FlightLeg {
    int id = 0;
    QString code;
    QString airline;
    Airport origin;
    Airport destination;
    QDateTime departure;
    QDateTime arrival;
    QString model;
    double price = 0.0;
    QString status;
};

struct JourneyPlan {
    QList<FlightLeg> legs;
    double totalPrice = 0.0;
    qint64 totalDurationMinutes = 0;
    int transferCount = 0;
    double recommendationScore = 0.0;
};

struct JourneySegment {
    int bookingId = 0;
    int revision = 1;
    int segmentOrder = 0;
    FlightLeg flight;
    std::optional<int> seatRow;
    std::optional<int> seatCol;
    QString status;
    double price = 0.0;
};

struct JourneySummary {
    int id = 0;
    int userId = 0;
    QString journeyNumber;
    QString passengerName;
    double totalPrice = 0.0;
    QString status;
    int rescheduleCount = 0;
    int currentRevision = 1;
    QList<FlightLeg> legs;
    QList<JourneySegment> segments;
};

struct BookingRequest {
    QString requestId;
    int userId = 0;
    int passengerId = 0;
    QString passengerName;
    QList<int> flightIds;
};

struct OperationResult {
    bool ok = false;
    int journeyId = 0;
    QString journeyNumber;
    double chargedAmount = 0.0;
    QString error;
};

#endif
