// Every example works in a folder of its own and leaves other folders alone.
#include <memory>
#include <string>
#include <vector>

#include "contract/run_program.hpp"
#include "test_harness.hpp"

using namespace ls_test;

namespace {

void together(const std::string& program) {
  const Scratch scratch;
  std::vector<std::unique_ptr<Program>> runs;
  for (int index = 0; index < 4; ++index) {
    runs.push_back(std::make_unique<Program>(scratch, program, std::vector<std::string>{}, scratch.file(".")));
  }
  for (const auto& run : runs) {
    const Finished done = run->finish();
    LS_CHECK_MSG(done.code == 0, std::to_string(done.code) + ": " + done.err);
  }
}

}  // namespace

LS_TEST(examples, a_lifecycle_runs_beside_itself) { together(PROGRAM_EXAMPLE_LIFECYCLE); }
LS_TEST(examples, protection_runs_beside_itself) { together(PROGRAM_EXAMPLE_PROTECTED_AND_UNKNOWN); }
LS_TEST(examples, stale_authority_runs_beside_itself) { together(PROGRAM_EXAMPLE_STALE_AUTHORITY); }
LS_TEST(examples, persistence_runs_beside_itself) { together(PROGRAM_EXAMPLE_PERSISTENCE_RECOVERY); }

LS_TEST(examples, a_folder_that_exists_is_not_emptied) {
  for (const char* program : {PROGRAM_EXAMPLE_LIFECYCLE, PROGRAM_EXAMPLE_PROTECTED_AND_UNKNOWN,
                              PROGRAM_EXAMPLE_STALE_AUTHORITY, PROGRAM_EXAMPLE_PERSISTENCE_RECOVERY,
                              PROGRAM_BENCH_PLAN}) {
    const Scratch scratch;
    const std::string mine = scratch.file("mine");
    std::filesystem::create_directories(from_utf8(mine));
    LS_CHECK(put_bytes(mine + "/letter.txt", "mine"));
    std::vector<std::string> words{mine};
    if (std::string(program) == PROGRAM_BENCH_PLAN) {
      words = {"--store", mine, "--loads", "4", "--operations", "1", "--repetitions", "1"};
    }
    const Finished done = Program(scratch, program, words, scratch.file("."), true).finish();
    LS_CHECK_NE(done.code, 0);
    LS_CHECK_EQ(file_bytes(mine + "/letter.txt"), std::string("mine"));
  }
}

LS_TEST(examples, a_folder_of_its_own_is_gone_afterwards) {
  const Scratch scratch;
  for (const char* program : {PROGRAM_EXAMPLE_LIFECYCLE, PROGRAM_EXAMPLE_PERSISTENCE_RECOVERY}) {
    const std::string store = scratch.file("store");
    const Finished done =
        Program(scratch, program, std::vector<std::string>{store}, scratch.file("."), true).finish();
    LS_CHECK_EQ(done.code, 0);
    LS_CHECK(!std::filesystem::exists(from_utf8(store)));
  }
}
