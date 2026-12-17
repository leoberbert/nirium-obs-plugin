/*
Copyright (C) 2022 DEV47APPS, github.com/dev47apps
Copyright (C) 2026 Leonardo Berbert (rewritten for the Niriun protocol: PC client, Opus, tally, camera controls)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "source.h"

#include <obs-frontend-api.h>

#include <util/platform.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "adb.h"
#include "discovery.h"
#include "ffmpeg_decode.h"
#include "net.h"
#include "niriun_protocol.h"
#include "plugin.h"
#include "util.h"

// ---- settings keys ---------------------------------------------------------------------------------------

#define OPT_DEVICE_LIST "device_list"
#define OPT_WIFI_IP "wifi_ip"
#define OPT_APP_PORT "app_port"
#define OPT_RESOLUTION "resolution_str"
#define OPT_FPS "fps"
#define OPT_VIDEO_FORMAT "video_format"
#define OPT_IS_ACTIVATED "activated"
#define OPT_HW_ACCEL "allow_hw_accel"
#define OPT_UNBUFFERED "unbuffered_output"
#define OPT_DEACTIVATE_WNS "deactivate_wns"
#define OPT_SEND_TALLY "send_tally"
#define OPT_COLOR_MATRIX "color_matrix"
#define OPT_ZOOM "zoom"
#define OPT_CAMERA "camera"
#define OPT_ZOOM_X "zoom_x"
#define OPT_CTL_TORCH "ctl_torch"
#define OPT_CTL_MIRROR "ctl_mirror"
#define OPT_CTL_LOCK "ctl_lock"
#define OPT_ACTIVE_DEV_ID "cur_dev_id"
#define OPT_ACTIVE_DEV_IP "cur_dev_ip"
#define OPT_ACTIVE_DEV_NAME "cur_dev_name"
#define OPT_ACTIVE_DEV_TYPE "cur_dev_type"

#define DEV_MANUAL "wifi_manual"
#define DEV_PREFIX_UUID "uuid:"
#define DEV_PREFIX_ADB "adb:"

#define LOC(key) obs_module_text(key)

namespace {

constexpr int kConnectTimeoutMs = 2000;
constexpr uint64_t kInboundTimeoutMs = 15000;
constexpr uint64_t kKeepAliveMs = 3000;
constexpr uint64_t kProbeCooldownMs = 8000;
constexpr size_t kMaxQueuedVideo = 16;
constexpr int kRetryDelayMs = 2000;
constexpr uint64_t kHelloWarnMs = 4000;
constexpr int kBusyRetryMs = 3000;

const char *const kResolutions[] = {"640x360", "640x480", "1280x720", "1920x1080", "2560x1440", "3840x2160"};
const int kFrameRates[] = {24, 30, 60};

// OBS saves these Mic/Aux channels with each scene collection and marks them Global in the mixer.
constexpr uint32_t kFirstMicChannel = 3;
constexpr uint32_t kLastMicChannel = 6;
constexpr char kGlobalMicId[] = "niriun_global_microphone";
constexpr char kCameraUuid[] = "camera_uuid";

using SourceRef = std::unique_ptr<obs_source_t, decltype(&obs_source_release)>;

struct GlobalMic {
    obs_weak_source_t *weak;
    std::string camera_uuid;
};

std::mutex g_global_mic_lock;
GlobalMic *g_global_mic = nullptr;

void global_mic_update(void *data, obs_data_t *settings)
{
    std::lock_guard<std::mutex> lock(g_global_mic_lock);
    static_cast<GlobalMic *>(data)->camera_uuid = obs_data_get_string(settings, kCameraUuid);
}

void *global_mic_create(obs_data_t *settings, obs_source_t *source)
{
    return new GlobalMic{obs_source_get_weak_source(source), obs_data_get_string(settings, kCameraUuid)};
}

obs_properties_t *global_mic_properties(void *data)
{
    auto *mic = static_cast<GlobalMic *>(data);
    std::string selected;
    if (mic) {
        std::lock_guard<std::mutex> lock(g_global_mic_lock);
        selected = mic->camera_uuid;
    }

    auto *props = obs_properties_create();
    auto *list = obs_properties_add_list(props, kCameraUuid, LOC("Device"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(list, LOC("GlobalMicNone"), "");
    struct Choices {
        obs_property_t *list;
        const std::string &selected;
        bool found = false;
    } choices{list, selected};

    obs_enum_sources([](void *arg, obs_source_t *source) {
        if (strcmp(obs_source_get_id(source), "niriun_source") != 0 || obs_source_removed(source))
            return true;
        auto &c = *static_cast<Choices *>(arg);
        const char *uuid = obs_source_get_uuid(source);
        obs_property_list_add_string(c.list, obs_source_get_name(source), uuid);
        c.found |= c.selected == uuid;
        return true;
    }, &choices);
    if (!selected.empty() && !choices.found) {
        const size_t index = obs_property_list_add_string(list, LOC("GlobalMicMissingDevice"), selected.c_str());
        obs_property_list_item_disable(list, index, true);
    }
    return props;
}

void global_mic_activate(void *data)
{
    std::lock_guard<std::mutex> lock(g_global_mic_lock);
    g_global_mic = static_cast<GlobalMic *>(data);
}

void global_mic_deactivate(void *data)
{
    std::lock_guard<std::mutex> lock(g_global_mic_lock);
    if (g_global_mic == data)
        g_global_mic = nullptr;
}

void global_mic_destroy(void *data)
{
    auto *mic = static_cast<GlobalMic *>(data);
    global_mic_deactivate(mic);
    obs_weak_source_release(mic->weak);
    delete mic;
}

// A weak reference avoids keeping the OBS channel alive after removal and avoids re-entering OBS with the lock held.
bool routes_to_global_mic(obs_source_t *camera, SourceRef *destination = nullptr)
{
    std::lock_guard<std::mutex> lock(g_global_mic_lock);
    if (!g_global_mic || g_global_mic->camera_uuid != obs_source_get_uuid(camera))
        return false;
    if (destination)
        destination->reset(obs_weak_source_get_source(g_global_mic->weak));
    return true;
}

enum class DeviceType : int { NONE = 0, WIFI_MANUAL = 1, DISCOVERED = 2, ADB = 3 };

struct Target {
    DeviceType type = DeviceType::NONE;
    std::string id;    // uuid (DISCOVERED), serial (ADB), unused (WIFI_MANUAL)
    std::string ip;    // WIFI_MANUAL address, or the last address a DISCOVERED phone was reached at
    std::string name;  // for the device list only
    int port = niriun::kTcpPort;
};

/** Everything the phone is told in START; a change forces a reconnect. */
struct StartParams {
    bool audio = false;
    bool hevc = false;
    bool hw = true;
    int width = 1920;
    int height = 1080;
    int fps = 30;

    bool operator==(const StartParams &o) const
    {
        return audio == o.audio && hevc == o.hevc && hw == o.hw && width == o.width && height == o.height &&
               fps == o.fps;
    }
    bool operator!=(const StartParams &o) const { return !(*this == o); }
};

/** What the properties dialog shows about the live connection. */
struct Info {
    bool linked = false;     // TCP is up, the phone has not said hello yet (its single slot may be taken)
    bool connected = false;
    bool streaming = false;
    std::string phone;
    std::string stream;  // "1920x1080 · H.264 · GPU"
    std::string error;
    std::vector<std::string> cameras;
    uint32_t camera = 0;
    bool microphone = false;
    bool cam_known = false;  // the phone has sent message 0x34 (an older app never does)
    niriun::CameraState cam;
};

struct VideoJob {
    std::vector<uint8_t> buf;  // whole packet; the Annex-B payload starts at offset 8
    size_t len = 0;
    uint32_t ts_bits = 0;
};

struct NiriunSource;

/** One TCP connection to the phone: the socket, the video decode thread and the decoders. */
struct Session {
    Session(NiriunSource *s, socket_t sk, const StartParams &p) : src(s), sock(sk), params(p)
    {
        memset(&vframe, 0, sizeof(vframe));
        memset(&aframe, 0, sizeof(aframe));
    }

    NiriunSource *src;
    socket_t sock;
    StartParams params;
    std::atomic<bool> alive{true};
    std::atomic<uint64_t> last_send_ms{0};
    std::mutex send_lock;

    std::mutex q_lock;
    std::condition_variable q_cv;
    std::deque<VideoJob> queue;
    std::vector<std::vector<uint8_t>> pool;
    std::thread decode_thread;

    FFmpegDecoder video;
    FFmpegDecoder audio;
    bool audio_ready = false;
    obs_source_frame2 vframe;
    obs_source_audio aframe;
    int shown_w = 0, shown_h = 0;
    niriun::StopScreen stop_mode = niriun::kStopClear;  // set by the phone just before a deliberate Stop

