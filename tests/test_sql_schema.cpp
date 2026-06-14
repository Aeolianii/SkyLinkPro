#include <QtTest>

#include <QFile>

class SqlSchemaTest : public QObject {
    Q_OBJECT

private slots:
    void resetScriptDefinesJourneySchema();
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
        "UNIQUE (JOURNEY_ID, SEGMENT_ORDER)",
        "UNIQUE (FLIGHT_ID, SEAT_ROW, SEAT_COL)",
        "SEAT_ROW INT DEFAULT NULL",
        "SEAT_COL INT DEFAULT NULL"
    };

    for (const QString& fragment : required) {
        QVERIFY2(sql.contains(fragment), qPrintable("Missing SQL fragment: " + fragment));
    }
}

QTEST_MAIN(SqlSchemaTest)
#include "test_sql_schema.moc"
