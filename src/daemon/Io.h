// Interfaces between the daemon's logic and the system, so the logic can be tested without real hardware.
#pragma once
#include <linux/input.h>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace daemonns {

using Code = std::pair<int, int>;   // (event type, event code)

struct Event { int type, code, value; };

struct AbsRange { int min = 0, max = 0, fuzz = 0, flat = 0; };

// A uinput device created by us.
struct OutputDevice {
    virtual ~OutputDevice() = default;
    virtual void write(int type, int code, int value) = 0;
    virtual std::string node() const { return {}; }   // /dev/input/eventN
};

struct OutputDesc {
    std::string name;
    int vendor = 0, product = 0;
    std::vector<int> keys;
    std::map<int, AbsRange> abs;
};

// A physical evdev device. The destructor ungrabs and closes it.
struct PhysicalDevice {
    virtual ~PhysicalDevice() = default;
    virtual std::string name() const = 0;
    virtual int fd() const = 0;
    virtual bool hasKey(int code) const = 0;
    virtual std::optional<AbsRange> abs(int code) const = 0;
    virtual bool isController() const = 0;
    virtual bool grab() = 0;
    virtual bool read(std::vector<Event> &out) = 0;   // false: the device is gone
};

using SavedModes = std::vector<std::pair<std::string, unsigned>>;

struct Backend {
    virtual ~Backend() = default;
    virtual std::set<std::string> listDevices() = 0;
    // nullptr if it cannot be opened; *denied tells apart "no permission" from "gone".
    virtual std::unique_ptr<PhysicalDevice> open(const std::string &path, bool *denied) = 0;
    virtual SavedModes hide(const std::string &eventPath) = 0;
    virtual void restore(const SavedModes &saved) = 0;
    virtual std::unique_ptr<OutputDevice> create(const OutputDesc &desc) = 0;   // throws std::runtime_error
};

}  // namespace daemonns
