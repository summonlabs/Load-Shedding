// What the evidence may say, and that whatever is accepted can be read back.
#include <string>

#include "contract/plant.hpp"

using namespace ls_test;

LS_TEST(facility, an_obligation_may_belong_to_no_single_load) {
  Plant plant;
  FacilitySnapshot snapshot = facility();
  snapshot.total_demand =
      PowerEvidence::known(Power::from_watts(400'000), snapshot.generation, snapshot.tick);
  plant.ready(make_default_policy(), snapshot);
  ProtectedObligation obligation;
  obligation.ref = ObligationRef::parse("site-reserve").value();
  obligation.reserved = Power::from_watts(100'000);
  obligation.tick = Tick::from_value(10);
  LS_REQUIRE_OK(plant.set(obligation));
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK_EQ(plant.engine.snapshot().obligations.size(), std::size_t{1});
  LS_CHECK(plant.engine.snapshot().obligations.front().load.empty());
  const auto outcome = plant.plan(20'000, 11);
  LS_CHECK(outcome.ok());
  LS_CHECK_EQ(outcome.value().plan.closure.effective_shedding_ceiling->watts(), std::int64_t{300'000});
}

LS_TEST(facility, amounts_beyond_the_domain_never_reach_the_store) {
  Plant plant;
  plant.ready(make_default_policy(), FacilityBuilder()
                                         .tick(10)
                                         .evidence_generation(1)
                                         .load("a", 600'000'000'000'000)
                                         .load("b", 600'000'000'000'000)
                                         .build());
  const auto outcome = plant.plan(1'000, 11);
  LS_REQUIRE_STATUS(outcome, StatusCode::OutOfRange);
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK_EQ(plant.engine.snapshot().loads.size(), std::size_t{2});
}

LS_TEST(facility, a_headroom_beyond_the_domain_never_reaches_the_store) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  LS_REQUIRE_STATUS(plant.restore(plan, 1'000'000'000'000'001, 12), StatusCode::OutOfRange);
  LS_REQUIRE_OK_STATUS(plant.reopen());
}

LS_TEST(facility, a_share_of_a_large_facility_is_no_overflow) {
  SheddingPolicy policy = make_default_policy();
  policy.stages[1].max_shed_ppm = 999'999;
  Plant plant;
  plant.ready(policy, FacilityBuilder()
                          .tick(10)
                          .evidence_generation(1)
                          .load("huge", 900'000'000'000'000)
                          .load("small", 1'000)
                          .build());
  const auto outcome = plant.plan(500, 11);
  LS_CHECK_MSG(outcome.ok(), outcome.status().to_string());
}

LS_TEST(facility, values_this_build_does_not_know_are_refused) {
  Plant plant;
  plant.ready();
  LoadRecord load = Plant::load("lights", 1'000, 10);
  load.load_class = static_cast<LoadClass>(9);
  LS_REQUIRE_STATUS(plant.set(load), StatusCode::Unsupported);
  load = Plant::load("lights", 1'000, 10);
  load.priority = static_cast<PriorityClass>(9);
  LS_REQUIRE_STATUS(plant.set(load), StatusCode::Unsupported);
  SheddingPolicy policy = make_default_policy();
  policy.mode = static_cast<SelectionMode>(9);
  LS_REQUIRE_STATUS(install_policy(plant.engine, policy), StatusCode::Unsupported);
  policy = make_default_policy();
  policy.recovery_order = static_cast<RecoveryOrder>(9);
  LS_REQUIRE_STATUS(install_policy(plant.engine, policy), StatusCode::Unsupported);
  policy = make_default_policy();
  policy.protected_priorities = {static_cast<PriorityClass>(9)};
  LS_REQUIRE_STATUS(install_policy(plant.engine, policy), StatusCode::Unsupported);
  const PlanId plan = plant.shed_everything();
  LS_REQUIRE_STATUS(plant.see(plan, "lights", static_cast<EffectState>(9), 12), StatusCode::Unsupported);
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK(plant.sound());
}

LS_TEST(facility, one_load_too_many_is_a_limit_and_no_damage) {
  FacilitySnapshot snapshot = facility();
  while (snapshot.loads.size() < limits::kMaxLoads) {
    LoadRecord load = Plant::load("load-" + std::to_string(snapshot.loads.size()), 100, 10);
    load.contribution.generation = snapshot.generation;
    snapshot.loads.push_back(load);
  }
  Plant plant;
  plant.ready(make_default_policy(), snapshot);
  LS_REQUIRE_STATUS(plant.set(Plant::load("one-more", 100, 10)), StatusCode::LimitExceeded);
  LS_REQUIRE_OK(plant.set(Plant::load("lights", 100, 10)));
}