    // network-thread state
    bool got_hello = false;
    bool busy = false;
    bool warned_hello = false;
    uint64_t linked_ms = 0;
    bool started = false;
    niriun::Sizes sizes;
    int last_tally = -1;
    uint64_t last_rx_ms = 0;

    bool send(const uint8_t *data, size_t len);
    std::vector<uint8_t> spare();
    void recycle(std::vector<uint8_t> &&buf);
    bool push_video(std::vector<uint8_t> &&buf, size_t len, uint32_t ts_bits);
    void start_decoding();
    void stop();
    void decode_loop();
};

struct NiriunSource {
    obs_source_t *source = nullptr;

    std::atomic<bool> activated{false};
    std::atomic<bool> showing{false};
    std::atomic<bool> deactivate_wns{false};
    std::atomic<bool> use_hw{true};
    std::atomic<bool> send_tally{true};
    std::atomic<bool> hevc{false};
    std::atomic<int> width{1920}, height{1080}, fps{30};
    std::atomic<int> color_matrix{0};
    std::atomic<int> zoom{0};
    std::atomic<bool> on_program{false};
    std::atomic<bool> on_preview{false};
    std::atomic<bool> phone_busy{false};  // the phone said another Niriun client has it

    std::mutex cfg_lock;
    Target target;
    std::string last_error;

    std::mutex info_lock;
    Info info;

    std::mutex cmd_lock;
    std::deque<std::pair<niriun::ControlId, int32_t>> cmds;

    std::atomic<bool> stopping{false};
    niriun::Signal wake;
    std::thread net_thread;

    int adb_port = 0;  // local end of `adb forward`, net thread only
    std::string adb_serial;
    uint64_t last_probe_ms = 0;

    StartParams params() const
    {
        StartParams p;
        p.audio = routes_to_global_mic(source);
        p.hevc = hevc.load();
        p.hw = use_hw.load();
        p.width = width.load();
        p.height = height.load();
        p.fps = fps.load();
        return p;
    }

    bool should_connect()
    {
        if (!activated.load() || (deactivate_wns.load() && !showing.load() && !routes_to_global_mic(source)))
            return false;
        std::lock_guard<std::mutex> g(cfg_lock);
        return target.type != DeviceType::NONE;
    }

    niriun::TallyState tally() const
    {
        if (on_program.load())
            return niriun::kTallyProgram;
        if (on_preview.load())
            return niriun::kTallyPreview;
        return niriun::kTallyOff;
    }

    void post_control(niriun::ControlId id, int32_t value)
    {
        {
            std::lock_guard<std::mutex> g(cmd_lock);
            cmds.emplace_back(id, value);
        }
        wake.set();
    }

    void set_error(const std::string &e)
    {
        std::lock_guard<std::mutex> g(cfg_lock);
        last_error = e;
    }

    /** Another source took the phone: stop serving it and say so. */
    void yield_to(const char *other);

    void run();
    socket_t connect_target(Target &t);
    void run_session(socket_t sock, const StartParams &sp);
    void show_stop_frame(niriun::StopScreen mode, int w, int h);
    std::vector<uint8_t> stop_buf;
    bool stop_card_shown = false;  // network thread only
    bool handle_packet(Session &s, niriun::Framer &framer, const std::string &peer);
    void flush_outgoing(Session &s);
    void publish(const std::function<void(Info &)> &fn)
    {
        std::lock_guard<std::mutex> g(info_lock);
        fn(info);
    }
};

// ---- adb device cache ------------------------------------------------------------------------------------

std::mutex g_adb_lock;
std::vector<AdbDevice> g_adb_devices;
std::thread g_warmup;
std::once_flag g_started;

void refresh_adb_cache()
{
    std::vector<AdbDevice> devs = Adb::instance().devices();
    std::lock_guard<std::mutex> g(g_adb_lock);
    g_adb_devices = std::move(devs);
}

std::vector<AdbDevice> adb_cache()
{
    std::lock_guard<std::mutex> g(g_adb_lock);
    return g_adb_devices;
}

std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return std::string();
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

bool parse_resolution(const char *s, int *w, int *h)
{
    int cx = 0, cy = 0;
    if (!s || sscanf(s, "%dx%d", &cx, &cy) != 2)
        return false;
    if (cx < 160 || cy < 120 || cx > 7680 || cy > 4320)
        return false;
    *w = cx;
    *h = cy;
    return true;
}

// ---- one phone, one source ---------------------------------------------------------------------------------
//
// The phone serves a single computer at a time. A second source aimed at the same phone still connects (the
// connection waits in the phone's accept queue) but never gets a hello, so it looked like "nothing happens" until
// the phone was stopped and started again. Sources removed from a scene stay alive in OBS for a while (undo
// history), activated and holding the phone. So the phone is owned by one source at a time, here, in OBS:
// pressing Activate takes it from another source (unless that one is on air); loading a saved activated source
// never does.

std::mutex g_owner_lock;
std::map<std::string, NiriunSource *> g_owners;

std::string device_key(const Target &t)
{
    switch (t.type) {
    case DeviceType::DISCOVERED:
        return DEV_PREFIX_UUID + t.id;
    case DeviceType::ADB:
        return DEV_PREFIX_ADB + t.id;
    case DeviceType::WIFI_MANUAL:
        // The same phone may be picked by its address: use its identity when discovery knows the address (only for
        // the app's own port: a forwarded port on one address can be a different phone).
        if (t.port == niriun::kTcpPort)
            for (const DeviceInfo &d : Discovery::instance().devices())
                if (d.ip == t.ip)
                    return DEV_PREFIX_UUID + d.uuid;
        return "ip:" + t.ip + ":" + std::to_string(t.port);
    case DeviceType::NONE:
        break;
    }
    return std::string();
}

std::string message_with_source(const char *format, const char *source)
{
    char buf[512];
    snprintf(buf, sizeof(buf), format, source);
    return buf;
}

void release_device(NiriunSource *self)
{
    std::lock_guard<std::mutex> g(g_owner_lock);
    for (auto it = g_owners.begin(); it != g_owners.end();) {
        if (it->second == self)
            it = g_owners.erase(it);
        else
            ++it;
    }
}

/**
 * Makes [self] the owner of the phone in [t]. False when another source keeps it: [takeover] (the user pressed
 * Activate) takes it from a source that is not on air, otherwise the other source stays. [holder] names it.
 */
bool claim_device(NiriunSource *self, const Target &t, bool takeover, std::string *holder)
{
    const std::string key = device_key(t);
    std::lock_guard<std::mutex> g(g_owner_lock);
    for (auto it = g_owners.begin(); it != g_owners.end();) {
        if (it->second == self && it->first != key)
            it = g_owners.erase(it);
        else
            ++it;
    }
    if (key.empty())
        return true;

    auto found = g_owners.find(key);
    if (found == g_owners.end() || found->second == self) {
        g_owners[key] = self;
        return true;
    }

    NiriunSource *other = found->second;
    if (!takeover || other->on_program.load() || routes_to_global_mic(other->source)) {
        *holder = obs_source_get_name(other->source);
        return false;
    }
    other->yield_to(obs_source_get_name(self->source));
    found->second = self;
    ilog("phone %s: \"%s\" took it from \"%s\"", key.c_str(), obs_source_get_name(self->source),
         obs_source_get_name(other->source));
    return true;
}

// ---- Session ---------------------------------------------------------------------------------------------

bool Session::send(const uint8_t *data, size_t len)
{
    if (!alive.load())
        return false;
    std::lock_guard<std::mutex> g(send_lock);
    if (!net_send_all(sock, data, len)) {
        alive = false;
        return false;
    }
    last_send_ms = niriun::now_ms();
    return true;
}

std::vector<uint8_t> Session::spare()
{
    std::lock_guard<std::mutex> g(q_lock);
    if (pool.empty())
        return std::vector<uint8_t>();
    std::vector<uint8_t> b = std::move(pool.back());
    pool.pop_back();
    return b;
}

void Session::recycle(std::vector<uint8_t> &&buf)
{
    std::lock_guard<std::mutex> g(q_lock);
    if (pool.size() < kMaxQueuedVideo)
        pool.push_back(std::move(buf));
}

bool Session::push_video(std::vector<uint8_t> &&buf, size_t len, uint32_t ts_bits)
{
    {
        std::lock_guard<std::mutex> g(q_lock);
        if (queue.size() < kMaxQueuedVideo) {
            VideoJob j;
            j.buf = std::move(buf);
            j.len = len;
            j.ts_bits = ts_bits;
            queue.push_back(std::move(j));
            q_cv.notify_one();
            return true;
        }
    }
    return false;
}

void Session::start_decoding()
{
    decode_thread = std::thread([this] { decode_loop(); });
}

