// The command line tool: every word is checked before a store is touched.
#include <string>
#include <vector>

#include "contract/plant.hpp"
#include "contract/run_program.hpp"

using namespace ls_test;

namespace {

struct Tool {
  Scratch scratch{};
  std::string store = scratch.file("store");

  Finished run(std::vector<std::string> words, bool writable = true) {
    words.insert(words.begin(), {"--store", store});
    return Program(scratch, PROGRAM_CLI, words, scratch.file("."), writable).finish();
  }
  void must(const std::vector<std::string>& words) {
    const Finished done = run(words);
    LS_CHECK_MSG(done.code == 0, words.front() + " ended with " + std::to_string(done.code) + ": " + done.err);
  }
  void ready() {
    must({"init", "--default-policy"});
    must({"load", "add", "--ref", "lights", "--contribution", "30000", "--priority", "optional", "--tick", "1"});
  }
  std::string marker() const { return file_bytes(store + "/HEAD"); }
};

}  // namespace

LS_TEST(tool, a_mistyped_command_changes_nothing) {
  Tool tool;
  tool.ready();
  const std::string before = tool.marker();
  const std::vector<std::vector<std::string>> wrong = {
      {"plan", "--request", "1", "--deficit", "1000", "--policy-generation", "1x"},
      {"plan", "--request", "1", "--deficit", "1000", "--evidence-generation", "-1"},
      {"plan", "--request", "1", "--deficit", "1000", "--revision", "99999999999999999999"},
      {"plan", "--request", "1", "--deficit", "1000", "--emergancy"},
      {"plan", "--request", "1", "--deficit", "1000", "--request", "2"},
      {"plan", "--request", "1", "--deficit", "1000", "--justification"},
      {"plan", "lst", "--request", "1", "--deficit", "1000"},
      {"plan", "--request", "1", "--deficit", "1000", "--limit", "3"},
      {"plan", "--request", "1"},
      {"load", "add", "--ref", "fans", "--contribution", "5", "--prioriti", "optional"},
      {"load", "add", "--ref", "fans", "--contribution", "5", "--priority", "optinal"},
      {"load", "add", "--ref", "fans", "--contribution", "5", "extra"},
      {"load", "ad", "--ref", "fans", "--contribution", "5"},
      {"protected", "add", "--ref", "o", "--reserved", "5", "--load"},
      {"init", "--default-policies"},
      {"history", "--limit", "many"},
  };
  for (const std::vector<std::string>& words : wrong) {
    const Finished done = tool.run(words);
    LS_CHECK_MSG(done.code == 2, words.front() + " " + words.back() + " ended with " + std::to_string(done.code));
    LS_CHECK(!done.err.empty());
    LS_CHECK_MSG(tool.marker() == before, "the store changed for " + words.front() + " " + words.back());
  }
}

LS_TEST(tool, a_mistyped_command_begins_no_store) {
  Tool tool;
  LS_CHECK_EQ(tool.run({"load", "add", "--ref", "fans", "--contribution", "x"}).code, 2);
  LS_CHECK(!std::filesystem::exists(from_utf8(tool.store)));
}

LS_TEST(tool, an_option_without_its_value_is_a_usage_error) {
  Tool tool;
  const Finished done =
      Program(tool.scratch, PROGRAM_CLI, {"stages", "--store"}, tool.scratch.file("."), true).finish();
  LS_CHECK_EQ(done.code, 2);
  LS_CHECK(done.err.find("requires a value") != std::string::npos);
}

LS_TEST(tool, a_load_without_an_amount_is_not_measured) {
  Tool tool;
  tool.ready();
  tool.must({"load", "add", "--ref", "fans", "--tick", "1"});
  const Finished list = tool.run({"load", "list", "--json"});
  LS_CHECK(list.out.find("\"state\":\"unknown\"") != std::string::npos);
  LS_CHECK_NE(tool.run({"load", "add", "--ref", "fans", "--evidence-state", "known", "--tick", "1"}).code, 0);
}

LS_TEST(tool, an_obligation_of_the_whole_site_is_recorded) {
  Tool tool;
  tool.ready();
  tool.must({"protected", "add", "--ref", "site", "--reserved", "1000"});
  LS_CHECK(tool.run({"protected", "list", "--json"}).out.find("\"site\"") != std::string::npos);
  tool.must({"verify"});
}

LS_TEST(tool, paths_and_documents_may_have_any_name_that_is_text) {
  Tool tool;
  tool.store = tool.scratch.file("\xE8\xB4\x9F\xE8\x8D\xB7");
  tool.ready();
  const std::string document = tool.scratch.file("\xD0\xBF\xD0\xBB\xD0\xB0\xD0\xBD.json");
  LS_CHECK(put_bytes(document, R"({"id":1,"evidence_generation":50,"tick":2,"loads":[]})"));
  tool.must({"snapshot", "install", "--file", document});
  tool.must({"store-audit"});
}

LS_TEST(tool, an_answer_that_cannot_be_written_is_no_success) {
  Tool tool;
  tool.ready();
  LS_CHECK_NE(tool.run({"load", "list"}, false).code, 0);
  LS_CHECK_EQ(tool.run({"load", "list"}, true).code, 0);
}

LS_TEST(tool, a_plan_goes_from_request_to_restoration) {
  Tool tool;
  tool.ready();
  tool.must({"plan", "--request", "1", "--deficit", "20000", "--tick", "2"});
  tool.must({"plan", "show", "--latest"});
  tool.must({"effect", "observe", "--request", "2", "--plan", "1", "--load", "lights", "--state", "shed",
             "--verification", "confirmed", "--tick", "3"});
  const Finished order =
      tool.run({"recovery-order", "--request", "3", "--plan", "1", "--headroom", "30000", "--tick", "4", "--json"});
  LS_CHECK_EQ(order.code, 0);
  LS_CHECK(order.out.find("\"restored\"") != std::string::npos);
  tool.must({"recovery", "show", "--latest"});
  tool.must({"history", "--limit", "5"});
  tool.must({"verify"});
  tool.must({"store-audit"});
}
