#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>

namespace whynot::record
{

/** O gravador de entrada sempre ligado (07/12, docs/fl-x-whynot-2026-12.md item 3; o "audio logger" do FL 26.1):
    os últimos minutos da entrada escolhida ficam numa memória circular, para salvar o que acabou de ser cantado
    sem ter apertado gravar.

    Um escritor só (a thread de áudio, write) e leitores na thread de mensagem (snapshot). A memória é alocada uma vez,
    no primeiro enable, antes de `on` virar true (release); o escritor só toca nela depois de ler `on` (acquire), e ela
    nunca muda de tamanho nem é liberada enquanto o objeto existe. O leitor confere `written` antes e depois de copiar
    e descarta o começo que o escritor alcançou durante a cópia. */
class InputLogger
{
public:
    static constexpr int maxChannels = 2;

    /** Liga (thread de mensagem). A primeira vez aloca `seconds` na taxa dada; as seguintes só religam e zeram. */
    void enable (double seconds, double sampleRate)
    {
        if (data == nullptr)
        {
            rate = juce::jmax (8000.0, sampleRate);
            capacity = juce::jmax ((int64_t) 1024, (int64_t) std::llround (juce::jlimit (5.0, 600.0, seconds) * rate));
            data = std::make_unique<float[]> ((size_t) (capacity * maxChannels));
        }

        resetRequested.store (true, std::memory_order_release);
        on.store (true, std::memory_order_release);
    }

    void disable() noexcept                     { on.store (false, std::memory_order_release); }
    bool isOn() const noexcept                  { return on.load (std::memory_order_acquire); }

    /** A placa (re)começou (thread da placa): o que estava na memória é de outro relógio e de outra taxa. */
    void deviceRestarted (double sampleRate) noexcept
    {
        newRate.store (sampleRate, std::memory_order_relaxed);
        resetRequested.store (true, std::memory_order_release);
    }

    double sampleRate() const noexcept
    {
        const double live = liveRate.load (std::memory_order_acquire);
        return live > 0.0 ? live : rate;
    }

    double capacitySeconds() const noexcept     { return data == nullptr ? 0.0 : (double) capacity / sampleRate(); }

    /** Quantos segundos já há para salvar (no máximo a capacidade menos a folga). */
    double availableSeconds() const noexcept
    {
        const auto end = written.load (std::memory_order_acquire);
        return data == nullptr ? 0.0 : (double) juce::jmin (end, capacity - margin()) / sampleRate();
    }

    /** Thread de áudio: copia o bloco da entrada (first, count canais; mono vai igual para os dois). */
    void write (const float* const* channels, int numChannels, int first, int count, int numSamples) noexcept
    {
        if (! on.load (std::memory_order_acquire) || numSamples <= 0)
            return;

        if (resetRequested.exchange (false, std::memory_order_acq_rel))
        {
            if (const double r = newRate.exchange (0.0, std::memory_order_relaxed); r > 0.0)
                liveRate.store (r, std::memory_order_release);

            written.store (0, std::memory_order_release);
        }

        count = juce::jlimit (1, maxChannels, count);
        usedChannels.store (count, std::memory_order_relaxed);
        const auto start = written.load (std::memory_order_relaxed);

        for (int ch = 0; ch < maxChannels; ++ch)
        {
            const int source = first + juce::jmin (ch, count - 1);
            const float* src = channels != nullptr && source >= 0 && source < numChannels ? channels[source] : nullptr;
            float* dest = data.get() + (size_t) ch * (size_t) capacity;
            int64_t pos = start % capacity;

            for (int done = 0; done < numSamples;)
            {
                const int n = (int) juce::jmin ((int64_t) (numSamples - done), capacity - pos);

                if (src != nullptr) std::copy (src + done, src + done + n, dest + pos);
                else                std::fill (dest + pos, dest + pos + n, 0.0f);   // canal que a placa não tem: silêncio

                done += n;
                pos = 0;
            }
        }

        written.store (start + numSamples, std::memory_order_release);
    }

    /** Thread de mensagem: os últimos `seconds` (ou o que houver). Vazio se nada foi gravado desde que ligou. */
    juce::AudioBuffer<float> snapshot (double seconds) const
    {
        if (data == nullptr)
            return {};

        const auto end = written.load (std::memory_order_acquire);
        const auto wanted = (int64_t) std::llround (juce::jmax (0.0, seconds) * sampleRate());
        const auto frames = juce::jmin (wanted, end, capacity - margin());

        if (frames <= 0)
            return {};

        const int channels = usedChannels.load (std::memory_order_relaxed);
        juce::AudioBuffer<float> out (channels, (int) frames);
        const auto start = end - frames;

        for (int ch = 0; ch < channels; ++ch)
        {
            const float* src = data.get() + (size_t) ch * (size_t) capacity;
            float* dest = out.getWritePointer (ch);
            int64_t pos = start % capacity;

            for (int64_t done = 0; done < frames;)
            {
                const auto n = juce::jmin (frames - done, capacity - pos);
                std::copy (src + pos, src + pos + n, dest + done);
                done += n;
                pos = 0;
            }
        }

        // o escritor andou durante a cópia: o que ele já sobrescreveu sai do começo; zerado no meio: nada vale
        const auto after = written.load (std::memory_order_acquire);

        if (after < end)
            return {};

        if (const auto overwritten = after - capacity - start; overwritten > 0)
        {
            if (overwritten >= frames)
                return {};

            juce::AudioBuffer<float> trimmed (channels, (int) (frames - overwritten));

            for (int ch = 0; ch < channels; ++ch)
                trimmed.copyFrom (ch, 0, out, ch, (int) overwritten, trimmed.getNumSamples());

            return trimmed;
        }

        return out;
    }

private:
    int64_t margin() const noexcept   { return juce::jmin (capacity / 4, (int64_t) std::llround (sampleRate())); }   // 1 s de folga para o escritor

    std::unique_ptr<float[]> data;   // canal 0 inteiro, depois o canal 1
    int64_t capacity = 0;            // amostras por canal
    double rate = 48000.0;           // a taxa da alocação (vale até a placa dizer a dela)

    std::atomic<bool> on { false }, resetRequested { false };
    std::atomic<double> newRate { 0.0 }, liveRate { 0.0 };
    std::atomic<int64_t> written { 0 };   // amostras escritas desde o último reset (só cresce)
    std::atomic<int> usedChannels { 1 };
};

} // namespace whynot::record
