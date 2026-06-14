#include "qt_sql_journey_repository.h"

#include "db_conn.h"

#include <QHash>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
QString queryError(const QSqlQuery& query, const QString& fallback) {
    const QString detail = query.lastError().text();
    return detail.isEmpty() ? fallback : fallback + ": " + detail;
}

FlightLeg readFlight(const QSqlQuery& query) {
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
    leg.price = query.value("flight_price").toDouble();
    leg.status = query.value("flight_status").toString();
    return leg;
}

QString flightSelect() {
    return "SELECT f.id AS flight_id, f.flight_code, f.airline, "
           "f.origin_airport_id, oa.airport_code AS origin_code, "
           "oa.airport_name AS origin_name, oa.city_name AS origin_city, "
           "oa.min_transfer_minutes AS origin_transfer, "
           "f.destination_airport_id, da.airport_code AS destination_code, "
           "da.airport_name AS destination_name, da.city_name AS destination_city, "
           "da.min_transfer_minutes AS destination_transfer, "
           "f.dep_time, f.arr_time, f.model, f.price AS flight_price, "
           "f.status AS flight_status FROM flights f "
           "JOIN airports oa ON oa.id = f.origin_airport_id "
           "JOIN airports da ON da.id = f.destination_airport_id ";
}
}

QtSqlJourneyRepository::QtSqlJourneyRepository()
    : m_db(DbManager::getConn(true)) {}

QtSqlJourneyRepository::~QtSqlJourneyRepository() {
    if (m_inTransaction) m_db.rollback();
    DbManager::removeConn(m_db);
}

bool QtSqlJourneyRepository::ensureOpen(QString& error) {
    if (m_db.isOpen() || m_db.open()) return true;
    error = m_db.lastError().text();
    return false;
}

bool QtSqlJourneyRepository::begin(QString& error) {
    if (!ensureOpen(error)) return false;
    if (!m_db.transaction()) {
        error = m_db.lastError().text();
        return false;
    }
    m_inTransaction = true;
    return true;
}

bool QtSqlJourneyRepository::rollback(QString& error) {
    if (!m_inTransaction) return true;
    const bool ok = m_db.rollback();
    m_inTransaction = false;
    if (!ok) error = m_db.lastError().text();
    return ok;
}

bool QtSqlJourneyRepository::commit(QString& error) {
    if (!m_inTransaction) return false;
    const bool ok = m_db.commit();
    if (!ok) error = m_db.lastError().text();
    m_inTransaction = !ok;
    return ok;
}

bool QtSqlJourneyRepository::findByRequestId(
    int userId, const QString& requestId, JourneySummary& existing,
    QString& error) {
    QSqlQuery query(m_db);
    query.prepare("SELECT id, journey_number, total_price, status, "
                  "reschedule_count, current_revision "
                  "FROM journeys WHERE user_id=:uid AND request_id=:request_id");
    query.bindValue(":uid", userId);
    query.bindValue(":request_id", requestId);
    if (!query.exec()) {
        error = queryError(query, "Request lookup failed");
        return false;
    }
    if (!query.next()) return false;
    existing.id = query.value("id").toInt();
    existing.journeyNumber = query.value("journey_number").toString();
    existing.totalPrice = query.value("total_price").toDouble();
    existing.status = query.value("status").toString();
    existing.rescheduleCount = query.value("reschedule_count").toInt();
    existing.currentRevision = query.value("current_revision").toInt();
    return true;
}

bool QtSqlJourneyRepository::lockFlights(
    const QList<int>& flightIds, QList<FlightLeg>& legs, QString& error) {
    if (flightIds.isEmpty()) {
        error = "No flights selected";
        return false;
    }
    QStringList placeholders;
    for (int index = 0; index < flightIds.size(); ++index) {
        placeholders << QString(":id%1").arg(index);
    }
    QSqlQuery query(m_db);
    query.prepare(flightSelect() +
                  "WHERE f.id IN (" + placeholders.join(",") + ") FOR UPDATE");
    for (int index = 0; index < flightIds.size(); ++index) {
        query.bindValue(placeholders[index], flightIds[index]);
    }
    if (!query.exec()) {
        error = queryError(query, "Flight locking failed");
        return false;
    }
    while (query.next()) legs.append(readFlight(query));
    return legs.size() == flightIds.size();
}

