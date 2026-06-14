#include <QtTest>

#include "journey_booking_service.h"
#include "journey_repository.h"

class FakeJourneyRepository : public JourneyRepository {
public:
    QStringList calls;
    QList<FlightLeg> lockedLegs;
    JourneySummary existing;
    bool hasExisting = false;
    bool failDeduct = false;
    bool failCommit = false;
    bool failCredit = false;
    bool failMark = false;
    bool failReplace = false;
    int failSegmentOrder = -1;
    JourneySummary loadedJourney;
    double creditedAmount = 0.0;
    double deductedAmount = 0.0;

    bool begin(QString&) override { calls << "begin"; return true; }
    bool rollback(QString&) override { calls << "rollback"; return true; }
    bool commit(QString&) override { calls << "commit"; return !failCommit; }
    bool findByRequestId(int, const QString&, JourneySummary& value, QString&) override {
        calls << "findByRequest";
        value = existing;
        return hasExisting;
    }
    bool lockFlights(const QList<int>&, QList<FlightLeg>& legs, QString&) override {
        calls << "lockFlights";
        legs = lockedLegs;
        return true;
    }
    bool deductBalance(int, double amount, QString& error) override {
        calls << "deductBalance";
        if (failDeduct) error = "Insufficient balance";
        deductedAmount = failDeduct ? 0.0 : amount;
        return !failDeduct;
    }
    bool insertJourney(const BookingRequest&, double, int& journeyId,
                       QString& number, QString&) override {
        calls << "insertJourney";
        journeyId = 42;
        number = "J-42";
        return true;
    }
    bool insertSegment(int, int order, const FlightLeg&, QString& error) override {
        calls << QString("insertSegment%1").arg(order);
        if (order == failSegmentOrder) error = "Segment insertion failed";
        return order != failSegmentOrder;
    }
    bool loadJourneyForUpdate(int, JourneySummary& journey, QString&) override {
        calls << "loadJourney";
        journey = loadedJourney;
        return loadedJourney.id != 0;
    }
    bool markJourneyAndSegments(int, const QString&, QString& error) override {
        calls << "markJourneyAndSegments";
        if (failMark) error = "Mark failed";
        return !failMark;
    }
    bool creditBalance(int, double amount, QString& error) override {
        calls << "creditBalance";
        creditedAmount = amount;
        if (failCredit) error = "Credit failed";
        return !failCredit;
    }
    bool replaceJourneySegments(int, const QList<FlightLeg>&, double, QString& error) override {
        calls << "replaceJourneySegments";
        if (failReplace) error = "Replace failed";
        return !failReplace;
    }
};

class JourneyBookingServiceTest : public QObject {
    Q_OBJECT

private slots:
    void booksAllSegmentsInOneTransaction();
    void rollsBackWhenSecondSegmentFails();
    void stopsWhenBalanceDeductionFails();
    void returnsFailureWhenCommitFails();
    void returnsExistingJourneyForRepeatedRequest();
    void refundsEverySegmentAsOneJourney();
    void rejectsRefundForDifferentUser();
    void rollsBackRefundWhenCreditFails();
    void reschedulesWholeJourneyAndChargesDifference();
    void refundsDifferenceWhenReplacementIsCheaper();
    void rejectsSecondReschedule();
    void rejectsRescheduleForDifferentUser();
    void rejectsRescheduleThatChangesEndpoints();

private:
    static QDateTime now();
    static QList<FlightLeg> validLegs();
    static BookingRequest request();
};

QDateTime JourneyBookingServiceTest::now() {
    return QDateTime(QDate(2026, 7, 1), QTime(6, 0));
}

QList<FlightLeg> JourneyBookingServiceTest::validLegs() {
    Airport pek{1, "PEK", "Capital", "Beijing", 120};
    Airport pvg{2, "PVG", "Pudong", "Shanghai", 120};
    Airport hkg{3, "HKG", "Hong Kong", "Hong Kong", 120};
    FlightLeg first{11, "F11", "Airline", pek, pvg,
                    now().addSecs(3600), now().addSecs(3 * 3600),
                    "A320", 500, "ON TIME"};
    FlightLeg second{12, "F12", "Airline", pvg, hkg,
                     now().addSecs(6 * 3600), now().addSecs(9 * 3600),
                     "A320", 700, "ON TIME"};
    return {first, second};
}

BookingRequest JourneyBookingServiceTest::request() {
    BookingRequest value;
    value.requestId = "request-1";
    value.userId = 7;
    value.passengerId = 9;
    value.passengerName = "Passenger";
    value.flightIds = {11, 12};
    return value;
}

void JourneyBookingServiceTest::booksAllSegmentsInOneTransaction() {
    FakeJourneyRepository repository;
    repository.lockedLegs = validLegs();

    OperationResult result =
        JourneyBookingService::book(request(), repository, now());

    QVERIFY(result.ok);
    QCOMPARE(result.chargedAmount, 1200.0);
    QCOMPARE(repository.calls, QStringList({
        "begin", "findByRequest", "lockFlights", "deductBalance",
        "insertJourney", "insertSegment1", "insertSegment2", "commit"
    }));
}

