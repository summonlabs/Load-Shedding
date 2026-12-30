// No link on the way to a store, also none that leads nowhere.
#include <filesystem>
#include <string>
#include <system_error>

#include "contract/plant.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace ls_test;

namespace {

// False where this place has no links.
bool make_link(const std::filesystem::path& target, const std::filesystem::path& link) {
#if defined(_WIN32)
  return ::CreateSymbolicLinkW(link.c_str(), target.c_str(), 0x1 | 0x2) != 0;
#else
  std::error_code error;
  std::filesystem::create_directory_symlink(target, link, error);
  return !error;
#endif
}

}  // namespace

LS_TEST(paths, a_link_that_leads_nowhere_is_still_a_link) {
  Plant plant;
  const std::filesystem::path elsewhere = plant.scratch.path() / "elsewhere";
  if (!make_link(elsewhere, plant.scratch.path() / "store")) {
    return;
  }
  LS_REQUIRE_STATUS(plant.open(), StatusCode::Rejected);
  LS_CHECK(!std::filesystem::exists(elsewhere));
}

LS_TEST(paths, a_link_above_the_store_is_refused) {
  Plant plant;
  const std::filesystem::path real = plant.scratch.path() / "real";
  std::filesystem::create_directories(real);
  if (!make_link(real, plant.scratch.path() / "link")) {
    return;
  }
  plant.options.store_directory = plant.scratch.file("link") + "/store";
  LS_REQUIRE_STATUS(plant.open(), StatusCode::Rejected);
}

LS_TEST(paths, a_store_may_have_any_name_that_is_text) {
  Plant plant;
  plant.options.store_directory = plant.scratch.file("\xE8\xB4\x9F\xE8\x8D\xB7 store");
  plant.ready();
  LS_REQUIRE_OK_STATUS(plant.reopen());
  LS_CHECK(LS_REQUIRE_OK(plant.engine.audit_store()).clean);
}
