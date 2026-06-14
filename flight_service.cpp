#include "flight_service.h"

#include "journey_booking_service.h"
#include "journey_search_service.h"
#include "qt_sql_journey_repository.h"

#include <QSqlQuery>

namespace {
FlightLeg readCandidate(const QSqlQuery& query) {
    FlightLeg leg;
    leg.id = query.value("flight_id").toInt();
    leg.code = query.value("flight_code").toString();
    leg.airline = query.value("airline").toString();
    leg.origin.id = query.value("origin_airport_id").toInt();
    leg.origin.code = query.value("origin_code").toString();
    leg.origin.name = query.value("origin_name").toString();
    leg.origin.city = query.value("origin_city").toString();
    leg.origin.minTransferMinutes = query.value("origin_transfer").toInt();
    leg.destination.id = query.value("destination_airport_id").toInt();
    leg.destination.code = query.value("destination_code").toString();
    leg.destination.name = query.value("destination_name").toString();
    leg.destination.city = query.value("destination_city").toString();
    leg.destination.minTransferMinutes = query.value("destination_transfer").toInt();
    leg.departure = query.value("dep_time").toDateTime();
    leg.arrival = query.value("arr_time").toDateTime();
    leg.model = query.value("model").toString();
    leg.price = query.value("price").toDouble();
    leg.status = query.value("status").toString();
    return leg;
}
}

QList<JourneyPlan> FlightService::searchJourneys(
    const QString& fromCity, const QString& toCity, const QDate& date,
    bool allowTransfers, JourneySortMode sortMode) {
    QList<FlightLeg> candidates;
    QSqlDatabase db = DbManager::getConn();
    if (!db.open()) return {};

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime selectedStart(date, QTime(0, 0));
    const QDateTime windowStart = qMax(now, selectedStart);
    const QDateTime windowEnd = selectedStart.addSecs(48 * 60 * 60);
    QSqlQuery query(db);
    query.prepare(
        "SELECT f.id AS flight_id, f.flight_code, f.airline, "
        "f.origin_airport_id, oa.airport_code AS origin_code, "
        "oa.airport_name AS origin_name, oa.city_name AS origin_city, "
        "oa.min_transfer_minutes AS origin_transfer, "
        "f.destination_airport_id, da.airport_code AS destination_code, "
        "da.airport_name AS destination_name, da.city_name AS destination_city, "
        "da.min_transfer_minutes AS destination_transfer, f.dep_time, f.arr_time, "
        "f.model, f.price, f.status FROM flights f "
        "JOIN airports oa ON oa.id=f.origin_airport_id "
        "JOIN airports da ON da.id=f.destination_airport_id "
        "WHERE f.dep_time >= :start AND f.dep_time <= :end "
        "AND f.status <> 'CANCELLED' ORDER BY f.dep_time");
    query.bindValue(":start", windowStart);
    query.bindValue(":end", windowEnd);
    if (query.exec()) {
        while (query.next()) candidates.append(readCandidate(query));
    }
    db.close();
    return JourneySearchService::search(candidates, fromCity, toCity, now,
                                        allowTransfers, sortMode);
}

OperationResult FlightService::bookJourney(const BookingRequest& request) {
    QtSqlJourneyRepository repository;
    return JourneyBookingService::book(
        request, repository, QDateTime::currentDateTime());
}

QList<JourneySummary> FlightService::getUserJourneys(int userId) {
    QList<int> journeyIds;
    QSqlDatabase db = DbManager::getConn();
    if (!db.open()) return {};
    QSqlQuery query(db);
    query.prepare("SELECT id FROM journeys WHERE user_id=:uid ORDER BY id DESC");
    query.bindValue(":uid", userId);
    if (query.exec()) {
        while (query.next()) journeyIds.append(query.value(0).toInt());
    }
    db.close();

    QList<JourneySummary> journeys;
    for (int journeyId : journeyIds) {
        QtSqlJourneyRepository repository;
        QString error;
        JourneySummary journey;
        if (repository.begin(error) &&
            repository.loadJourneyForUpdate(journeyId, journey, error) &&
            repository.commit(error)) {
            journeys.append(journey);
        }
    }
    return journeys;
}