void Session::stop()
{
    alive = false;
    q_cv.notify_all();
    if (decode_thread.joinable())
        decode_thread.join();
}

void Session::decode_loop()
{
    bool ready = false;
    uint8_t ack[niriun::kAckSize];

    while (alive.load()) {
        VideoJob job;
        {
            std::unique_lock<std::mutex> l(q_lock);
            q_cv.wait_for(l, std::chrono::milliseconds(100), [&] { return !queue.empty() || !alive.load(); });
            if (queue.empty())
                continue;
            job = std::move(queue.front());
            queue.pop_front();
        }

        const uint64_t t0 = os_gettime_ns();

        if (!ready) {
            if (!video.init_video(params.hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264, params.hw)) {
                elog("could not start the %s decoder", params.hevc ? "HEVC" : "H.264");
                src->publish([](Info &i) { i.error = "decoder"; });
                alive = false;
                break;
            }
            ready = true;
        }

        video.set_color_matrix((ColorMatrix)src->color_matrix.load());

        const uint8_t *payload = job.buf.data() + 8;
        const size_t payload_size = job.len - 8;
        float seconds;
        memcpy(&seconds, &job.ts_bits, sizeof(seconds));

        bool got = false;
        if (!video.decode_video(payload, payload_size, (int64_t)((double)seconds * 1e6), &vframe, &got)) {
            elog("video decoder failed, restarting the connection");
            alive = false;
            break;
        }

        if (got) {
            vframe.timestamp = (uint64_t)((double)seconds * 1e9);
            obs_source_output_video2(src->source, &vframe);

            if ((int)vframe.width != shown_w || (int)vframe.height != shown_h) {
                shown_w = (int)vframe.width;
                shown_h = (int)vframe.height;
                src->publish([&](Info &i) {
                    char buf[96];
                    snprintf(buf, sizeof(buf), "%dx%d \xC2\xB7 %s \xC2\xB7 %s", shown_w, shown_h,
                             params.hevc ? "H.265" : "H.264", video.hardware() ? "GPU" : "CPU");
                    i.stream = buf;
                });
            }
        }

        // Confirm every packet (parameter sets and damaged frames too): the phone stops feeding its encoder when
        // it is more than about two frames ahead of the last ACK.
        uint32_t ms = (uint32_t)((os_gettime_ns() - t0) / 1000000ULL);
        niriun::build_ack(ack, job.ts_bits, ms, 0);
        send(ack, sizeof(ack));

        recycle(std::move(job.buf));
    }
}

// ---- NiriunSource: network thread ------------------------------------------------------------------------

void NiriunSource::yield_to(const char *other)
{
    activated = false;
    set_error(message_with_source(LOC("TakenBy"), other));
    obs_data_t *settings = obs_source_get_settings(source);
    obs_data_set_bool(settings, OPT_IS_ACTIVATED, false);
    obs_data_release(settings);
    wake.set();
}

socket_t NiriunSource::connect_target(Target &t)
{
    std::string host;
    int port = t.port;

    switch (t.type) {
    case DeviceType::WIFI_MANUAL:
        host = t.ip;
        break;

    case DeviceType::DISCOVERED: {
        DeviceInfo dev;
        if (!Discovery::instance().find(t.id, &dev)) {
            const uint64_t now = niriun::now_ms();
            if (now - last_probe_ms > kProbeCooldownMs) {
                last_probe_ms = now;
                Discovery::instance().probe_subnets();
            }
        }
        if (Discovery::instance().find(t.id, &dev))
            host = dev.ip;
        else
            host = t.ip;  // last address it had
        if (host.empty())
            return INVALID_SOCKET;
        break;
    }

    case DeviceType::ADB: {
        if (adb_port == 0 || adb_serial != t.id) {
            if (adb_port)
                Adb::instance().remove_forward(adb_port);
            adb_port = Adb::instance().forward(t.id, (uint16_t)t.port);
            adb_serial = t.id;
            if (adb_port == 0)
                return INVALID_SOCKET;
        }
        host = "127.0.0.1";
        port = adb_port;
        break;
    }

    case DeviceType::NONE:
        return INVALID_SOCKET;
    }

    socket_t sock = net_connect(host.c_str(), niriun_bind_ip().c_str(), (uint16_t)port, kConnectTimeoutMs, &stopping);
    if (sock == INVALID_SOCKET && t.type == DeviceType::ADB) {
        // The forward may be stale (phone re-plugged, app restarted): make a new one next time.
        Adb::instance().remove_forward(adb_port);
        adb_port = 0;
    }
    return sock;
}

void NiriunSource::flush_outgoing(Session &s)
{
    if (!s.started)
        return;

    std::deque<std::pair<niriun::ControlId, int32_t>> pending;
    {
        std::lock_guard<std::mutex> g(cmd_lock);
        pending.swap(cmds);
    }
    uint8_t buf[niriun::kTallySize];
    for (const auto &c : pending) {
        niriun::build_control(buf, c.first, c.second);
        s.send(buf, niriun::kControlSize);
    }

    // Tally: what OBS says now, or "off" when the user turned the option off.
    const int want = send_tally.load() ? (int)tally() : (int)niriun::kTallyOff;
    if (want != s.last_tally) {
        niriun::build_tally(buf, (niriun::TallyState)want, obs_source_get_name(source));
        if (s.send(buf, niriun::kTallySize)) {
            s.last_tally = want;
            ilog("tally -> %s", want == niriun::kTallyProgram ? "program" : want == niriun::kTallyPreview ? "preview" : "off");
        }
    }

    if (niriun::now_ms() - s.last_send_ms.load() >= kKeepAliveMs) {
        niriun::build_noop(buf);
        s.send(buf, niriun::kNoopSize);
    }
}

bool NiriunSource::handle_packet(Session &s, niriun::Framer &framer, const std::string &peer)
{
    const uint8_t *data = framer.data();
    const size_t len = framer.size();

    switch (framer.type()) {
    case niriun::kMsgBusy:
        s.busy = true;
        phone_busy = true;
        ilog("the phone is in use by another Niriun client (another OBS or computer)");
        return false;

    case niriun::kMsgHello: {
        niriun::Hello h;
        if (niriun::parse_hello(data, len, &h)) {
            s.got_hello = true;
            phone_busy = false;
            ilog("phone: \"%s\" (%s)", h.name.c_str(), h.uuid_hex().c_str());
            Discovery::instance().note(h.uuid_hex(), h.name, peer);
            publish([&](Info &i) {
                i.linked = false;
                i.connected = true;
                i.phone = h.name;
            });
        }
        break;
    }

    case niriun::kMsgSizes: {
        if (!niriun::parse_sizes(data, len, &s.sizes))
            break;
        publish([&](Info &i) { i.microphone = s.sizes.microphone(); });
        if (s.started)
            break;

        uint8_t buf[niriun::kStartSize];
        niriun::build_start(buf, s.params.audio && s.sizes.microphone(),
                            s.params.hevc ? niriun::kCodecHevc : niriun::kCodecH264, s.params.width,
                            s.params.height, (float)s.params.fps);
        if (!s.send(buf, niriun::kStartSize))
            return false;
        s.started = true;
        ilog("START %dx%d @%d %s%s", s.params.width, s.params.height, s.params.fps, s.params.hevc ? "HEVC" : "H.264",
             (s.params.audio && s.sizes.microphone()) ? " + audio" : "");
        publish([](Info &i) { i.streaming = true; });

        // A fresh phone-side camera starts at zoom 0; bring back the zoom saved with this source.
        const int z = zoom.load();
        if (z > 0)
            post_control(niriun::kCtlZoom, z);
        break;
    }

    case niriun::kMsgCameras: {
        niriun::Cameras c;
        if (niriun::parse_cameras(data, len, &c))
            publish([&](Info &i) {
                i.cameras = c.names;
                i.camera = c.selected;
            });
        break;
    }

    case niriun::kMsgCameraState: {
        niriun::CameraState c;
        if (niriun::parse_camera_state(data, len, &c)) {
            bool first_or_flags;
            publish([&](Info &i) {
                first_or_flags = !i.cam_known || i.cam.flags != c.flags || i.cam.zoom_max != c.zoom_max;
                i.cam = c;
                i.cam_known = true;
            });
            if (first_or_flags)  // zoom changes are too frequent to log
                ilog("camera state: zoom %.2fx (%.2f..%.2f), torch %s, mirror %s, lock %s", c.zoom, c.zoom_min, c.zoom_max,
                     c.torch_available() ? (c.torch() ? "on" : "off") : "n/a", c.mirror() ? "on" : "off",
                     c.lock() ? "on" : "off");
        }
        break;
    }

    case niriun::kMsgVideo: {
        niriun::VideoView v;
        if (!s.started || !niriun::parse_video(data, len, &v))
            break;
        const size_t n = framer.size();
        std::vector<uint8_t> buf = framer.take(s.spare());
        if (!s.push_video(std::move(buf), n, v.ts_bits)) {
            // Decoder too far behind: let the phone go on, the next IDR repairs the picture.
            uint8_t ack[niriun::kAckSize];
            niriun::build_ack(ack, v.ts_bits, 0, 0);
            s.send(ack, sizeof(ack));
            elog("video: dropped a packet, the decoder is behind");
        }
        break;
    }

    case niriun::kMsgAudio: {
        const uint8_t *payload;
        size_t size;
        if (!s.started || !niriun::parse_audio(data, len, &payload, &size))
            break;
        SourceRef mic(nullptr, obs_source_release);
        if (!routes_to_global_mic(source, &mic) || !mic)
            break;
        if (!s.audio_ready) {
            if (!s.audio.init_opus())
                break;
            s.audio_ready = true;
        }
        bool got = false;
        if (s.audio.decode_audio(payload, size, &s.aframe, &got) && got) {
            s.aframe.timestamp = os_gettime_ns();
            obs_source_output_audio(mic.get(), &s.aframe);
        }
        break;
    }

    case niriun::kMsgStopScreen: {
        niriun::StopScreen mode;
        if (niriun::parse_stop_screen(data, len, &mode))
            s.stop_mode = mode;
        break;
    }

    default:
        break;  // CAMERA_USAGE, control echoes and unknown types are ignored
    }
    return true;
}

