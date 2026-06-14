# Multi-Stop Journeys Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace city-paired direct/one-stop booking with airport-based journeys containing up to three flight segments, booked, refunded, and rescheduled atomically.

**Architecture:** Introduce typed journey models and a pure bounded best-first search service that can be tested without MySQL. Put transaction sequencing behind a repository interface so fake repositories verify rollback and commit behavior, while a Qt SQL repository implements production persistence. Migrate the UI and administrator workflows from booking rows to journey-level operations.

**Tech Stack:** C++17, Qt 6 Core/Widgets/Sql/Test, CMake, MySQL-compatible reset SQL, QODBC

---

## File Map

**Create**

- `journey_models.h`: typed airport, flight, journey, booking request, and result values.
- `journey_search_service.h/.cpp`: pure route expansion, validation, scoring, and sorting.
- `journey_repository.h`: persistence interface used by transaction orchestration.
- `journey_booking_service.h/.cpp`: database-independent booking/refund/reschedule orchestration.
- `qt_sql_journey_repository.h/.cpp`: QSqlDatabase implementation of the repository.
- `tests/test_journey_search.cpp`: pure search and ranking tests.
- `tests/test_journey_booking_service.cpp`: fake-repository transaction tests.
- `tests/test_sql_schema.cpp`: static reset-script contract tests.

**Modify**

- `CMakeLists.txt`: add production sources, Qt Test, CTest, and test targets.
- `MySQL生成代码.txt`: airport, journey, segment, idempotency, and seed schema.
- `flight_service.h/.cpp`: load typed candidates and journey summaries; delegate writes.
- `mainwindow.h/.cpp/.ui`: display and book `JourneyPlan`; journey-level order list.
- `order_detail_dialog.h/.cpp/.ui`: journey detail and whole-journey refund.
- `reschedule_dialog.h/.cpp/.ui`: whole-journey alternative search and reschedule.
- `checkin_dialog.cpp`: nullable seats and active-status conflict rules.
- `admin_window.cpp/.ui`: airport-backed flight management and journey-safe orders.

## Task 1: Add Qt Test Infrastructure and Domain Models

**Files:**

- Create: `journey_models.h`
- Create: `tests/test_journey_search.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Add a failing domain-model test target**

Add `Qt6::Test`, CTest, and a `test_journey_search` target to `CMakeLists.txt`:

```cmake
find_package(Qt6 REQUIRED COMPONENTS Core Widgets Sql Test)
include(CTest)

add_executable(test_journey_search
  tests/test_journey_search.cpp
  journey_search_service.cpp
)
target_include_directories(test_journey_search PRIVATE ".")
target_link_libraries(test_journey_search PRIVATE Qt6::Core Qt6::Test)
add_test(NAME journey_search COMMAND test_journey_search)
```

Create `tests/test_journey_search.cpp` with a test that includes
`journey_models.h` and constructs a `JourneyPlan`.

- [ ] **Step 2: Configure to verify RED**

Run:

```powershell
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' -S . -B build-codex -G Ninja `
  -DCMAKE_PREFIX_PATH='C:\Qt\6.9.3\mingw_64' `
  -DCMAKE_MAKE_PROGRAM='C:\Qt\Tools\Ninja\ninja.exe' `
  -DCMAKE_CXX_COMPILER='C:\Qt\Tools\mingw1310_64\bin\g++.exe'
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' --build build-codex --target test_journey_search
```

Expected: build fails because `journey_models.h` and
`journey_search_service.cpp` do not exist.

- [ ] **Step 3: Add minimal typed domain models**

Create `journey_models.h` with:

```cpp
#ifndef JOURNEY_MODELS_H
#define JOURNEY_MODELS_H

#include <QDateTime>
#include <QList>
#include <QString>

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

