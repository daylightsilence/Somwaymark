#include "host.h"
#include <dlfcn.h>
#include <cstring>
#include "libretro.h"
#include "chrono.h"
#include "lufia.h"
#include "metroid.h"
#include "som.h"
#include "stage.h"
#include "zelda.h"

namespace {
#define CORE_FUNCS(X) X(retro_set_environment) X(retro_set_video_refresh) X(retro_set_audio_sample) \
    X(retro_set_audio_sample_batch) X(retro_set_input_poll) X(retro_set_input_state) X(retro_init) \
    X(retro_deinit) X(retro_get_system_av_info) X(retro_reset) X(retro_run) X(retro_serialize_size) \
    X(retro_serialize) X(retro_unserialize) X(retro_load_game) X(retro_unload_game) \
    X(retro_get_memory_data) X(retro_get_memory_size) X(retro_set_controller_port_device)
#define DECL(n) decltype(&n) p_##n = nullptr;
CORE_FUNCS(DECL)
const WaymarkView* (*p_view)() = nullptr;                      // only our own build of the core has it

void cbVideo(const void* d, unsigned w, unsigned h, size_t p) { Host::get().video(d, w, h, p); }
void cbSample(int16_t l, int16_t r) { auto& s = Host::get().sound; s.push_back(l); s.push_back(r); }
size_t cbBatch(const int16_t* d, size_t n) { auto& s = Host::get().sound; s.insert(s.end(), d, d + n * 2); return n; }
void cbPoll() {}
int16_t cbState(unsigned port, unsigned dev, unsigned, unsigned id) {
    if (port || (dev & 0xFF) != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return int16_t(Host::get().pad);
    return id < 16 ? Host::get().pad >> id & 1 : 0;
}
bool cbEnv(unsigned c, void* d) { return Host::get().environment(c, d); }
}  // namespace

std::vector<StageMark> GameModule::marks() const { return {}; }

Host& Host::get() { static Host h; return h; }

bool Host::environment(unsigned cmd, void* data) {
    switch (cmd) {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *static_cast<retro_pixel_format*>(data) == RETRO_PIXEL_FORMAT_RGB565;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char**>(data) = "."; return true;
        case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool*>(data) = false; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto* v = static_cast<retro_variable*>(data);
            v->value = nullptr;
            if (!std::strcmp(v->key, "snes9x_overscan")) v->value = "enabled";     // always 224 lines
            return v->value != nullptr;
        }
        default: return false;
    }
}

bool Host::openCore(const char* path, std::string& error) {
    if (lib_) return true;
    lib_ = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib_) { const char* e = dlerror(); error = e ? e : "core not found"; return false; }
#define LOAD(n) p_##n = reinterpret_cast<decltype(p_##n)>(dlsym(lib_, #n)); \
    if (!p_##n) { error = "core is missing " #n; dlclose(lib_); lib_ = nullptr; return false; }
    CORE_FUNCS(LOAD)
    p_view = reinterpret_cast<decltype(p_view)>(dlsym(lib_, "retro_waymark_view"));
    p_retro_set_environment(cbEnv);
    p_retro_set_video_refresh(cbVideo);
    p_retro_set_audio_sample(cbSample);
    p_retro_set_audio_sample_batch(cbBatch);
    p_retro_set_input_poll(cbPoll);
    p_retro_set_input_state(cbState);
    p_retro_init();
    inited_ = true;
    return true;
}

bool Host::loadGame(const uint8_t* rom, size_t size, std::string& error) {
    if (!inited_) { error = "core not open"; return false; }
    unload();
    Stage::get().reset();
    if (size % 0x8000 == 512) { rom += 512; size -= 512; }       // copier header
    rom_.assign(rom, rom + size);
    retro_game_info info{};
    info.path = "game.sfc";
    info.data = rom_.data();
    info.size = rom_.size();
    if (!p_retro_load_game(&info)) { error = "This file is not a Super Nintendo game the emulator can read."; return false; }
    p_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    retro_system_av_info av{};
    p_retro_get_system_av_info(&av);
    if (av.timing.sample_rate > 1000) rate_ = av.timing.sample_rate;
    if (av.timing.fps > 10) fps_ = av.timing.fps;
    loaded_ = true;
    // The first module that knows this ROM looks after it; others play without extras.
    auto attempt = [&](std::unique_ptr<GameModule> g) {
        if (supported_) return;
        game_ = std::move(g);
        supported_ = game_->init(rom_.data(), rom_.size());
    };
    supported_ = false;
    attempt(std::make_unique<Lufia>());
    attempt(std::make_unique<Chrono>());
    attempt(std::make_unique<Zelda>());
    attempt(std::make_unique<Metroid>());
    attempt(std::make_unique<som::Game>());
    return true;
}

