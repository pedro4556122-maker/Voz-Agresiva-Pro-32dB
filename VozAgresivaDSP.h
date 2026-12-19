#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <atomic>

class VozAgresivaDSP
{
public:
    static constexpr int fftOrder = 11; // 2048
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int numBins = fftSize / 2 + 1;
    static constexpr int hopSize = fftSize / 4; // 512

    VozAgresivaDSP()
        : forwardFFT(fftOrder),
          window(fftSize, juce::dsp::WindowingFunction<float>::hann)
    {
    }

    void prepare(double sampleRate, int samplesPerBlock, int numChannels)
    {
        sr = sampleRate;
        channels = std::max(1, numChannels);

        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(samplesPerBlock), static_cast<juce::uint32>(channels) };

        hpf.prepare(spec);
        sibilanceDetector.prepare(spec);
        deEsserCut.prepare(spec);
        compEnv.assign(channels, 0.0f);
        deEsserEnv.assign(channels, 0.0f);

        limiter.prepare(spec);
        limiter.setThreshold(-0.9f);
        limiter.setRelease(25.0f);

        channelStates.resize(channels);
        for (auto& st : channelStates)
            st.reset();

        prevSample.fill(0.0f);
        currentDeEssDb = 0.0f;
        currentCrackleRedDb = 0.0f;
        currentCompRedDb = 0.0f;

