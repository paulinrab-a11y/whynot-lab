#pragma once

// Relógios de CPU do autoteste (22/12): medem o tempo que a thread (ou o processo) passou rodando, não o da parede.
// Com builds de outras sessões e a CPU em 100%, o Windows tira a thread da vez e o relógio da parede chegou a dar 3,7
// vezes mais; o de CPU, ~1,5 vez. (24/12) No Mac valem também o do processo e o da máquina; o
// da thread cai na parede. Fora dos dois, todos caem na parede (o da máquina, em 0).
// Cuidado: espera por trava, disco ou outra thread não conta aqui. Quem checa "não trava" mede os dois relógios.

namespace whynot::selftest
{

/** ms de CPU da thread que chama (ciclos da thread convertidos pelo TSC; precisão de microssegundos). */
double threadCpuMs();

/** ms de CPU de todas as threads do processo (resolução de ~16 ms: só para medidas de segundos). */
double processCpuMs();

/** ms de CPU ocupada da máquina inteira, somando os núcleos (23/12); 0 fora do Windows e do Mac. */
double machineBusyMs();

} // namespace whynot::selftest
