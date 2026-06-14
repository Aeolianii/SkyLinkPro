#include <QtTest>

#include "journey_models.h"
#include "journey_search_service.h"

class JourneySearchTest : public QObject {
    Q_OBJECT

private slots:
    void constructsJourneyPlan();
    void findsDirectOneAndTwoTransferRoutes();
    void rejectsCrossAirportConnection();
    void excludesCancelledDepartedAndCyclicRoutes();
    void enforcesTransferAndDurationBoundaries();
    void scoresAndSortsPlans();

private:
    static Airport airport(int id, const char* code, const char* city,
                           int minTransferMinutes = 120);
    static FlightLeg leg(int id, const Airport& from, const Airport& to,
                         const QDateTime& departure, int durationMinutes,
                         double price, const char* status = "ON TIME");
};

void JourneySearchTest::constructsJourneyPlan() {
    JourneyPlan plan;
    plan.transferCount = 2;

    QCOMPARE(plan.transferCount, 2);
    QVERIFY(plan.legs.isEmpty());
}

Airport JourneySearchTest::airport(int id, const char* code, const char* city,
                                   int minTransferMinutes) {
    Airport value;
    value.id = id;
    value.code = code;
    value.name = QString(code) + " Airport";
    value.city = city;
    value.minTransferMinutes = minTransferMinutes;
    return value;
}

FlightLeg JourneySearchTest::leg(int id, const Airport& from, const Airport& to,
                                 const QDateTime& departure, int durationMinutes,
                                 double price, const char* status) {
    FlightLeg value;
    value.id = id;
    value.code = QString("F%1").arg(id);
    value.origin = from;
    value.destination = to;
    value.departure = departure;
    value.arrival = departure.addSecs(durationMinutes * 60);
    value.price = price;
    value.status = status;
    return value;
}

void JourneySearchTest::findsDirectOneAndTwoTransferRoutes() {
    const QDateTime now(QDate(2026, 7, 1), QTime(6, 0));
    const Airport pek = airport(1, "PEK", "Beijing");
    const Airport pvg = airport(2, "PVG", "Shanghai");
    const Airport can = airport(3, "CAN", "Guangzhou");
    const Airport syx = airport(4, "SYX", "Sanya");

    const QList<FlightLeg> flights{
        leg(1, pek, syx, now.addSecs(3 * 3600), 240, 2600),
        leg(2, pek, can, now.addSecs(2 * 3600), 180, 1000),
        leg(3, can, syx, now.addSecs(8 * 3600), 120, 700),
        leg(4, pek, pvg, now.addSecs(1 * 3600), 120, 600),
        leg(5, pvg, can, now.addSecs(6 * 3600), 150, 500),
        leg(6, can, syx, now.addSecs(12 * 3600), 120, 550)
    };

    const QList<JourneyPlan> plans = JourneySearchService::search(
        flights, "Beijing", "Sanya", now, true, JourneySortMode::Recommended);

    QSet<int> legCounts;
    for (const JourneyPlan& plan : plans) {
        legCounts.insert(plan.legs.size());
        QVERIFY(plan.legs.size() <= 3);
    }
    QCOMPARE(legCounts, QSet<int>({1, 2, 3}));
}

void JourneySearchTest::rejectsCrossAirportConnection() {
    const QDateTime now(QDate(2026, 7, 1), QTime(6, 0));
    const Airport pek = airport(1, "PEK", "Beijing");
    const Airport pvg = airport(2, "PVG", "Shanghai");
    const Airport sha = airport(3, "SHA", "Shanghai");
    const Airport hkg = airport(4, "HKG", "Hong Kong");

    const QList<FlightLeg> flights{
        leg(1, pek, pvg, now.addSecs(3600), 120, 500),
        leg(2, sha, hkg, now.addSecs(6 * 3600), 150, 600)
    };

    const QList<JourneyPlan> plans = JourneySearchService::search(
        flights, "Beijing", "Hong Kong", now, true, JourneySortMode::Recommended);

    QVERIFY(plans.isEmpty());
}

