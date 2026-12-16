/* fleet/yaml_edit.h -- comment-preserving scalar edits of the radiance YAML file.
 *
 * The dashboard's settings write straight into radiance.yaml, which stays the one source of truth
 * across restarts. The file is the operator's, carrying comments, ordering and indentation, so
 * edits splice the value of an existing scalar in place, or append a missing key inside its
 * mapping; everything else is left byte for byte as it was. Only block-style mappings are edited:
 * a key written in flow style (`{...}`), an alias, anchor or block scalar is refused with a reason
 * instead of being rewritten.
 */
#pragma once

#include "rad_core.h"

#include <cstdint>
#include <string>
#include <vector>

namespace rad::fleet {

struct YamlEdit {
    enum class Section { Models, Defaults, Scheduler };
    Section     section;
    std::string model;  /* Models only: the entry under models: */
    std::string key;    /* the scalar key under the section or model */
    std::string value;  /* the scalar text to write, already validated by the caller */
};

/* Rename the model `from` to `to` under `models:`. Updates references in pool:, together: and
 * exclusive: lists, removes `to` from the model's aliases if it was one, and keeps the old name as
 * an alias so existing clients keep working. Returns RAD_OK or RAD_E_INVAL with *error. */
int yaml_rename_model(const std::string& text, const std::string& from, const std::string& to,
                      std::string* out, std::string* error);

/* Apply `edits` in order to `text`. On success writes *out and returns RAD_OK. On failure leaves
 * *out untouched and returns RAD_E_INVAL, with *error saying which key could not be edited and
 * why. */
int yaml_edit(const std::string& text, const std::vector<YamlEdit>& edits, std::string* out,
              std::string* error);

/* A millisecond duration in the file's spelling: "0" for zero, else the largest exact unit among
 * h, m, s and ms ("1h", "15m", "30s", "250ms"). */
std::string format_duration_ms(int64_t ms);

}  // namespace rad::fleet
