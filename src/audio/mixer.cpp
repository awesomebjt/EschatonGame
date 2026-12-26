#include "audio/mixer.h"

#include <cstdio>
#include <vector>

#include <miniaudio.h>

namespace audio {

namespace {

constexpr uint32_t k_rate = 48000;   // the clips' (tools/sounds.py), and the mix's without a device

ma_sound_group* group(ma_sound_group* buses, Bus b) { return &buses[b == Bus::Music ? 1 : 0]; }

} // namespace

struct Mixer::Impl
{
    ma_engine      engine{};
    ma_sound_group buses[2]{};
    ma_lpf_node    lpf{};               // the world's bus goes through it while it is muffled
    bool           has_lpf = false;
    float          muffled = 0;         // Hz; 0: it goes straight to the end
    bool           ok = false;
    bool           device = false;

    struct Clip
    {
        std::string               path;
        bool                      stream = false;
        std::unique_ptr<ma_sound> proto;   // a decoded clip's: holds its data in the resource manager for copies
    };
    std::vector<Clip> clips;

    // ma_sounds must not move once made, hence the pointers. A voice is (generation << 16) | (slot + 1), so
    // a handle kept past its sound's end can't reach the next sound in the slot.
    struct Slot
    {
        std::unique_ptr<ma_sound> sound;
        uint16_t                  gen  = 0;
        bool                      used = false, loop = false;
    };
    std::vector<Slot> slots;

    Slot* find(Voice v)
    {
        const uint32_t i = (v & 0xFFFFu);
        if (i == 0 || i > slots.size()) return nullptr;
        Slot& s = slots[i - 1];
        return s.used && s.gen == (v >> 16) ? &s : nullptr;
    }

