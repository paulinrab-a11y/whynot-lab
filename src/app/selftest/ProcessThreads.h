#pragma once

namespace whynot::selftest
{

/** Quantas threads o processo tem agora (0 fora do Windows). Sem JUCE, para o windows.h não brigar com ele. */
int processThreadCount() noexcept;

/** Sobe a prioridade da thread atual, para o medidor rodar com a máquina cheia (nada fora do Windows). */
void raiseThisThreadPriority() noexcept;

} // namespace whynot::selftest