bool QtSqlJourneyRepository::deductBalance(
    int userId, double amount, QString& error) {
    QSqlQuery query(m_db);
    query.prepare("UPDATE users SET balance=balance-:amount "
                  "WHERE id=:uid AND balance >= :amount");
    query.bindValue(":amount", amount);
    query.bindValue(":uid", userId);
    if (!query.exec() || query.numRowsAffected() != 1) {
        error = queryError(query, "Insufficient balance");
        return false;
    }
    return true;
}

bool QtSqlJourneyRepository::insertJourney(
    const BookingRequest& request, double total, int& journeyId,
    QString& journeyNumber, QString& error) {
    journeyNumber = "J-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO journeys "
                  "(journey_number, request_id, user_id, passenger_id, "
                  "passenger_name, total_price, status, reschedule_count, "
                  "current_revision, booking_time) "
                  "VALUES (:number, :request, :uid, :pid, :name, :total, "
                  "'Paid', 0, 1, NOW())");
    query.bindValue(":number", journeyNumber);
    query.bindValue(":request", request.requestId);
    query.bindValue(":uid", request.userId);
    query.bindValue(":pid", request.passengerId);
    query.bindValue(":name", request.passengerName);
    query.bindValue(":total", total);
    if (!query.exec()) {
        error = queryError(query, "Journey insertion failed");
        return false;
    }
    journeyId = query.lastInsertId().toInt();
    return journeyId > 0;
}

bool QtSqlJourneyRepository::insertSegment(
    int journeyId, int segmentOrder, const FlightLeg& leg, QString& error) {
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO bookings "
                  "(journey_id, flight_id, revision, segment_order, seat_row, "
                  "seat_col, status, price, booking_time) "
                  "VALUES (:journey, :flight, 1, :segment_order, NULL, NULL, "
                  "'Paid', :price, NOW())");
    query.bindValue(":journey", journeyId);
    query.bindValue(":flight", leg.id);
    query.bindValue(":segment_order", segmentOrder);
    query.bindValue(":price", leg.price);
    if (query.exec()) return true;
    error = queryError(query, "Segment insertion failed");
    return false;
}

bool QtSqlJourneyRepository::loadJourneyForUpdate(
    int journeyId, JourneySummary& journey, QString& error) {
    QSqlQuery query(m_db);
    query.prepare("SELECT id, user_id, journey_number, passenger_name, total_price, "
                  "status, reschedule_count, current_revision "
                  "FROM journeys WHERE id=:id FOR UPDATE");
    query.bindValue(":id", journeyId);
    if (!query.exec() || !query.next()) {
        error = queryError(query, "Journey locking failed");
        return false;
    }
    journey.id = query.value("id").toInt();
    journey.userId = query.value("user_id").toInt();
    journey.journeyNumber = query.value("journey_number").toString();
    journey.passengerName = query.value("passenger_name").toString();
    journey.totalPrice = query.value("total_price").toDouble();
    journey.status = query.value("status").toString();
    journey.rescheduleCount = query.value("reschedule_count").toInt();
    journey.currentRevision = query.value("current_revision").toInt();

    QSqlQuery segments(m_db);
    segments.prepare(
        "SELECT b.id AS booking_id, b.revision, b.segment_order, b.seat_row, "
        "b.seat_col, b.status AS booking_status, b.price AS booking_price, x.* "
        "FROM bookings b JOIN (" + flightSelect() +
        ") x ON x.flight_id=b.flight_id "
        "WHERE b.journey_id=:id AND b.revision=:revision "
        "ORDER BY b.segment_order");
    segments.bindValue(":id", journeyId);
    segments.bindValue(":revision", journey.currentRevision);
    if (!segments.exec()) {
        error = queryError(segments, "Journey segments loading failed");
        return false;
    }
    while (segments.next()) {
        JourneySegment segment;
        segment.bookingId = segments.value("booking_id").toInt();
        segment.revision = segments.value("revision").toInt();
        segment.segmentOrder = segments.value("segment_order").toInt();
        if (!segments.value("seat_row").isNull()) {
            segment.seatRow = segments.value("seat_row").toInt();
            segment.seatCol = segments.value("seat_col").toInt();
        }
        segment.status = segments.value("booking_status").toString();
        segment.price = segments.value("booking_price").toDouble();
        segment.flight = readFlight(segments);
        journey.segments.append(segment);
        journey.legs.append(segment.flight);
    }
    return !journey.legs.isEmpty();
}