OperationResult FlightService::refundJourney(int journeyId, int userId) {
    QtSqlJourneyRepository repository;
    return JourneyBookingService::refundJourney(
        journeyId, userId, repository, QDateTime::currentDateTime());
}

OperationResult FlightService::rescheduleJourney(
    int journeyId, int userId, const QList<int>& newFlightIds) {
    QtSqlJourneyRepository repository;
    return JourneyBookingService::rescheduleJourney(
        journeyId, userId, newFlightIds, repository, QDateTime::currentDateTime());
}

QList<QVariantMap> FlightService::getHotRecommendations() {
    QList<QVariantMap> results;
    QSqlDatabase db = DbManager::getConn();
    if (!db.open()) return results;
    QSqlQuery query(db);
    query.exec("SELECT f.id, f.flight_code, oa.city_name AS origin, "
               "da.city_name AS destination, f.dep_time, f.price "
               "FROM flights f "
               "JOIN airports oa ON oa.id=f.origin_airport_id "
               "JOIN airports da ON da.id=f.destination_airport_id "
               "WHERE f.status <> 'CANCELLED' AND f.dep_time > NOW() "
               "ORDER BY f.price ASC LIMIT 3");
    while (query.next()) {
        QVariantMap item;
        item["id"] = query.value("id");
        item["flight_code"] = query.value("flight_code");
        item["origin"] = query.value("origin");
        item["destination"] = query.value("destination");
        item["dep_time"] = query.value("dep_time");
        item["price"] = query.value("price");
        results.append(item);
    }
    db.close();
    return results;
}

bool FlightService::verifyPassword(int userId, const QString& password) {
    QSqlDatabase db = DbManager::getConn();
    if (!db.open()) return false;
    QSqlQuery query(db);
    query.prepare("SELECT id FROM users WHERE id=:uid AND password=:password");
    query.bindValue(":uid", userId);
    query.bindValue(":password", password);
    const bool found = query.exec() && query.next();
    db.close();
    return found;
}

int FlightService::findUserByName(const QString& username) {
    QSqlDatabase db = DbManager::getConn();
    if (!db.open()) return -1;
    QSqlQuery query(db);
    query.prepare("SELECT id FROM users WHERE username=:username");
    query.bindValue(":username", username);
    const int id = query.exec() && query.next() ? query.value(0).toInt() : -1;
    db.close();
    return id;
}

QList<QVariantMap> FlightService::getFlightStatus(const QString& keyword) {
    QList<QVariantMap> results;
    QSqlDatabase db = DbManager::getConn();
    if (!db.open()) return results;
    QSqlQuery query(db);
    QString sql = "SELECT f.flight_code, oa.airport_code AS origin, "
                  "da.airport_code AS destination, f.dep_time, f.arr_time, "
                  "f.status FROM flights f "
                  "JOIN airports oa ON oa.id=f.origin_airport_id "
                  "JOIN airports da ON da.id=f.destination_airport_id WHERE 1=1";
    if (keyword.isEmpty()) {
        sql += " AND f.dep_time BETWEEN :start AND :end";
    } else {
        sql += " AND f.flight_code LIKE :keyword";
    }
    sql += " ORDER BY f.dep_time LIMIT 50";
    query.prepare(sql);
    const QDateTime now = QDateTime::currentDateTime();
    if (keyword.isEmpty()) {
        query.bindValue(":start", now.addDays(-1));
        query.bindValue(":end", now.addDays(2));
    } else {
        query.bindValue(":keyword", "%" + keyword + "%");
    }
    if (query.exec()) {
        while (query.next()) {
            QVariantMap item;
            item["flight_code"] = query.value("flight_code");
            item["route"] = query.value("origin").toString() + " -> " +
                            query.value("destination").toString();
            const QDateTime departure = query.value("dep_time").toDateTime();
            const QDateTime arrival = query.value("arr_time").toDateTime();
            item["dep_time"] = departure;
            item["arr_time"] = arrival;
            QString status = query.value("status").toString().toUpper();
            if (status == "ON TIME") {
                if (now >= arrival) status = "ARRIVED";
                else if (now >= departure) status = "FLYING";
                else if (now >= departure.addSecs(-40 * 60)) status = "BOARDING";
            }
            item["status"] = status;
            results.append(item);
        }
    }
    db.close();
    return results;
}
