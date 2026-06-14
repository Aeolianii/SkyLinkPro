#include <QtTest>

#include <QFile>

class SqlSchemaTest : public QObject {
    Q_OBJECT

private slots:
    void resetScriptDefinesJourneySchema();
    void repositoryUsesAtomicSql();
    void flightServiceLoadsAirportCandidates();
    void checkInClaimsOnlyAnActiveMatchingSegment();
};

void SqlSchemaTest::resetScriptDefinesJourneySchema() {
    QFile file(QStringLiteral(SKYLINK_SOURCE_DIR) + "/MySQL生成代码.txt");
    QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
             qPrintable(file.errorString()));
    QString sql = QString::fromUtf8(file.readAll()).toUpper();
    sql.replace(QRegularExpression("\\s+"), " ");

    const QStringList required{
        "CREATE TABLE AIRPORTS",
        "CREATE TABLE JOURNEYS",
        "ORIGIN_AIRPORT_ID",
        "DESTINATION_AIRPORT_ID",
        "REQUEST_ID VARCHAR(64) NOT NULL",
        "UNIQUE (REQUEST_ID)",
        "JOURNEY_ID INT NOT NULL",
        "SEGMENT_ORDER TINYINT NOT NULL",
        "CURRENT_REVISION TINYINT NOT NULL",
        "REVISION TINYINT NOT NULL",
        "UNIQUE (JOURNEY_ID, REVISION, SEGMENT_ORDER)",
        "UNIQUE (FLIGHT_ID, SEAT_ROW, SEAT_COL)",
        "SEAT_ROW INT DEFAULT NULL",
        "SEAT_COL INT DEFAULT NULL"
    };

    for (const QString& fragment : required) {
        QVERIFY2(sql.contains(fragment), qPrintable("Missing SQL fragment: " + fragment));
    }
}

void SqlSchemaTest::repositoryUsesAtomicSql() {
    QFile file(QStringLiteral(SKYLINK_SOURCE_DIR) + "/qt_sql_journey_repository.cpp");
    QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
             qPrintable(file.errorString()));
    QString source = QString::fromUtf8(file.readAll()).toUpper();

    const QStringList required{
        "FOR UPDATE",
        "BALANCE >= :AMOUNT",
        "NUMROWSAFFECTED()",
        "INSERT INTO JOURNEYS",
        "INSERT INTO BOOKINGS",
        "SEGMENT_ORDER",
        "DB.COMMIT()"
    };
    for (const QString& fragment : required) {
        QVERIFY2(source.contains(fragment),
                 qPrintable("Missing repository fragment: " + fragment));
    }
}

void SqlSchemaTest::flightServiceLoadsAirportCandidates() {
    QFile file(QStringLiteral(SKYLINK_SOURCE_DIR) + "/flight_service.cpp");
    QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
             qPrintable(file.errorString()));
    QString source = QString::fromUtf8(file.readAll()).toUpper();

    const QStringList required{
        "JOIN AIRPORTS",
        "ORIGIN_AIRPORT_ID",
        "DESTINATION_AIRPORT_ID",
        "STATUS <> 'CANCELLED'",
        "JOURNEYSEARCHSERVICE::SEARCH",
        "JOURNEYBOOKINGSERVICE::BOOK"
    };
    for (const QString& fragment : required) {
        QVERIFY2(source.contains(fragment),
                 qPrintable("Missing flight service fragment: " + fragment));
    }
}

void SqlSchemaTest::checkInClaimsOnlyAnActiveMatchingSegment() {
    QFile file(QStringLiteral(SKYLINK_SOURCE_DIR) + "/checkin_dialog.cpp");
    QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
             qPrintable(file.errorString()));
    QString source = QString::fromUtf8(file.readAll()).toUpper();

    const QStringList required{
        "WHERE ID = :BID",
        "AND FLIGHT_ID = :FID",
        "AND STATUS = 'PAID'",
        "Q.BINDVALUE(\":FID\", M_FLIGHTID)",
        "Q.NUMROWSAFFECTED() == 1"
    };
    for (const QString& fragment : required) {
        QVERIFY2(source.contains(fragment),
                 qPrintable("Missing check-in safety fragment: " + fragment));
    }
}

QTEST_MAIN(SqlSchemaTest)
#include "test_sql_schema.moc"
