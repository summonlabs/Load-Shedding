// Which loads a plan selects.
#include <string>
#include <vector>

#include "contract/plant.hpp"

using namespace ls_test;

LS_TEST(selection, an_acknowledgement_does_not_show_that_a_load_was_energized) {
  SheddingPolicy policy = make_default_policy();
  policy.min_on_ticks = 5;
  Plant plant;
  plant.ready(policy, facility());
  const auto first = plant.plan(1'000, 11);
  LS_CHECK(first.ok());
  const PlanId plan = first.value().plan.identity.plan_id;
  LS_CHECK_EQ(verdict_of(first.value().plan, "pumps"), LoadVerdict::MinOnNotElapsed);
  LS_REQUIRE_OK(plant.see(plan, "pumps", EffectState::Energized, 12, EffectVerification::Acknowledged));
  LS_REQUIRE_OK(plant.see(plan, "office", EffectState::Energized, 12));
  const auto later = plant.plan(1'000, 17);
  LS_CHECK(later.ok());
  LS_CHECK_EQ(verdict_of(later.value().plan, "pumps"), LoadVerdict::MinOnNotElapsed);
  LS_CHECK_EQ(verdict_of(later.value().plan, "office"), LoadVerdict::Selected);
}

LS_TEST(selection, the_documented_order_decides) {
  Plant plant;
  plant.ready();
  const auto outcome = plant.plan(90'000, 11);
  LS_CHECK(outcome.ok());
  std::vector<std::string> order;
  for (const ShedAction& action : outcome.value().plan.actions) {
    order.push_back(action.load.value());
  }
  LS_CHECK(order == (std::vector<std::string>{"lights", "pumps"}));
  LS_CHECK_EQ(outcome.value().plan.closure.overshoot.watts(), std::int64_t{10'000});
  LS_CHECK_EQ(verdict_of(outcome.value().plan, "office"), LoadVerdict::SkippedCoverageMet);
  LS_CHECK_EQ(verdict_of(outcome.value().plan, "core"), LoadVerdict::ProtectedClass);
}
