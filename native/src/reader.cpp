#include "reader.h"
#include "log.h"
#include "speech.h"
#include "text.h"

#include <chrono>

namespace t8 {
namespace {
const auto started = std::chrono::steady_clock::now();

std::string tidy(std::string_view raw)
{
    std::string out;
    for (char ch : raw) {
        if (ch == '\t' || ch == '\r' || ch == '\n') ch = ' ';
        if (ch == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += ch;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
}

double now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

void Output::say(std::string text, bool force)
{
    text = tidy(text);
    if (text.empty() || !enabled_) return;
    const auto t = now();
    if (!force && text == last_text_ && t - last_t_ < 0.25) return;
    help_text_.clear();
    if (!force && t - last_t_ < 0.12) {
        last_text_ = text;
        last_t_ = t;
        spoken_ += ". " + text;
        speech::say(text, false);
        return;
    }
    last_text_ = text;
    last_t_ = t;
    spoken_ = text;
    speech::say(text, true);
}

void Output::queue(std::string text)
{
    text = tidy(text);
    if (text.empty() || !enabled_) return;
    spoken_ += " " + text;
    speech::say(text, false);
}

void Output::help(std::string text, double delay)
{
    help_text_ = tidy(text);
    help_at_ = now() + delay;
}

void Output::tick()
{
    if (help_text_.empty() || now() < help_at_) return;
    auto text = std::move(help_text_);
    help_text_.clear();
    if (enabled_ && text != last_text_) {
        spoken_ += " " + text;
        speech::say(text, false);
    }
}

void Output::repeat_last()
{
    speech::say(spoken_.empty() ? "Nothing yet." : spoken_, true);
}

void Output::toggle()
{
    enabled_ = !enabled_;
    speech::say(enabled_ ? "Speech on" : "Speech off", true);
}

std::optional<std::int64_t> Call::int_arg(std::size_t i) const
{
    const auto field = param(i);
    return field && locals ? read_int(*field, locals) : std::nullopt;
}

std::optional<bool> Call::bool_arg(std::size_t i) const
{
    const auto field = param(i);
    return field && locals ? read_bool(*field, locals) : std::nullopt;
}

namespace {
std::optional<std::string> string_value(Unreal& e, Widgets& w, const Field& field, Address at)
{
    std::optional<std::string> value;
    if (field.kind == Kind::String) value = e.string(at);
    else if (field.kind == Kind::Text) value = e.text(at);
    else if (field.kind == Kind::Name) {
        if (const auto id = read<NameId>(at)) value = e.name(*id);
    }
    if (!value || value->empty()) return std::nullopt;
    if (text::starts_with(*value, "TEXT_")) value = w.loc(*value);
    auto cleaned = text::clean(*value);
    if (cleaned.empty()) return std::nullopt;
    return cleaned;
}
}

std::optional<std::string> Call::text_arg(std::size_t i) const
{
    const auto field = param(i);
    if (!field || !locals) return std::nullopt;
    return string_value(e, w, *field, locals + field->offset);
}

std::optional<std::string> Call::struct_text(std::size_t i, std::string_view member) const
{
    const auto field = param(i);
    if (!field || !locals || field->kind != Kind::Struct || !field->child) return std::nullopt;
    const auto inner = e.property(e.capture(field->child), member);
    if (!inner) return std::nullopt;
    return string_value(e, w, *inner, locals + field->offset + inner->offset);
}

std::string Call::describe_args() const
{
    std::string out;
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i) out += ", ";
        if (auto t = text_arg(i)) out += *t;
        else if (auto n = int_arg(i)) out += std::to_string(*n);
        else if (auto b = bool_arg(i)) out += *b ? "true" : "false";
        else out += "?";
    }
    return out;
}

void Reader::defer(std::function<void()> fn, double delay)
{
    deferred_.push_back({now() + delay, std::move(fn)});
}

void Reader::run_deferred()
{
    if (deferred_.empty()) return;
    const auto t = now();
    auto list = std::move(deferred_);
    deferred_.clear();
    for (auto& item : list) {
        if (t >= item.at) item.fn();
        else deferred_.push_back(std::move(item));
    }
}

void Reader::log(const std::string& line)
{
    log::line(line);
}

}
