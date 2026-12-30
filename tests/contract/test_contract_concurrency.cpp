// Readers and inspections beside a writer that works.
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "contract/plant.hpp"

using namespace ls_test;

LS_TEST(concurrency, inspections_beside_a_writer_cost_it_nothing) {
  Plant plant;
  plant.ready();
  std::atomic<bool> done{false};
  std::atomic<int> looks{0};
  std::vector<std::thread> inspectors;
  for (int index = 0; index < 3; ++index) {
    inspectors.emplace_back([&] {
      while (!done) {
        (void)inspect_store(plant.options.store_directory);
        ++looks;
      }
    });
  }
  int failed = 0;
  std::string reason;
  for (std::uint64_t round = 0; round < 40; ++round) {
    const auto outcome = plant.plan(1'000, 11 + round);
    if (!outcome.ok() && ++failed == 1) {
      reason = outcome.status().to_string();
    }
  }
  while (looks == 0) {
    std::this_thread::yield();
  }
  done = true;
  for (std::thread& inspector : inspectors) {
    inspector.join();
  }
  LS_CHECK_MSG(failed == 0, std::to_string(failed) + " commits failed: " + reason);
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK_EQ(plant.engine.plan_generation().value(), std::uint64_t{40});
  LS_CHECK(plant.sound());
}

LS_TEST(concurrency, a_plan_is_read_whole_while_others_are_made) {
  Plant plant;
  plant.options.max_plans_retained = 4;
  plant.options.max_idempotency_entries = 4;
  plant.ready();
  LS_REQUIRE_OK(plant.plan(1'000, 11));
  std::atomic<bool> done{false};
  std::atomic<int> torn{0};
  std::vector<std::thread> readers;
  for (int index = 0; index < 4; ++index) {
    readers.emplace_back([&] {
      while (!done) {
        const auto plan = plant.engine.plan_at(0);
        if (!plan.ok() || !plan.value().verify().ok()) {
          ++torn;
        }
      }
    });
  }
  for (std::uint64_t round = 0; round < 40; ++round) {
    LS_REQUIRE_OK(plant.plan(1'000, 12 + round));
  }
  done = true;
  for (std::thread& reader : readers) {
    reader.join();
  }
  LS_CHECK_EQ(torn.load(), 0);
}