namespace {

/** The "offline" card: a ring with a slash through it, centered. */
bool offline_card_pixel(int x, int y, int w, int h)
{
    const float unit = (float)(w < h ? w : h);
    const float radius = unit * 0.14f, half = unit * 0.012f;
    const float dx = (float)x - w * 0.5f, dy = (float)y - h * 0.5f;
    const float d = sqrtf(dx * dx + dy * dy);
    if (fabsf(d - radius) <= half)
        return true;
    return d < radius && fabsf(dx - dy) * 0.70710678f <= half;
}

}  // namespace

void NiriunSource::show_stop_frame(niriun::StopScreen mode, int w, int h)
{
    if (w < 2 || h < 2) {
        w = 1280;
        h = 720;
    }
    w &= ~1;
    h &= ~1;
    const int cw = w / 2, ch = h / 2;
    const bool card = mode == niriun::kStopOffline;
    stop_buf.assign((size_t)w * h + 2 * (size_t)cw * ch, 0);
    uint8_t *y = stop_buf.data();
    uint8_t *u = y + (size_t)w * h;
    uint8_t *v = u + (size_t)cw * ch;
    // Limited-range BT.709: black is 16/128/128; the card is dark purple with a light purple ring.
    memset(y, card ? 24 : 16, (size_t)w * h);
    memset(u, card ? 137 : 128, (size_t)cw * ch);
    memset(v, card ? 133 : 128, (size_t)cw * ch);
    if (card) {
        for (int row = 0; row < h; row++)
            for (int col = 0; col < w; col++)
                if (offline_card_pixel(col, row, w, h))
                    y[(size_t)row * w + col] = 153;
        for (int row = 0; row < ch; row++)
            for (int col = 0; col < cw; col++)
                if (offline_card_pixel(col * 2, row * 2, w, h)) {
                    u[(size_t)row * cw + col] = 173;
                    v[(size_t)row * cw + col] = 149;
                }
    }

    obs_source_frame2 f = {};
    f.width = (uint32_t)w;
    f.height = (uint32_t)h;
    f.format = VIDEO_FORMAT_I420;
    f.range = VIDEO_RANGE_PARTIAL;
    f.timestamp = os_gettime_ns();
    video_format_get_parameters_for_format(VIDEO_CS_709, VIDEO_RANGE_PARTIAL, VIDEO_FORMAT_I420, f.color_matrix,
                                           f.color_range_min, f.color_range_max);
    f.data[0] = y;
    f.data[1] = u;
    f.data[2] = v;
    f.linesize[0] = (uint32_t)w;
    f.linesize[1] = f.linesize[2] = (uint32_t)cw;
    obs_source_output_video2(source, &f);
    stop_card_shown = true;
    ilog("showing the %s screen after Stop", card ? "offline" : "black");
}

void NiriunSource::run_session(socket_t sock, const StartParams &sp)
{
    set_recv_buf_len(sock, 1 << 20);
    set_send_timeout(sock, 3000);

    const std::string peer = net_peer_ip(sock);
    Session s(this, sock, sp);
    s.last_rx_ms = niriun::now_ms();
    s.last_send_ms = niriun::now_ms();
    s.start_decoding();

    // "Connected" waits for the phone's hello: a TCP connect alone also succeeds when the phone's single slot is
    // still busy with a previous computer (the connection waits in its accept backlog and nothing arrives).
    publish([](Info &i) {
        i = Info();
        i.linked = true;
    });
    set_error("");
    s.linked_ms = niriun::now_ms();
    ilog("connected to %s", peer.c_str());

    // Say who we are before anything else: a phone held by another program (Iriun Webcam connects to every phone
    // it finds) hands over to the first Niriun client that asks.
    uint8_t id[niriun::kClientIdSize];
    niriun::build_client_id(id);
    s.send(id, sizeof(id));

    niriun::Framer framer;
    while (!stopping.load() && s.alive.load() && should_connect() && params() == sp) {
        flush_outgoing(s);

        if (!s.got_hello && !s.warned_hello && niriun::now_ms() - s.linked_ms > kHelloWarnMs) {
            s.warned_hello = true;
            elog("no hello from the phone after %llus: its single slot is probably taken (another computer or "
                 "source), or the app is stuck; stop and start the phone app if it stays like this",
                 (unsigned long long)(kHelloWarnMs / 1000));
        }

        int w = net_wait_readable(sock, 50);
        if (w < 0)
            break;
        if (w == 0) {
            if (niriun::now_ms() - s.last_rx_ms > kInboundTimeoutMs) {
                elog("nothing received from the phone for %llus, reconnecting",
                     (unsigned long long)(kInboundTimeoutMs / 1000));
                break;
            }
            continue;
        }

        size_t need;
        uint8_t *dst = framer.want(&need);
        ssize_t n = net_recv(sock, dst, need);
        if (n <= 0) {
            ilog("phone closed the connection");
            break;
        }
        s.last_rx_ms = niriun::now_ms();

        int r = framer.commit((size_t)n);
        if (r < 0) {
            elog("invalid packet length from the phone");
            break;
        }
        if (r == 1 && !handle_packet(s, framer, peer))
            break;
    }

    s.stop();
    net_close(sock);

    // A deliberate Stop on the phone says what to leave on screen; a dropped connection clears the picture. A
    // connection that closes before the phone even said hello (adb forward with the app stopped) must not wipe
    // the card that is already showing.
    if (s.stop_mode != niriun::kStopClear && !stopping.load() && should_connect()) {
        show_stop_frame(s.stop_mode, s.shown_w, s.shown_h);
    } else if (s.got_hello || !stop_card_shown) {
        obs_source_output_video2(source, NULL);
        stop_card_shown = false;
    }
    publish([](Info &i) {
        Info keep;
        keep.phone = i.phone;
        keep.cameras = i.cameras;
        i = keep;
    });
    ilog("disconnected");
}

void NiriunSource::run()
{
    ilog("network thread started for \"%s\"", obs_source_get_name(source));

    while (!stopping.load()) {
        wake.reset();

        if (!should_connect()) {
            if (adb_port) {
                Adb::instance().remove_forward(adb_port);
                adb_port = 0;
            }
            if (stop_card_shown) {
                obs_source_output_video2(source, NULL);
                stop_card_shown = false;
            }
            wake.wait_ms(250);
            continue;
        }

        Target t;
        {
            std::lock_guard<std::mutex> g(cfg_lock);
            t = target;
        }

        const StartParams sp = params();
        socket_t sock = connect_target(t);
        if (sock == INVALID_SOCKET) {
            publish([](Info &i) { i.connected = false; });
            wake.wait_ms(kRetryDelayMs);
            continue;
        }

        run_session(sock, sp);

        if (!stopping.load())
            wake.wait_ms(phone_busy.load() ? kBusyRetryMs : 500);
    }

    if (adb_port) {
        Adb::instance().remove_forward(adb_port);
        adb_port = 0;
    }
    ilog("network thread stopped");
}

// ---- settings --------------------------------------------------------------------------------------------

