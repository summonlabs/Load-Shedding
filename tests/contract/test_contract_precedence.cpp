// The documented order of refusals: request identity, quantities, the grant, authority, the
// policy, evidence and effect generations, the revision, and the tick last.
#include <string>

#include "contract/plant.hpp"

using namespace ls_test;

LS_TEST(precedence, the_tick_is_asked_last) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK(plant.plan(1'000, 20));
  PlanRequest request = plan_request(plant.engine, 90, 1'000, 5);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::StaleTick);
  request.base_revision = StateRevision::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::RevisionConflict);
  request.effect_generation = EffectGeneration::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::StaleEffectGeneration);
  request.evidence_generation = EvidenceGeneration::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::StaleEvidenceGeneration);
  request.policy_generation = PolicyGeneration::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::StalePolicyGeneration);
  request.authority_epoch = AuthorityEpoch::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::StaleAuthority);
}

LS_TEST(precedence, quantities_and_the_grant_come_before_authority) {
  Plant plant;
  plant.ready();
  const std::uint64_t committed = plant.engine.commit().generation;
  PlanRequest request = plan_request(plant.engine, 90, 1'000'000'000'000'001, 11);
  request.authority_epoch = AuthorityEpoch::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::OutOfRange);
  request = plan_request(plant.engine, 90, 1'000, 11);
  request.authority_epoch = AuthorityEpoch::from_value(999);
  request.emergency_justification = std::string(limits::kMaxJustificationBytes + 1, 'x');
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::Overlong);
  request.emergency_justification = "bad \xFF text";
  LS_REQUIRE_STATUS(plant.engine.plan(request), StatusCode::InvalidArgument);
  LS_CHECK_EQ(plant.engine.commit().generation, committed);
}

LS_TEST(precedence, recovery_and_effects_ask_the_tick_last_too) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything(20);
  RecoveryRequest recovery = recovery_request(plant.engine, 90, plan, 1'000, 5);
  LS_REQUIRE_STATUS(plant.engine.recovery(recovery), StatusCode::StaleTick);
  recovery.policy_generation = PolicyGeneration::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.recovery(recovery), StatusCode::StalePolicyGeneration);
  EffectObservationRequest effect = effect_request(plant.engine, 91, plan, "lights", EffectState::Shed, 5);
  LS_REQUIRE_STATUS(plant.engine.observe_effect(effect), StatusCode::StaleTick);
  effect.base_revision = StateRevision::from_value(999);
  LS_REQUIRE_STATUS(plant.engine.observe_effect(effect), StatusCode::RevisionConflict);
}
