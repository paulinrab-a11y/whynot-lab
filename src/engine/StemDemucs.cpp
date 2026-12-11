// A ponte para o demucs.cpp (ver StemDemucs.h). Compila só na biblioteca whynot_demucs, com o Eigen e o /openmp.

#include "StemDemucs.h"

#include "model.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#ifdef _OPENMP
 #include <omp.h>   // no Mac o compilador da Apple não traz o OpenMP: o Eigen roda numa thread por bloco
#endif
#include <thread>

namespace whynot::stems
{

namespace
{
    struct Cancelled {};   // sai do meio de um trecho pelo callback de progresso (chamado fora das regiões OpenMP)

    constexpr int chunkSamples = 15 * modelRate;         // cada trecho: 15 s, mais a sobreposição dos dois lados
    constexpr int overlapSamples = modelRate * 3 / 2;    // 1,5 s de cada lado, cruzados em rampa

    std::mutex modelLock;
    std::string loadedFile;
    std::unique_ptr<demucscpp::demucs_model> loaded;     // fica carregado entre uma separação e outra

    const demucscpp::demucs_model* modelFor (const std::string& file, std::string& error)
    {
        std::lock_guard<std::mutex> sl (modelLock);

        if (loaded == nullptr || loadedFile != file)
        {
            auto m = std::make_unique<demucscpp::demucs_model>();

            if (! demucscpp::load_demucs_model (file, m.get()) || ! m->is_4sources)
            {
                error = "O modelo de separação não abriu (arquivo estragado ou de outro tipo).";
                return nullptr;
            }

            loaded = std::move (m);
            loadedFile = file;
        }

        return loaded.get();
    }
}

std::string demucsSeparate (const std::string& modelFile, const std::vector<float>& left, const std::vector<float>& right,
                            StemAudio& out, const Progress& progress, int maxWorkers)
{
    std::string error;
    const auto* model = modelFor (modelFile, error);

    if (model == nullptr)
        return error;

    const int total = (int) left.size();
    const int chunks = std::max (1, (total + chunkSamples - 1) / chunkSamples);
    const int hw = (int) std::max (1u, std::thread::hardware_concurrency());
    const int workers = std::clamp (maxWorkers, 1, std::min ({ 4, chunks, hw }));   // cada um com hw/workers threads do Eigen

    for (auto& stem : out)
        for (auto& ch : stem)
            ch.assign ((size_t) total, 0.0f);

    std::vector<float> weight ((size_t) total, 0.0f);
    std::vector<float> done ((size_t) chunks, 0.0f);
    std::atomic<int> next { 0 };
    std::atomic<bool> stop { false };
    std::mutex outLock;
    std::string failure;

    auto report = [&]   // com o outLock
    {
        float sum = 0.0f;

        for (auto d : done)
            sum += d;

        return progress (sum / (float) chunks);
    };

    auto work = [&]
    {
       #ifdef _OPENMP
        omp_set_num_threads (std::max (1, hw / workers));
       #endif

        for (int c = next++; c < chunks && ! stop; c = next++)
        {
            const int start = c * chunkSamples;
            const int from = std::max (0, start - overlapSamples);
            const int to = std::min (total, start + chunkSamples + overlapSamples);
            const int n = to - from;

            Eigen::MatrixXf audio (2, n);

            for (int i = 0; i < n; ++i)
            {
                audio (0, i) = left[(size_t) (from + i)];
                audio (1, i) = right[(size_t) (from + i)];
            }

            try
            {
                const auto result = demucscpp::demucs_inference (*model, audio, [&, c] (float p, const std::string&)
                {
                    bool keep;

                    {
                        std::lock_guard<std::mutex> sl (outLock);
                        done[(size_t) c] = std::clamp (p, 0.0f, 0.99f);
                        keep = report() && ! stop;
                    }

                    if (! keep)
                    {
                        stop = true;
                        throw Cancelled {};
                    }
                });

                std::lock_guard<std::mutex> sl (outLock);

                for (int i = 0; i < n; ++i)
                {
                    // rampa nas bordas que se sobrepõem a outro trecho; o começo e o fim da música ficam com peso 1
                    const int g = from + i;
                    float w = 1.0f;

                    if (from > 0 && i < 2 * overlapSamples)
                        w = std::min (w, (float) (i + 1) / (float) (2 * overlapSamples + 1));

                    if (to < total && n - i <= 2 * overlapSamples)
                        w = std::min (w, (float) (n - i) / (float) (2 * overlapSamples + 1));

                    weight[(size_t) g] += w;

                    for (int s = 0; s < 4; ++s)
                        for (int ch = 0; ch < 2; ++ch)
                            out[(size_t) s][(size_t) ch][(size_t) g] += w * result (s, ch, i);
                }

                done[(size_t) c] = 1.0f;
            }
            catch (const Cancelled&)
            {
                return;
            }
            catch (const std::exception& e)
            {
                std::lock_guard<std::mutex> sl (outLock);
                failure = std::string ("A separação falhou: ") + e.what();
                stop = true;
                return;
            }
        }
    };

    std::vector<std::thread> pool;

    for (int i = 1; i < workers; ++i)
        pool.emplace_back (work);

    work();

    for (auto& t : pool)
        t.join();

    if (! failure.empty())
        return failure;

    if (stop)
        return "cancelado";

    for (size_t i = 0; i < weight.size(); ++i)
        if (weight[i] > 0.0f)
            for (auto& stem : out)
                for (auto& ch : stem)
                    ch[i] /= weight[i];

    return {};
}

} // namespace whynot::stems
