// Integration stress for the "real camera attached -> app closes" report. Linux-portable emulation of the
// Windows DShowSource: a LiveSource that fitFrame()s the newest camera-like frame (arbitrary size / stride /
// alpha / zero-size before the first frame) while the Program clock, the UI-preview feeder and the "UI thread"
// hammer one Engine. Meant to be run under ASan+UBSan and TSan (see docs/AGENT_RULES.md); HB_STRESS_MS
// scales the duration (default is short so ctest stays fast).
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#include "app/engine.hpp"
#include "chroma/chroma_filter.hpp"
#include "chroma/segmenter.hpp"
#include "multitrack/frame_sampler.hpp"
#include "overlay/manager.hpp"
#include "perf/quality_governor.hpp"
#include "perf/ui_frame_gate.hpp"
#include "scene/scene.hpp"
#include "video/frame_ops.hpp"
#include "video/pixel_convert.hpp"

using namespace hb;
using namespace std::chrono_literals;

namespace {

struct Dim { int w, h; };
const Dim kCamDims[] = {{1280, 720}, {1920, 1080}, {640, 480}, {1366, 768}, {800, 600}, {1281, 721},
                        {2, 2},      {1, 1},       {3, 5},     {4096, 2160}, {0, 0}};
// the all-sources sweep skips 4K cameras: scene compilation in a sanitizer build makes it minutes long


// A camera-like frame: arbitrary size, optional stride padding, alpha byte 0 or random, exact-size heap buffer
// (so ASan sees any overread).
std::shared_ptr<const video::Frame> makeCamFrame(std::mt19937& rng) {
    const Dim d = kCamDims[rng() % (sizeof(kCamDims) / sizeof(kCamDims[0]))];
    auto f = std::make_shared<video::Frame>();
    f->width = d.w;
    f->height = d.h;
    const int pad = (rng() % 4 == 0) ? 4 * static_cast<int>(rng() % 16) : 0;
    f->stride = d.w * 4 + pad;
    f->data.resize(static_cast<std::size_t>(f->stride) * static_cast<std::size_t>(d.h));
    const int alphaMode = static_cast<int>(rng() % 3);
    for (std::size_t i = 0; i < f->data.size(); ++i) f->data[i] = static_cast<std::uint8_t>(rng());
    if (alphaMode == 0)
        for (std::size_t i = 3; i < f->data.size(); i += 4) f->data[i] = 0;
    return f;
}

// Mirrors DShowSource: mutex-protected shared_ptr<const Frame> replaced by a capture thread; render() fits it.
class FakeLiveSource final : public video::LiveSource {
public:
    FakeLiveSource(std::string name, unsigned seed) : name_(std::move(name)) {
        thread_ = std::thread([this, seed] {
            std::mt19937 rng(seed);
            while (!stop_) {
                auto f = makeCamFrame(rng);
                {
                    std::lock_guard lock(mutex_);
                    latest_ = std::move(f);
                    last_ = std::chrono::steady_clock::now();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10 + rng() % 40));
            }
        });
    }
    ~FakeLiveSource() override { stop_ = true; thread_.join(); }
    const std::string& name() const override { return name_; }
    void render(video::Frame& out, std::uint64_t) const override {
        std::shared_ptr<const video::Frame> f;
        {
            std::lock_guard lock(mutex_);
            f = latest_;
        }
        if (f) { video::fitFrame(*f, out); return; }
        for (std::size_t i = 0; i + 3 < out.data.size(); i += 4) { out.data[i] = 43; out.data[i + 1] = 18; out.data[i + 2] = 7; out.data[i + 3] = 255; }
    }
    video::SourceStatus status() const override {
        using S = video::SourceStatus::State;
        std::shared_ptr<const video::Frame> f;
        { std::lock_guard lock(mutex_); f = latest_; }
        video::SourceStatus s;
        s.state = static_cast<S>(counter_++ % 3);
        if (f) { s.width = f->width; s.height = f->height; }
        return s;
    }

private:
    std::string name_;
    mutable std::mutex mutex_;
    std::shared_ptr<const video::Frame> latest_;
    std::chrono::steady_clock::time_point last_{};
    mutable std::atomic<unsigned> counter_{0};
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

class FakeSeg final : public chroma::ISegmenter {
public:
    int inputWidth() const override { return 32; }
    int inputHeight() const override { return 18; }
    bool segment(const video::Frame& in, chroma::Mask& out, std::string&) override {
        out.resize(in.width, in.height);
        for (int y = 0; y < in.height; ++y)
            for (int x = 0; x < in.width; ++x) out.data[static_cast<std::size_t>(y) * in.width + x] = x < in.width / 2 ? 255 : 0;
        return true;
    }
};

std::shared_ptr<const scene::Scene> makeScene(std::mt19937& rng) {
    auto s = std::make_shared<scene::Scene>();
    s->id = "s";
    s->name = "stress";
    const int n = 1 + static_cast<int>(rng() % 4);
    for (int i = 0; i < n; ++i) {
        scene::Layer l;
        l.slot = static_cast<int>(rng() % 20) - 2;   // includes -2,-1 and 16,17 (out of the camera range)
        l.rect = {0.05 * i, 0.05 * i, 0.5, 0.5};
        l.fit = static_cast<scene::FitMode>(rng() % 3);
        l.zoom = 1 + (rng() % 30) / 10.0;
        l.radius = (rng() % 3) * 0.1;
        l.border.width = (rng() % 2) * 0.01;
        l.shadow.blur = (rng() % 2) * 0.02;
        l.z = i;
        s->layers.push_back(l);
    }
    return s;
}

int stressMs() {
    const char* e = std::getenv("HB_STRESS_MS");
    return e ? std::max(200, std::atoi(e)) : 1200;
}

void runStress(video::ProgramFormat fmt) {
    app::Engine engine(fmt);
    overlay::OverlayManager overlays(&engine.bus());
    engine.setPostRenderHook(overlays.programHook());
    for (const char* type : {"timer", "lowerthird", "qr", "captions"}) {
        auto c = overlay::defaultConfig(type);
        c.qrText = "https://example.com/stress";
        const std::string id = overlays.upsert(c);
        overlays.setOn(id, true);
        overlays.timerCommand(id, "start", 0);
    }
    overlays.setPreviewOverlay(true);

    auto seg = std::make_shared<FakeSeg>();
    std::vector<std::shared_ptr<chroma::ChromaFilter>> filters;
    for (int i = 0; i < 4; ++i) {
        auto cf = std::make_shared<chroma::ChromaFilter>();
        cf->setSegmenter(seg);
        filters.push_back(cf);
    }
    for (int i = 0; i < 6; ++i)
        engine.assignSlot(i, std::make_shared<FakeLiveSource>("cam" + std::to_string(i), 100u + i), "dev" + std::to_string(i), "Camera " + std::to_string(i));
    std::mt19937 r0(1);
    for (int i = 0; i < 4; ++i) engine.setScene(i, makeScene(r0));

    // multitrack ISO frame sampler on slot 0 (clean camera, pooled frame)
    multitrack::SessionClock sclock;
    std::atomic<int> sampled{0};
    multitrack::VideoSampler sampler(
        640, 360, 30, 1,
        [&engine](video::Frame& f, std::uint64_t i) {
            auto s = engine.slotSource(0);
            if (s) s->render(f, i);
        },
        [&sampled](std::shared_ptr<const video::Frame> f, multitrack::Ns) { if (f) ++sampled; }, &sclock);

    engine.start();
    sampler.start();
    std::atomic<bool> stop{false};
    std::atomic<int> uiFrames{0};
    const auto presets = app::Engine::previewQualityPresets();

    std::thread feeder([&] {
        perf::UiFrameGate gate;
        video::Frame out, full;
        std::vector<std::string> ids = {"pgm", "pvw"};
        for (int i = 0; i < 16; ++i) { ids.push_back("s" + std::to_string(i)); ids.push_back("c" + std::to_string(i)); }
        ids.push_back("s16"); ids.push_back("x"); ids.push_back("s"); ids.push_back("c99");
        double t = 0;
        while (!stop) {
            for (const auto& id : ids) {
                if (engine.renderUiFrame(id, out)) { gate.shouldSend(id, out, t); ++uiFrames; }
            }
            video::prepareFrame(full, fmt.width, fmt.height);
            engine.switcher().renderPreview(full, 0);
            overlays.renderPreview(full);
            t += 0.07;
        }
    });

    std::thread ui([&] {
        std::mt19937 rng(7);
        perf::QualityGovernor gov({}, static_cast<int>(presets.size()), 2);
        std::uint64_t n = 0;
        while (!stop) {
            const int idx = static_cast<int>(rng() % 36) - 2;   // -2..33
            switch (rng() % 14) {
                case 0: engine.switcher().setPreview(idx); break;
                case 1: engine.switcher().setProgram(idx); break;
                case 2: engine.switcher().cut(); break;
                case 3: engine.switcher().startDissolve(20 + static_cast<int>(rng() % 100)); break;
                case 4: engine.switcher().setTBarPosition((rng() % 101) / 100.f); break;
                case 5: {
                    const int slot = static_cast<int>(rng() % 20) - 2;
                    if (rng() % 2) engine.assignSlot(slot, std::make_shared<FakeLiveSource>("c", static_cast<unsigned>(rng())), "d", "D");
                    else engine.clearSlot(slot);
                    break;
                }
                case 6: engine.setPreviewQuality(presets[rng() % presets.size()].id); break;
                case 7: engine.setScene(static_cast<int>(rng() % 18) - 1, (rng() % 3) ? makeScene(rng) : nullptr); break;
                case 8: {
                    const int slot = static_cast<int>(rng() % 18) - 1;
                    auto cf = filters[rng() % filters.size()];
                    chroma::Settings s;
                    s.mode = static_cast<chroma::Mode>(rng() % 4);   // off / green / blue / ai
                    cf->setSettings(s);
                    engine.setSlotFilter(slot, (rng() % 4) ? cf : nullptr);
                    break;
                }
                case 9: {
                    auto c = overlay::defaultConfig((rng() % 2) ? "timer" : "qr");
                    c.qrText = "x";
                    const std::string id = overlays.upsert(c);
                    if (rng() % 2) overlays.remove(id);
                    break;
                }
                case 10: engine.bus().publish({"caption.text", {{"text", "legenda de teste " + std::to_string(n)}, {"final", (rng() % 2) ? "1" : "0"}}}); break;
                case 11: engine.setPreviewQualityIndex(gov.update({30.0, n, 30}, static_cast<double>(n))); break;
                case 12: (void)engine.snapshot(); (void)engine.slotInfo(static_cast<int>(rng() % 20) - 2); break;
                default: engine.setPreviewQualityIndex(static_cast<int>(rng() % 6) - 1); break;
            }
            ++n;
            if (n % 8 == 0) std::this_thread::sleep_for(1ms);
        }
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(stressMs()));
    stop = true;
    feeder.join();
    ui.join();
    sampler.stop();
    engine.stop();
    for (auto& f : filters) f->shutdown();
    EXPECT_GT(uiFrames.load(), 0);
    EXPECT_GT(engine.program().framesProduced(), 0u);
}

}  // namespace

TEST(StressCameraPreview, Engine1080p30) { runStress({1920, 1080, {30, 1}}); }
TEST(StressCameraPreview, Engine720p60) { runStress({1280, 720, {60, 1}}); }

// Every Source reachable from the switcher, rendered into every canvas size, with live cameras of every size.
TEST(StressCameraPreview, EverySourceEveryCanvasEveryCameraSize) {
    app::Engine engine({640, 360, {30, 1}});
    std::mt19937 rng(3);
    struct Fixed final : video::LiveSource {
        std::shared_ptr<const video::Frame> f;
        std::string n = "fixed";
        const std::string& name() const override { return n; }
        void render(video::Frame& out, std::uint64_t) const override { video::fitFrame(*f, out); }
        video::SourceStatus status() const override { return {}; }
    };
    std::vector<std::shared_ptr<const video::Frame>> frames;
    for (const Dim& d : kCamDims) {
        if (d.w * d.h > 2000000) continue;
        auto f = std::make_shared<video::Frame>();
        f->width = d.w; f->height = d.h; f->stride = d.w * 4;
        f->data.assign(static_cast<std::size_t>(f->stride) * d.h, static_cast<std::uint8_t>(rng()));
        frames.push_back(f);
    }
    for (std::size_t k = 0; k < frames.size(); ++k) {
        auto d = std::make_shared<Fixed>();
        d->f = frames[k];
        for (int slot = 0; slot < app::Engine::kSourceCount; ++slot) engine.assignSlot(slot, d, "id", "n");
        for (int sc = 0; sc < 4; ++sc) engine.setScene(sc, makeScene(rng));
        for (int i = 0; i < engine.switcher().sourceCount(); ++i)
            for (const Dim& cv : {Dim{1280, 720}, Dim{640, 360}, Dim{192, 108}, Dim{1, 1}, Dim{7, 3}}) {
                video::Frame out;
                video::prepareFrame(out, cv.w, cv.h);
                engine.switcher().source(i).render(out, 0);
            }
    }
    EXPECT_FALSE(engine.switcher().setPreview(32));
    EXPECT_FALSE(engine.switcher().setProgram(-1));
}

// Pixel converters / scalers with camera-like geometry on exact-size heap buffers.
TEST(StressCameraPreview, ConvertersAndScalersWithCameraSizes) {
    std::mt19937 rng(5);
    for (const Dim& d : kCamDims) {
        if (d.w <= 0 || d.h <= 0 || d.w * d.h > 3000000) continue;
        const int w = d.w, h = d.h;
        std::vector<std::uint8_t> yuy2(static_cast<std::size_t>(w) * 2 * h);   // exact: no slack
        for (auto& b : yuy2) b = static_cast<std::uint8_t>(rng());
        std::vector<std::uint8_t> bgra(static_cast<std::size_t>(w) * 4 * h);
        video::convertYuy2ToBgra(yuy2.data(), w, h, w * 2, bgra.data());
        video::convertUyvyToBgra(yuy2.data(), w, h, w * 2, bgra.data());
        std::vector<std::uint8_t> yp(static_cast<std::size_t>(w) * h), uv(static_cast<std::size_t>((w + 1) / 2) * 2 * ((h + 1) / 2));
        for (auto& b : yp) b = static_cast<std::uint8_t>(rng());
        for (auto& b : uv) b = static_cast<std::uint8_t>(rng());
        video::convertNv12ToBgra(yp.data(), w, uv.data(), (w + 1) / 2 * 2, w, h, bgra.data());

        video::Frame src;
        src.width = w; src.height = h; src.stride = w * 4; src.data = bgra;
        for (const Dim& c : {Dim{1920, 1080}, Dim{1280, 720}, Dim{640, 360}, Dim{192, 108}, Dim{3, 3}, Dim{1, 1}, Dim{4096, 2160}}) {
            video::Frame a, b;
            video::prepareFrame(a, c.w, c.h);
            video::fitFrame(src, a);
            video::downscaleBox(src, b, c.w, c.h);
            (void)perf::hashFrame(a);
            (void)perf::hashFrame(b);
        }
    }
    // degenerate sources never read out of bounds
    video::Frame bad, out;
    video::prepareFrame(out, 64, 36);
    for (const Dim& d : {Dim{0, 0}, Dim{2, 2}, Dim{-1, 5}, Dim{5, -1}}) {
        bad.width = d.w; bad.height = d.h; bad.stride = std::max(0, d.w) * 4;
        bad.data.assign(3, 0);   // too small for any size
        video::fitFrame(bad, out);
        video::downscaleBox(bad, out, 64, 36);
        (void)perf::hashFrame(bad);
    }
}
