# Multi-Stop Journey Redesign

## Objective

Upgrade SkyLinkPro from city-based direct or one-stop booking to airport-based
journey planning with up to two transfers. A journey contains one to three
flight segments and is booked, refunded, and rescheduled as one unit.

The implementation will update the SQL initialization script and C++ code. It
will not require a live MySQL connection for verification. Pure journey rules
will be covered by Qt Test, and the application must configure and compile from
a clean build directory.

## Confirmed Product Rules

- A journey may contain one, two, or three flight segments.
- A transfer is valid only when the previous destination airport equals the
  next origin airport.
- Each transfer wait must be between 2 and 24 hours.
- Total journey duration must not exceed 48 hours.
- Cancelled and already-departed flights are not searchable.
- Routes may not revisit an airport.
- Journey search defaults to a combined recommendation score and can also sort
  by lowest price or shortest duration.
- A journey is refunded as a whole.
- A journey is rescheduled as a whole and may be rescheduled once.
- Booking follows this exact transaction order:
  1. Start transaction.
  2. Query and validate all flights.
  3. Conditionally deduct the latest total price.
  4. Create the journey.
  5. Create every segment booking.
  6. Confirm every operation succeeded.
  7. Commit.

## Data Model

### Airports

Add an `airports` table:

| Column | Purpose |
| --- | --- |
| `id` | Primary key |
| `airport_code` | Unique IATA-like code such as `PEK` or `PVG` |
| `airport_name` | Display name |
| `city_name` | City-level search grouping |
| `min_transfer_minutes` | Airport-specific minimum connection time |

Flights reference airports through `origin_airport_id` and
`destination_airport_id`. The existing `origin` and `destination` text columns
are removed from the final schema rather than maintained as duplicate sources
of truth.

### Journeys

Add a `journeys` table:

| Column | Purpose |
| --- | --- |
| `id` | Primary key |
| `journey_number` | User-visible journey identifier |
| `request_id` | Unique idempotency key generated before booking |
| `user_id` | Journey owner |
| `passenger_id` / `passenger_name` | Passenger snapshot |
| `total_price` | Latest committed journey total |
| `status` | `Paid`, `Checked-in`, `Refunded`, or `Replaced` |
| `reschedule_count` | Limits whole-journey rescheduling to once |
| `booking_time` | Creation timestamp |

`request_id` makes booking retries idempotent. If the client loses the success
response after commit, retrying the same request returns the existing journey
instead of deducting the balance again.

### Bookings

Bookings become journey segments:

| Column | Purpose |
| --- | --- |
| `journey_id` | Parent journey |
| `flight_id` | Segment flight |
| `segment_order` | One-based order inside the journey |
| `seat_row` / `seat_col` | Nullable until check-in |
| `status` | Segment status |
| `price` | Price snapshot for the segment |

Constraints:

- `UNIQUE(journey_id, segment_order)` prevents duplicate segment positions.
- `UNIQUE(flight_id, seat_row, seat_col)` prevents duplicate occupied seats.
  Unselected seats use `NULL`, allowing multiple unselected bookings in MySQL.

### Migration Scope

`MySQL生成代码.txt` remains a complete reset-and-seed script rather than an
incremental migration. Seed data will include multiple airports in one city,
valid one- and two-transfer examples, a cancelled flight, and invalid
cross-airport connection examples.

## Domain Model

Add typed models instead of encoding segment IDs into strings:

```text
Airport
FlightLeg
JourneyPlan
JourneySummary
JourneySortMode
BookingRequest
OperationResult
```

`FlightLeg` stores airport IDs, airport codes and names, city names, schedule,
status, model, airline, and price.

`JourneyPlan` stores an ordered list of one to three `FlightLeg` values,
calculated total price, total duration, transfer count, and recommendation
score.

`JourneySummary` represents a persisted journey and its ordered segment
bookings for the order page and detail dialog.

## Journey Search

### Candidate Loading

The database-facing service loads all non-cancelled flights that:

- depart from an airport in the selected origin city,
- depart no earlier than the selected day,
- depart within the following 48 hours, and
- have not departed at query time.

The pure `JourneySearchService` receives this candidate list and destination
city. Keeping route expansion pure makes it testable without MySQL.

### Search State

Use a bounded best-first search:

```text
SearchState
- currentAirportId
- arrivalTime
- legs
- visitedAirportIds
- totalPrice
```

Start states are valid flights departing from any airport in the origin city.
Each state may expand to another flight only when:

- the next origin airport equals the current destination airport,
- the airport's minimum transfer time and the global 2-hour minimum are met,
- waiting time is no more than 24 hours,
- total journey time remains no more than 48 hours,
- the next airport has not already been visited, and
- the route will contain no more than three legs.

Reaching any airport in the destination city produces a candidate
`JourneyPlan`. The service returns a bounded result set to protect the UI.