bool make_target(obs_data_t *settings, const std::string &id, Target *out, std::string *err)
{
    Target t;
    t.port = (int)obs_data_get_int(settings, OPT_APP_PORT);
    if (t.port <= 0 || t.port > 65535) {
        *err = LOC("BadPort");
        return false;
    }

    if (id == DEV_MANUAL) {
        t.type = DeviceType::WIFI_MANUAL;
        t.ip = trim(obs_data_get_string(settings, OPT_WIFI_IP));
        if (t.ip.empty()) {
            *err = LOC("NoWifiIP");
            return false;
        }
        t.name = t.ip;
    } else if (id.rfind(DEV_PREFIX_UUID, 0) == 0) {
        t.type = DeviceType::DISCOVERED;
        t.id = id.substr(strlen(DEV_PREFIX_UUID));
        DeviceInfo dev;
        if (Discovery::instance().find(t.id, &dev)) {
            t.ip = dev.ip;
            t.name = dev.name;
        } else {
            // Not seen this session: keep the address and name saved when it was last activated.
            const char *old_id = obs_data_get_string(settings, OPT_ACTIVE_DEV_ID);
            if (old_id && t.id == old_id) {
                t.ip = obs_data_get_string(settings, OPT_ACTIVE_DEV_IP);
                t.name = obs_data_get_string(settings, OPT_ACTIVE_DEV_NAME);
            }
        }
    } else if (id.rfind(DEV_PREFIX_ADB, 0) == 0) {
        t.type = DeviceType::ADB;
        t.id = id.substr(strlen(DEV_PREFIX_ADB));
        t.name = t.id;
        for (const AdbDevice &d : adb_cache())
            if (d.serial == t.id && !d.model.empty())
                t.name = d.model;
    } else {
        *err = LOC("NoDevice");
        return false;
    }

    *out = t;
    return true;
}

/** Copies the persisted state into the live source. Used by create and update. */
void load_settings(NiriunSource *s, obs_data_t *settings)
{
    s->use_hw = obs_data_get_bool(settings, OPT_HW_ACCEL);
    s->send_tally = obs_data_get_bool(settings, OPT_SEND_TALLY);
    s->deactivate_wns = obs_data_get_bool(settings, OPT_DEACTIVATE_WNS);
    s->hevc = obs_data_get_int(settings, OPT_VIDEO_FORMAT) == 1;
    s->fps = std::max(1, std::min(120, (int)obs_data_get_int(settings, OPT_FPS)));
    s->color_matrix = (int)obs_data_get_int(settings, OPT_COLOR_MATRIX);
    s->zoom = std::max(0, std::min(100, (int)obs_data_get_int(settings, OPT_ZOOM)));

    int w, h;
    if (parse_resolution(obs_data_get_string(settings, OPT_RESOLUTION), &w, &h)) {
        s->width = w;
        s->height = h;
    }

    obs_source_set_async_unbuffered(s->source, obs_data_get_bool(settings, OPT_UNBUFFERED));
    obs_source_set_async_decoupled(s->source, true);  // only effective in unbuffered mode

    Target t;
    t.type = (DeviceType)obs_data_get_int(settings, OPT_ACTIVE_DEV_TYPE);
    t.id = obs_data_get_string(settings, OPT_ACTIVE_DEV_ID);
    t.ip = obs_data_get_string(settings, OPT_ACTIVE_DEV_IP);
    t.name = obs_data_get_string(settings, OPT_ACTIVE_DEV_NAME);
    t.port = (int)obs_data_get_int(settings, OPT_APP_PORT);
    if (t.port <= 0 || t.port > 65535)
        t.port = niriun::kTcpPort;
    const bool valid = t.type != DeviceType::NONE && (t.type == DeviceType::WIFI_MANUAL ? !t.ip.empty() : !t.id.empty());
    if (!valid)
        t.type = DeviceType::NONE;
    {
        std::lock_guard<std::mutex> g(s->cfg_lock);
        s->target = t;
    }
    bool want = obs_data_get_bool(settings, OPT_IS_ACTIVATED) && valid;
    if (want) {
        // A saved activated source never takes the phone from another one.
        std::string holder;
        if (claim_device(s, t, false, &holder)) {
            s->set_error("");
        } else {
            want = false;
            obs_data_set_bool(settings, OPT_IS_ACTIVATED, false);
            s->set_error(message_with_source(LOC("InUseBy"), holder.c_str()));
        }
    } else {
        release_device(s);
    }
    s->activated = want;
    s->wake.set();
}

const char *niriun_name(void *)
{
    return LOC("NiriunSource");
}

void *niriun_create(obs_data_t *settings, obs_source_t *source)
{
    std::call_once(g_started, [] {
        Discovery::instance().start();
        g_warmup = std::thread([] {
            if (Adb::instance().available())
                refresh_adb_cache();
        });
    });

    NiriunSource *s = new NiriunSource();
    s->source = source;
    ilog("source \"%s\" created", obs_source_get_name(source));
    load_settings(s, settings);
    s->net_thread = std::thread([s] { s->run(); });
    return s;
}

void niriun_destroy(void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    ilog("source \"%s\" destroyed", obs_source_get_name(s->source));
    s->stopping = true;
    s->wake.set();
    if (s->net_thread.joinable())
        s->net_thread.join();
    release_device(s);
    delete s;
}

void niriun_update(void *data, obs_data_t *settings)
{
    load_settings((NiriunSource *)data, settings);
}

void niriun_defaults(obs_data_t *settings)
{
    obs_data_set_default_string(settings, OPT_DEVICE_LIST, DEV_MANUAL);
    obs_data_set_default_int(settings, OPT_APP_PORT, niriun::kTcpPort);
    obs_data_set_default_string(settings, OPT_RESOLUTION, "1920x1080");
    obs_data_set_default_int(settings, OPT_FPS, 30);
    obs_data_set_default_int(settings, OPT_VIDEO_FORMAT, 0);
    obs_data_set_default_bool(settings, OPT_IS_ACTIVATED, false);
    obs_data_set_default_bool(settings, OPT_HW_ACCEL, true);
    obs_data_set_default_bool(settings, OPT_UNBUFFERED, true);
    obs_data_set_default_bool(settings, OPT_DEACTIVATE_WNS, false);
    obs_data_set_default_bool(settings, OPT_SEND_TALLY, true);
    obs_data_set_default_int(settings, OPT_COLOR_MATRIX, 0);
    obs_data_set_default_int(settings, OPT_ZOOM, 0);
}

// ---- tally: OBS tells the source when it becomes visible / live -------------------------------------------

// show/hide: the source is visible somewhere (the preview in Studio Mode, the editing view, a projector).
// activate/deactivate: it is part of the program output. Program wins when both are true.
void niriun_show(void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    s->on_preview = true;
    s->showing = true;
    s->wake.set();
}

void niriun_hide(void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    s->on_preview = false;
    s->showing = false;
    s->wake.set();
}

void niriun_activate(void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    s->on_program = true;
    s->wake.set();
}

void niriun_deactivate(void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    s->on_program = false;
    s->wake.set();
}

// ---- properties ------------------------------------------------------------------------------------------

obs_property_t *find_prop(obs_properties_t *ppts, const char *group, const char *name);
void apply_global_mic(NiriunSource *s, bool use_this_phone, bool replace);
void fill_global_mic_properties(obs_properties_t *media, NiriunSource *s);

void apply_enabled(obs_properties_t *ppts, bool activated)
{
    for (const char *name : {OPT_DEVICE_LIST, "refresh", OPT_WIFI_IP, OPT_APP_PORT}) {
        obs_property_t *p = find_prop(ppts, "conn_group", name);
        if (p)
            obs_property_set_enabled(p, !activated);
    }
}

/** The four read-only lines at the top of the dialog; "-" where there is nothing to say yet. */
struct StatusLines {
    std::string state, device, stream, tally;
};

StatusLines status_lines(NiriunSource *s)
{
    StatusLines out;
    out.device = out.stream = out.tally = "\xE2\x80\x94";
    if (!s)
        return out;
    Info info;
    std::string err;
    Target target;
    {
        std::lock_guard<std::mutex> g(s->info_lock);
        info = s->info;
    }
    {
        std::lock_guard<std::mutex> g(s->cfg_lock);
        err = s->last_error;
        target = s->target;
    }

    if (!err.empty()) {
        out.state = err;
    } else if (!s->activated.load()) {
        out.state = LOC("StatusIdle");
    } else if (!info.connected) {
        out.state = LOC(s->phone_busy.load() ? "StatusBusy" : info.linked ? "StatusLinked" : "StatusSearching");
    } else {
        out.state = LOC("StatusConnected");
        out.device = info.phone;
        out.device += target.type == DeviceType::ADB ? " \xE2\x80\xA2 USB" : " \xE2\x80\xA2 Wi-Fi";
        if (target.type != DeviceType::ADB && !target.ip.empty())
            out.device += " (" + target.ip + ")";
        if (!info.stream.empty())
            out.stream = info.stream;
        out.tally = s->tally() == niriun::kTallyProgram ? LOC("TallyProgram")
                    : s->tally() == niriun::kTallyPreview ? LOC("TallyPreview")
                                                          : LOC("TallyOff");
    }
    return out;
}

