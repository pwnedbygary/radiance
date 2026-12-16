/* fleet/yaml_edit.cpp -- line-preserving scalar edits of radiance YAML (fleet/yaml_edit.h). */
#include "fleet/yaml_edit.h"

#include <cctype>
#include <string_view>

namespace rad::fleet {

std::string format_duration_ms(int64_t ms) {
    if (ms == 0) return "0";
    if (ms % 3600000 == 0) return std::to_string(ms / 3600000) + "h";
    if (ms % 60000 == 0) return std::to_string(ms / 60000) + "m";
    if (ms % 1000 == 0) return std::to_string(ms / 1000) + "s";
    return std::to_string(ms) + "ms";
}

namespace {

struct Line {
    size_t start = 0;    /* first byte */
    size_t end = 0;      /* first byte of the line terminator */
    size_t next = 0;     /* first byte of the next line */
    size_t eol = 0;      /* terminator length: 0, 1 or 2 */
};

std::vector<Line> split_lines(const std::string& text) {
    std::vector<Line> out;
    size_t i = 0;
    while (i < text.size()) {
        Line l;
        l.start = i;
        const size_t nl = text.find('\n', i);
        if (nl == std::string::npos) {
            l.end = l.next = text.size();
            l.eol = 0;
            out.push_back(l);
            break;
        }
        l.eol = (nl > i && text[nl - 1] == '\r') ? 2 : 1;
        l.end = nl + 1 - l.eol;
        l.next = nl + 1;
        out.push_back(l);
        i = nl + 1;
    }
    return out;
}

std::string_view view(const std::string& text, const Line& l) {
    return std::string_view(text).substr(l.start, l.end - l.start);
}

size_t indent_of(std::string_view s) {
    size_t n = 0;
    while (n < s.size() && s[n] == ' ') ++n;
    return n;
}

bool blank_or_comment(std::string_view s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return i == s.size() || s[i] == '#';
}

bool has_tab_indent(std::string_view s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) {
        if (s[i] == '\t') return true;
        ++i;
    }
    return false;
}

struct KeyLine {
    bool        ok = false;
    std::string key;
    size_t      value_col = 0;  /* absolute column of the first value byte, or the comment/eol */
    bool        has_value = false;
    std::string error;
};

/* Parse a mapping key line at `indent`. A key is plain or quoted and must be followed by ':' and
 * then a space, tab or end of line. */
KeyLine parse_key(std::string_view s, size_t indent) {
    KeyLine k;
    if (indent >= s.size()) {
        k.error = "the line has no key at its indentation";
        return k;
    }
    if (has_tab_indent(s)) {
        k.error = "tab indentation is not supported";
        return k;
    }
    size_t i = indent;
    if (s[i] == '#' || s[i] == '-' || s[i] == '?') return k;  /* comment, sequence item, explicit key */
    std::string key;
    if (s[i] == '"' || s[i] == '\'') {
        const char q = s[i++];
        std::string tmp;
        bool closed = false;
        while (i < s.size()) {
            if (q == '"' && s[i] == '\\' && i + 1 < s.size()) {
                tmp.push_back(s[i + 1]);
                i += 2;
                continue;
            }
            if (q == '\'' && s[i] == '\'' && i + 1 < s.size() && s[i + 1] == '\'') {
                tmp.push_back('\'');
                i += 2;
                continue;
            }
            if (s[i] == q) {
                ++i;
                closed = true;
                break;
            }
            tmp.push_back(s[i++]);
        }
        if (!closed) {
            k.error = "unterminated quoted key";
            return k;
        }
        key = std::move(tmp);
        while (i < s.size() && s[i] == ' ') ++i;
        if (i >= s.size() || s[i] != ':') return k;
    } else {
        size_t colon = std::string_view::npos;
        for (size_t j = i; j < s.size(); ++j) {
            if (s[j] == ':' && (j + 1 == s.size() || s[j + 1] == ' ' || s[j + 1] == '\t')) {
                colon = j;
                break;
            }
            if (s[j] == '#' && (j == i || s[j - 1] == ' ')) break;
        }
        if (colon == std::string_view::npos) return k;
        size_t e = colon;
        while (e > i && s[e - 1] == ' ') --e;
        key.assign(s.substr(i, e - i));
        i = colon;
    }
    if (key.empty()) return k;
    if (i >= s.size() || s[i] != ':') return k;
    ++i;  /* ':' */
    if (i < s.size() && s[i] != ' ' && s[i] != '\t') return k;
    size_t v = i;
    while (v < s.size() && (s[v] == ' ' || s[v] == '\t')) ++v;
    k.ok = true;
    k.key = std::move(key);
    k.value_col = v;
    k.has_value = v < s.size() && s[v] != '#';
    return k;
}

std::string where(const YamlEdit& e) {
    switch (e.section) {
        case YamlEdit::Section::Models: return "models." + e.model + "." + e.key;
        case YamlEdit::Section::Defaults: return "defaults." + e.key;
        case YamlEdit::Section::Scheduler: return "scheduler." + e.key;
    }
    return e.key;
}

int fail(std::string* error, const YamlEdit& e, const std::string& msg) {
    if (error) *error = where(e) + ": " + msg;
    return RAD_E_INVAL;
}

std::string default_eol(const std::string& text) {
    const size_t nl = text.find('\n');
    if (nl != std::string::npos && nl > 0 && text[nl - 1] == '\r') return "\r\n";
    return "\n";
}

/* Replace or insert one value on the key line `li`, returning the new text or an error. */
int set_on_line(const std::string& text, const std::vector<Line>& lines, size_t li,
                const KeyLine& kl, const YamlEdit& e, std::string* out, std::string* error) {
    const std::string_view s = view(text, lines[li]);
    const size_t vc = kl.value_col;
    if (kl.has_value) {
        const char c0 = s[vc];
        if (c0 == '*' || c0 == '&' || c0 == '!' || c0 == '|' || c0 == '>') {
            return fail(error, e, std::string("its value starts with '") + c0 +
                                      "'; edit an anchor, alias or block scalar in the file");
        }
        size_t token_end = vc;
        if (c0 == '"' || c0 == '\'') {
            const char q = c0;
            size_t i = vc + 1;
            bool closed = false;
            while (i < s.size()) {
                if (q == '"' && s[i] == '\\' && i + 1 < s.size()) { i += 2; continue; }
                if (q == '\'' && s[i] == '\'' && i + 1 < s.size() && s[i + 1] == '\'') { i += 2; continue; }
                if (s[i] == q) { ++i; closed = true; break; }
                ++i;
            }
            if (!closed) return fail(error, e, "its quoted value is not closed on this line");
            token_end = i;
        } else if (c0 == '{' || c0 == '[') {
            const char close = c0 == '{' ? '}' : ']';
            int depth = 0;
            size_t i = vc;
            bool closed = false;
            for (; i < s.size(); ++i) {
                if (s[i] == '{' || s[i] == '[') ++depth;
                else if (s[i] == '}' || s[i] == ']') {
                    if (--depth == 0) { ++i; closed = true; break; }
                }
            }
            if (!closed) return fail(error, e, "its value is a multi-line collection; edit it in the file");
            token_end = i;
        } else {
            size_t i = vc;
            while (i < s.size()) {
                if (s[i] == '#' && i > vc && (s[i - 1] == ' ' || s[i - 1] == '\t')) break;
                ++i;
            }
            while (i > vc && (s[i - 1] == ' ' || s[i - 1] == '\t')) --i;
            token_end = i;
        }
        const size_t abs_a = lines[li].start + vc;
        const size_t abs_b = lines[li].start + token_end;
        *out = text.substr(0, abs_a) + e.value + text.substr(abs_b);
        return RAD_OK;
    }
    /* No value on the key line: refuse a nested block (`key:` with indented children). */
    if (li + 1 < lines.size()) {
        const std::string_view ns = view(text, lines[li + 1]);
        if (!blank_or_comment(ns) && indent_of(ns) > indent_of(s) && !has_tab_indent(ns))
            return fail(error, e, "its value is a nested block; edit it in the file");
    }
    const size_t abs_a = lines[li].start + vc;
    const std::string insert = s.substr(vc).empty() ? e.value : e.value + " ";
    *out = text.substr(0, abs_a) + insert + text.substr(abs_a);
    return RAD_OK;
}

/* Look up `key` among the direct children of the mapping at `key_line`. Returns the child's line
 * index (or npos), its indentation (the mapping's child indent, or parent + 2 when empty), and
 * refuses a duplicate. */
int find_key(const std::string& text, const std::vector<Line>& lines, size_t key_line,
             const std::string& key, const YamlEdit& e, size_t* found_line,
             size_t* child_indent, std::string* error) {
    const std::string_view ks = view(text, lines[key_line]);
    const size_t parent_indent = indent_of(ks);
    *found_line = std::string::npos;
    /* Find the mapping's extent and first child. */
    size_t first_child = std::string::npos;
    size_t end = lines.size();  /* exclusive: first content line with indent <= parent */
    for (size_t i = key_line + 1; i < lines.size(); ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s)) continue;
        if (has_tab_indent(s)) return fail(error, e, "the file uses tab indentation near this mapping");
        const size_t ind = indent_of(s);
        if (ind <= parent_indent) {
            end = i;
            break;
        }
        if (first_child == std::string::npos) first_child = i;
    }
    if (first_child == std::string::npos) {
        *child_indent = parent_indent + 2;
        return RAD_OK;
    }
    *child_indent = indent_of(view(text, lines[first_child]));
    for (size_t i = first_child; i < end; ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s) || has_tab_indent(s)) continue;
        if (indent_of(s) != *child_indent) continue;
        const KeyLine kl = parse_key(s, *child_indent);
        if (!kl.ok || kl.key != key) continue;
        if (*found_line != std::string::npos)
            return fail(error, e, "the key is given more than once");
        *found_line = i;
    }
    return RAD_OK;
}