        updateStaticFilters(105.0f, 6500.0f);
    }

    void triggerLearnNoise() { learnRequested.store(true); }
    void triggerClearNoise() { clearRequested.store(true); }

    void updateStaticFilters(float hpfHz, float sibilanceHz)
    {
        if (sr <= 0.0) return;
        *hpf.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass(
            sr, juce::jlimit(40.0f, 260.0f, hpfHz), 0.78f);
        *sibilanceDetector.state = *juce::dsp::IIR::Coefficients<float>::makeBandPass(
            sr, juce::jlimit(3800.0f, 11500.0f, sibilanceHz), 2.2f);
    }

    void process(juce::AudioBuffer<float>& buffer,
                 float hpfHz,
                 float sibilanceHz,
                 float deEssThreshDb,
                 float deEssMaxDb,
                 float crackleAmtPct,
                 float distortionCleanPct,
                 float compDrivePct,
                 float compReleaseMs,
                 float outGainDb)
    {
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0) return;

        updateStaticFilters(hpfHz, sibilanceHz);

        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> ctx(block);

        // 1. Corte de graves/retumbo
        hpf.process(ctx);

        // 2. De-esser agresivo de ataque instantáneo (0.4 ms) hasta 32 dB
        detectBuffer.setSize(numChannels, numSamples, false, false, true);
        for (int ch = 0; ch < numChannels; ++ch)
            detectBuffer.copyFrom(ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> detBlock(detectBuffer);
        juce::dsp::ProcessContextReplacing<float> detCtx(detBlock);
        sibilanceDetector.process(detCtx);

        const float deEssAtk = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.0004f));
        const float deEssRel = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.032f));
        const float maxCut = juce::jlimit(0.0f, 32.0f, std::abs(deEssMaxDb));

        float maxDeEssSampleDb = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            float sMag = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                sMag = std::max(sMag, std::abs(detectBuffer.getSample(ch, i)));

            float& env = deEsserEnv[0];
            env += (sMag - env) * (sMag > env ? deEssAtk : deEssRel);

            float db = juce::Decibels::gainToDecibels(env + 1e-6f);
            float over = std::max(0.0f, db - deEssThreshDb);
            float cutDb = std::min(maxCut, over * 2.2f);
            maxDeEssSampleDb = std::max(maxDeEssSampleDb, cutDb);

            float gain = juce::Decibels::decibelsToGain(-cutDb);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float dry = buffer.getSample(ch, i);
                float sib = detectBuffer.getSample(ch, i);
                float out = dry - sib * (1.0f - gain);
                buffer.setSample(ch, i, out);
            }
        }
        currentDeEssDb = currentDeEssDb * 0.7f + (-maxDeEssSampleDb) * 0.3f;

        // 3. Eliminador de fritura (FFT espectral agresivo) + supresor de distorsión/clics
        const bool doLearn = learnRequested.exchange(false);
        const bool doClear = clearRequested.exchange(false);
        const float crackleAmt = juce::jlimit(0.0f, 1.0f, crackleAmtPct * 0.01f);
        const float distCleanAmt = juce::jlimit(0.0f, 1.0f, distortionCleanPct * 0.01f);

        float redSum = 0.0f;
        int redFrames = 0;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& st = channelStates[ch % static_cast<int>(channelStates.size())];
            if (doClear) st.clearProfile();

            float* data = buffer.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
            {
                st.inputFifo[st.fifoWritePos] = data[i];
                st.fifoWritePos = (st.fifoWritePos + 1) % fftSize;
                st.samplesSinceHop++;

                if (st.samplesSinceHop >= hopSize)
                {
                    st.samplesSinceHop = 0;
                    processSpectralFrame(st, crackleAmt, doLearn, redSum, redFrames);
                }

                float s = st.outputAccum[st.accumReadPos] * 1.5f;
                st.outputAccum[st.accumReadPos] = 0.0f;
                st.accumReadPos = (st.accumReadPos + 1) % fftSize;

                float& prev = prevSample[ch % 2];
                float diff = std::abs(s - prev);
                if (distCleanAmt > 0.001f && diff > 0.28f)
                {
                    float att = 1.0f - distCleanAmt * juce::jlimit(0.0f, 0.85f, (diff - 0.28f) * 1.8f);
                    s = prev + (s - prev) * att;
                }
                prev = s;

                data[i] = s;
            }
        }

        if (redFrames > 0)
            currentCrackleRedDb = currentCrackleRedDb * 0.75f + (redSum / static_cast<float>(redFrames)) * 0.25f;

        // 4. Nivelador / Compresor de ataque agresivo (0.6 ms)
        const float compDrive = juce::jlimit(0.0f, 1.0f, compDrivePct * 0.01f);
        const float atk = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.0006f));
        const float rel = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * (std::max(15.0f, compReleaseMs) * 0.001f)));
        const float thresh = juce::jmap(compDrive, 0.0f, 1.0f, 0.45f, 0.08f);

        float maxCompDb = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                peak = std::max(peak, std::abs(buffer.getSample(ch, i)));

            float& env = compEnv[0];
            env += (peak - env) * (peak > env ? atk : rel);

            float gain = 1.0f;
            if (env > thresh && compDrive > 0.001f)
            {
                float over = env - thresh;
                float ratio = 2.0f + compDrive * 10.0f;
                float compressedOver = over / ratio;
                gain = (thresh + compressedOver) / std::max(env, 1e-6f);
                gain = juce::jlimit(0.15f, 1.0f, gain);
            }

            float redDb = -juce::Decibels::gainToDecibels(gain);
            maxCompDb = std::max(maxCompDb, redDb);

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.setSample(ch, i, buffer.getSample(ch, i) * gain);
        }
        currentCompRedDb = currentCompRedDb * 0.7f + (-maxCompDb) * 0.3f;

        // 5. Ganancia de salida + limitador
        buffer.applyGain(juce::Decibels::decibelsToGain(outGainDb));
        limiter.process(ctx);
    }

    float getDeEssDb() const noexcept { return currentDeEssDb; }
    float getCrackleDb() const noexcept { return currentCrackleRedDb; }
    float getCompDb() const noexcept { return currentCompRedDb; }
    bool hasProfile() const noexcept { return !channelStates.empty() && channelStates[0].profileFrames > 0; }

