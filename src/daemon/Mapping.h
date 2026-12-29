// Translation of a physical controller into the virtual one, and the keyboard shortcuts.
#pragma once
#include "daemon/Settings.h"

#include <chrono>

namespace daemonns {

using Clock = std::chrono::steady_clock;

class Mapper {
public:
    Mapper(const PhysicalDevice &dev, const DeviceSpec &spec);
    std::vector<Event> translate(const Event &ev);   // events for the virtual controller

private:
    std::map<Code, Code> m_table;
    std::set<Code> m_invert;
    std::map<int, AbsRange> m_abs;
    std::map<int, int> m_pressed;                    // axis -> button state, to send only changes
    std::map<int, std::map<int, int>> m_hatHeld;     // d-pad axis -> {physical button held: direction}
};

// Virtual keyboard used to emit the shortcuts' keys.
class KeyOutput {
public:
    KeyOutput(Backend &backend, const KeyboardConfig &cfg, const std::set<int> &extra);
    ~KeyOutput();
    void press(const std::vector<int> &codes);
    void release(const std::vector<int> &codes);
    void tap(const std::vector<int> &codes, Clock::time_point now);
    void tick(Clock::time_point now);                 // releases the taps that are due
    std::optional<Clock::time_point> nextDue() const;

private:
    void syn() { m_dev->write(EV_SYN, SYN_REPORT, 0); }

    std::unique_ptr<OutputDevice> m_dev;
    std::set<int> m_down;
    std::vector<std::pair<Clock::time_point, std::vector<int>>> m_taps;
    Clock::duration m_tap;
};

class ShortcutEngine {
public:
    ShortcutEngine(Backend &backend, const std::vector<Shortcut> &shortcuts, const KeyboardConfig &cfg);
    void update(int type, int code, int value);
    void prime(const std::map<Code, int> &state);     // combos already held do not fire
    void evaluate();                                  // after every SYN_REPORT of the virtual controller
    KeyOutput &output() { return m_out; }

private:
    std::set<size_t> complete() const;
    bool active(const Control &c) const;

    std::vector<Shortcut> m_shortcuts;
    double m_threshold;
    KeyOutput m_out;
    std::map<int, int> m_keys, m_axes;
    std::set<size_t> m_on;
};

// The single, persistent virtual controller with a fixed profile.
class VirtualPad {
public:
    VirtualPad(Backend &backend, const Settings &settings);
    ~VirtualPad();
    void write(int type, int code, int value);
    void syn();
    void reset();                                     // buttons released and axes at 0
    void setShortcuts(const std::vector<Shortcut> &shortcuts, const KeyboardConfig &cfg);
    ShortcutEngine *engine() { return m_engine.get(); }
    std::string node() const { return m_dev->node(); }

private:
    Backend &m_backend;
    std::unique_ptr<OutputDevice> m_dev;
    std::unique_ptr<ShortcutEngine> m_engine;
    std::map<Code, int> m_state;
};

}  // namespace daemonns
