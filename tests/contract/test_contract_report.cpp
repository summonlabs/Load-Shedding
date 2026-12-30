// The benchmark measures in a folder of its own, also beside itself, and removes it.
#include <memory>
#include <string>
#include <vector>

#include "contract/run_program.hpp"
#include "test_harness.hpp"

using namespace ls_test;

LS_TEST(report, the_benchmark_runs_beside_itself) {
  const Scratch scratch;
  const std::vector<std::string> words = {"--loads", "32", "--operations", "20", "--repetitions", "2"};
  std::vector<std::unique_ptr<Program>> runs;
  for (int index = 0; index < 3; ++index) {
    runs.push_back(std::make_unique<Program>(scratch, PROGRAM_BENCH_PLAN, words, scratch.file(".")));
  }
  for (const auto& run : runs) {
    const Finished done = run->finish();
    LS_CHECK_MSG(done.code == 0, std::to_string(done.code) + ": " + done.err);
    LS_CHECK(done.out.find("store audit        : clean") != std::string::npos);
  }
}
