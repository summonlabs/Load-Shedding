// Observed states: when they began, and what an acknowledgement is not.
#include "contract/plant.hpp"

using namespace ls_test;

LS_TEST(effects, a_state_that_is_seen_again_began_when_it_was_first_seen) {
  SheddingPolicy policy = make_default_policy();
  policy.min_off_ticks = 10;
  Plant plant;
  plant.ready(policy, facility());
  const PlanId plan = plant.shed_everything();
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Shed, 12));
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Shed, 20));
  LS_CHECK_EQ(LS_REQUIRE_OK(plant.engine.observed_state(ref("lights"))).since.value(), std::uint64_t{12});
  LS_CHECK_EQ(verdict_of(LS_REQUIRE_OK(plant.restore(plan, 500'000, 21)), "lights"),
              RecoveryVerdict::MinOffNotElapsed);
  LS_CHECK_EQ(verdict_of(LS_REQUIRE_OK(plant.restore(plan, 500'000, 22)), "lights"),
              RecoveryVerdict::Restored);
}

LS_TEST(effects, a_state_begins_with_its_first_sighting_and_not_with_a_promise) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Shed, 12, EffectVerification::Acknowledged));
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Shed, 15));
  LS_CHECK_EQ(LS_REQUIRE_OK(plant.engine.observed_state(ref("lights"))).since.value(), std::uint64_t{15});
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Energized, 18));
  LS_CHECK_EQ(LS_REQUIRE_OK(plant.engine.observed_state(ref("lights"))).since.value(), std::uint64_t{18});
}

LS_TEST(effects, evidence_against_a_shed_load_is_reported_as_such) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Shed, 12, EffectVerification::Contradicted));
  LS_REQUIRE_OK(plant.see(plan, "pumps", EffectState::Shed, 12, EffectVerification::Acknowledged));
  const RecoveryDecision decision = LS_REQUIRE_OK(plant.restore(plan, 500'000, 13));
  LS_CHECK_EQ(verdict_of(decision, "lights"), RecoveryVerdict::EvidenceContradicted);
  LS_CHECK_EQ(verdict_of(decision, "pumps"), RecoveryVerdict::AwaitingEffectConfirmation);
  LS_CHECK_EQ(decision.restored_count, std::uint64_t{0});
}

LS_TEST(effects, a_restoration_stays_inside_the_headroom) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  for (const char* load : {"lights", "office", "pumps"}) {
    LS_REQUIRE_OK(plant.see(plan, load, EffectState::Shed, 12));
  }
  // Later stages first: pumps (70 kW), office (50 kW), then lights (30 kW).
  const RecoveryDecision decision = LS_REQUIRE_OK(plant.restore(plan, 100'000, 13));
  LS_CHECK_EQ(verdict_of(decision, "pumps"), RecoveryVerdict::Restored);
  LS_CHECK_EQ(verdict_of(decision, "office"), RecoveryVerdict::SkippedHeadroom);
  LS_CHECK_EQ(verdict_of(decision, "lights"), RecoveryVerdict::Restored);
  LS_CHECK_EQ(decision.remaining_headroom.watts(), std::int64_t{0});
}