bool QtSqlJourneyRepository::markJourneyAndSegments(
    int journeyId, const QString& status, QString& error) {
    QSqlQuery journeyQuery(m_db);
    journeyQuery.prepare("UPDATE journeys SET status=:status WHERE id=:id");
    journeyQuery.bindValue(":status", status);
    journeyQuery.bindValue(":id", journeyId);
    if (!journeyQuery.exec()) {
        error = queryError(journeyQuery, "Journey status update failed");
        return false;
    }
    QSqlQuery segmentQuery(m_db);
    segmentQuery.prepare("UPDATE bookings SET status=:status, seat_row=NULL, "
                         "seat_col=NULL WHERE journey_id=:id "
                         "AND status <> 'Replaced'");
    segmentQuery.bindValue(":status", status);
    segmentQuery.bindValue(":id", journeyId);
    if (segmentQuery.exec()) return true;
    error = queryError(segmentQuery, "Segment status update failed");
    return false;
}

bool QtSqlJourneyRepository::creditBalance(
    int userId, double amount, QString& error) {
    QSqlQuery query(m_db);
    query.prepare("UPDATE users SET balance=balance+:amount WHERE id=:uid");
    query.bindValue(":amount", amount);
    query.bindValue(":uid", userId);
    if (!query.exec() || query.numRowsAffected() != 1) {
        error = queryError(query, "Balance credit failed");
        return false;
    }
    return true;
}

bool QtSqlJourneyRepository::replaceJourneySegments(
    int journeyId, const QList<FlightLeg>& newLegs, double newTotal,
    QString& error) {
    QSqlQuery oldSegments(m_db);
    oldSegments.prepare("UPDATE bookings SET status='Replaced', seat_row=NULL, "
                        "seat_col=NULL WHERE journey_id=:id "
                        "AND revision=(SELECT current_revision FROM journeys "
                        "WHERE id=:id)");
    oldSegments.bindValue(":id", journeyId);
    if (!oldSegments.exec()) {
        error = queryError(oldSegments, "Old segment replacement failed");
        return false;
    }

    QSqlQuery updateJourney(m_db);
    updateJourney.prepare("UPDATE journeys SET total_price=:total, status='Paid', "
                          "reschedule_count=reschedule_count+1, "
                          "current_revision=current_revision+1 WHERE id=:id");
    updateJourney.bindValue(":total", newTotal);
    updateJourney.bindValue(":id", journeyId);
    if (!updateJourney.exec()) {
        error = queryError(updateJourney, "Journey replacement failed");
        return false;
    }

    QSqlQuery revisionQuery(m_db);
    revisionQuery.prepare("SELECT current_revision FROM journeys WHERE id=:id");
    revisionQuery.bindValue(":id", journeyId);
    if (!revisionQuery.exec() || !revisionQuery.next()) {
        error = queryError(revisionQuery, "Journey revision lookup failed");
        return false;
    }
    const int revision = revisionQuery.value(0).toInt();

    for (int index = 0; index < newLegs.size(); ++index) {
        QSqlQuery insert(m_db);
        insert.prepare("INSERT INTO bookings "
                       "(journey_id, flight_id, revision, segment_order, "
                       "seat_row, seat_col, status, price, booking_time) "
                       "VALUES (:journey, :flight, :revision, :segment_order, "
                       "NULL, NULL, 'Paid', :price, NOW())");
        insert.bindValue(":journey", journeyId);
        insert.bindValue(":flight", newLegs[index].id);
        insert.bindValue(":revision", revision);
        insert.bindValue(":segment_order", index + 1);
        insert.bindValue(":price", newLegs[index].price);
        if (!insert.exec()) {
            error = queryError(insert, "Replacement segment insertion failed");
            return false;
        }
    }
    return true;
}
