// Documents say what they mean or are refused.
#include <string>

#include "load_shedding/json_io.hpp"
#include "test_harness.hpp"

using namespace load_shedding;

namespace {

JsonValue json(const std::string& text) { return LS_REQUIRE_OK(parse_json(text)); }

std::string policy_text(const std::string& head, const std::string& index) {
  return "{\"name\":\"p\"," + head + "\"stages\":[{" + index +
         "\"name\":\"first\",\"priorities\":[\"optional\"]}]}";
}

}  // namespace

LS_TEST(json, a_missing_amount_is_not_zero) {
  LS_REQUIRE_STATUS(load_record_from_json(json(R"({"ref":"a","tick":1,"evidence_state":"known"})")),
                    StatusCode::InvalidArgument);
  const LoadRecord unmeasured = LS_REQUIRE_OK(load_record_from_json(json(R"({"ref":"a","tick":1})")));
  LS_CHECK_EQ(unmeasured.contribution.state, EvidenceState::Unknown);
  const LoadRecord zero =
      LS_REQUIRE_OK(load_record_from_json(json(R"({"ref":"a","tick":1,"contribution_watts":0})")));
  LS_CHECK_EQ(zero.contribution.state, EvidenceState::Known);
  LS_REQUIRE_STATUS(facility_snapshot_from_json(
                        json(R"({"id":1,"evidence_generation":1,"tick":1,"total_demand_state":"known"})")),
                    StatusCode::InvalidArgument);
}

LS_TEST(json, a_schema_version_is_not_cut) {
  LS_REQUIRE_OK(policy_from_json(json(policy_text("\"schema_version\":1,", ""))));
  LS_REQUIRE_STATUS(policy_from_json(json(policy_text("\"schema_version\":4294967297,", ""))),
                    StatusCode::Unsupported);
}

LS_TEST(json, a_stage_that_declares_another_position_is_refused) {
  LS_REQUIRE_OK(policy_from_json(json(policy_text("", "\"index\":0,"))));
  LS_REQUIRE_STATUS(policy_from_json(json(policy_text("", "\"index\":1,"))), StatusCode::InvalidArgument);
}

LS_TEST(json, a_policy_comes_back_from_its_own_document) {
  SheddingPolicy policy = make_default_policy();
  policy.stages[1].max_shed_ppm = 250'000;
  policy.min_off_ticks = 7;
  const SheddingPolicy back = LS_REQUIRE_OK(policy_from_json(to_json(policy)));
  LS_CHECK_EQ(back.content_digest().hex(), policy.content_digest().hex());
  JsonValue changed = to_json(policy);
  changed.set("min_off_ticks", JsonValue::integer(8));
  LS_REQUIRE_STATUS(policy_from_json(changed), StatusCode::Corrupt);
  changed.set("min_of_ticks", JsonValue::integer(8));
  LS_REQUIRE_STATUS(policy_from_json(changed), StatusCode::InvalidArgument);
}
