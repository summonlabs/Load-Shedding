// A request identity is decided once, inside the replay window and after it.
#include <string>

#include "contract/plant.hpp"

using namespace ls_test;

LS_TEST(idempotency, an_identity_that_left_the_window_is_not_decided_again) {
  Plant plant;
  plant.options.max_plans_retained = 2;
  plant.options.max_idempotency_entries = 2;
  plant.ready();
  const PlanRequest first = plan_request(plant.engine, 1, 1'000, 11);
  LS_REQUIRE_OK(plant.engine.plan(first));
  LS_CHECK(LS_REQUIRE_OK(plant.engine.plan(first)).replayed);
  for (std::uint64_t request = 2; request <= 4; ++request) {
    LS_REQUIRE_OK(plant.engine.plan(plan_request(plant.engine, request, 1'000, 11)));
  }
  LS_REQUIRE_STATUS(plant.engine.plan(first), StatusCode::NotFound);
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_REQUIRE_STATUS(plant.engine.plan(first), StatusCode::NotFound);
  const PlanId plan = plant.engine.latest_plan().value().identity.plan_id;
  LS_REQUIRE_STATUS(plant.engine.recovery(recovery_request(plant.engine, 1, plan, 1'000, 11)),
                    StatusCode::NotFound);
  LS_CHECK_EQ(plant.engine.plan_generation().value(), std::uint64_t{4});
}

LS_TEST(idempotency, the_newest_decisions_are_the_ones_that_stay) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  const std::size_t kept = limits::kMaxRecoveryDecisionsRetained;
  RecoveryRequest last;
  for (std::size_t round = 0; round < kept + 3; ++round) {
    last = recovery_request(plant.engine, 1'000 + round, plan, static_cast<std::int64_t>(round), 12);
    LS_REQUIRE_OK(plant.engine.recovery(last));
  }
  LS_CHECK_EQ(plant.engine.recovery_decisions().size(), kept);
  LS_CHECK_EQ(LS_REQUIRE_OK(plant.engine.last_recovery_decision()).request_id.value(),
              last.request_id.value());
  LS_CHECK_EQ(LS_REQUIRE_OK(plant.engine.recovery(last)).requested_headroom.watts(),
              last.available_headroom.watts());
  LS_REQUIRE_STATUS(plant.engine.recovery_by_request(RequestId::from_value(1'000)), StatusCode::NotFound);
}

LS_TEST(idempotency, an_outcome_names_the_digest_of_its_request) {
  Plant plant;
  plant.ready();
  const PlanRequest request = plan_request(plant.engine, 1, 1'000, 11);
  const PlanOutcome first = LS_REQUIRE_OK(plant.engine.plan(request));
  const PlanOutcome again = LS_REQUIRE_OK(plant.engine.plan(request));
  LS_CHECK_EQ(first.request_digest.hex(), request.digest().hex());
  LS_CHECK_EQ(again.request_digest.hex(), first.request_digest.hex());
  LS_CHECK_EQ(again.plan.content_digest().hex(), first.plan.content_digest().hex());
}

LS_TEST(idempotency, a_changed_request_under_an_old_identity_is_a_conflict) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK(plant.engine.plan(plan_request(plant.engine, 1, 1'000, 11)));
  LS_REQUIRE_STATUS(plant.engine.plan(plan_request(plant.engine, 1, 2'000, 11)),
                    StatusCode::IdempotencyConflict);
}