/** A property that lives in one of the dialog's groups (they are nested one level, so look there explicitly). */
obs_property_t *find_prop(obs_properties_t *ppts, const char *group, const char *name)
{
    obs_property_t *g = obs_properties_get(ppts, group);
    obs_properties_t *inner = g ? obs_property_group_content(g) : nullptr;
    return inner ? obs_properties_get(inner, name) : nullptr;
}

void fill_status(obs_properties_t *ppts, NiriunSource *s)
{
    const StatusLines l = status_lines(s);
    const std::pair<const char *, const std::string *> rows[] = {
        {"status", &l.state}, {"phone_info", &l.device}, {"stream_info", &l.stream}, {"tally_info", &l.tally}};
    for (const auto &r : rows)
        if (obs_property_t *p = find_prop(ppts, "conn_group", r.first))
            obs_property_set_long_description(p, r.second->c_str());
}

/** The device combo box, rebuilt in place. */
void fill_devices(obs_property_t *list, NiriunSource *s, const std::string &selected)
{
    obs_property_list_clear(list);
    bool have_selected = false;
    std::vector<DeviceInfo> found = Discovery::instance().devices();
    std::sort(found.begin(), found.end(), [](const DeviceInfo &a, const DeviceInfo &b) { return a.name < b.name; });
    for (const DeviceInfo &d : found) {
        std::string label = (d.name.empty() ? d.uuid.substr(0, 8) : d.name) + " [WiFi] (" + d.ip + ")";
        std::string value = DEV_PREFIX_UUID + d.uuid;
        obs_property_list_add_string(list, label.c_str(), value.c_str());
        have_selected |= value == selected;
    }
    for (const AdbDevice &d : adb_cache()) {
        std::string label = (d.model.empty() ? d.serial : d.model) + " [USB] (" + d.serial + ")";
        std::string value = DEV_PREFIX_ADB + d.serial;
        size_t idx = obs_property_list_add_string(list, label.c_str(), value.c_str());
        if (!d.online())
            obs_property_list_item_disable(list, idx, true);
        have_selected |= value == selected;
    }
    if (s && !have_selected && selected.rfind(DEV_PREFIX_UUID, 0) == 0) {
        // Chosen earlier but silent now (beacons stop while a computer is connected): keep it selectable.
        obs_data_t *settings = obs_source_get_settings(s->source);
        std::string name = obs_data_get_string(settings, OPT_ACTIVE_DEV_NAME);
        std::string ip = obs_data_get_string(settings, OPT_ACTIVE_DEV_IP);
        obs_data_release(settings);
        std::string label = (name.empty() ? selected.substr(strlen(DEV_PREFIX_UUID), 8) : name) + " [WiFi] (" + ip + ")";
        obs_property_list_add_string(list, label.c_str(), selected.c_str());
    }
    obs_property_list_add_string(list, LOC("UseWiFi"), DEV_MANUAL);
}

/**
 * OBS re-renders the open dialog from the very properties object a button callback receives; it does not call
 * get_properties again. So a callback that changes what the dialog shows has to change that object.
 */
void apply_activation_ui(obs_properties_t *ppts, NiriunSource *s, bool activated)
{
    apply_enabled(ppts, activated);
    if (obs_property_t *b = find_prop(ppts, "conn_group", "activate"))
        obs_property_set_description(b, activated ? LOC("Deactivate") : LOC("Activate"));
    fill_status(ppts, s);
}

bool refresh_clicked(obs_properties_t *ppts, obs_property_t *, void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    ilog("refreshing the device list");
    Discovery::instance().probe_subnets();
    refresh_adb_cache();

    std::string selected;
    if (s) {
        obs_data_t *settings = obs_source_get_settings(s->source);
        selected = obs_data_get_string(settings, OPT_DEVICE_LIST);
        obs_data_release(settings);
    }
    if (obs_property_t *list = find_prop(ppts, "conn_group", OPT_DEVICE_LIST))
        fill_devices(list, s, selected);
    return true;
}

bool activate_clicked(obs_properties_t *ppts, obs_property_t *, void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    if (!s)
        return false;

    obs_data_t *settings = obs_source_get_settings(s->source);

    if (obs_data_get_bool(settings, OPT_IS_ACTIVATED)) {
        obs_data_set_bool(settings, OPT_IS_ACTIVATED, false);
        obs_data_release(settings);
        s->activated = false;
        s->phone_busy = false;
        release_device(s);
        s->set_error("");
        s->wake.set();
        ilog("deactivated");
        apply_activation_ui(ppts, s, false);
        return true;
    }

    const std::string id = obs_data_get_string(settings, OPT_DEVICE_LIST);
    Target t;
    std::string err;
    if (!make_target(settings, id, &t, &err)) {
        elog("cannot activate: %s", err.c_str());
        s->set_error(err);
        obs_data_release(settings);
        apply_activation_ui(ppts, s, false);
        return true;
    }

    std::string holder;
    if (!claim_device(s, t, true, &holder)) {
        elog("cannot activate: the phone is in use by \"%s\"", holder.c_str());
        s->set_error(message_with_source(LOC("InUseBy"), holder.c_str()));
        obs_data_release(settings);
        apply_activation_ui(ppts, s, false);
        return true;
    }

    obs_data_set_string(settings, OPT_ACTIVE_DEV_ID, t.id.c_str());
    obs_data_set_string(settings, OPT_ACTIVE_DEV_IP, t.ip.c_str());
    obs_data_set_string(settings, OPT_ACTIVE_DEV_NAME, t.name.c_str());
    obs_data_set_int(settings, OPT_ACTIVE_DEV_TYPE, (long long)t.type);
    obs_data_set_bool(settings, OPT_IS_ACTIVATED, true);
    obs_data_release(settings);

    s->set_error("");
    s->phone_busy = false;
    {
        std::lock_guard<std::mutex> g(s->cfg_lock);
        s->target = t;
    }
    // First explicit activation selects the microphone if none is configured; later cameras never take it over.
    obs_queue_task(OBS_TASK_UI, [](void *arg) {
        apply_global_mic(static_cast<NiriunSource *>(arg), true, false);
    }, s, true);
    fill_global_mic_properties(obs_property_group_content(obs_properties_get(ppts, "media_group")), s);
    s->activated = true;
    s->wake.set();
    ilog("activated: type=%d id=%s ip=%s port=%d", (int)t.type, t.id.c_str(), t.ip.c_str(), t.port);
    apply_activation_ui(ppts, s, true);
    return true;
}

bool torch_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    if (data)
        ((NiriunSource *)data)->post_control(niriun::kCtlTorch, 0);
    return false;
}

// Back to the phone's 1x: the slider and the phone follow.
bool zoom_reset_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    if (!s)
        return false;
    if (obs_data_t *settings = obs_source_get_settings(s->source)) {
        obs_data_set_int(settings, OPT_ZOOM, 0);
        {
            std::lock_guard<std::mutex> g(s->info_lock);
            if (s->info.cam_known) {
                s->info.cam.zoom = s->info.cam.zoom_base();
                obs_data_set_double(settings, OPT_ZOOM_X, s->info.cam.zoom);
            }
        }
        obs_data_release(settings);
    }
    if (s->zoom.exchange(0) != 0)
        s->post_control(niriun::kCtlZoom, 0);
    return true;
}

// The phone told us its zoom range, so the slider shows the camera's own ratio (1.0x, 2.5x...) like the app does.
bool zoom_x_changed(void *data, obs_properties_t *, obs_property_t *, obs_data_t *settings)
{
    NiriunSource *s = (NiriunSource *)data;
    if (!s)
        return false;
    int percent;
    {
        std::lock_guard<std::mutex> g(s->info_lock);
        if (!s->info.cam_known)
            return false;
        s->info.cam.zoom = (float)obs_data_get_double(settings, OPT_ZOOM_X);
        percent = s->info.cam.zoom_percent();
    }
    obs_data_set_int(settings, OPT_ZOOM, percent);
    if (percent != s->zoom.exchange(percent))
        s->post_control(niriun::kCtlZoom, percent);
    return false;
}

/**
 * Torch, mirror and AE/AF lock are toggles on the phone. The check box shows the state the phone reported; flipping it
 * sends one toggle and remembers the new state until the phone confirms with its own report.
 */
bool toggle_changed(NiriunSource *s, obs_data_t *settings, const char *key, niriun::CameraStateFlag flag, niriun::ControlId id)
{
    if (!s)
        return false;
    const bool wanted = obs_data_get_bool(settings, key);
    {
        std::lock_guard<std::mutex> g(s->info_lock);
        if (!s->info.cam_known || wanted == ((s->info.cam.flags & flag) != 0))
            return false;
        s->info.cam.flags ^= flag;
    }
    s->post_control(id, 0);
    return false;
}

