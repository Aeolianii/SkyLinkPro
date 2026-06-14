#include <QtTest>

#include "journey_models.h"

class JourneySearchTest : public QObject {
    Q_OBJECT

private slots:
    void constructsJourneyPlan();
};

void JourneySearchTest::constructsJourneyPlan() {
    JourneyPlan plan;
    plan.transferCount = 2;

    QCOMPARE(plan.transferCount, 2);
    QVERIFY(plan.legs.isEmpty());
}

QTEST_MAIN(JourneySearchTest)
#include "test_journey_search.moc"
