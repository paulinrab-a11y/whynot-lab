#pragma once

namespace whynot::library
{

/** Memória física livre agora, em MB (-1 = não deu para saber). A fila de prévias espera quando falta:
    o render carrega os plugins do projeto uma segunda vez. */
int availableMemoryMB() noexcept;

/** Memória que este processo usa agora, em MB (Windows: os bytes privados; macOS: a residente; -1 = não deu para
    saber). O teste de carga mede com ela se abrir e fechar projetos vaza (12/12). */
int processMemoryMB() noexcept;

} // namespace whynot::library
