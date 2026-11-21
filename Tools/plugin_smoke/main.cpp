// Headless smoke test for the JUCE plugin glue.
//
// It constructs the real AudioProcessor (no window), renders MIDI through the
// engine, checks that audio and voice activity appear, exercises MIDI routing
// modes, and round-trips plugin state. This is what catches "it builds but the
// plugin is silent / crashes on load" before a DAW is involved.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (!condition) {
    ++failures;
    std::printf("  FAIL: %s\n", what);
  }
}

float renderFor(AcnaPlaitboxAudioProcessor& processor,
                int blocks,
                int blockSize,
                juce::MidiBuffer firstBlockMidi = {}) {
  juce::AudioBuffer<float> buffer(2, blockSize);
  float peak = 0.0f;

  for (int block = 0; block < blocks; ++block) {
    buffer.clear();
    juce::MidiBuffer midi;
    if (block == 0) {
      midi = firstBlockMidi;
    }
    processor.processBlock(buffer, midi);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch) {
      const float* data = buffer.getReadPointer(ch);
      for (int i = 0; i < blockSize; ++i) {
        peak = std::max(peak, std::fabs(data[i]));
      }
    }
  }
  return peak;
}

}  // namespace

int main() {
  juce::ScopedJuceInitialiser_GUI juceInit;

  std::printf("ACNA PLAITBOX plugin smoke test\n");

  constexpr int kBlock = 256;
  constexpr double kRate = 48000.0;

  AcnaPlaitboxAudioProcessor processor;
  processor.setPlayConfigDetails(0, 2, kRate, kBlock);
  processor.prepareToPlay(kRate, kBlock);

  // The headless console target counts as a non-host context, so the engine
  // starts stopped. Take manual control for the deterministic MIDI tests.
  auto setGenerate = [&processor](bool on) {
    if (auto* parameter = processor.parameters().getParameter("generate")) {
      parameter->setValueNotifyingHost(on ? 1.0f : 0.0f);
    }
  };
  check(!processor.generator().running(), "engine does not auto-start");
  processor.setTransportPlaying(false);
  setGenerate(false);
  renderFor(processor, 4, kBlock);

  // ---- silence before any note -----------------------------------------
  {
    const float peak = renderFor(processor, 8, kBlock);
    check(peak < 1.0e-6f, "engine is silent with no notes");
  }

  // ---- round robin: a note produces audio and activates a voice ---------
  {
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    const float peak = renderFor(processor, 40, kBlock, midi);
    std::printf("  round-robin note peak: %.4f\n", peak);
    check(peak > 1.0e-3f, "note produces audio");
    check(processor.voices().activeVoiceCount() > 0, "a voice is active");
  }

  processor.panic();
  renderFor(processor, 300, kBlock);  // let tails retire (silence hold is 200 ms)

  // ---- per-channel routing ---------------------------------------------
  {
    processor.setMidiMode(0);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(3, 55, 0.8f), 0);
    renderFor(processor, 4, kBlock, midi);
    check(processor.voices().voice(2).active(), "channel 3 routes to voice 3");
    check(!processor.voices().voice(0).active(), "channel 3 does not use voice 1");
    processor.panic();
    renderFor(processor, 300, kBlock);
    processor.setMidiMode(1);
  }

  // ---- voice configuration and mute ------------------------------------
  {
    acna::VoiceConfig config = processor.voiceConfig(4);
    config.model = 7;
    config.pan = -0.5f;
    processor.setVoiceConfig(4, config);
    check(processor.voiceConfig(4).model == 7, "voice config round trip");

    processor.setVoiceMute(4, true);
    check(processor.voiceMute(4), "mute flag stored");
    processor.setVoiceMute(4, false);
    check(!processor.voiceMute(4), "unmute flag stored");
  }

  // ---- state round trip ------------------------------------------------
  {
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    check(state.getSize() > 0, "state is not empty");

    AcnaPlaitboxAudioProcessor restored;
    restored.setPlayConfigDetails(0, 2, kRate, kBlock);
    restored.prepareToPlay(kRate, kBlock);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));

    check(restored.voiceConfig(4).model == 7, "voice model restored");
    check(std::fabs(restored.voiceConfig(4).pan + 0.5f) < 1.0e-4f, "pan restored");
    check(restored.midiMode() == 1, "midi mode restored");

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.9f), 0);
    const float peak = renderFor(restored, 40, kBlock, midi);
    std::printf("  restored instance peak: %.4f\n", peak);
    check(peak > 1.0e-3f, "restored instance makes sound");
  }

  // ---- mono output layout ----------------------------------------------
  {
    AcnaPlaitboxAudioProcessor mono;
    mono.setPlayConfigDetails(0, 1, kRate, kBlock);
    mono.prepareToPlay(kRate, kBlock);
    juce::AudioBuffer<float> buffer(1, kBlock);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    mono.processBlock(buffer, midi);
    bool finite = true;
    for (int i = 0; i < kBlock; ++i) {
      finite = finite && std::isfinite(buffer.getReadPointer(0)[i]);
    }
    check(finite, "mono layout renders finite audio");
  }

  // ---- autonomous generation -------------------------------------------
  {
    setGenerate(true);
    processor.setTransportPlaying(true);
    const uint64_t before = processor.generator().notesEmitted();

    juce::AudioBuffer<float> buffer(2, kBlock);
    float peak = 0.0f;
    for (int block = 0; block < 400; ++block) {  // ~2.1 s
      buffer.clear();
      juce::MidiBuffer midi;
      processor.processBlock(buffer, midi);
      for (int ch = 0; ch < 2; ++ch) {
        const float* data = buffer.getReadPointer(ch);
        for (int i = 0; i < kBlock; ++i) {
          peak = std::max(peak, std::fabs(data[i]));
        }
      }
    }

    const uint64_t emitted = processor.generator().notesEmitted();
    std::printf("  generator: %llu notes, peak %.4f, bar %d\n",
                static_cast<unsigned long long>(emitted - before), peak,
                processor.generator().currentBar());
    check(emitted > before, "generator emits notes");
    check(peak > 1.0e-3f, "generator produces audio");
    check(processor.generator().currentBar() > 0, "generator advances bars");

    processor.setTransportPlaying(false);
    setGenerate(false);
    processor.panic();
    renderFor(processor, 300, kBlock);
  }

  // ---- randomisation ---------------------------------------------------
  {
    const acna::VoiceConfig before = processor.voiceConfig(3);
    processor.randomiseVoice(3, 1.0f);
    const acna::VoiceConfig after = processor.voiceConfig(3);
    std::printf("  randomise voice 4: harm %.2f -> %.2f, pan %.2f -> %.2f\n",
                before.harmonics, after.harmonics, before.pan, after.pan);
    check(after.model == before.model, "randomise keeps the model");
    check(after.role == before.role, "randomise keeps the role");
    check(after.harmonics >= 0.0f && after.harmonics <= 1.0f, "harmonics in range");
    check(after.pan >= -1.0f && after.pan <= 1.0f, "pan in range");
    check(after.harmonics != before.harmonics || after.pan != before.pan ||
              after.timbre != before.timbre,
          "randomise changes the sound");

    const uint32_t seedBefore = processor.generator().seed();
    processor.randomiseAll();
    check(processor.generator().seed() != seedBefore,
          "randomise all rolls a new seed");
    const acna::VoiceConfig voice0 = processor.voiceConfig(0);
    check(voice0.harmonics >= 0.0f && voice0.harmonics <= 1.0f,
          "all voices stay in range");
  }

  // ---- chronicle capture -----------------------------------------------
  {
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("acna_smoke_captures");
    temp.deleteRecursively();
    temp.createDirectory();
#if defined(_WIN32)
    _putenv_s("ACNA_CAPTURE_DIR", temp.getFullPathName().toRawUTF8());
#else
    setenv("ACNA_CAPTURE_DIR", temp.getFullPathName().toRawUTF8(), 1);
#endif

    AcnaPlaitboxAudioProcessor captureProcessor;
    captureProcessor.setPlayConfigDetails(0, 2, kRate, kBlock);
    captureProcessor.prepareToPlay(kRate, kBlock);
    if (auto* parameter = captureProcessor.parameters().getParameter("generate")) {
      parameter->setValueNotifyingHost(1.0f);
    }
    captureProcessor.setTransportPlaying(true);

    juce::AudioBuffer<float> buffer(2, kBlock);
    for (int block = 0; block < 300; ++block) {  // ~1.6 s of material
      buffer.clear();
      juce::MidiBuffer midi;
      captureProcessor.processBlock(buffer, midi);
    }

    const double buffered = captureProcessor.chronicle().bufferedSeconds();
    std::printf("  chronicle buffered: %.2f s\n", buffered);
    check(buffered > 0.5, "rolling buffer is filling");

    captureProcessor.captureMoment();

    int files = 0;
    for (int attempt = 0; attempt < 100 && files == 0; ++attempt) {
      juce::Thread::sleep(20);
      files = captureProcessor.captures().size();
    }
    check(files >= 1, "capture moment writes a file");
    if (files > 0) {
      const auto info = captureProcessor.captures().front();
      check(juce::File(juce::String(info.wavPath)).existsAsFile(),
            "capture wav exists");
      std::vector<uint8_t> state;
      check(captureProcessor.chronicle().loadState(info, state),
            "capture stores restorable state");
      check(!state.empty(), "capture state is not empty");
    }

    captureProcessor.setTransportPlaying(false);
    temp.deleteRecursively();
  }

  // ---- offline export ---------------------------------------------------
  {
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("acna_smoke_exports");
    temp.deleteRecursively();
    temp.createDirectory();
#if defined(_WIN32)
    _putenv_s("ACNA_EXPORT_DIR", temp.getFullPathName().toRawUTF8());
#else
    setenv("ACNA_EXPORT_DIR", temp.getFullPathName().toRawUTF8(), 1);
#endif

    AcnaPlaitboxAudioProcessor exporter;
    exporter.setPlayConfigDetails(0, 2, kRate, kBlock);
    exporter.prepareToPlay(kRate, kBlock);
    exporter.startExport(2, true, true, true, true, 1);

    int guard = 0;
    while (exporter.exportRunning() && guard++ < 3000) {
      juce::Thread::sleep(10);
    }
    const auto state = exporter.exportState();
    std::printf("  export: ok=%d seconds=%.1f midi=%d folder=%s\n",
                static_cast<int>(state.ok), state.seconds, state.midiNotes,
                state.folder.c_str());
    check(state.ok, "export completes");
    check(state.midiNotes > 0, "export writes midi notes");
    check(juce::File(juce::String(state.folder))
              .getChildFile("MASTER")
              .getChildFile("composition.wav")
              .existsAsFile(),
          "export writes a master wav");
    check(juce::File(juce::String(state.folder))
              .getChildFile("STEMS")
              .getChildFile("voice_01.wav")
              .existsAsFile(),
          "export writes stems");
    check(juce::File(juce::String(state.folder))
              .getChildFile("manifest.json")
              .existsAsFile(),
          "export writes a manifest");

    temp.deleteRecursively();
  }

  std::printf("-----------------------------\n");
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
