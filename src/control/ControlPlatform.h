#pragma once

// O pouco de Windows que a ponte de controle usa, sem JUCE (testável com `cl`): o aleatório do sistema para
// o token e a conferência de que o processo que abriu o app sem janela ainda existe.

#include <cstddef>
#include <cstdint>

namespace whynot::control
{

/** Bytes do gerador do sistema (BCryptGenRandom). false se o Windows não deu. */
bool secureRandomBytes (std::uint8_t* out, std::size_t size) noexcept;

/** O processo existe e ainda não saiu? */
bool isProcessAlive (std::uint32_t pid) noexcept;

std::uint32_t currentProcessId() noexcept;

/** Manda tudo pelo socket (o handle cru do JUCE), mesmo com ele em modo não bloqueante: no Windows, o
    read (..., false) do JUCE liga o FIONBIO no socket inteiro, e aí o send() devolve "would block" quando o
    buffer de envio enche (cliente lento). Espera dar para escrever, de 100 em 100 ms, enquanto stillOpen()
    for true. false se o socket deu erro ou foi fechado. */
template <typename StillOpen>
bool sendAll (int handle, const std::uint8_t* data, std::size_t size, StillOpen&& stillOpen);

/** Um passo do sendAll: espera até timeoutMs dar para escrever e manda o que couber.
    Devolve os bytes mandados, 0 se ainda não deu, -1 em erro. */
int sendSome (int handle, const std::uint8_t* data, int size, int timeoutMs) noexcept;

template <typename StillOpen>
bool sendAll (int handle, const std::uint8_t* data, std::size_t size, StillOpen&& stillOpen)
{
    while (size > 0)
    {
        if (! stillOpen())
            return false;

        const int sent = sendSome (handle, data, (int) (size < 65536 ? size : 65536), 100);

        if (sent < 0)
            return false;

        data += sent;
        size -= (std::size_t) sent;
    }

    return true;
}

} // namespace whynot::control
