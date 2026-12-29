// evdev and uinput through libevdev.
#include "daemon/ControllerFilter.h"
#include "daemon/LinuxBackend.h"
#include "daemon/Log.h"

#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace daemonns {
namespace {

std::vector<std::string> entries(const std::string &dir, const char *prefix)
{
    std::vector<std::string> out;
    if (DIR *d = opendir(dir.c_str())) {
        while (const dirent *e = readdir(d))
            if (std::strncmp(e->d_name, prefix, std::strlen(prefix)) == 0) out.push_back(e->d_name);
        closedir(d);
    }
    return out;
}

class EvdevDevice : public PhysicalDevice {
public:
    EvdevDevice(int fd, libevdev *dev) : m_fd(fd), m_dev(dev) {}
    ~EvdevDevice() override
    {
        if (m_grabbed) libevdev_grab(m_dev, LIBEVDEV_UNGRAB);
        libevdev_free(m_dev);
        ::close(m_fd);
    }
    std::string name() const override
    {
        const char *n = libevdev_get_name(m_dev);
        return n ? n : "";
    }
    int fd() const override { return m_fd; }
    bool hasKey(int code) const override { return libevdev_has_event_code(m_dev, EV_KEY, code); }
    std::optional<AbsRange> abs(int code) const override
    {
        const input_absinfo *a = libevdev_get_abs_info(m_dev, code);
        if (!a) return {};
        return AbsRange{a->minimum, a->maximum, a->fuzz, a->flat};
    }
    bool isController() const override
    {
        return looksLikeController([this](int t, int c) { return libevdev_has_event_code(m_dev, t, c) != 0; },
                                   [this](int p) { return libevdev_has_property(m_dev, p) != 0; });
    }
    bool grab() override
    {
        m_grabbed = libevdev_grab(m_dev, LIBEVDEV_GRAB) == 0;
        return m_grabbed;
    }
    bool read(std::vector<Event> &out) override
    {
        unsigned flags = LIBEVDEV_READ_FLAG_NORMAL;
        // Bounded, so that a device that never stops sending cannot starve the loop.
        for (int i = 0; i < 1024; ++i) {
            input_event ev{};
            const int rc = libevdev_next_event(m_dev, flags, &ev);
            if (rc == -EAGAIN) {
                if (flags == LIBEVDEV_READ_FLAG_NORMAL) return true;
                flags = LIBEVDEV_READ_FLAG_NORMAL;   // resynchronized after dropped events
                continue;
            }
            if (rc < 0) return false;
            if (rc == LIBEVDEV_READ_STATUS_SYNC && flags == LIBEVDEV_READ_FLAG_NORMAL) {
                flags = LIBEVDEV_READ_FLAG_SYNC;     // SYN_DROPPED: read what changed meanwhile
                continue;
            }
            out.push_back({ev.type, ev.code, ev.value});
        }
        return true;
    }

private:
    int m_fd;
    libevdev *m_dev;
    bool m_grabbed = false;
};

class UinputDevice : public OutputDevice {
public:
    explicit UinputDevice(const OutputDesc &d)
    {
        libevdev *dev = libevdev_new();
        libevdev_set_name(dev, d.name.c_str());
        libevdev_set_id_vendor(dev, d.vendor);
        libevdev_set_id_product(dev, d.product);
        libevdev_set_id_version(dev, 1);
        libevdev_set_id_bustype(dev, BUS_USB);
        for (int code : d.keys) libevdev_enable_event_code(dev, EV_KEY, code, nullptr);
        for (const auto &[code, r] : d.abs) {
            input_absinfo a{};
            a.minimum = r.min;
            a.maximum = r.max;
            a.fuzz = r.fuzz;
            a.flat = r.flat;
            libevdev_enable_event_code(dev, EV_ABS, code, &a);
        }
        const int rc = libevdev_uinput_create_from_device(dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &m_ui);
        libevdev_free(dev);
        if (rc == -ENOENT) throw std::runtime_error("/dev/uinput does not exist (is the uinput module loaded? sudo modprobe uinput)");
        if (rc == -EACCES || rc == -EPERM) throw std::runtime_error("No permission for /dev/uinput or /dev/input/*.");
        if (rc < 0) throw std::runtime_error(std::string("cannot create a virtual device: ") + std::strerror(-rc));
    }
    ~UinputDevice() override { libevdev_uinput_destroy(m_ui); }
    void write(int type, int code, int value) override { libevdev_uinput_write_event(m_ui, type, code, value); }
    std::string node() const override
    {
        const char *n = libevdev_uinput_get_devnode(m_ui);
        return n ? n : "";
    }

private:
    libevdev_uinput *m_ui = nullptr;
};

class LinuxBackend : public Backend {
public:
    std::set<std::string> listDevices() override
    {
        std::set<std::string> out;
        for (const auto &n : entries("/dev/input", "event")) out.insert("/dev/input/" + n);
        return out;
    }

    std::unique_ptr<PhysicalDevice> open(const std::string &path, bool *denied) override
    {
        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            *denied = errno == EACCES || errno == EPERM;
            return nullptr;
        }
        libevdev *dev = nullptr;
        struct stat st{};
        if (fstat(fd, &st) != 0 || !S_ISCHR(st.st_mode) || libevdev_new_from_fd(fd, &dev) < 0) {
            ::close(fd);
            return nullptr;
        }
        return std::make_unique<EvdevDevice>(fd, dev);
    }

    // Removes all permissions from the event, js and hidraw nodes of the controller.
    SavedModes hide(const std::string &eventPath) override
    {
        if (geteuid() != 0) {
            log("[!] hide_physical needs root (sudo). Only grab() of the evdev device will be done.");
            return {};
        }
        const std::string base = "/sys/class/input/" + eventPath.substr(eventPath.rfind('/') + 1) + "/device";
        std::set<std::string> nodes = {eventPath};
        for (const auto &js : entries(base, "js")) nodes.insert("/dev/input/" + js);
        for (const auto &hr : entries(base + "/device/hidraw", "hidraw")) nodes.insert("/dev/" + hr);
        SavedModes saved;
        std::string names;
        for (const auto &node : nodes) {
            struct stat st{};
            if (stat(node.c_str(), &st) != 0 || chmod(node.c_str(), 0) != 0) continue;
            saved.push_back({node, st.st_mode & 07777});
            names += (names.empty() ? "" : ", ") + node;
        }
        if (!saved.empty()) log("    hidden: " + names);
        return saved;
    }

    void restore(const SavedModes &saved) override
    {
        for (const auto &[node, mode] : saved) chmod(node.c_str(), mode_t(mode));   // fails if unplugged: fine
    }

    std::unique_ptr<OutputDevice> create(const OutputDesc &desc) override { return std::make_unique<UinputDevice>(desc); }
};

}  // namespace

std::unique_ptr<Backend> makeLinuxBackend() { return std::make_unique<LinuxBackend>(); }

}  // namespace daemonns