private:
    struct ChannelState
    {
        std::array<float, fftSize> inputFifo{};
        std::array<float, fftSize * 2> fftData{};
        std::array<float, fftSize> outputAccum{};
        std::array<float, numBins> noiseMag{};
        std::array<float, numBins> prevGain{};
        std::array<float, numBins> smoothedMag{};

        int fifoWritePos = 0;
        int accumReadPos = 0;
        int samplesSinceHop = 0;
        int profileFrames = 0;

        void reset()
        {
            inputFifo.fill(0.0f);
            fftData.fill(0.0f);
            outputAccum.fill(0.0f);
            smoothedMag.fill(0.0f);
            prevGain.fill(1.0f);
            fifoWritePos = 0;
            accumReadPos = 0;
            samplesSinceHop = 0;
            clearProfile();
        }

        void clearProfile()
        {
            noiseMag.fill(1e-6f);
            profileFrames = 0;
        }
    };

    void processSpectralFrame(ChannelState& st, float crackleAmt, bool captureNoise, float& redSum, int& redFrames)
    {
        for (int i = 0; i < fftSize; ++i)
            st.fftData[i] = st.inputFifo[(st.fifoWritePos + i) % fftSize];
        std::fill(st.fftData.begin() + fftSize, st.fftData.end(), 0.0f);

        window.multiplyWithWindowingTable(st.fftData.data(), fftSize);
        forwardFFT.performRealOnlyForwardTransform(st.fftData.data(), true);

        const float binHz = static_cast<float>(sr) / static_cast<float>(fftSize);
        float vocalSum = 0.0f;
        int vocalCount = 0;
        for (int b = 1; b < numBins; ++b)
        {
            float hz = b * binHz;
            if (hz >= 180.0f && hz <= 3800.0f)
            {
                float re = st.fftData[2 * b];
                float im = st.fftData[2 * b + 1];
                vocalSum += std::sqrt(re * re + im * im);
                vocalCount++;
            }
        }
        const bool voiceActive = (vocalCount > 0 ? vocalSum / vocalCount : 0.0f) > 0.015f;

        float avgGain = 1.0f;
        for (int b = 0; b < numBins; ++b)
        {
            float hz = b * binHz;
            float re = st.fftData[2 * b];
            float im = st.fftData[2 * b + 1];
            float mag = std::sqrt(re * re + im * im) + 1e-9f;

            st.smoothedMag[b] = st.smoothedMag[b] * 0.55f + mag * 0.45f;

            if (captureNoise)
            {
                float alpha = st.profileFrames == 0 ? 1.0f : 0.25f;
                st.noiseMag[b] = st.noiseMag[b] * (1.0f - alpha) + mag * alpha;
            }
            else if (!voiceActive)
            {
                float alpha = st.profileFrames < 10 ? 0.22f : 0.02f;
                st.noiseMag[b] = std::min(st.noiseMag[b] * (1.0f - alpha) + mag * alpha, st.noiseMag[b] * 1.15f + 1e-7f);
            }

            float bandBoost = hz > 4500.0f ? 1.35f : 1.0f;
            float overSub = (1.15f + crackleAmt * 2.9f) * bandBoost;
            float clean = std::max(0.0f, st.smoothedMag[b] - overSub * st.noiseMag[b]);
            float floorGain = voiceActive ? 0.08f : 0.01f;
            float targetGain = juce::jlimit(floorGain, 1.0f, clean / st.smoothedMag[b]);

            float g = st.prevGain[b] * 0.55f + targetGain * 0.45f;
            st.prevGain[b] = g;

            st.fftData[2 * b] = re * g;
            st.fftData[2 * b + 1] = im * g;
            avgGain += g;
        }

        if (captureNoise || !voiceActive)
            st.profileFrames = std::min(st.profileFrames + 1, 64);

        avgGain /= static_cast<float>(numBins);
        redSum += juce::Decibels::gainToDecibels(juce::jlimit(0.0001f, 1.0f, avgGain));
        redFrames++;

        forwardFFT.performRealOnlyInverseTransform(st.fftData.data());
        window.multiplyWithWindowingTable(st.fftData.data(), fftSize);

        for (int i = 0; i < fftSize; ++i)
            st.outputAccum[(st.accumReadPos + i) % fftSize] += st.fftData[i];
    }

    double sr = 48000.0;
    int channels = 2;
    float currentDeEssDb = 0.0f;
    float currentCrackleRedDb = 0.0f;
    float currentCompRedDb = 0.0f;

    std::vector<float> compEnv;
    std::vector<float> deEsserEnv;
    std::array<float, 2> prevSample{ 0.0f, 0.0f };

    juce::dsp::FFT forwardFFT;
    juce::dsp::WindowingFunction<float> window;
    std::vector<ChannelState> channelStates;
    juce::AudioBuffer<float> detectBuffer;

    std::atomic<bool> learnRequested{ false };
    std::atomic<bool> clearRequested{ false };

    using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    Filter hpf, sibilanceDetector, deEsserCut;
    juce::dsp::Limiter<float> limiter;
};