void JourneyBookingServiceTest::rollsBackWhenSecondSegmentFails() {
    FakeJourneyRepository repository;
    repository.lockedLegs = validLegs();
    repository.failSegmentOrder = 2;

    OperationResult result =
        JourneyBookingService::book(request(), repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
    QVERIFY(!repository.calls.contains("commit"));
}

void JourneyBookingServiceTest::stopsWhenBalanceDeductionFails() {
    FakeJourneyRepository repository;
    repository.lockedLegs = validLegs();
    repository.failDeduct = true;

    OperationResult result =
        JourneyBookingService::book(request(), repository, now());

    QVERIFY(!result.ok);
    QVERIFY(!repository.calls.contains("insertJourney"));
    QCOMPARE(repository.calls.last(), QString("rollback"));
}

void JourneyBookingServiceTest::returnsFailureWhenCommitFails() {
    FakeJourneyRepository repository;
    repository.lockedLegs = validLegs();
    repository.failCommit = true;

    OperationResult result =
        JourneyBookingService::book(request(), repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
}

void JourneyBookingServiceTest::returnsExistingJourneyForRepeatedRequest() {
    FakeJourneyRepository repository;
    repository.hasExisting = true;
    repository.existing.id = 88;
    repository.existing.journeyNumber = "J-88";

    OperationResult result =
        JourneyBookingService::book(request(), repository, now());

    QVERIFY(result.ok);
    QCOMPARE(result.journeyId, 88);
    QCOMPARE(result.chargedAmount, 0.0);
    QCOMPARE(repository.calls, QStringList({"begin", "findByRequest", "commit"}));
}

void JourneyBookingServiceTest::refundsEverySegmentAsOneJourney() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 7;
    repository.loadedJourney.totalPrice = 1200;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();

    OperationResult result =
        JourneyBookingService::refundJourney(42, 7, repository, now());

    QVERIFY(result.ok);
    QCOMPARE(repository.creditedAmount, 1080.0);
    QCOMPARE(repository.calls, QStringList({
        "begin", "loadJourney", "markJourneyAndSegments",
        "creditBalance", "commit"
    }));
}

void JourneyBookingServiceTest::rejectsRefundForDifferentUser() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 8;
    repository.loadedJourney.totalPrice = 1200;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();

    OperationResult result =
        JourneyBookingService::refundJourney(42, 7, repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
    QVERIFY(!repository.calls.contains("markJourneyAndSegments"));
    QVERIFY(!repository.calls.contains("creditBalance"));
}

void JourneyBookingServiceTest::rollsBackRefundWhenCreditFails() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 7;
    repository.loadedJourney.totalPrice = 1200;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();
    repository.failCredit = true;

    OperationResult result =
        JourneyBookingService::refundJourney(42, 7, repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
}

void JourneyBookingServiceTest::reschedulesWholeJourneyAndChargesDifference() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 7;
    repository.loadedJourney.totalPrice = 1000;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();
    repository.lockedLegs = validLegs();
    repository.lockedLegs[0].price = 700;
    repository.lockedLegs[1].price = 700;

    OperationResult result = JourneyBookingService::rescheduleJourney(
        42, 7, {11, 12}, repository, now());

    QVERIFY(result.ok);
    QCOMPARE(result.chargedAmount, 400.0);
    QVERIFY(repository.calls.contains("deductBalance"));
    QVERIFY(repository.calls.contains("replaceJourneySegments"));
}

void JourneyBookingServiceTest::refundsDifferenceWhenReplacementIsCheaper() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 7;
    repository.loadedJourney.totalPrice = 1500;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();
    repository.lockedLegs = validLegs();

    OperationResult result = JourneyBookingService::rescheduleJourney(
        42, 7, {11, 12}, repository, now());

    QVERIFY(result.ok);
    QCOMPARE(repository.creditedAmount, 300.0);
    QVERIFY(!repository.calls.contains("deductBalance"));
}

void JourneyBookingServiceTest::rejectsSecondReschedule() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 7;
    repository.loadedJourney.totalPrice = 1200;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.rescheduleCount = 1;
    repository.loadedJourney.legs = validLegs();

    OperationResult result = JourneyBookingService::rescheduleJourney(
        42, 7, {11, 12}, repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
    QVERIFY(!repository.calls.contains("lockFlights"));
}

void JourneyBookingServiceTest::rejectsRescheduleForDifferentUser() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 8;
    repository.loadedJourney.totalPrice = 1200;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();

    OperationResult result = JourneyBookingService::rescheduleJourney(
        42, 7, {11, 12}, repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
    QVERIFY(!repository.calls.contains("lockFlights"));
}

void JourneyBookingServiceTest::rejectsRescheduleThatChangesEndpoints() {
    FakeJourneyRepository repository;
    repository.loadedJourney.id = 42;
    repository.loadedJourney.userId = 7;
    repository.loadedJourney.totalPrice = 1200;
    repository.loadedJourney.status = "Paid";
    repository.loadedJourney.legs = validLegs();
    repository.lockedLegs = validLegs();
    repository.lockedLegs.last().destination =
        Airport{4, "SZX", "Bao'an", "Shenzhen", 120};

    OperationResult result = JourneyBookingService::rescheduleJourney(
        42, 7, {11, 12}, repository, now());

    QVERIFY(!result.ok);
    QCOMPARE(repository.calls.last(), QString("rollback"));
    QVERIFY(!repository.calls.contains("replaceJourneySegments"));
}

QTEST_MAIN(JourneyBookingServiceTest)
#include "test_journey_booking_service.moc"