    void release(Slot& s)
    {
        ma_sound_uninit(s.sound.get());
        s.sound.reset();
        s.used = false;
    }
};

Mixer::Mixer() : m(std::make_unique<Impl>()) {}

Mixer::~Mixer() { shutdown(); }

bool Mixer::init(bool device)
{
    if (m->ok) return true;
    ma_engine_config cfg = ma_engine_config_init();
    cfg.listenerCount = 1;
    cfg.noDevice      = device ? MA_FALSE : MA_TRUE;
    // A device mixes in its own format; without one, the mix is stereo at the clips' rate.
    cfg.channels   = device ? 0 : 2;
    cfg.sampleRate = device ? 0 : k_rate;
    if (const ma_result r = ma_engine_init(&cfg, &m->engine); r != MA_SUCCESS) {
        std::fprintf(stderr, "audio: no output (%s); the game runs silent\n", ma_result_description(r));
        return false;
    }
    // Buses only sum and fade: what they carry is placed voice by voice.
    for (ma_sound_group& g : m->buses) ma_sound_group_init(&m->engine, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &g);
    const ma_uint32 rate = ma_engine_get_sample_rate(&m->engine);
    const ma_lpf_node_config lpf = ma_lpf_node_config_init(ma_engine_get_channels(&m->engine), rate, 1000.0, 2);
    m->has_lpf = ma_lpf_node_init(ma_engine_get_node_graph(&m->engine), &lpf, nullptr, &m->lpf) == MA_SUCCESS;
    if (m->has_lpf) ma_node_attach_output_bus(&m->lpf, 0, ma_engine_get_endpoint(&m->engine), 0);
    m->ok     = true;
    m->device = device;
    if (device) std::printf("audio: %s, %u Hz\n", device_name().c_str(), ma_engine_get_sample_rate(&m->engine));
    return true;
}

void Mixer::shutdown()
{
    if (!m->ok) return;
    for (Impl::Slot& s : m->slots)
        if (s.used) m->release(s);
    m->slots.clear();
    for (Impl::Clip& c : m->clips)
        if (c.proto) ma_sound_uninit(c.proto.get());
    m->clips.clear();
    for (ma_sound_group& g : m->buses) ma_sound_group_uninit(&g);
    if (m->has_lpf) ma_lpf_node_uninit(&m->lpf, nullptr);
    m->has_lpf = false;
    m->muffled = 0;
    ma_engine_uninit(&m->engine);
    m->ok = false;
}

bool Mixer::ready() const { return m->ok; }

std::string Mixer::device_name() const
{
    if (!m->ok) return "none";
    const ma_device* d = ma_engine_get_device(&m->engine);
    return d ? d->playback.name : "no device";
}

int Mixer::load(const std::string& path, bool stream)
{
    if (!m->ok) return -1;
    // Streams are decoded a page ahead by miniaudio's job thread, which keeps up with a device's real time
    // but not with read() pulling seconds at once (the checks, --shot), where a stream would play silence.
    // Without a device, then, everything is decoded up front.
    stream = stream && m->device;
    Impl::Clip c;
    c.path   = path;
    c.stream = stream;
    if (stream) {
        // Opened once to see that it can be: each voice streams it afresh.
        ma_sound probe;
        if (ma_sound_init_from_file(&m->engine, path.c_str(), MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION,
                                    nullptr, nullptr, &probe) != MA_SUCCESS) {
            std::fprintf(stderr, "audio: can't open %s\n", path.c_str());
            return -1;
        }
        ma_sound_uninit(&probe);
    } else {
        c.proto = std::make_unique<ma_sound>();
        if (ma_sound_init_from_file(&m->engine, path.c_str(), MA_SOUND_FLAG_DECODE, nullptr, nullptr, c.proto.get())
            != MA_SUCCESS) {
            std::fprintf(stderr, "audio: can't decode %s\n", path.c_str());
            return -1;
        }
    }
    m->clips.push_back(std::move(c));
    return static_cast<int>(m->clips.size()) - 1;
}

Voice Mixer::start(int clip, Bus bus, bool loop, float gain, float pitch, const std::optional<Falloff>& spatial,
                   const Vec3& at)
{
    if (!m->ok || clip < 0 || clip >= static_cast<int>(m->clips.size())) return 0;
    const Impl::Clip& c = m->clips[static_cast<size_t>(clip)];

    size_t i = 0;
    while (i < m->slots.size() && m->slots[i].used) ++i;
    if (i == m->slots.size()) {
        if (i >= 0xFFFFu) return 0;
        m->slots.emplace_back();
    }
    Impl::Slot& s = m->slots[i];
    s.sound = std::make_unique<ma_sound>();
    const ma_uint32 flags = spatial ? 0 : MA_SOUND_FLAG_NO_SPATIALIZATION;
    const ma_result r = c.stream
        ? ma_sound_init_from_file(&m->engine, c.path.c_str(), flags | MA_SOUND_FLAG_STREAM, group(m->buses, bus),
                                  nullptr, s.sound.get())
        : ma_sound_init_copy(&m->engine, c.proto.get(), flags, group(m->buses, bus), s.sound.get());
    if (r != MA_SUCCESS) {
        s.sound.reset();
        return 0;
    }
    ma_sound* snd = s.sound.get();
    if (spatial) {
        ma_sound_set_attenuation_model(snd, ma_attenuation_model_inverse);
        ma_sound_set_min_distance(snd, spatial->near);
        ma_sound_set_max_distance(snd, spatial->far);
        ma_sound_set_rolloff(snd, 1.0f);
        // Doppler would need every source's velocity in the listener's moving, turning frame; not yet.
        ma_sound_set_doppler_factor(snd, 0.0f);
        ma_sound_set_position(snd, -at.x, at.y, at.z);
    }
    ma_sound_set_looping(snd, loop ? MA_TRUE : MA_FALSE);
    ma_sound_set_volume(snd, gain);
    ma_sound_set_pitch(snd, pitch);
    ma_sound_start(snd);
    s.used = true;
    s.loop = loop;
    ++s.gen;
    return (static_cast<uint32_t>(s.gen) << 16) | static_cast<uint32_t>(i + 1);
}

void Mixer::set(Voice v, float gain, float pitch)
{
    if (Impl::Slot* s = m->find(v)) {
        ma_sound_set_volume(s->sound.get(), gain);
        ma_sound_set_pitch(s->sound.get(), pitch);
    }
}

// Render space is left-handed (bgfx's view: +x is to the right of a look along +z with +y up); miniaudio's
// is right-handed. Mirroring x on the way in, in the listener and every source alike, puts what is on the
// screen's right in the right ear.
void Mixer::place(Voice v, const Vec3& at)
{
    if (Impl::Slot* s = m->find(v)) ma_sound_set_position(s->sound.get(), -at.x, at.y, at.z);
}

void Mixer::listener(const Vec3& forward, const Vec3& up)
{
    if (!m->ok) return;
    ma_engine_listener_set_position(&m->engine, 0, 0, 0, 0);
    ma_engine_listener_set_direction(&m->engine, 0, -forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(&m->engine, 0, -up.x, up.y, up.z);
}

void Mixer::stop(Voice v)
{
    if (Impl::Slot* s = m->find(v)) m->release(*s);
}

bool Mixer::playing(Voice v) const
{
    Impl::Slot* s = m->find(v);
    return s && !ma_sound_at_end(s->sound.get());
}

void Mixer::collect()
{
    for (Impl::Slot& s : m->slots)
        if (s.used && !s.loop && ma_sound_at_end(s.sound.get())) m->release(s);
}

size_t Mixer::voices() const
{
    size_t n = 0;
    for (const Impl::Slot& s : m->slots) n += s.used;
    return n;
}

void Mixer::bus_gain(Bus bus, float gain, float fade)
{
    if (!m->ok) return;
    // The fader, not the volume, so that a fade starts from wherever the last one had got to.
    const auto ms = static_cast<ma_uint64>(fade > 0 ? fade * 1000.0f : 1.0f);
    ma_sound_group_set_fade_in_milliseconds(group(m->buses, bus), -1.0f, gain, ms);
}

void Mixer::master(float gain)
{
    if (m->ok) ma_engine_set_volume(&m->engine, gain);
}

void Mixer::muffle(float hz)
{
    if (!m->ok || !m->has_lpf || hz == m->muffled) return;
    if (hz > 0) {
        const ma_lpf_config c = ma_lpf_config_init(ma_format_f32, ma_engine_get_channels(&m->engine), ma_engine_get_sample_rate(&m->engine), hz, 2);
        ma_lpf_node_reinit(&c, &m->lpf);
    }
    if ((hz > 0) != (m->muffled > 0))
        ma_node_attach_output_bus(group(m->buses, Bus::World), 0, hz > 0 ? static_cast<ma_node*>(&m->lpf) : ma_engine_get_endpoint(&m->engine), 0);
    m->muffled = hz;
}

size_t Mixer::read(float* out, size_t frames)
{
    if (!m->ok) return 0;
    ma_uint64 got = 0;
    ma_engine_read_pcm_frames(&m->engine, out, frames, &got);
    return static_cast<size_t>(got);
}

uint32_t Mixer::sample_rate() const { return m->ok ? ma_engine_get_sample_rate(&m->engine) : 0; }

} // namespace audio
