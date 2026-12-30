// verify() re-derives every field of a plan and of a decision from its own trace.
#include <functional>
#include <string>
#include <vector>

#include "contract/plant.hpp"

using namespace ls_test;

namespace {

SheddingPlan sample() {
  Plant plant;
  plant.ready();
  return plant.plan(90'000, 11).value().plan;
}

}  // namespace

LS_TEST(accounting, every_amount_of_a_plan_is_derived_again) {
  const SheddingPlan plan = sample();
  LS_REQUIRE_OK_STATUS(plan.verify());
  const std::vector<std::function<Power&(AccountingClosure&)>> amounts = {
      [](AccountingClosure& c) -> Power& { return c.eligible_known_capacity; },
      [](AccountingClosure& c) -> Power& { return c.remaining_eligible_known_capacity; },
      [](AccountingClosure& c) -> Power& { return c.protected_known_amount; },
      [](AccountingClosure& c) -> Power& { return c.non_sheddable_known_amount; },
      [](AccountingClosure& c) -> Power& { return c.unavailable_known_amount; }};
  for (const auto& amount : amounts) {
    SheddingPlan forged = plan;
    Power& value = amount(forged.closure);
    value = Power::from_watts(value.watts() + 1);
    LS_REQUIRE_STATUS(forged.verify(), StatusCode::Corrupt);
  }
}

LS_TEST(accounting, a_stage_summary_is_derived_again) {
  SheddingPlan forged = sample();
  forged.stages[1].selected += 1;
  LS_REQUIRE_STATUS(forged.verify(), StatusCode::Corrupt);
  forged = sample();
  forged.stages[1].selected_power = Power::from_watts(1);
  LS_REQUIRE_STATUS(forged.verify(), StatusCode::Corrupt);
}

LS_TEST(accounting, a_protected_load_is_not_selected_without_a_grant) {
  SheddingPlan forged = sample();
  forged.actions.front().load_class = LoadClass::Protected;
  LS_REQUIRE_STATUS(forged.verify(), StatusCode::Corrupt);
}

LS_TEST(accounting, a_load_selected_twice_is_found) {
  SheddingPlan forged = sample();
  forged.actions[1].load = forged.actions[0].load;
  LS_REQUIRE_STATUS(forged.verify(), StatusCode::Corrupt);
}

LS_TEST(accounting, a_restoration_needs_a_confirmation) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  LS_REQUIRE_OK(plant.see(plan, "lights", EffectState::Shed, 12));
  RecoveryDecision decision = LS_REQUIRE_OK(plant.restore(plan, 500'000, 13));
  LS_REQUIRE_OK_STATUS(decision.verify());
  LS_CHECK_EQ(decision.restored_count, std::uint64_t{1});
  for (RecoveryCandidate& candidate : decision.candidates) {
    candidate.verification = EffectVerification::Acknowledged;
  }
  LS_REQUIRE_STATUS(decision.verify(), StatusCode::Corrupt);
}