struct JourneySummary {
    int id = 0;
    QString journeyNumber;
    QString passengerName;
    double totalPrice = 0.0;
    QString status;
    int rescheduleCount = 0;
    QList<FlightLeg> legs;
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
```

Create an empty `journey_search_service.cpp` so the target links.

- [ ] **Step 4: Build and run the model smoke test**

Run:

```powershell
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' --build build-codex --target test_journey_search
& 'C:\Qt\Tools\CMake_64\bin\ctest.exe' --test-dir build-codex -R journey_search --output-on-failure
```

Expected: `journey_search` passes.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt journey_models.h journey_search_service.cpp tests/test_journey_search.cpp
git commit -m "test: add journey domain model harness"
```

## Task 2: Implement Pure Airport-Based Journey Search

**Files:**

- Create: `journey_search_service.h`
- Modify: `journey_search_service.cpp`
- Modify: `tests/test_journey_search.cpp`

- [ ] **Step 1: Write failing route-discovery tests**

Add fixtures for `PEK -> PVG -> CAN -> SYX` and tests asserting:

- direct, one-transfer, and two-transfer plans are returned;
- no plan contains more than three legs;
- `PVG` arrival cannot connect to `SHA` departure;
- a cancelled or departed flight is excluded;
- a route revisiting `PEK` is excluded.

Use a fixed `QDateTime now` passed to the service so tests are deterministic.

- [ ] **Step 2: Run search tests to verify RED**

Run:

```powershell
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' --build build-codex --target test_journey_search
& 'C:\Qt\Tools\CMake_64\bin\ctest.exe' --test-dir build-codex -R journey_search --output-on-failure
```

Expected: fails because `JourneySearchService::search` does not exist.

- [ ] **Step 3: Implement bounded search**

Create `journey_search_service.h`:

```cpp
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
```

Implement a priority-queue-backed search in `journey_search_service.cpp`.
Expansion must require exact airport ID continuity, 2-to-24-hour waiting,
no repeated airport, no more than three legs, and no more than 48 hours from
first departure to final arrival.

- [ ] **Step 4: Run route-discovery tests to verify GREEN**

Run the `journey_search` CTest target. Expected: route-discovery tests pass.

- [ ] **Step 5: Write failing boundary and ranking tests**

Add tests for:

- wait of 119 minutes rejected and 120 minutes accepted;
- airport `minTransferMinutes = 180` overrides the global 120-minute minimum;
- wait over 24 hours rejected;
- duration over 48 hours rejected;
- recommended score uses `0.55`, `0.45`, and `0.25`;
- lowest-price and shortest-duration sorts use documented tie-breakers.

- [ ] **Step 6: Implement validation, scoring, and sorting**

`validateLegs` must produce a specific error string for segment count, status,
departure, airport continuity, wait, duration, and cycle failures.
`scoreAndSort` must normalize against the candidate list's lowest positive price
and shortest positive duration.

- [ ] **Step 7: Run all journey search tests**

Run CTest. Expected: all `journey_search` tests pass.

- [ ] **Step 8: Commit**

```powershell
git add journey_search_service.h journey_search_service.cpp tests/test_journey_search.cpp
git commit -m "feat: add bounded airport journey search"
```

## Task 3: Redesign the Reset SQL Schema

**Files:**

- Modify: `MySQL生成代码.txt`
- Create: `tests/test_sql_schema.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write failing static schema contract tests**

Create a Qt Test that reads `MySQL生成代码.txt` from
`SKYLINK_SOURCE_DIR` and requires these normalized fragments:

```text
CREATE TABLE airports
CREATE TABLE journeys
origin_airport_id
destination_airport_id
request_id VARCHAR(64) NOT NULL
UNIQUE (request_id)
journey_id INT NOT NULL
segment_order TINYINT NOT NULL
UNIQUE (journey_id, segment_order)
UNIQUE (flight_id, seat_row, seat_col)
seat_row INT DEFAULT NULL
seat_col INT DEFAULT NULL
```

Add `test_sql_schema` to CMake and define:

```cmake
target_compile_definitions(test_sql_schema
  PRIVATE SKYLINK_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
```

- [ ] **Step 2: Run schema test to verify RED**

Expected: failures for missing airport and journey schema.

- [ ] **Step 3: Replace the reset schema and seed data**

Rewrite the reset script in dependency order:

```text
users
airports
flights
journeys
bookings
```

Use InnoDB explicitly. Replace flight city text with airport foreign keys.
Use nullable seats and the two unique booking constraints. Add airport and
journey indexes for city search, schedule expansion, request idempotency, and
ordered segment loading.

Seed at least:

- `PEK`, `PKX`, `PVG`, `SHA`, `CAN`, `SYX`, `HKG`;
- a valid `PEK -> PVG -> CAN -> SYX` route;
- an invalid `PEK -> PVG` plus `SHA -> HKG` cross-airport route;
- one cancelled candidate;
- direct and one-transfer alternatives.

- [ ] **Step 4: Run static schema tests**

Expected: `sql_schema` passes without connecting to MySQL.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt 'MySQL生成代码.txt' tests/test_sql_schema.cpp
git commit -m "feat: add airport and journey schema"
```

## Task 4: Define Repository Contract and Test Transaction Rollback

**Files:**

- Create: `journey_repository.h`
- Create: `journey_booking_service.h`
- Create: `journey_booking_service.cpp`
- Create: `tests/test_journey_booking_service.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write fake-repository booking failure tests**

Create a `FakeJourneyRepository` in the test file that records calls and can
fail at a configured segment index or commit. Tests must assert:

- call order is `begin`, `findByRequest`, `lockFlights`, `deductBalance`,
  `insertJourney`, repeated `insertSegment`, `commit`;
- failure inserting segment two calls `rollback`;
- commit failure returns `ok == false`;
- insufficient balance stops before journey insertion;
- repeated request ID returns the existing journey without deduction.

- [ ] **Step 2: Run booking-service test to verify RED**

Expected: fails because repository and service do not exist.

- [ ] **Step 3: Add repository interface**

Create `journey_repository.h` with an abstract interface whose operations map
directly to transaction steps:

```cpp
class JourneyRepository {
public:
    virtual ~JourneyRepository() = default;
    virtual bool begin(QString& error) = 0;
    virtual bool rollback(QString& error) = 0;
    virtual bool commit(QString& error) = 0;
    virtual bool findByRequestId(int userId, const QString& requestId,
                                 JourneySummary& existing, QString& error) = 0;
    virtual bool lockFlights(const QList<int>& flightIds,
                             QList<FlightLeg>& legs, QString& error) = 0;
    virtual bool deductBalance(int userId, double amount, QString& error) = 0;
    virtual bool insertJourney(const BookingRequest& request, double total,
                               int& journeyId, QString& journeyNumber,
                               QString& error) = 0;
    virtual bool insertSegment(int journeyId, int segmentOrder,
                               const FlightLeg& leg, QString& error) = 0;
    virtual bool loadJourneyForUpdate(int journeyId, JourneySummary& journey,
                                      QString& error) = 0;
    virtual bool markJourneyAndSegments(int journeyId, const QString& status,
                                        QString& error) = 0;
    virtual bool creditBalance(int userId, double amount, QString& error) = 0;
    virtual bool replaceJourneySegments(int journeyId,
                                        const QList<FlightLeg>& newLegs,
                                        double newTotal, QString& error) = 0;
};
```

- [ ] **Step 4: Implement booking orchestration**

`JourneyBookingService::book` must:

1. reject flight ID counts outside one to three;
2. begin;
3. return an existing request idempotently;
4. lock and reorder flights to match requested IDs;
5. call `JourneySearchService::validateLegs`;
6. calculate latest total;
7. deduct balance;
8. insert journey;
9. insert every segment;
10. commit and require success;
11. rollback on every failure after begin.

- [ ] **Step 5: Run transaction tests to verify GREEN**

Expected: all booking orchestration tests pass.

- [ ] **Step 6: Commit**

```powershell
git add CMakeLists.txt journey_repository.h journey_booking_service.h journey_booking_service.cpp tests/test_journey_booking_service.cpp
git commit -m "feat: orchestrate atomic journey booking"
```

## Task 5: Add Whole-Journey Refund and Reschedule Orchestration

**Files:**

- Modify: `journey_booking_service.h`
- Modify: `journey_booking_service.cpp`
- Modify: `tests/test_journey_booking_service.cpp`

- [ ] **Step 1: Write failing refund tests**

Test that refund:

- locks the whole journey;
- rejects `Refunded`, `Replaced`, or departed journeys;
- credits exactly `totalPrice * 0.9`;
- marks every segment and journey refunded;
- rolls back when credit or commit fails.

- [ ] **Step 2: Implement `refundJourney`**

Add:

```cpp
OperationResult refundJourney(int journeyId, int userId,
                              JourneyRepository& repository,
                              const QDateTime& now);
```

Use one transaction and require successful commit.

- [ ] **Step 3: Run refund tests**

Expected: refund tests pass.

- [ ] **Step 4: Write failing whole-reschedule tests**

Test:

- `rescheduleCount >= 1` is rejected;
- every new flight is revalidated and repriced;
- positive difference uses conditional deduction;
- negative difference credits balance;
- old segments become `Replaced`;
- any replacement or commit failure rolls back.

- [ ] **Step 5: Implement `rescheduleJourney`**

Add a service method accepting `journeyId`, ordered new flight IDs, user ID,
repository, and current time. It must preserve the parent journey ID and number.

- [ ] **Step 6: Run all booking-service tests**

Expected: booking, refund, and reschedule tests pass.

- [ ] **Step 7: Commit**

```powershell
git add journey_booking_service.h journey_booking_service.cpp tests/test_journey_booking_service.cpp
git commit -m "feat: add whole-journey refund and reschedule"
```

## Task 6: Implement the Qt SQL Repository

**Files:**

- Create: `qt_sql_journey_repository.h`
- Create: `qt_sql_journey_repository.cpp`
- Modify: `CMakeLists.txt`
- Modify: `db_conn.h`

- [ ] **Step 1: Add repository SQL-shape tests**

Extend `test_sql_schema.cpp` to read `qt_sql_journey_repository.cpp` and require:

```text
FOR UPDATE
balance >= :amount
numRowsAffected()
INSERT INTO journeys
INSERT INTO bookings
segment_order
db.commit()
```

Expected: RED because the repository does not exist.

- [ ] **Step 2: Implement connection-safe repository**

`QtSqlJourneyRepository` owns one unique `QSqlDatabase` connection for its
lifetime. Implement all interface methods with prepared statements.

Important rules:

- `lockFlights` uses `SELECT ... FOR UPDATE`;
- reorder rows to requested flight ID order in the service;
- `deductBalance` checks `numRowsAffected() == 1`;
- insert seats as SQL `NULL`;
- `commit` returns false when `db.commit()` fails;
- destructor rolls back an active transaction and removes the connection;
- `removeConn` must release local `QSqlDatabase` handles before
  `QSqlDatabase::removeDatabase`.

- [ ] **Step 3: Run SQL-shape test and compile**

Run:

```powershell
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' --build build-codex
& 'C:\Qt\Tools\CMake_64\bin\ctest.exe' --test-dir build-codex --output-on-failure
```

Expected: static tests pass and no live database is contacted by tests.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt db_conn.h qt_sql_journey_repository.h qt_sql_journey_repository.cpp tests/test_sql_schema.cpp
git commit -m "feat: persist journeys with atomic sql repository"
```

## Task 7: Integrate Typed Search and Booking into FlightService

**Files:**

- Modify: `flight_service.h`
- Modify: `flight_service.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Add failing service query-shape tests**

Extend static tests to require airport joins and cancellation filtering in
`flight_service.cpp`:

```text
JOIN airports
origin_airport_id
destination_airport_id
status <> 'CANCELLED'
```

- [ ] **Step 2: Replace legacy transit APIs**

Remove `searchTransitFlights`, `bookFlight`, and `bookTransitFlight`.
Add:

```cpp
static QList<JourneyPlan> searchJourneys(
    const QString& fromCity, const QString& toCity, const QDate& date,
    bool allowTransfers, JourneySortMode sortMode);
static OperationResult bookJourney(const BookingRequest& request);
static QList<JourneySummary> getUserJourneys(int userId);
static OperationResult refundJourney(int journeyId, int userId);
static OperationResult rescheduleJourney(int journeyId, int userId,
                                         const QList<int>& newFlightIds);
```

Load all airport-enriched candidates for the 48-hour window, then delegate to
`JourneySearchService`. Writes instantiate `QtSqlJourneyRepository` and
delegate to `JourneyBookingService`.

- [ ] **Step 3: Compile and run tests**

Expected: all test targets and application compile.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt flight_service.h flight_service.cpp
git commit -m "refactor: expose typed journey flight service"
```

## Task 8: Migrate Search and Booking UI

**Files:**

- Modify: `mainwindow.h`
- Modify: `mainwindow.cpp`
- Modify: `mainwindow.ui`
- Modify: `passenger_confirm_dialog.h`
- Modify: `passenger_confirm_dialog.cpp`

- [ ] **Step 1: Add the journey sort selector**

Add a `QComboBox` named `cmbJourneySort` beside `chkTransit` with:

```text
综合推荐
最低价格
最短时间
```

Map indexes to `JourneySortMode`.

- [ ] **Step 2: Replace string-encoded flight IDs**

Change `loadFlightList` to consume `QList<JourneyPlan>` and
`onPreBookClicked` to accept a `JourneyPlan`. Store the selected plan in the
button lambda rather than joining IDs with underscores.

Display:

- ordered airport codes and names;
- segment and transfer counts;
- total journey duration;
- total price;
- all flight codes.

- [ ] **Step 3: Submit one idempotent booking request**

Generate `requestId` with `QUuid::createUuid().toString(QUuid::WithoutBraces)`
when the confirmation dialog opens. Populate `flightIds` from ordered legs and
call `FlightService::bookJourney`.

Update the in-memory balance using `OperationResult::chargedAmount`, not the
stale displayed price.

- [ ] **Step 4: Build the application**

Expected: the application compiles with no legacy direct/transit booking calls.

- [ ] **Step 5: Commit**

```powershell
git add mainwindow.h mainwindow.cpp mainwindow.ui passenger_confirm_dialog.h passenger_confirm_dialog.cpp
git commit -m "feat: show and book complete journeys"
```

## Task 9: Migrate Orders, Details, Refund, and Reschedule

**Files:**

- Modify: `mainwindow.cpp`
- Modify: `order_detail_dialog.h`
- Modify: `order_detail_dialog.cpp`
- Modify: `order_detail_dialog.ui`
- Modify: `reschedule_dialog.h`
- Modify: `reschedule_dialog.cpp`
- Modify: `reschedule_dialog.ui`

- [ ] **Step 1: Display one row per journey**

Replace `getUserOrders` usage with `getUserJourneys`. Show journey number,
passenger, complete airport route, first departure, segment count, total price,
and status. Open detail by `journeyId`.

- [ ] **Step 2: Display ordered segments in journey detail**

Change `OrderDetailDialog` constructor from `orderId` to `journeyId`.
Render all active segment flight codes, airport routes, schedules, prices, and
seat states. Keep check-in buttons per segment.

- [ ] **Step 3: Replace partial refund**

After password verification, call `FlightService::refundJourney`. Remove direct
booking-row updates and update the UI only when `OperationResult::ok` is true.

- [ ] **Step 4: Replace partial reschedule**

Change `RescheduleDialog` to search complete `JourneyPlan` alternatives and
submit ordered new flight IDs to `FlightService::rescheduleJourney`. Show total
new price and whole-journey difference.

- [ ] **Step 5: Build and run tests**

Expected: application compiles; all pure and static tests pass.

- [ ] **Step 6: Commit**

```powershell
git add mainwindow.cpp order_detail_dialog.h order_detail_dialog.cpp order_detail_dialog.ui reschedule_dialog.h reschedule_dialog.cpp reschedule_dialog.ui
git commit -m "feat: manage orders as whole journeys"
```

## Task 10: Align Check-In and Administrator Workflows

**Files:**

- Modify: `checkin_dialog.cpp`
- Modify: `admin_window.cpp`
- Modify: `admin_window.ui`

- [ ] **Step 1: Make check-in compatible with nullable seats**

Treat SQL `NULL` as unselected. Occupancy queries must exclude `Refunded` and
`Replaced` in addition to `Cancelled`. Keep check-in scoped to one segment.

- [ ] **Step 2: Make flight administration airport-backed**

Replace free-text origin and destination persistence with airport selectors
whose values are airport IDs. Flight list queries join airports for display.
Insertion and update statements write `origin_airport_id` and
`destination_airport_id`.

- [ ] **Step 3: Make order administration journey-safe**

Display parent journey number and segment order. Remove direct deletion and
editing of an active individual booking. Allow journey-level status inspection;
normal refund and reschedule operations remain in the user workflow.

- [ ] **Step 4: Build and run tests**

Expected: full application and all tests compile and pass.

- [ ] **Step 5: Commit**

```powershell
git add checkin_dialog.cpp admin_window.cpp admin_window.ui
git commit -m "refactor: align check-in and admin with journeys"
```

## Task 11: Final Verification and Review

**Files:**

- Modify only files required by review findings.

- [ ] **Step 1: Run clean configure and build**

```powershell
$repo = (Resolve-Path '.').Path
$verifyBuild = Join-Path $repo 'build-verify'
if ((Split-Path $verifyBuild -Parent) -ne $repo) {
  throw "Refusing to remove build directory outside repository"
}
Remove-Item -LiteralPath $verifyBuild -Recurse -Force -ErrorAction SilentlyContinue
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' -S . -B build-verify -G Ninja `
  -DCMAKE_PREFIX_PATH='C:\Qt\6.9.3\mingw_64' `
  -DCMAKE_MAKE_PROGRAM='C:\Qt\Tools\Ninja\ninja.exe' `
  -DCMAKE_CXX_COMPILER='C:\Qt\Tools\mingw1310_64\bin\g++.exe'
& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' --build build-verify
```

Expected: configuration and build succeed.

- [ ] **Step 2: Run all tests**

```powershell
& 'C:\Qt\Tools\CMake_64\bin\ctest.exe' --test-dir build-verify --output-on-failure
```

Expected: all tests pass without a live database.

- [ ] **Step 3: Run static safety checks**

```powershell
git diff --check
rg -n "searchTransitFlights|bookTransitFlight|bookFlight|flightId.contains|split\\(\"_\"\\)|seat_row=-1|seat_col=-1"
```

Expected: no legacy transit encoding or `-1` seat sentinel remains.

- [ ] **Step 4: Request code review**

Use `superpowers:requesting-code-review`. Address each technically valid
finding, rerun the clean build and tests, and keep unrelated changes untouched.

- [ ] **Step 5: Commit review fixes**

```powershell
git add -- CMakeLists.txt 'MySQL生成代码.txt' journey_models.h `
  journey_search_service.h journey_search_service.cpp journey_repository.h `
  journey_booking_service.h journey_booking_service.cpp `
  qt_sql_journey_repository.h qt_sql_journey_repository.cpp `
  flight_service.h flight_service.cpp mainwindow.h mainwindow.cpp mainwindow.ui `
  order_detail_dialog.h order_detail_dialog.cpp order_detail_dialog.ui `
  reschedule_dialog.h reschedule_dialog.cpp reschedule_dialog.ui `
  checkin_dialog.cpp admin_window.cpp admin_window.ui tests
git commit -m "fix: address journey redesign review"
```
