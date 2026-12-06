#include <chrono>
#include <thread>

#include "core/session/LiveSession.h"
#include "engine/rendering/OfflineRenderer.h"
#include "tests/TestHarness.h"
#include "tests/TestUtil.h"

using namespace atmos;
using namespace atmos::core;

TEST_CASE("session/rebuild at a new sample rate keeps settings and re-resamples the track") {
    LiveSession s(48000, 512);
    s.setBusGain(Bus::Atmosphere, 0.9f);
    s.setBusMuted(Bus::MicTransformed, true);
    s.setMasterGain(1.0f);
    s.setLimiterCeilingDb(0.0f);
    s.setMicEchoSeconds(0.2f);
    auto original = std::make_shared<const AudioClip>(test::makeImpulse(44100, 44100, 4410, 0.5f));
    REQUIRE(s.setTrack(original));
    CHECK(s.hasTrack());
    CHECK(s.engine().timelineLengthFrames() == 48000);

    CHECK(s.rebuildIfNeeded(44100, 512));
    CHECK(!s.rebuildIfNeeded(44100, 256)); // smaller block fits: no rebuild
    CHECK(s.sampleRate() == 44100);
    CHECK_NEAR(s.engine().busGain(Bus::Atmosphere), 0.9, 1e-6);
    CHECK(s.engine().busMuted(Bus::MicTransformed));
    CHECK_NEAR(s.engine().micTransform().echoSeconds.get(), 0.2, 1e-6);
    CHECK(s.engine().timelineLengthFrames() == 44100);

    AudioBuffer out;
    REQUIRE(renderOffline(s.engine(), {0, 44100, 512, {}}, out));
    CHECK_NEAR(out.channel(0)[4410], 0.5, 1e-4); // native rate again: impulse back at its own frame
}

TEST_CASE("session/prepared clip at a stale rate is re-prepared") {
    LiveSession s(48000, 512);
    auto original = std::make_shared<const AudioClip>(test::makeSine(44100, 4410, 440));
    auto stale = std::make_shared<const AudioClip>(test::makeSine(96000, 9600, 440));
    REQUIRE(s.setTrack(original, stale, 96000));
    CHECK(s.engine().timelineLengthFrames() == 4800);
    s.clearTrack();
    CHECK(!s.hasTrack());
    CHECK(!s.setTrack(nullptr));
}

TEST_CASE("session/song audition pins one song and restores the real weather resolver") {
    LiveSession s(48000, 512);
    DimensionManifest dimension;
    dimension.id = "viksen";
    dimension.name = "Viksen";
    WorldManifest day;
    day.id = "viksen/day";
    day.name = "Day";
    day.stems.emplace_back();
    day.stems.front().id = "synth";
    day.stems.front().file = "day.wav";
    auto storm = day;
    storm.id = "viksen/storm";
    storm.name = "Storm";
    storm.plays = WorldManifest::Plays::Storm;
    storm.stems.front().file = "storm.wav";
    storm.loopToSeconds = 22.0;
    storm.breathingLoop = BreathingLoop{20.0, 0.5, {"synth"}};
    dimension.songs = {day, storm};
    auto clip = std::make_shared<const AudioClip>(test::makeSine(48000, 24 * 48000, 220));
    auto decode = [&](const std::string&, double, std::string&) {
        return std::make_unique<ClipStemDecoder>(clip);
    };
    ConditionContext ctx;
    s.updateWorld(0.0, ctx);
    REQUIRE(s.loadDimension(dimension, decode));
    CHECK(s.worldStatus().songTitle == "Day");
    CHECK(!s.loadDimensionAudition(dimension, "no-such-song", decode));
    CHECK(s.worldStatus().songTitle == "Day");
    REQUIRE(s.loadDimensionAudition(dimension, "viksen/storm", decode));
    CHECK(s.worldStatus().id == "viksen");
    CHECK(s.worldStatus().songCount == 1);
    CHECK_NEAR(s.loopPreviewStart(15.0), 5.0, 1e-9);
    s.seekWorld(s.loopPreviewStart(15.0));
    s.startWorld(true);
    s.updateWorld(5.0, ctx);
    CHECK(s.worldStatus().songTitle == "Storm");
    CHECK(dimension.songs.size() == 2);         // No mutation of the normal catalog.
    REQUIRE(s.loadDimension(dimension, decode));
    CHECK(s.worldStatus().songTitle == "Day");
    ctx.storming = true;
    s.updateWorld(0.0, ctx);
    REQUIRE(s.loadDimension(dimension, decode));
    CHECK(s.worldStatus().songTitle == "Storm");
}

TEST_CASE("session/tail edit extends only its stem and keeps its source position after seek") {
    constexpr int rate = 48000;
    LiveSession s(rate, 512);
    s.setWorldSpatialEnabled(false);
    s.setMasterGain(1.0f);
    s.setBusGain(Bus::Music, 1.0f);
    DimensionManifest d;
    d.id = "tail";
    WorldManifest song;
    song.id = "tail/song";
    song.fadeSeconds = 0.0f;
    song.stems.emplace_back();
    auto& st = song.stems.front();
    st.id = "synth";
    st.file = "original";
    st.tailEditFile = "tail-edit";
    st.tailEditFromSeconds = 2.0;
    song.loopToSeconds = 3.0;
    d.songs = {song};
    auto a = std::make_shared<AudioClip>();
    a->sampleRate = rate;
    a->samples.setSize(2, rate * 5 / 2);
    auto edit = std::make_shared<AudioClip>();
    edit->sampleRate = rate;
    edit->samples.setSize(2, rate);
    for (int c = 0; c < 2; ++c) {
        std::fill_n(a->samples.channel(c), a->numFrames(), 0.13f);
        std::fill_n(edit->samples.channel(c), edit->numFrames(), 0.07f);
    }
    auto decode = [&](const std::string& file, double, std::string&) {
        return std::make_unique<ClipStemDecoder>(file == "original" ? a : edit);
    };
    REQUIRE(s.loadDimension(d, decode));
    CHECK_NEAR(s.loopPreviewStart(0.25), 2.75, 1e-9);
    s.seekWorld(2.60);   // Only the optional edit has audio here.
    s.startWorld(true);
    constexpr int blockSize = 512;
    std::vector<float> l(blockSize), r(blockSize);
    float* out[] = {l.data(), r.data()};
    for (int i = 0; i < 28; ++i) {
        for (int tries = 0; s.engine().worldPlayer().readableFrames() < blockSize && tries < 500; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        s.updateWorld(static_cast<double>(blockSize) / rate, {});
        s.engine().process(nullptr, 0, out, 2, blockSize);
    }
    CHECK_NEAR(s.worldStatus().lengthSeconds, 3.0, 1e-6);
    CHECK(s.worldStatus().positionSeconds > 2.8);
    CHECK_NEAR(test::peakOf(l.data(), blockSize), 0.07f, 0.012f);
}