bool torch_toggled(void *data, obs_properties_t *, obs_property_t *, obs_data_t *settings)
{
    return toggle_changed((NiriunSource *)data, settings, OPT_CTL_TORCH, niriun::kCamTorchOn, niriun::kCtlTorch);
}

bool mirror_toggled(void *data, obs_properties_t *, obs_property_t *, obs_data_t *settings)
{
    return toggle_changed((NiriunSource *)data, settings, OPT_CTL_MIRROR, niriun::kCamMirrorOn, niriun::kCtlMirror);
}

bool lock_toggled(void *data, obs_properties_t *, obs_property_t *, obs_data_t *settings)
{
    return toggle_changed((NiriunSource *)data, settings, OPT_CTL_LOCK, niriun::kCamLockOn, niriun::kCtlLockExposureFocus);
}

bool mirror_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    if (data)
        ((NiriunSource *)data)->post_control(niriun::kCtlMirror, 0);
    return false;
}

bool lock_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    if (data)
        ((NiriunSource *)data)->post_control(niriun::kCtlLockExposureFocus, 0);
    return false;
}

// OBS runs every modified-callback once when the dialog opens, so compare with what is already applied.
bool zoom_changed(void *data, obs_properties_t *, obs_property_t *, obs_data_t *settings)
{
    NiriunSource *s = (NiriunSource *)data;
    if (!s)
        return false;
    int z = std::max(0, std::min(100, (int)obs_data_get_int(settings, OPT_ZOOM)));
    if (z != s->zoom.exchange(z))
        s->post_control(niriun::kCtlZoom, z);
    return false;
}

bool camera_changed(void *data, obs_properties_t *, obs_property_t *, obs_data_t *settings)
{
    NiriunSource *s = (NiriunSource *)data;
    if (!s)
        return false;
    uint32_t wanted = (uint32_t)obs_data_get_int(settings, OPT_CAMERA);
    uint32_t current;
    size_t count;
    {
        std::lock_guard<std::mutex> g(s->info_lock);
        current = s->info.camera;
        count = s->info.cameras.size();
    }
    if (wanted != current && wanted < count) {
        s->post_control(niriun::kCtlSelectCamera, (int32_t)wanted);
        std::lock_guard<std::mutex> g(s->info_lock);
        s->info.camera = wanted;  // the phone confirms with a new camera list
    }
    return false;
}

struct MicSlot {
    uint32_t channel = 0;
    SourceRef mic{nullptr, obs_source_release};
};

MicSlot find_mic_slot()
{
    MicSlot slot;
    for (uint32_t channel = kFirstMicChannel; channel <= kLastMicChannel; ++channel) {
        SourceRef source(obs_get_output_source(channel), obs_source_release);
        if (!source) {
            if (!slot.channel)
                slot.channel = channel;
        } else if (strcmp(obs_source_get_id(source.get()), kGlobalMicId) == 0) {
            return {channel, std::move(source)};
        }
    }
    return slot;
}

void remove_global_mic(const MicSlot &slot)
{
    if (void *mic = obs_obj_get_data(slot.mic.get()))
        global_mic_deactivate(mic);
    obs_set_output_source(slot.channel, nullptr);
    obs_source_remove(slot.mic.get());
    obs_frontend_save();
}

void clean_up_global_mic()
{
    const auto slot = find_mic_slot();
    if (!slot.mic)
        return;

    auto *settings = obs_source_get_settings(slot.mic.get());
    const char *uuid = obs_data_get_string(settings, kCameraUuid);
    bool keep = false;
    if (*uuid) {
        SourceRef camera(obs_get_source_by_uuid(uuid), obs_source_release);
        keep = camera && !obs_source_removed(camera.get()) && strcmp(obs_source_get_id(camera.get()), "niriun_source") == 0;
    } else {
        // Keep an explicit "None" choice while there's still a Niriun camera to choose from.
        obs_enum_sources([](void *arg, obs_source_t *source) {
            if (strcmp(obs_source_get_id(source), "niriun_source") != 0 || obs_source_removed(source))
                return true;
            *static_cast<bool *>(arg) = true;
            return false;
        }, &keep);
    }
    obs_data_release(settings);
    if (!keep)
        remove_global_mic(slot);
}

void niriun_source_removed(void *, calldata_t *params)
{
    auto *source = static_cast<obs_source_t *>(calldata_ptr(params, "source"));
    if (source && strcmp(obs_source_get_id(source), "niriun_source") == 0) {
        // Defer changing output channels until OBS has finished removing the source.
        obs_queue_task(OBS_TASK_UI, [](void *) { clean_up_global_mic(); }, nullptr, false);
    }
}

void fill_global_mic_properties(obs_properties_t *media, NiriunSource *s)
{
    auto slot = find_mic_slot();
    std::string status = LOC(slot.channel ? "GlobalMicOff" : "GlobalMicNoSlot");
    bool selected = false;
    if (slot.mic) {
        obs_data_t *settings = obs_source_get_settings(slot.mic.get());
        const char *uuid = obs_data_get_string(settings, kCameraUuid);
        SourceRef camera(*uuid ? obs_get_source_by_uuid(uuid) : nullptr, obs_source_release);
        selected = s && camera.get() == s->source;
        if (camera)
            status = message_with_source(LOC("GlobalMicSelected"), obs_source_get_name(camera.get()));
        else
            status = LOC(*uuid ? "GlobalMicMissing" : "GlobalMicOff");
        obs_data_release(settings);
    }
    obs_property_set_long_description(obs_properties_get(media, "global_mic_status"), status.c_str());
    obs_property_set_enabled(obs_properties_get(media, "global_mic_select"), s && slot.channel && !selected);
    obs_property_set_enabled(obs_properties_get(media, "global_mic_remove"), slot.mic != nullptr);
}

void apply_global_mic(NiriunSource *s, bool use_this_phone, bool replace)
{
    auto slot = find_mic_slot();
    if (!slot.channel || (!replace && slot.mic))
        return;

    if (use_this_phone) {
        obs_data_t *settings = obs_data_create();
        obs_data_set_string(settings, kCameraUuid, obs_source_get_uuid(s->source));
        if (slot.mic) {
            obs_source_update(slot.mic.get(), settings);
        } else {
            slot.mic.reset(obs_source_create(kGlobalMicId, LOC("GlobalMicSource"), settings, nullptr));
            if (slot.mic) {
                obs_set_output_source(slot.channel, slot.mic.get());
                // OBS delivers activation on a later tick; bind now so the first START already contains audio.
                if (void *mic = obs_obj_get_data(slot.mic.get()))
                    global_mic_activate(mic);
            }
        }
        obs_data_release(settings);
        s->wake.set();
        obs_frontend_save();
    } else if (slot.mic) {
        remove_global_mic(slot);
    }
}

bool global_mic_clicked(obs_properties_t *ppts, obs_property_t *property, void *data)
{
    auto *s = static_cast<NiriunSource *>(data);
    if (!s)
        return false;
    struct Change {
        NiriunSource *source;
        bool select;
    } change{s, strcmp(obs_property_name(property), "global_mic_select") == 0};
    // Slots are shared with OBS settings; serialize the free-slot check and assignment with the frontend.
    obs_queue_task(OBS_TASK_UI, [](void *arg) {
        const auto &c = *static_cast<Change *>(arg);
        apply_global_mic(c.source, c.select, true);
    }, &change, true);
    fill_global_mic_properties(obs_property_group_content(obs_properties_get(ppts, "media_group")), s);
    return true;
}