int insert_key(const std::string& text, const std::vector<Line>& lines, size_t parent_line,
               const YamlEdit& e, std::string* out, std::string* error) {
    const std::string_view ps = view(text, lines[parent_line]);
    const size_t parent_indent = indent_of(ps);
    size_t found = 0, child_indent = 0;
    if (int s = find_key(text, lines, parent_line, e.key, e, &found, &child_indent, error); s < 0)
        return s;
    /* Last content line inside the parent mapping. */
    size_t last = parent_line;
    for (size_t i = parent_line + 1; i < lines.size(); ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s)) continue;
        if (has_tab_indent(s)) return fail(error, e, "the file uses tab indentation near this mapping");
        if (indent_of(s) <= parent_indent) break;
        last = i;
    }
    std::string line = std::string(child_indent, ' ') + e.key + ": " + e.value;
    const std::string eol = default_eol(text);
    if (last == lines.size() - 1 && lines[last].eol == 0) {
        *out = text + eol + line + eol;
    } else {
        const size_t pos = lines[last].next;
        *out = text.substr(0, pos) + line + eol + text.substr(pos);
    }
    return RAD_OK;
}

/* Edit one scalar under a section whose mapping is a direct child of top level. */
int apply_direct(const std::string& text, const YamlEdit& e, const std::string& section,
                 std::string* out, std::string* error) {
    const std::vector<Line> lines = split_lines(text);
    size_t sec_line = std::string::npos;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s) || has_tab_indent(s)) continue;
        if (indent_of(s) != 0) continue;
        const KeyLine kl = parse_key(s, 0);
        if (!kl.ok || kl.key != section) continue;
        if (sec_line != std::string::npos) return fail(error, e, section + ": is given more than once");
        if (kl.has_value)
            return fail(error, e, section + ": is written in flow style; edit it in the file");
        sec_line = i;
    }
    if (sec_line == std::string::npos) {
        const std::string eol = default_eol(text);
        std::string base = text;
        if (!base.empty() && base.back() != '\n') base += eol;
        *out = base + section + ":" + eol + "  " + e.key + ": " + e.value + eol;
        return RAD_OK;
    }
    size_t found = 0, child_indent = 0;
    if (int s = find_key(text, lines, sec_line, e.key, e, &found, &child_indent, error); s < 0)
        return s;
    if (found != std::string::npos) {
        const KeyLine kl = parse_key(view(text, lines[found]), indent_of(view(text, lines[found])));
        return set_on_line(text, lines, found, kl, e, out, error);
    }
    return insert_key(text, lines, sec_line, e, out, error);
}

