// Options, counters and the clock of the authoritative state.
#include <functional>
#include <string>

#include "contract/plant.hpp"
#include "detail/durable_store.hpp"

using namespace ls_test;

namespace {

/// Changes the committed state of a closed store the way only a writer can.
void edit(const Plant& plant, const std::function<void(detail::StoreState&)>& change) {
  auto store = detail::DurableStore::open(plant.options.store_directory, false);
  LS_CHECK_MSG(store.ok(), store.status().to_string());
  detail::StoreState state = LS_REQUIRE_OK(store.value().load_committed());
  change(state);
  LS_REQUIRE_OK(store.value().commit(state, detail::CrashPoint::None));
}

}  // namespace

LS_TEST(state, a_window_larger_than_the_format_is_refused) {
  for (int which = 0; which < 4; ++which) {
    Plant plant;
    plant.options.max_plans_retained += which == 0 ? 1 : 0;
    plant.options.max_effect_records += which == 1 ? 1 : 0;
    plant.options.max_audit_entries += which == 2 ? 1 : 0;
    if (which == 3) {
      plant.options.max_plans_retained = 0;
    }
    LS_REQUIRE_STATUS(plant.open(), StatusCode::InvalidArgument);
  }
}

LS_TEST(state, a_new_store_begins_at_the_given_tick) {
  Plant plant;
  plant.options.initial_tick = Tick::from_value(500);
  LS_REQUIRE_OK_STATUS(plant.open());
  LS_CHECK_EQ(plant.engine.tick().value(), std::uint64_t{500});
  LS_REQUIRE_OK(install_policy(plant.engine, make_default_policy()));
  LS_REQUIRE_STATUS(install_snapshot(plant.engine, facility(499)), StatusCode::StaleTick);
  LS_REQUIRE_OK(install_snapshot(plant.engine, facility(500)));
  // A store that has a clock keeps it.
  plant.options.initial_tick = Tick::from_value(900);
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK_EQ(plant.engine.tick().value(), std::uint64_t{500});
}

LS_TEST(state, an_exhausted_counter_leaves_no_half_mutation) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  edit(plant, [](detail::StoreState& state) {
    state.revision = StateRevision::from_value(UINT64_MAX);
    state.snapshot.revision = state.revision;
  });
  LS_REQUIRE_OK_STATUS(plant.open());
  const AuthorityStatus authority = plant.engine.authority();
  LS_REQUIRE_STATUS(plant.engine.remove_load(ref("lights"), authority.epoch, authority.incarnation),
                    StatusCode::Overflow);
  LS_CHECK_EQ(plant.engine.snapshot().loads.size(), std::size_t{4});
  LS_CHECK_EQ(plant.engine.evidence_generation().value(), std::uint64_t{1});
  LS_CHECK(plant.sound());
}

LS_TEST(state, what_no_open_accepts_is_not_published) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  auto store = LS_REQUIRE_OK(detail::DurableStore::open(plant.options.store_directory, false));
  detail::StoreState state = LS_REQUIRE_OK(store.load_committed());
  state.audit.front().kind = static_cast<AuditKind>(99);
  LS_CHECK(!store.commit(state, detail::CrashPoint::None).ok());
  LS_REQUIRE_OK_STATUS(plant.open());
}

LS_TEST(state, a_change_to_the_history_or_a_plan_is_found) {
  Plant plant;
  plant.ready();
  const PlanId plan = plant.shed_everything();
  LS_CHECK_EQ(LS_REQUIRE_OK(plant.engine.revalidate(plan)).verdict, RevalidationVerdict::Current);
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  edit(plant, [](detail::StoreState& state) {
    state.audit.back().detail = "nothing happened";
    state.plans.back().identity.tick = Tick::from_value(3);
  });
  LS_REQUIRE_OK_STATUS(plant.open());
  const VerificationReport report = LS_REQUIRE_OK(plant.engine.verify());
  LS_CHECK(!report.ok);
  const RevalidationReport revalidated = LS_REQUIRE_OK(plant.engine.revalidate(plan));
  LS_CHECK_EQ(revalidated.verdict, RevalidationVerdict::DigestMismatch);
  LS_CHECK_NE(revalidated.recorded_digest.hex(), revalidated.recomputed_digest.hex());
}
