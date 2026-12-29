#include "daemon/Mapping.h"
#include "daemon/Log.h"

#include <algorithm>
#include <cmath>

namespace daemonns {

Mapper::Mapper(const PhysicalDevice &dev, const DeviceSpec &spec) : m_invert(spec.invert)
{
    std::string missing;
    for (const auto &[src, dst] : spec.table) {
        bool present = false;
        if (src.first == EV_ABS) {
            if (const auto info = dev.abs(src.second)) {
                m_abs[src.second] = *info;
                present = true;
            }
        } else {
            present = dev.hasKey(src.second);
        }
        if (present) m_table[src] = dst;
        else missing += (missing.empty() ? "" : ", ") + spec.names.at(src);
    }
    if (!missing.empty()) log("[i] " + dev.name() + " does not have: " + missing + " (ignored)");
}

std::vector<Event> Mapper::translate(const Event &ev)
{
    const Code src{ev.type, ev.code};
    const auto found = m_table.find(src);
    if (found == m_table.end()) return {};
    const auto [dtype, dcode] = found->second;

    if (ev.type == EV_KEY) {
        if (dtype == EV_KEY) return {{dtype, dcode, ev.value ? 1 : 0}};
        if (dcode == ABS_HAT0X || dcode == ABS_HAT0Y) {        // button -> one side of the d-pad
            auto &held = m_hatHeld[dcode];
            if (ev.value) held[ev.code] = m_invert.count(src) ? -1 : 1;
            else held.erase(ev.code);
            int sum = 0;
            for (const auto &h : held) sum += h.second;
            return {{dtype, dcode, std::clamp(sum, -1, 1)}};
        }
        const AbsRange &d = profileAxes().at(dcode);           // button -> axis
        return {{dtype, dcode, ev.value ? d.max : d.min}};
    }

    const AbsRange &s = m_abs.at(ev.code);
    if (s.max == s.min) return {};
    const double span = double(s.max) - double(s.min);
    if (dtype == EV_KEY) {                                     // axis -> button
        const int pressed = double(ev.value) >= s.min + span / 2;
        const auto it = m_pressed.find(ev.code);
        if (it != m_pressed.end() && it->second == pressed) return {};
        m_pressed[ev.code] = pressed;
        return {{dtype, dcode, pressed}};
    }
    const AbsRange &d = profileAxes().at(dcode);               // axis -> axis (normalized)
    double ratio = (double(ev.value) - double(s.min)) / span;
    if (m_invert.count(src)) ratio = 1.0 - ratio;
    // nearbyint rounds halves to even, so results do not lean one way
    const double out = std::nearbyint(d.min + ratio * (d.max - d.min));
    return {{dtype, dcode, int(std::clamp(out, -2147483648.0, 2147483647.0))}};
}

KeyOutput::KeyOutput(Backend &backend, const KeyboardConfig &cfg, const std::set<int> &extra)
    : m_tap(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(cfg.tapSeconds)))
{
    std::set<int> codes = extra;
    for (int c = 1; c < 249; ++c) codes.insert(c);   // a full "normal" keyboard
    OutputDesc desc;
    desc.name = cfg.name;
    desc.vendor = cfg.vendor;
    desc.product = cfg.product;
    desc.keys.assign(codes.begin(), codes.end());
    m_dev = backend.create(desc);
}

KeyOutput::~KeyOutput() { release({m_down.begin(), m_down.end()}); }

void KeyOutput::press(const std::vector<int> &codes)
{
    for (int c : codes) {
        m_dev->write(EV_KEY, c, 1);
        m_down.insert(c);
    }
    syn();
}

void KeyOutput::release(const std::vector<int> &codes)
{
    for (auto it = codes.rbegin(); it != codes.rend(); ++it)
        if (m_down.erase(*it)) m_dev->write(EV_KEY, *it, 0);
    syn();
}

void KeyOutput::tap(const std::vector<int> &codes, Clock::time_point now)
{
    press(codes);
    m_taps.push_back({now + m_tap, codes});
}

void KeyOutput::tick(Clock::time_point now)
{
    for (size_t i = 0; i < m_taps.size();) {
        if (m_taps[i].first > now) { ++i; continue; }
        release(m_taps[i].second);
        m_taps.erase(m_taps.begin() + long(i));
    }
}

std::optional<Clock::time_point> KeyOutput::nextDue() const
{
    std::optional<Clock::time_point> due;
    for (const auto &t : m_taps)
        if (!due || t.first < *due) due = t.first;
    return due;
}

