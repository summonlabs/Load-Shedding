// Identities, exact arithmetic and names.
#include <cstdint>
#include <limits>
#include <string>

#include "load_shedding/ids.hpp"
#include "load_shedding/text.hpp"
#include "load_shedding/units.hpp"
#include "test_harness.hpp"

using namespace load_shedding;

namespace {
constexpr std::int64_t kMin = (std::numeric_limits<std::int64_t>::min)();
constexpr std::int64_t kMax = (std::numeric_limits<std::int64_t>::max)();
}  // namespace

LS_TEST(values, an_identity_beyond_64_bits_is_refused_and_not_wrapped) {
  LS_CHECK_EQ(PlanId::parse("plan:18446744073709551615").value().value(), UINT64_MAX);
  for (const char* text : {"plan:18446744073709551616", "plan:55340232221128654848",
                           "plan:30000000000000000000", "plan:50000000000000000000"}) {
    LS_REQUIRE_STATUS(PlanId::parse(text), StatusCode::Overflow);
  }
  LS_REQUIRE_STATUS(PlanId::parse("plan:"), StatusCode::InvalidArgument);
  LS_REQUIRE_STATUS(PlanId::parse("tick:1"), StatusCode::InvalidArgument);
}

LS_TEST(values, a_share_is_exact_over_the_whole_power_domain) {
  // 1 PW is inside the documented domain, and so is every share of it.
  const Power petawatt = Power::from_watts(1'000'000'000'000'000);
  LS_CHECK_EQ(LS_REQUIRE_OK(scale_ppm(petawatt, 999'999)).watts(), std::int64_t{999'999'000'000'000});
  LS_CHECK_EQ(LS_REQUIRE_OK(scale_ppm(petawatt, 1)).watts(), std::int64_t{1'000'000'000});
  LS_CHECK_EQ(LS_REQUIRE_OK(scale_ppm(Power::from_watts(kMax), 1'000'000)).watts(), kMax);
  LS_CHECK_EQ(LS_REQUIRE_OK(scale_ppm(Power::from_watts(kMax), 999'999)).watts(),
              std::int64_t{9'223'362'813'482'738'952});
  LS_CHECK_EQ(LS_REQUIRE_OK(scale_ppm(Power::from_watts(kMin), 999'999)).watts(),
              std::int64_t{-9'223'362'813'482'738'953});
  LS_CHECK_EQ(LS_REQUIRE_OK(checked_mul_div(kMax, kMax, kMax, true)), kMax);
  LS_CHECK_EQ(LS_REQUIRE_OK(checked_mul_div(kMax, 3, 7, false)), std::int64_t{3'952'873'730'080'618'203});
}

LS_TEST(values, arithmetic_is_exact_or_refused) {
  LS_CHECK_EQ(LS_REQUIRE_OK(checked_mul_div(10, 3, 4, false)), std::int64_t{7});
  LS_CHECK_EQ(LS_REQUIRE_OK(checked_mul_div(-10, 3, 4, false)), std::int64_t{-7});
  LS_REQUIRE_STATUS(checked_mul_div(10, 3, 4, true), StatusCode::OutOfRange);
  LS_REQUIRE_STATUS(checked_mul_div(10, 3, 0, false), StatusCode::InvalidArgument);
  LS_REQUIRE_STATUS(checked_mul_div(kMax, 3, 2, false), StatusCode::Overflow);
  LS_REQUIRE_STATUS(checked_mul_div(kMin, -1, 1, false), StatusCode::Overflow);
  LS_CHECK_EQ(LS_REQUIRE_OK(checked_mul_div(kMin, 1, 1, true)), kMin);
  LS_REQUIRE_STATUS(checked_add(kMax, std::int64_t{1}), StatusCode::Overflow);
  LS_REQUIRE_STATUS(checked_sub(std::int64_t{0}, kMin), StatusCode::Overflow);
  LS_REQUIRE_STATUS(parse_power("1000000000000001"), StatusCode::OutOfRange);
}

LS_TEST(values, a_device_name_with_a_blank_before_its_ending_is_one) {
  for (const char* name : {"NUL", "nul.txt", "NUL .txt", "com1  .log"}) {
    LS_REQUIRE_STATUS(validate_relative_component(name, "file"), StatusCode::Rejected);
  }
  for (const char* name : {"NULL", "com10", "state.lsg", "nu l"}) {
    LS_REQUIRE_OK_STATUS(validate_relative_component(name, "file"));
  }
}
