# Correções no Tracktion Engine, aplicadas na configuração (o submódulo continua o mesmo repositório e o mesmo
# commit). Cada correção troca um trecho exato por outro: se o trecho novo já está lá, não mexe; se nem o velho nem
# o novo estão, para com erro, porque o Tracktion mudou e a correção precisa ser revista. Texto de uma linha só,
# então tanto faz o fim de linha (CRLF ou LF). Avisado em tools/portatil/AVISOS-DE-TERCEIROS.txt (licença).
#
# A data do arquivo: numa pasta já configurada, a segunda configuração não regrava, e nada recompila. No CI com
# cache, não: o checkout traz o arquivo original, o datas-do-cache.ps1 devolve a ele a data antiga (o conteúdo é o
# do git) e aqui ele é regravado com a data de agora, então o tracktion_engine recompila a cada run com cache.
#
# O git status mostra o submódulo modificado (" M external/tracktion_engine"): é esta correção. Antes de trocar o
# commit do Tracktion, desfaça-a (docs/como-rodar.md, seção 2c).
#
# Anotado, sem mexer (25/12): o mesmo descarte do primeiro bloco em tracktion_NodeRenderContext.cpp:359 quando o
# render inteiro tem menos de 512 amostras, e o mesmo erro de data.offset em tracktion_ClipEffects.cpp:569 e 598
# (efeitos de clipe do Tracktion, que a WHYNOT não usa).

function(whynot_patch_tracktion file old new why)
    set(path "${CMAKE_SOURCE_DIR}/external/tracktion_engine/${file}")

    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "Correção do Tracktion: não achei ${file} (o submódulo foi baixado?)")
    endif()

    file(READ "${path}" text)
    string(FIND "${text}" "${new}" hasNew)

    if(NOT hasNew EQUAL -1)
        message(STATUS "Tracktion: ${why} (já aplicada)")
        return()
    endif()

    string(FIND "${text}" "${old}" first)
    string(FIND "${text}" "${old}" last REVERSE)

    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "Correção do Tracktion: o trecho de ${file} mudou (achei ${first}/${last}). "
                            "Reveja a correção \"${why}\" em cmake/TracktionPatches.cmake.")
    endif()

    string(REPLACE "${old}" "${new}" text "${text}")
    file(WRITE "${path}" "${text}")
    message(STATUS "Tracktion: ${why} (aplicada agora)")
endfunction()

# (25/12) Exportar com latência que não é múltiplo do bloco: o primeiro bloco descarta a latência pela vista
# (getFrameRange guarda o começo em data.offset), mas o writeAudioBlock montava o buffer só com data.channels e
# gravava o começo do bloco em vez do resto. O som do primeiro bloco saía atrasado pela latência inteira (o kick no
# zero com um synth de 38 amostras) e a emenda com o segundo bloco pulava L amostras.
whynot_patch_tracktion(
    "modules/tracktion_engine/playback/graph/tracktion_NodeRenderContext.cpp"
    "juce::AudioBuffer<float> buffer (block.data.channels, numOutputChans, blockSizeSamples);"
    "juce::AudioBuffer<float> buffer (block.data.channels, numOutputChans, (int) block.data.offset, blockSizeSamples);"
    "o primeiro bloco do render respeita a latência descontada")