### Ranking

After collecting candidates, calculate:

```text
priceFactor = journey price / lowest candidate price
durationFactor = journey minutes / shortest candidate minutes
transferPenalty = transfer count * 0.25
recommendationScore = priceFactor * 0.55
                    + durationFactor * 0.45
                    + transferPenalty
```

Supported sorts:

- Recommended: ascending recommendation score.
- Lowest price: ascending total price, then duration.
- Shortest duration: ascending duration, then price.

## Booking Transaction

Expose one booking operation for direct and connecting journeys. The client
submits user and passenger data, `request_id`, and an ordered list of flight
IDs. Client-side prices are display-only.

Within one unique database connection and one transaction:

1. Return the existing journey if `request_id` already exists for the user.
2. Lock and load all selected flights in segment order.
3. Revalidate status, departure time, airport continuity, transfer waits,
   segment count, repeated airports, and total duration.
4. Calculate the latest total price from locked flight rows.
5. Conditionally deduct the balance:
   `UPDATE users SET balance = balance - :total
    WHERE id = :userId AND balance >= :total`.
6. Require exactly one affected row.
7. Insert the parent journey.
8. Insert every booking segment with its latest price and `NULL` seat.
9. Check every execution result.
10. Commit and check the commit result.

Any failure rolls back the balance deduction, journey, and every segment. A
process or connection failure before commit is also rolled back by MySQL
InnoDB.

## Whole-Journey Refund

Selecting any segment opens the parent journey detail. Refund runs in one
transaction:

1. Lock and validate the journey.
2. Reject already-refunded, replaced, or departed journeys.
3. Calculate a 90 percent refund from `journeys.total_price`.
4. Mark the journey and every segment `Refunded`.
5. Clear all segment seats to `NULL`.
6. Credit the user's balance.
7. Commit and check the commit result.

Partial segment refunds are not supported.

## Whole-Journey Reschedule

The reschedule dialog searches complete `JourneyPlan` alternatives between the
original journey's origin and destination cities.

Within one transaction:

1. Lock the original journey and reject invalid status or
   `reschedule_count >= 1`.
2. Revalidate and price the new route.
3. Conditionally deduct a positive difference or credit a negative difference.
4. Mark old segments `Replaced` and clear their seats.
5. Insert the new ordered segments under the same journey.
6. Update total price, status, and `reschedule_count`.
7. Commit and check the commit result.

The journey number remains stable so users can follow its history. Old segments
are retained for audit and excluded from active journey displays.

## UI Changes

### Search

The search table displays one `JourneyPlan` per row:

```text
PEK Beijing Capital -> PVG Shanghai Pudong -> HKG Hong Kong
2 segments | 1 transfer | 7h30m | CNY 1700
```

Add a sort selector for recommended, lowest price, and shortest duration.
The existing "accept transfers" checkbox controls whether routes with more than
one segment are included.

### Orders and Details

The order page displays one row per journey instead of one row per booking.
The detail dialog lists every active segment in order. Check-in remains a
per-segment action because seats belong to individual flights. Refund and
reschedule remain journey-level actions.

### Administration

Flight administration selects origin and destination airports rather than free
text cities. Order administration displays parent journey information and
ordered segments. Destructive segment-only operations are removed so an
administrator cannot silently break an active journey.

## Error Handling

User-facing failures distinguish:

- Route no longer valid.
- Flight cancelled or already departed.
- Latest price changed and balance is insufficient.
- Balance deduction affected no user.
- Journey already exists for the request.
- Journey already refunded or rescheduled.
- Segment creation failed.
- Commit failed.

All unique database connections are removed on every exit path. No operation
reports success until `commit()` returns true.

## Testing and Verification

Qt Test covers pure rules without a live database:

- Direct, one-transfer, and two-transfer route discovery.
- Maximum three segments.
- Exact airport continuity and rejection of cross-airport city connections.
- Cancelled and departed flight exclusion.
- Minimum and maximum transfer waits.
- Maximum 48-hour duration.
- Cycle prevention.
- Recommendation, price, and duration sorting.
- Route revalidation against updated schedules and prices.

Transaction orchestration is tested through a small repository interface with a
fake implementation:

- Any segment insertion failure triggers rollback.
- Conditional balance deduction failure prevents inserts.
- Commit failure returns failure.
- Repeated `request_id` returns the existing journey.
- Whole refund and whole reschedule affect every active segment.

Static verification checks the reset SQL script for required tables, foreign
keys, and unique constraints. Final verification configures and builds the
application and Qt Test targets from a clean directory.

## Out of Scope

- Live MySQL integration testing.
- Arbitrarily many transfers.
- Cross-airport ground transfers.
- Seat inventory beyond the existing seat grid.
- Password hashing and credential configuration, which remain separate
  security improvements.

