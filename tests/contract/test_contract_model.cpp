// Random histories of plans, observations, restorations, retries and restarts against an
// independent model written from the README alone.
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "contract/plant.hpp"

using namespace ls_test;

namespace {

struct Machine {
  std::string name;
  std::int64_t watts = 0;
  int stage = 0;
  int importance = 0;  // lower is more important
};

struct Seen {
  EffectState state = EffectState::Unknown;
  EffectVerification how = EffectVerification::Acknowledged;
  std::uint64_t since = 0;
};

const std::vector<Machine>& machines() {
  // In the documented order of selection: stage, least important first, larger first, name.
  static const std::vector<Machine> all = {{"lights", 30'000, 0, 5}, {"signs", 30'000, 0, 5},
                                           {"den", 45'000, 0, 4},    {"pumps", 70'000, 1, 3},
                                           {"office", 50'000, 1, 3}, {"annex", 40'000, 2, 2}};
  return all;
}

FacilitySnapshot site() {
  FacilityBuilder builder;
  builder.tick(10).evidence_generation(1);
  const PriorityClass classes[] = {PriorityClass::Critical, PriorityClass::Essential,
                                   PriorityClass::Important, PriorityClass::Standard,
                                   PriorityClass::Deferrable, PriorityClass::Optional};
  for (const Machine& machine : machines()) {
    builder.load(machine.name, machine.watts, classes[machine.importance]);
  }
  return builder.build();
}

bool sighting(const Seen& seen) {
  return seen.how == EffectVerification::Confirmed ||
         (seen.how == EffectVerification::Contradicted && seen.state == EffectState::Energized);
}

struct Tally {
  int plans = 0;
  int restored = 0;
  int waiting = 0;
  int early = 0;
  int narrow = 0;
  int retries = 0;
  int restarts = 0;
};

void history(std::uint32_t seed, Tally& tally) {
  std::mt19937 random(seed);
  const auto pick = [&](std::uint32_t bound) { return static_cast<std::uint32_t>(random() % bound); };
  SheddingPolicy policy = make_default_policy();
  const bool exact = pick(2) == 0;
  policy.mode = exact ? SelectionMode::NoOvershootGreedy : SelectionMode::WholeLoadGreedy;
  std::optional<std::uint64_t> wait;
  if (pick(2) == 0) {
    wait = 6;
    policy.min_off_ticks = wait;
  }
  Plant plant;
  plant.ready(policy, site());
  std::map<std::string, Seen> seen;
  std::map<std::uint64_t, std::vector<std::string>> selections;
  std::vector<std::pair<PlanRequest, std::string>> sent;
  std::uint64_t tick = 11;
  const auto wrong = [&](int step, const std::string& what) {
    LS_CHECK_MSG(false, "history " + std::to_string(seed) + " step " + std::to_string(step) + ": " + what);
  };
  for (int step = 0; step < 40; ++step) {
    LS_COUNT_ITERATION();
    tick += pick(4);
    const std::uint32_t choice = pick(20);
    if (choice < 5 || selections.empty()) {
      const std::int64_t wanted = 5'000 * (1 + static_cast<std::int64_t>(pick(60)));
      std::vector<std::string> expected;
      std::int64_t selected = 0;
      for (const Machine& machine : machines()) {
        if (selected < wanted && (!exact || selected + machine.watts <= wanted)) {
          expected.push_back(machine.name);
          selected += machine.watts;
        }
      }
      const PlanRequest request = plan_request(plant.engine, plant.next(), wanted, tick);
      const auto outcome = plant.engine.plan(request);
      if (!outcome.ok()) {
        wrong(step, outcome.status().to_string());
        return;
      }
      std::vector<std::string> actual;
      for (const ShedAction& action : outcome.value().plan.actions) {
        actual.push_back(action.load.value());
      }
      const AccountingClosure& closure = outcome.value().plan.closure;
      if (actual != expected || closure.selected_expected_reduction.watts() != selected ||
          closure.residual_deficit.watts() != std::max<std::int64_t>(wanted - selected, 0) ||
          closure.overshoot.watts() != std::max<std::int64_t>(selected - wanted, 0)) {
        wrong(step, "the selection differs");
      }
      selections[outcome.value().plan.identity.plan_id.value()] = expected;
      sent.emplace_back(request, outcome.value().plan.content_digest().hex());
      ++tally.plans;
    } else if (choice < 12) {
      const Machine& machine = machines()[pick(static_cast<std::uint32_t>(machines().size()))];
      Seen now;
      now.state = pick(4) == 0 ? EffectState::Energized : EffectState::Shed;
      now.how = pick(3) == 0 ? static_cast<EffectVerification>(pick(3)) : EffectVerification::Confirmed;
      now.since = tick;
      const auto before = seen.find(machine.name);
      if (before != seen.end() && before->second.state == now.state &&
          (sighting(before->second) || !sighting(now))) {
        now.since = before->second.since;
      }
      const auto recorded = plant.see(PlanId::from_value(selections.rbegin()->first), machine.name,
                                      now.state, tick, now.how);
      if (!recorded.ok()) {
        wrong(step, recorded.status().to_string());
        return;
      }
      seen[machine.name] = now;
    } else if (choice < 16) {
      auto source = selections.begin();
      std::advance(source, static_cast<std::ptrdiff_t>(pick(static_cast<std::uint32_t>(selections.size()))));
      const std::int64_t headroom = 10'000 * static_cast<std::int64_t>(pick(25));
      const auto decision = plant.restore(PlanId::from_value(source->first), headroom, tick);
      if (!decision.ok()) {
        wrong(step, decision.status().to_string());
        return;
      }
      std::vector<Machine> order;
      for (const Machine& machine : machines()) {
        if (std::find(source->second.begin(), source->second.end(), machine.name) != source->second.end()) {
          order.push_back(machine);
        }
      }
      std::sort(order.begin(), order.end(), [](const Machine& left, const Machine& right) {
        if (left.stage != right.stage) return left.stage > right.stage;
        if (left.importance != right.importance) return left.importance < right.importance;
        if (left.watts != right.watts) return left.watts > right.watts;
        return left.name < right.name;
      });
      std::int64_t restored = 0;
      for (std::size_t position = 0; position < order.size(); ++position) {
        const Machine& machine = order[position];
        const auto known = seen.find(machine.name);
        RecoveryVerdict expected = RecoveryVerdict::Restored;
        if (known == seen.end()) {
          expected = RecoveryVerdict::UnknownObservedState;
        } else if (known->second.state == EffectState::Energized ||
                   known->second.how == EffectVerification::Contradicted) {
          expected = RecoveryVerdict::EvidenceContradicted;
        } else if (known->second.how == EffectVerification::Acknowledged) {
          expected = RecoveryVerdict::AwaitingEffectConfirmation;
          ++tally.waiting;
        } else if (wait.has_value() && tick - known->second.since < *wait) {
          expected = RecoveryVerdict::MinOffNotElapsed;
          ++tally.early;
        } else if (restored + machine.watts > headroom) {
          expected = RecoveryVerdict::SkippedHeadroom;
          ++tally.narrow;
        } else {
          restored += machine.watts;
          ++tally.restored;
        }
        const RecoveryCandidate& candidate = decision.value().candidates.at(position);
        if (candidate.load.value() != machine.name || candidate.verdict != expected) {
          wrong(step, "position " + std::to_string(position) + " is " + candidate.load.value() + " " +
                          std::string(to_string(candidate.verdict)) + " and not " + machine.name + " " +
                          std::string(to_string(expected)));
        }
      }
      if (decision.value().restored_expected.watts() != restored) {
        wrong(step, "the restored power differs");
      }
    } else if (choice < 18) {
      const auto& again = sent[pick(static_cast<std::uint32_t>(sent.size()))];
      const auto outcome = plant.engine.plan(again.first);
      if (!outcome.ok() || !outcome.value().replayed ||
          outcome.value().plan.content_digest().hex() != again.second) {
        wrong(step, "a retry is not answered as the first: " + outcome.status().to_string());
      }
      ++tally.retries;
    } else {
      const std::string digest = plant.engine.state_digest().hex();
      if (!plant.reopen().ok() || plant.engine.state_digest().hex() != digest) {
        wrong(step, "a restart changed the state");
        return;
      }
      ++tally.restarts;
    }
  }
  LS_CHECK(plant.sound());
}

}  // namespace

LS_TEST(model, random_histories_agree_with_the_readme) {
  Tally tally;
  for (std::uint32_t seed = 1; seed <= 20; ++seed) {
    history(seed, tally);
  }
  // The histories did reach what they are about.
  LS_CHECK(tally.plans > 50);
  LS_CHECK(tally.restored > 20);
  LS_CHECK(tally.waiting > 3);
  LS_CHECK(tally.early > 3);
  LS_CHECK(tally.narrow > 10);
  LS_CHECK(tally.retries > 20);
  LS_CHECK(tally.restarts > 20);
}
