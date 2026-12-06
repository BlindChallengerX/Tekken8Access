// Shared services for the screen readers: speech with the Lua mod's timing rules (out.lua),
// hook calls with their arguments, and work deferred to a later game-thread tick.
#pragma once

#include "unreal.h"
#include "widgets.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace t8 {

double now();  // seconds since the reader started

// out.lua: say() interrupts (cursor moves), queue() follows, help() speaks after the cursor
// rests ~350 ms. A second say() within 120 ms of the first follows it instead of cutting it off.
class Output {
public:
    void say(std::string text, bool force = false);
    void queue(std::string text);
    void help(std::string text, double delay = 0.35);
    void tick();
    void repeat_last();
    void toggle();
    bool enabled() const { return enabled_; }

private:
    std::string last_text_;
    double last_t_ = -1;
    std::string help_text_;
    double help_at_ = 0;
    std::string spoken_;  // what F8 repeats
    bool enabled_ = true;
};

// One Blueprint function call seen by the hook. Arguments are the function's parameters in
// declaration order, read from the frame's locals.
struct Call {
    Unreal& e;
    Widgets& w;
    ObjectRef self;
    ObjectRef function;
    Address locals;
    const std::vector<Field>& params;

    const Field* param(std::size_t i) const { return i < params.size() ? &params[i] : nullptr; }
    std::optional<std::int64_t> int_arg(std::size_t i) const;
    std::optional<bool> bool_arg(std::size_t i) const;
    // FText / FString / FName argument, text ids localised, cleaned; nullopt for other kinds.
    std::optional<std::string> text_arg(std::size_t i) const;
    // String-like member of a struct argument (fighter info).
    std::optional<std::string> struct_text(std::size_t i, std::string_view member) const;
    std::string describe_args() const;  // for the log
};

using Handler = std::function<void(Call&)>;

class Reader {
public:
    explicit Reader(Unreal& engine) : e(engine), w(engine) {}
    Unreal& e;
    Widgets w;
    Output out;
    double last_menu_t = -10;  // last menu event (the fight module will mute the beacon by it)

    void touch() { last_menu_t = now(); }
    void defer(std::function<void()> fn, double delay = 0);
    void run_deferred();
    void log(const std::string& line);

private:
    struct Deferred {
        double at;
        std::function<void()> fn;
    };
    std::vector<Deferred> deferred_;
};

}