void Host::unload() {
    if (loaded_) p_retro_unload_game();
    loaded_ = false;
    forget();
}

uint8_t* Host::wram() {
    if (!loaded_ || p_retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) < 0x20000) return nullptr;
    return static_cast<uint8_t*>(p_retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
}

void Host::video(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (!data || !w || !h || w > 1024 || h > 1024) return;       // null: repeat the last picture
    width = int(w); height = int(h);
    picture.resize(size_t(w) * h);
    for (unsigned y = 0; y < h; y++)
        std::memcpy(&picture[size_t(y) * w], static_cast<const uint8_t*>(data) + y * pitch, size_t(w) * 2);
}

void Host::run(uint32_t buttons) {
    if (!loaded_) return;
    pad = buttons;
    sound.clear();
    p_retro_run();
    if (uint8_t* r = supported_ ? wram() : nullptr) {
        game_->frame(r);
        if (StageGame* s = game_->stage()) Stage::get().frame(*s, r, p_view ? p_view() : nullptr, picture.empty() ? nullptr : picture.data(), width, height, game_->marks());
        if (!picture.empty()) game_->draw(picture.data(), width, height, width);
    }
}

std::vector<uint8_t> Host::saveState() {
    std::vector<uint8_t> v;
    if (!loaded_) return v;
    v.resize(p_retro_serialize_size());
    if (!p_retro_serialize(v.data(), v.size())) v.clear();
    return v;
}
bool Host::loadState(const uint8_t* d, size_t n) {
    bool ok = loaded_ && p_retro_unserialize(d, n);
    Stage::get().reset();
    if (game_) game_->reset();
    return ok;
}
void Host::remember() {
    if (!loaded_) return;
    // Asking for the size costs as much as saving, and it does not change while a game runs.
    if (moment_.empty()) moment_.resize(p_retro_serialize_size());
    if (p_retro_serialize(moment_.data(), moment_.size())) past_.add(moment_);
}
bool Host::back() {
    const auto* s = loaded_ ? past_.back() : nullptr;
    if (!s || !p_retro_unserialize(s->data(), s->size())) return false;
    Stage::get().moved();
    return true;
}
std::vector<uint8_t> Host::scene() {
    std::vector<uint8_t> o;
    const WaymarkView* v = p_view ? p_view() : nullptr;
    const uint8_t* r = wram();
    if (!v || !r || !supported_ || width != 256 || height < 224) return o;
    auto add = [&](const void* d, size_t n) { auto* p = static_cast<const uint8_t*>(d); o.insert(o.end(), p, p + n); };
    char head[32] = "WAYMARK SCENE 1";
    std::strncpy(head + 16, game_->name(), 15);
    WaymarkView copy = *v;
    copy.colors = nullptr; copy.sprites = copy.video = copy.depth = nullptr;
    const uint32_t size = sizeof copy;
    add(head, sizeof head); add(&size, 4); add(&copy, sizeof copy);
    add(r, 0x20000); add(v->video, 0x10000); add(v->colors, 512); add(v->sprites, 544); add(v->depth, 512 * 224);
    add(picture.data(), 256 * 224 * 2);
    return o;
}
std::vector<uint8_t> Host::sram() {
    if (!loaded_) return {};
    auto* p = static_cast<uint8_t*>(p_retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    size_t n = p_retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    return p && n ? std::vector<uint8_t>(p, p + n) : std::vector<uint8_t>();
}
void Host::setSram(const uint8_t* d, size_t n) {
    if (!loaded_) return;
    auto* p = static_cast<uint8_t*>(p_retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    size_t m = p_retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (p) std::memcpy(p, d, n < m ? n : m);
}
void Host::resetGame() { if (loaded_) p_retro_reset(); Stage::get().reset(); if (game_) game_->reset(); }
