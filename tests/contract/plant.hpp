#pragma once

// One store, one engine and a facility for a contract case.

#include <cstdint>
#include <string>
#include <utility>

#include "contract/scratch.hpp"
#include "fixture.hpp"
#include "load_shedding/engine.hpp"
#include "load_shedding/store.hpp"
#include "test_harness.hpp"

namespace ls_test {

using namespace load_shedding;

inline LoadRef ref(const std::string& name) { return LoadRef::parse(name).value(); }

/// Three sheddable loads and one protected, all measured at `tick`.
inline FacilitySnapshot facility(std::uint64_t tick = 10, std::uint64_t generation = 1) {
  return FacilityBuilder()
      .tick(tick)
      .evidence_generation(generation)
      .load("lights", 30'000, PriorityClass::Optional)
      .load("office", 50'000, PriorityClass::Standard)
      .load("pumps", 70'000, PriorityClass::Standard)
      .load("core", 90'000, PriorityClass::Critical, LoadClass::Protected)
      .build();
}

struct Plant {
  Scratch scratch{};
  EngineOptions options{};
  Engine engine{};
  std::uint64_t requests = 0;

  Plant() {
    options.store_directory = scratch.file("store");
    options.incarnation = Incarnation::from_value(1);
  }

  std::string file(const std::string& name) const { return options.store_directory + "/" + name; }
  static std::string generation_name(std::uint64_t generation) {
    const std::string digits = std::to_string(generation);
    return "state-" + std::string(20 - digits.size(), '0') + digits + ".lsg";
  }
  bool exists(const std::string& name) const { return std::filesystem::exists(from_utf8(file(name))); }

  Status open() {
    auto opened = Engine::open(options);
    if (!opened.ok()) {
      return opened.status();
    }
    engine = std::move(opened.value());
    return Status::success();
  }
  Status reopen() {
    const Status closed = engine.close();
    return closed.ok() ? open() : closed;
  }
  /// An open store with a policy and evidence.
  void ready(const SheddingPolicy& policy = make_default_policy(),
             const FacilitySnapshot& snapshot = facility()) {
    LS_REQUIRE_OK_STATUS(open());
    LS_REQUIRE_OK(install_policy(engine, policy));
    LS_REQUIRE_OK(install_snapshot(engine, snapshot));
  }
  std::uint64_t next() { return ++requests; }

  Result<PlanOutcome> plan(std::int64_t watts, std::uint64_t tick) {
    return engine.plan(plan_request(engine, next(), watts, tick));
  }
  /// A plan that sheds all three sheddable loads.
  PlanId shed_everything(std::uint64_t tick = 11) {
    const auto outcome = plan(150'000, tick);
    LS_CHECK_MSG(outcome.ok(), outcome.status().to_string());
    return outcome.value().plan.identity.plan_id;
  }
  Result<EffectObservation> see(PlanId plan_id, const std::string& load, EffectState state,
                                std::uint64_t tick,
                                EffectVerification how = EffectVerification::Confirmed) {
    return engine.observe_effect(effect_request(engine, next(), plan_id, load, state, tick, how));
  }
  Result<RecoveryDecision> restore(PlanId plan_id, std::int64_t headroom, std::uint64_t tick) {
    return engine.recovery(recovery_request(engine, next(), plan_id, headroom, tick));
  }
  Result<StateRevision> set(LoadRecord load) {
    const AuthorityStatus authority = engine.authority();
    return engine.upsert_load(load, authority.epoch, authority.incarnation);
  }
  Result<StateRevision> set(const ProtectedObligation& obligation) {
    const AuthorityStatus authority = engine.authority();
    return engine.upsert_obligation(obligation, authority.epoch, authority.incarnation);
  }
  static LoadRecord load(const std::string& name, std::int64_t watts, std::uint64_t tick) {
    LoadRecord record;
    record.ref = ref(name);
    record.contribution =
        PowerEvidence::known(Power::from_watts(watts), EvidenceGeneration(), Tick::from_value(tick));
    return record;
  }
  bool sound() const {
    const auto report = engine.verify();
    if (report.ok() && !report.value().ok) {
      report_failure(__FILE__, __LINE__, "the store verifies", report.value().failures.front().detail);
    }
    return report.ok() && report.value().ok;
  }
};

inline RecoveryVerdict verdict_of(const RecoveryDecision& decision, const std::string& load) {
  for (const RecoveryCandidate& candidate : decision.candidates) {
    if (candidate.load.value() == load) {
      return candidate.verdict;
    }
  }
  report_failure(__FILE__, __LINE__, "the decision names '" + load + "'", "");
  return RecoveryVerdict::NotShedByPlan;
}

inline LoadVerdict verdict_of(const SheddingPlan& plan, const std::string& load) {
  const LoadConsideration* found = plan.find_consideration(ref(load));
  if (found == nullptr) {
    report_failure(__FILE__, __LINE__, "the plan names '" + load + "'", "");
    return LoadVerdict::EvidenceUnknown;
  }
  return found->verdict;
}

}  // namespace ls_test