int apply_model(const std::string& text, const YamlEdit& e, std::string* out, std::string* error) {
    const std::vector<Line> lines = split_lines(text);
    size_t models_line = std::string::npos;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s) || has_tab_indent(s)) continue;
        if (indent_of(s) != 0) continue;
        const KeyLine kl = parse_key(s, 0);
        if (!kl.ok || kl.key != "models") continue;
        if (models_line != std::string::npos) return fail(error, e, "models: is given more than once");
        if (kl.has_value) return fail(error, e, "models: is written in flow style; edit it in the file");
        models_line = i;
    }
    if (models_line == std::string::npos) return fail(error, e, "the file has no models: section");
    /* Locate the model entry at the immediate child indent of models:. */
    size_t first_child = std::string::npos;
    size_t end = lines.size();
    for (size_t i = models_line + 1; i < lines.size(); ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s)) continue;
        if (has_tab_indent(s)) return fail(error, e, "the file uses tab indentation under models:");
        const size_t ind = indent_of(s);
        if (ind == 0) { end = i; break; }
        if (first_child == std::string::npos) first_child = i;
    }
    if (first_child == std::string::npos)
        return fail(error, e, "models: names no model '" + e.model + "'");
    const size_t entry_indent = indent_of(view(text, lines[first_child]));
    size_t model_line = std::string::npos;
    for (size_t i = first_child; i < end; ++i) {
        const std::string_view s = view(text, lines[i]);
        if (blank_or_comment(s)) continue;
        if (indent_of(s) != entry_indent) continue;
        const KeyLine kl = parse_key(s, entry_indent);
        if (!kl.ok || kl.key != e.model) continue;
        if (model_line != std::string::npos)
            return fail(error, e, "model '" + e.model + "' is given more than once under models:");
        if (kl.has_value)
            return fail(error, e, "model '" + e.model + "' is written in flow style; edit it in the file");
        model_line = i;
    }
    if (model_line == std::string::npos) return fail(error, e, "no model '" + e.model + "' under models:");
    size_t found = 0, child_indent = 0;
    if (int s = find_key(text, lines, model_line, e.key, e, &found, &child_indent, error); s < 0)
        return s;
    if (found != std::string::npos) {
        const KeyLine kl = parse_key(view(text, lines[found]), indent_of(view(text, lines[found])));
        return set_on_line(text, lines, found, kl, e, out, error);
    }
    return insert_key(text, lines, model_line, e, out, error);
}

}  // namespace

int yaml_edit(const std::string& text, const std::vector<YamlEdit>& edits, std::string* out,
              std::string* error) {
    std::string cur = text;
    for (const YamlEdit& e : edits) {
        if (e.key.empty() || e.value.empty())
            return fail(error, e, "the key and value must not be empty");
        for (char c : e.value)
            if (c == '\n' || c == '\r' || c == '\0' || static_cast<unsigned char>(c) < 0x20)
                return fail(error, e, "the value must be a single line of text");
        std::string next;
        int s = RAD_OK;
        switch (e.section) {
            case YamlEdit::Section::Models:
                if (e.model.empty()) return fail(error, e, "a model name is required");
                s = apply_model(cur, e, &next, error);
                break;
            case YamlEdit::Section::Defaults:
                s = apply_direct(cur, e, "defaults", &next, error);
                break;
            case YamlEdit::Section::Scheduler:
                s = apply_direct(cur, e, "scheduler", &next, error);
                break;
        }
        if (s < 0) return s;
        cur = std::move(next);
    }
    *out = std::move(cur);
    return RAD_OK;
}

}  // namespace rad::fleet
