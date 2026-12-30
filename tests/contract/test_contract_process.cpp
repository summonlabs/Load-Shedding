// Another process beside a writer: inspected, locked out, or ended in the middle.
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "contract/plant.hpp"
#include "contract/run_program.hpp"

using namespace ls_test;

namespace {

Finished tool(const Plant& plant, std::vector<std::string> words) {
  words.insert(words.begin(), {"--store", plant.options.store_directory});
  return Program(plant.scratch, PROGRAM_CLI, words, plant.scratch.file("."), true).finish();
}

}  // namespace

LS_TEST(process, an_audit_from_another_process_costs_a_writer_nothing) {
  Plant plant;
  plant.ready();
  std::atomic<bool> done{false};
  std::atomic<int> audits{0};
  std::vector<std::thread> auditors;
  for (int index = 0; index < 2; ++index) {
    auditors.emplace_back([&] {
      while (!done) {
        (void)tool(plant, {"store-audit"});
        ++audits;
      }
    });
  }
  int failed = 0;
  std::string reason;
  std::uint64_t tick = 11;
  while (audits < 12) {
    const auto outcome = plant.plan(1'000, tick++);
    if (!outcome.ok() && ++failed == 1) {
      reason = outcome.status().to_string();
    }
  }
  done = true;
  for (std::thread& auditor : auditors) {
    auditor.join();
  }
  LS_CHECK_MSG(failed == 0, std::to_string(failed) + " commits failed: " + reason);
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK(plant.sound());
}

LS_TEST(process, a_second_writer_is_locked_out_and_changes_nothing) {
  Plant plant;
  plant.ready();
  const std::uint64_t generation = plant.engine.commit().generation;
  const Finished writer = tool(plant, {"load", "add", "--ref", "fans", "--contribution", "5", "--json"});
  LS_CHECK_EQ(writer.code, 1);
  LS_CHECK(writer.out.find("lock-conflict") != std::string::npos);
  LS_CHECK_EQ(plant.engine.commit().generation, generation);
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  LS_CHECK_EQ(tool(plant, {"load", "add", "--ref", "fans", "--contribution", "5", "--json"}).code, 0);
}