void JourneySearchTest::excludesCancelledDepartedAndCyclicRoutes() {
    const QDateTime now(QDate(2026, 7, 1), QTime(12, 0));
    const Airport pek = airport(1, "PEK", "Beijing");
    const Airport pvg = airport(2, "PVG", "Shanghai");
    const Airport hkg = airport(3, "HKG", "Hong Kong");

    const QList<FlightLeg> flights{
        leg(1, pek, hkg, now.addSecs(3600), 180, 800, "CANCELLED"),
        leg(2, pek, hkg, now.addSecs(-3600), 180, 700),
        leg(3, pek, pvg, now.addSecs(3600), 120, 500),
        leg(4, pvg, pek, now.addSecs(6 * 3600), 120, 300)
    };

    const QList<JourneyPlan> plans = JourneySearchService::search(
        flights, "Beijing", "Hong Kong", now, true, JourneySortMode::Recommended);

    QVERIFY(plans.isEmpty());
}

void JourneySearchTest::enforcesTransferAndDurationBoundaries() {
    const QDateTime now(QDate(2026, 7, 1), QTime(6, 0));
    const Airport pek = airport(1, "PEK", "Beijing");
    const Airport pvg = airport(2, "PVG", "Shanghai", 180);
    const Airport hkg = airport(3, "HKG", "Hong Kong");

    QString error;
    QList<FlightLeg> tooShort{
        leg(1, pek, pvg, now.addSecs(3600), 120, 500),
        leg(2, pvg, hkg, now.addSecs(6 * 3600 - 60), 180, 600)
    };
    QVERIFY(!JourneySearchService::validateLegs(tooShort, now, &error));
    QCOMPARE(error, QString("Transfer wait is too short"));

    QList<FlightLeg> accepted = tooShort;
    accepted[1].departure = accepted[0].arrival.addSecs(180 * 60);
    accepted[1].arrival = accepted[1].departure.addSecs(180 * 60);
    QVERIFY(JourneySearchService::validateLegs(accepted, now, &error));

    QList<FlightLeg> tooLongWait = accepted;
    tooLongWait[1].departure = accepted[0].arrival.addSecs(24 * 3600 + 1);
    tooLongWait[1].arrival = tooLongWait[1].departure.addSecs(180 * 60);
    QVERIFY(!JourneySearchService::validateLegs(tooLongWait, now, &error));
    QCOMPARE(error, QString("Transfer wait is too long"));

    const QList<FlightLeg> overDuration{
        leg(10, pek, hkg, now.addSecs(3600), 49 * 60, 500)
    };
    const QList<JourneyPlan> plans = JourneySearchService::search(
        overDuration, "Beijing", "Hong Kong", now, true,
        JourneySortMode::Recommended);
    QVERIFY(plans.isEmpty());
}

void JourneySearchTest::scoresAndSortsPlans() {
    JourneyPlan cheapSlow;
    cheapSlow.totalPrice = 100;
    cheapSlow.totalDurationMinutes = 200;
    cheapSlow.transferCount = 1;

    JourneyPlan expensiveFast;
    expensiveFast.totalPrice = 200;
    expensiveFast.totalDurationMinutes = 100;
    expensiveFast.transferCount = 0;

    QList<JourneyPlan> plans{expensiveFast, cheapSlow};
    JourneySearchService::scoreAndSort(plans, JourneySortMode::LowestPrice);
    QCOMPARE(plans.first().totalPrice, 100.0);

    JourneySearchService::scoreAndSort(plans, JourneySortMode::ShortestDuration);
    QCOMPARE(plans.first().totalDurationMinutes, 100);

    JourneySearchService::scoreAndSort(plans, JourneySortMode::Recommended);
    QCOMPARE(plans.first().recommendationScore, 1.55);
    QCOMPARE(plans.last().recommendationScore, 1.7);
}

QTEST_MAIN(JourneySearchTest)
#include "test_journey_search.moc"
