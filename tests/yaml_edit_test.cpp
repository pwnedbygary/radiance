/* yaml_edit_test.cpp -- comment-preserving edits of radiance.yaml (core/fleet/yaml_edit.h). */
#include "rad_test.h"

#include "rad_core.h"
#include "fleet/config.h"
#include "fleet/yaml_edit.h"

#include <string>
#include <vector>

using namespace rad;
using rad::fleet::YamlEdit;

namespace {

int edit(const std::string& text, const std::vector<YamlEdit>& edits, std::string* out, std::string* err = nullptr) {
    std::string e;
    const int rc = fleet::yaml_edit(text, edits, out, &e);
    if (err) *err = e;
    return rc;
}


}  // namespace

TEST(yaml_edit_replaces_scalar_and_keeps_comments) {
    const std::string text =
        "# top comment\n"
        "defaults:\n"
        "  ttl: 1h          # default idle timeout\n"
        "  park: unload\n"
        "\n"
        "models:\n"
        "  # first model\n"
        "  iq4r:\n"
        "    model: /m/a.rad\n"
        "    ttl: 0           # keep resident\n"
        "    preload: false\n"
        "  other:\n"
        "    model: /m/b.rad\n";
    std::string out;
    const int rc = edit(text, { { YamlEdit::Section::Models, "iq4r", "ttl", "30m" } }, &out);
    REQUIRE_EQ(rc, RAD_OK);
    CHECK(has(out, "    ttl: 30m           # keep resident\n"));
    CHECK(!has(out, "ttl: 0"));
    CHECK(has(out, "  ttl: 1h          # default idle timeout\n"));
    fleet::FleetConfig fc;
    CHECK_EQ(fleet::parse(out, "x.yaml", &fc), RAD_OK);
    REQUIRE_EQ(fc.models.size(), 2u);
    CHECK_EQ(fc.models[0].ttl_ms, 30 * 60 * 1000);
    CHECK_EQ(fc.models[1].ttl_ms, 60 * 60 * 1000);
}

TEST(yaml_edit_appends_missing_model_keys_inside_the_entry) {
    const std::string text =
        "models:\n"
        "  a:\n"
        "    model: /m/a.rad\n"
        "    ttl: 1h\n"
        "  # about b\n"
        "  b:\n"
        "    model: /m/b.rad\n"
        "\n"
        "groups:\n"
        "  g: {together: [a, b]}\n";
    std::string out;
    const int rc = edit(text, {
        { YamlEdit::Section::Models, "a", "pin", "true" },
        { YamlEdit::Section::Models, "a", "park", "unload" },
        { YamlEdit::Section::Models, "b", "priority", "10" },
    }, &out);
    REQUIRE_EQ(rc, RAD_OK);
    CHECK(has(out, "    model: /m/a.rad\n    ttl: 1h\n    pin: true\n    park: unload\n  # about b\n"));
    CHECK(has(out, "  b:\n    model: /m/b.rad\n    priority: 10\n"));
    fleet::FleetConfig fc;
    CHECK_EQ(fleet::parse(out, "x.yaml", &fc), RAD_OK);
    REQUIRE_EQ(fc.models.size(), 2u);
    CHECK(fc.models[0].pin);
    CHECK_EQ(fc.models[0].park.ram, fleet::ParkSpec::Ram::Never);
    CHECK_EQ(fc.models[1].priority, 10);
}

TEST(yaml_edit_updates_defaults_and_scheduler) {
    const std::string text =
        "scheduler:\n"
        "  load-timeout: 600s\n"
        "  swap-hold: 60s   # keep busy models a while\n"
        "defaults:\n"
        "  ttl: 1h\n"
        "models:\n"
        "  a:\n"
        "    model: /m/a.rad\n";
    std::string out;
    const int rc = edit(text, {
        { YamlEdit::Section::Defaults, "", "ttl", "0" },
        { YamlEdit::Section::Defaults, "", "park", "ram" },
        { YamlEdit::Section::Scheduler, "", "swap-hold", "30s" },
        { YamlEdit::Section::Scheduler, "", "drain-timeout", "45s" },
    }, &out);
    REQUIRE_EQ(rc, RAD_OK);
    CHECK(has(out, "  swap-hold: 30s   # keep busy models a while\n"));
    CHECK(has(out, "  drain-timeout: 45s\n"));
    CHECK(has(out, "  ttl: 0\n  park: ram\n"));
    fleet::FleetConfig fc;
    CHECK_EQ(fleet::parse(out, "x.yaml", &fc), RAD_OK);
    CHECK_EQ(fc.models[0].ttl_ms, 0);
    CHECK_EQ(fc.models[0].park.ram, fleet::ParkSpec::Ram::Required);
    CHECK_EQ(fc.drain_timeout_ms, 45000);
    CHECK_EQ(fc.swap_hold_ms, 30000);
}