obs_properties_t *niriun_properties(void *data)
{
    NiriunSource *s = (NiriunSource *)data;
    obs_properties_t *ppts = obs_properties_create();

    bool activated = false;
    std::string selected;
    obs_data_t *settings = s ? obs_source_get_settings(s->source) : nullptr;
    if (settings) {
        activated = obs_data_get_bool(settings, OPT_IS_ACTIVATED);
        selected = obs_data_get_string(settings, OPT_DEVICE_LIST);
    }
    Info info;
    if (s) {
        std::lock_guard<std::mutex> g(s->info_lock);
        info = s->info;
    }
    // What the dialog shows is what the phone really does, so the zoom callback has nothing to resend (and rounding
    // the phone's zoom to a whole percent would otherwise nudge it every time the dialog opens).
    if (s && info.cam_known)
        s->zoom = info.cam.zoom_percent();

    // ---- connection: what is connected, then how to reach it ----
    obs_properties_t *conn = obs_properties_create();
    obs_properties_add_text(conn, "status", LOC("Status"), OBS_TEXT_INFO);
    obs_properties_add_text(conn, "phone_info", LOC("PhoneInfo"), OBS_TEXT_INFO);
    obs_properties_add_text(conn, "stream_info", LOC("StreamInfo"), OBS_TEXT_INFO);
    obs_properties_add_text(conn, "tally_info", LOC("TallyInfo"), OBS_TEXT_INFO);

    obs_property_t *p = obs_properties_add_list(conn, OPT_DEVICE_LIST, LOC("Device"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    fill_devices(p, s, selected);
    obs_properties_add_button2(conn, "refresh", LOC("Refresh"), refresh_clicked, s);
    obs_properties_add_text(conn, OPT_WIFI_IP, LOC("WifiIP"), OBS_TEXT_DEFAULT);
    obs_properties_add_int(conn, OPT_APP_PORT, LOC("Port"), 1, 65535, 1);
    obs_properties_add_button2(conn, "activate", activated ? LOC("Deactivate") : LOC("Activate"), activate_clicked, s);
    obs_properties_add_group(ppts, "conn_group", LOC("GroupConnection"), OBS_GROUP_NORMAL, conn);
    apply_enabled(ppts, activated);
    fill_status(ppts, s);

    // ---- video and audio ----
    obs_properties_t *media = obs_properties_create();
    p = obs_properties_add_list(media, OPT_RESOLUTION, LOC("Resolution"), OBS_COMBO_TYPE_EDITABLE, OBS_COMBO_FORMAT_STRING);
    for (const char *r : kResolutions)
        obs_property_list_add_string(p, r, r);

    p = obs_properties_add_list(media, OPT_FPS, LOC("FrameRate"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    for (int f : kFrameRates) {
        char label[16];
        snprintf(label, sizeof(label), "%d", f);
        obs_property_list_add_int(p, label, f);
    }

    p = obs_properties_add_list(media, OPT_VIDEO_FORMAT, LOC("VideoFormat"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(p, "AVC/H.264", 0);
    obs_property_list_add_int(p, "HEVC/H.265", 1);
    obs_properties_add_text(media, "global_mic_status", LOC("GlobalMicStatus"), OBS_TEXT_INFO);
    obs_properties_add_button2(media, "global_mic_select", LOC("GlobalMicSelect"), global_mic_clicked, s);
    obs_properties_add_button2(media, "global_mic_remove", LOC("GlobalMicRemove"), global_mic_clicked, s);
    fill_global_mic_properties(media, s);
    obs_properties_add_group(ppts, "media_group", LOC("GroupMedia"), OBS_GROUP_NORMAL, media);

    // ---- camera controls (sent to the phone while connected) ----
    obs_properties_t *cam = obs_properties_create();
    p = obs_properties_add_list(cam, OPT_CAMERA, LOC("Camera"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    for (size_t i = 0; i < info.cameras.size(); i++)
        obs_property_list_add_int(p, info.cameras[i].c_str(), (long long)i);
    if (settings)
        obs_data_set_int(settings, OPT_CAMERA, info.camera);
    obs_property_set_modified_callback2(p, camera_changed, s);

    if (info.cam_known) {
        // The phone reported its state: real zoom ratio, and check boxes that show what the camera is doing now.
        if (settings) {
            obs_data_set_double(settings, OPT_ZOOM_X, info.cam.zoom);
            obs_data_set_int(settings, OPT_ZOOM, info.cam.zoom_percent());
            obs_data_set_bool(settings, OPT_CTL_TORCH, info.cam.torch());
            obs_data_set_bool(settings, OPT_CTL_MIRROR, info.cam.mirror());
            obs_data_set_bool(settings, OPT_CTL_LOCK, info.cam.lock());
        }
        const bool can_zoom = info.cam.zoom_max > info.cam.zoom_base();
        p = obs_properties_add_float_slider(cam, OPT_ZOOM_X, LOC("Zoom"), info.cam.zoom_base(),
                                            can_zoom ? info.cam.zoom_max : info.cam.zoom_base() + 0.1, 0.1);
        obs_property_float_set_suffix(p, "\xC3\x97");
        obs_property_set_enabled(p, can_zoom);
        obs_property_set_modified_callback2(p, zoom_x_changed, s);
        obs_properties_add_button2(cam, "zoom_reset", LOC("ZoomReset"), zoom_reset_clicked, s);
        p = obs_properties_add_bool(cam, OPT_CTL_TORCH, LOC("Torch"));
        obs_property_set_enabled(p, info.cam.torch_available());
        obs_property_set_modified_callback2(p, torch_toggled, s);
        p = obs_properties_add_bool(cam, OPT_CTL_MIRROR, LOC("Mirror"));
        obs_property_set_modified_callback2(p, mirror_toggled, s);
        p = obs_properties_add_bool(cam, OPT_CTL_LOCK, LOC("LockFocus"));
        obs_property_set_modified_callback2(p, lock_toggled, s);
    } else {
        // No state from the phone (not connected, or an older app): zoom as a percentage and plain buttons.
        p = obs_properties_add_int_slider(cam, OPT_ZOOM, LOC("ZoomPercent"), 0, 100, 1);
        obs_property_set_modified_callback2(p, zoom_changed, s);
        obs_properties_add_button2(cam, "zoom_reset", LOC("ZoomReset"), zoom_reset_clicked, s);
        obs_properties_add_button2(cam, "torch", LOC("TorchButton"), torch_clicked, s);
        obs_properties_add_button2(cam, "mirror", LOC("MirrorButton"), mirror_clicked, s);
        obs_properties_add_button2(cam, "lock", LOC("LockFocusButton"), lock_clicked, s);
    }
    obs_properties_add_group(ppts, "camera_group", LOC("CameraControls"), OBS_GROUP_NORMAL, cam);

    // ---- advanced ----
    obs_properties_t *adv = obs_properties_create();
    p = obs_properties_add_list(adv, OPT_COLOR_MATRIX, LOC("ColorMatrix"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(p, LOC("ColorAuto"), 0);
    obs_property_list_add_int(p, "Rec. 601", 1);
    obs_property_list_add_int(p, "Rec. 709", 2);
    obs_properties_add_bool(adv, OPT_SEND_TALLY, LOC("SendTally"));
    obs_properties_add_bool(adv, OPT_DEACTIVATE_WNS, LOC("DeactivateWhenNotShowing"));
    p = obs_properties_add_bool(adv, OPT_UNBUFFERED, LOC("LatencyToggle"));
    obs_property_set_long_description(p, LOC("LatencyToolTip"));
    obs_properties_add_bool(adv, OPT_HW_ACCEL, LOC("AllowHWAccel"));
    obs_properties_add_group(ppts, "advanced_group", LOC("GroupAdvanced"), OBS_GROUP_NORMAL, adv);

    if (settings)
        obs_data_release(settings);
    return ppts;
}

}  // namespace

void register_niriun_source(void)
{
    static struct obs_source_info info;
    memset(&info, 0, sizeof(info));
    info.id = "niriun_source";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_ASYNC_VIDEO;
    info.icon_type = OBS_ICON_TYPE_CAMERA;
    info.get_name = niriun_name;
    info.create = niriun_create;
    info.destroy = niriun_destroy;
    info.update = niriun_update;
    info.get_defaults = niriun_defaults;
    info.get_properties = niriun_properties;
    info.show = niriun_show;
    info.hide = niriun_hide;
    info.activate = niriun_activate;
    info.deactivate = niriun_deactivate;
    obs_register_source(&info);

    static struct obs_source_info mic;
    mic.id = kGlobalMicId;
    mic.type = OBS_SOURCE_TYPE_INPUT;
    mic.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_CAP_DISABLED;
    mic.icon_type = OBS_ICON_TYPE_AUDIO_INPUT;
    mic.get_name = [](void *) { return LOC("GlobalMicSource"); };
    mic.create = global_mic_create;
    mic.destroy = global_mic_destroy;
    mic.update = global_mic_update;
    mic.get_properties = global_mic_properties;
    mic.activate = global_mic_activate;
    mic.deactivate = global_mic_deactivate;
    obs_register_source(&mic);
    signal_handler_connect(obs_get_signal_handler(), "source_remove", niriun_source_removed, nullptr);
    signal_handler_connect(obs_get_signal_handler(), "source_destroy", niriun_source_removed, nullptr);
}

void niriun_clean_up_global_mic()
{
    clean_up_global_mic();
}

void niriun_source_shutdown(void)
{
    signal_handler_disconnect(obs_get_signal_handler(), "source_remove", niriun_source_removed, nullptr);
    signal_handler_disconnect(obs_get_signal_handler(), "source_destroy", niriun_source_removed, nullptr);
    if (g_warmup.joinable())
        g_warmup.join();
    Discovery::instance().stop();
}