static std::set<int> allKeys(const std::vector<Shortcut> &shortcuts)
{
    std::set<int> keys;
    for (const auto &s : shortcuts) keys.insert(s.keys.begin(), s.keys.end());
    return keys;
}

ShortcutEngine::ShortcutEngine(Backend &backend, const std::vector<Shortcut> &shortcuts, const KeyboardConfig &cfg)
    : m_shortcuts(shortcuts), m_threshold(cfg.threshold), m_out(backend, cfg, allKeys(shortcuts)) {}

void ShortcutEngine::update(int type, int code, int value)
{
    if (type == EV_KEY) m_keys[code] = value;
    else if (type == EV_ABS) m_axes[code] = value;
}

bool ShortcutEngine::active(const Control &c) const
{
    const auto &map = c.abs ? m_axes : m_keys;
    const auto it = map.find(c.code);
    const int value = it == map.end() ? 0 : it->second;
    if (!c.abs) return value == 1;
    const AbsRange &r = profileAxes().at(c.code);
    if (c.direction > 0) return r.max > 0 && double(value) / r.max >= m_threshold;
    return r.min < 0 && double(value) / r.min >= m_threshold;
}

std::set<size_t> ShortcutEngine::complete() const
{
    std::set<size_t> out;
    for (size_t i = 0; i < m_shortcuts.size(); ++i) {
        const auto &c = m_shortcuts[i].controls;
        if (std::all_of(c.begin(), c.end(), [this](const Control &x) { return active(x); })) out.insert(i);
    }
    return out;
}

void ShortcutEngine::prime(const std::map<Code, int> &state)
{
    for (const auto &[code, value] : state) update(code.first, code.second, value);
    m_on = complete();
}

void ShortcutEngine::evaluate()
{
    const std::set<size_t> now = complete();
    std::vector<size_t> rising;
    std::set_difference(now.begin(), now.end(), m_on.begin(), m_on.end(), std::back_inserter(rising));
    for (size_t i : rising) {
        const Shortcut &s = m_shortcuts[i];
        // If a bigger combo containing this one was completed at the same time, the bigger one wins.
        const bool covered = std::any_of(rising.begin(), rising.end(), [&](size_t j) {
            const auto &o = m_shortcuts[j].controls;
            return o.size() > s.controls.size()
                && std::includes(o.begin(), o.end(), s.controls.begin(), s.controls.end());
        });
        if (covered) continue;
        log("[shortcut] " + s.label);
        if (s.hold) m_out.press(s.keys);
        else m_out.tap(s.keys, Clock::now());
    }
    for (size_t i : m_on)
        if (!now.count(i) && m_shortcuts[i].hold) m_out.release(m_shortcuts[i].keys);
    m_on = now;
}

VirtualPad::VirtualPad(Backend &backend, const Settings &settings) : m_backend(backend)
{
    OutputDesc desc;
    desc.name = settings.virtualName;
    desc.vendor = settings.vendor;
    desc.product = settings.product;
    desc.keys = profileButtons();
    desc.abs = profileAxes();
    m_dev = backend.create(desc);
    if (!settings.shortcuts.empty())
        m_engine = std::make_unique<ShortcutEngine>(backend, settings.shortcuts, settings.keyboard);
}

VirtualPad::~VirtualPad() { m_engine.reset(); }   // releases its keys before the controller goes away

void VirtualPad::write(int type, int code, int value)
{
    m_state[{type, code}] = value;
    // Programs expect the Xbox driver's codes, where X is BTN_X (= BTN_NORTH) and Y is BTN_Y (= BTN_WEST):
    // those two are swapped on the way out. Everywhere else the names mean positions.
    int out = code;
    if (type == EV_KEY && code == BTN_NORTH) out = BTN_WEST;
    else if (type == EV_KEY && code == BTN_WEST) out = BTN_NORTH;
    m_dev->write(type, out, value);
    if (m_engine) m_engine->update(type, code, value);
}

void VirtualPad::syn()
{
    m_dev->write(EV_SYN, SYN_REPORT, 0);
    if (m_engine) m_engine->evaluate();
}

void VirtualPad::reset()
{
    for (int code : profileButtons()) write(EV_KEY, code, 0);
    for (const auto &a : profileAxes()) write(EV_ABS, a.first, 0);
    syn();
}

void VirtualPad::setShortcuts(const std::vector<Shortcut> &shortcuts, const KeyboardConfig &cfg)
{
    m_engine.reset();   // releases any key it was holding
    if (shortcuts.empty()) return;
    auto engine = std::make_unique<ShortcutEngine>(m_backend, shortcuts, cfg);
    engine->prime(m_state);
    m_engine = std::move(engine);
}

}  // namespace daemonns