TEST(yaml_edit_appends_new_sections_and_handles_no_trailing_newline) {
    const std::string text = "models:\n  a:\n    model: /m/a.rad";
    std::string out;
    REQUIRE_EQ(edit(text, { { YamlEdit::Section::Scheduler, "", "swap-hold", "15s" } }, &out), RAD_OK);
    CHECK(has(out, "    model: /m/a.rad\nscheduler:\n  swap-hold: 15s\n"));
    fleet::FleetConfig fc;
    CHECK_EQ(fleet::parse(out, "x.yaml", &fc), RAD_OK);
    CHECK_EQ(fc.swap_hold_ms, 15000);
}

TEST(yaml_edit_handles_crlf_and_quoted_values) {
    const std::string text = "models:\r\n  a:\r\n    model: /m/a.rad\r\n    ttl: \"1h\"  # q\r\n";
    std::string out;
    REQUIRE_EQ(edit(text, { { YamlEdit::Section::Models, "a", "ttl", "2h" },
                            { YamlEdit::Section::Models, "a", "pin", "false" } }, &out), RAD_OK);
    CHECK(has(out, "    ttl: 2h  # q\r\n    pin: false\r\n"));
    CHECK(!has(out, "\n\n"));
    fleet::FleetConfig fc;
    CHECK_EQ(fleet::parse(out, "x.yaml", &fc), RAD_OK);
    CHECK_EQ(fc.models[0].ttl_ms, 2 * 3600 * 1000);
}

TEST(yaml_edit_refuses_forms_it_cannot_safely_edit) {
    std::string out, err;
    const std::string flow = "models:\n  a: {model: /m/a.rad}\n";
    CHECK_EQ(edit(flow, { { YamlEdit::Section::Models, "a", "ttl", "1h" } }, &out, &err), RAD_E_INVAL);
    CHECK(has(err, "flow style"));

    const std::string dup = "models:\n  a:\n    model: /m/a.rad\n    ttl: 1h\n    ttl: 2h\n";
    CHECK_EQ(edit(dup, { { YamlEdit::Section::Models, "a", "ttl", "30m" } }, &out, &err), RAD_E_INVAL);
    CHECK(has(err, "more than once"));

    const std::string alias = "models:\n  a:\n    model: /m/a.rad\n    ttl: *keep\n";
    CHECK_EQ(edit(alias, { { YamlEdit::Section::Models, "a", "ttl", "30m" } }, &out, &err), RAD_E_INVAL);

    CHECK_EQ(edit(flow, { { YamlEdit::Section::Models, "zz", "ttl", "1h" } }, &out, &err), RAD_E_INVAL);
    CHECK(has(err, "no model 'zz'"));

    const std::string nested = "models:\n  a:\n    model: /m/a.rad\n    park:\n      ram: required\n";
    CHECK_EQ(edit(nested, { { YamlEdit::Section::Models, "a", "park", "unload" } }, &out, &err), RAD_E_INVAL);
    CHECK(has(err, "nested block"));
}

TEST(yaml_edit_formats_durations) {
    CHECK_EQ(fleet::format_duration_ms(0), std::string("0"));
    CHECK_EQ(fleet::format_duration_ms(3600000), std::string("1h"));
    CHECK_EQ(fleet::format_duration_ms(900000), std::string("15m"));
    CHECK_EQ(fleet::format_duration_ms(30000), std::string("30s"));
    CHECK_EQ(fleet::format_duration_ms(250), std::string("250ms"));
}
