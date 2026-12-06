#pragma once

// Separação de stems por IA (item 30 da pesquisa): a ponte para o demucs.cpp (MIT, Demucs v4 em C++ com Eigen).
// Fica fora do JUCE e fora do /W4: compila junto com o demucs.cpp na biblioteca whynot_demucs (CMakeLists.txt),
// só quando o código dele existe em external/demucs.cpp. Dono: frente Stems (extra-stems).

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace whynot::stems
{

/** As 4 partes na ordem do modelo HTDemucs de 4 fontes, cada uma com esquerda e direita a 44,1 kHz. */
using StemAudio = std::array<std::array<std::vector<float>, 2>, 4>;   // bateria, baixo, resto, voz

/** O progresso de 0 a 1; devolver false cancela (o trecho em andamento termina, os outros não começam). */
using Progress = std::function<bool (float)>;

constexpr int modelRate = 44100;

/** Separa o estéreo a 44,1 kHz. Volta vazio quando deu certo, "cancelado" se o Progress pediu, ou o erro.
    Divide a música em trechos com sobreposição e roda `workers` em paralelo (o modelo é um só, só leitura); cada
    trecho em andamento ocupa por volta de 1,3 GB de RAM. */
std::string demucsSeparate (const std::string& modelFile, const std::vector<float>& left, const std::vector<float>& right,
                            StemAudio& out, const Progress& progress, int workers);

} // namespace whynot::stems
