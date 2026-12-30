// The inspection reads. It removes nothing, beside a writer or alone.
#include <filesystem>
#include <string>
#include <vector>

#include "contract/plant.hpp"
#include "detail/crc32c.hpp"

using namespace ls_test;

namespace {

bool mentions(const std::vector<std::string>& lines, const std::string& what) {
  for (const std::string& line : lines) {
    if (line.find(what) != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

LS_TEST(files, an_inspection_removes_nothing) {
  Plant plant;
  plant.ready();
  const std::uint64_t generation = plant.engine.commit().generation;
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  // What a writer has on the disk in the middle of a commit.
  LS_CHECK(put_bytes(plant.file(Plant::generation_name(generation + 1)),
                     file_bytes(plant.file(Plant::generation_name(generation)))));
  LS_CHECK(put_bytes(plant.file(Plant::generation_name(generation + 2) + ".staging"), "half"));
  LS_CHECK(put_bytes(plant.file("HEAD.staging"), "half"));
  const std::vector<std::string> before = plant.scratch.names("store");
  const StoreAudit audit = LS_REQUIRE_OK(inspect_store(plant.options.store_directory));
  LS_CHECK(plant.scratch.names("store") == before);
  LS_CHECK(!audit.clean);
  LS_CHECK(audit.state_readable);
  LS_CHECK(mentions(audit.findings, "never committed"));
}

LS_TEST(files, a_name_outside_the_format_is_a_stray_file) {
  Plant plant;
  plant.ready();
  LS_CHECK(LS_REQUIRE_OK(plant.engine.audit_store()).clean);
  LS_CHECK(put_bytes(plant.file("backup.lsg"), "mine"));
  LS_CHECK(put_bytes(plant.file("notes.staging"), "mine"));
  const StoreAudit audit = LS_REQUIRE_OK(plant.engine.audit_store());
  LS_CHECK_EQ(audit.stray_files.size(), std::size_t{2});
  LS_CHECK(!audit.clean);
}

LS_TEST(files, a_marker_of_another_version_is_not_valid) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  std::string marker = file_bytes(plant.file("HEAD"));
  LS_CHECK_EQ(marker.size(), std::size_t{116});
  marker[4] = 9;
  const std::uint32_t checksum = detail::crc32c(std::string_view(marker).substr(0, 112));
  for (std::size_t index = 0; index < 4; ++index) {
    marker[112 + index] = static_cast<char>((checksum >> (8 * index)) & 0xFFu);
  }
  LS_CHECK(put_bytes(plant.file("HEAD"), marker));
  const StoreAudit audit = LS_REQUIRE_OK(inspect_store(plant.options.store_directory));
  LS_CHECK(!audit.commit_marker_valid);
  LS_CHECK(!audit.clean);
}

LS_TEST(files, a_damaged_generation_in_the_window_is_found) {
  Plant plant;
  plant.ready();
  const std::string older = plant.file(Plant::generation_name(plant.engine.commit().generation - 1));
  std::string bytes = file_bytes(older);
  LS_CHECK(bytes.size() > 100);
  bytes[60] = static_cast<char>(bytes[60] ^ 0x20);
  LS_CHECK(put_bytes(older, bytes));
  const StoreAudit audit = LS_REQUIRE_OK(plant.engine.audit_store());
  LS_CHECK(!audit.clean);
  for (const StoreGenerationInfo& info : audit.generations) {
    LS_CHECK_EQ(info.verified, info.committed);
    LS_CHECK_EQ(info.decodable, info.committed);
  }
}

LS_TEST(files, a_path_that_is_no_text_is_refused_without_an_exception) {
  LS_REQUIRE_STATUS(inspect_store("store-\xFF"), StatusCode::InvalidArgument);
  LS_CHECK(!inspect_store(std::string("store\0x", 7)).ok());
  LS_CHECK(!inspect_store("").ok());
}
