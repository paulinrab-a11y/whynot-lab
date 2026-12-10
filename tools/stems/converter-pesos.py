#!/usr/bin/env python
"""Converte os pesos oficiais do HTDemucs de 4 fontes (Meta) para o formato que o demucs.cpp lê.

Separação de stems da WHYNOT LAB (06/12). O formato é o do scripts/convert-pth-to-ggml.py do demucs.cpp (MIT):
o número mágico "dmc4" e, para cada tensor, as dimensões, o nome e os dados como vieram no checkpoint.
Diferença: não precisa do pacote demucs instalado. O checkpoint guarda a classe do modelo por nome (pickle);
aqui ela vira um objeto vazio, porque só o dicionário "state" interessa.

Uso (precisa do PyTorch):
    curl -L -o 955717e8-8726e21a.th https://dl.fbaipublicfiles.com/demucs/hybrid_transformer/955717e8-8726e21a.th
    python converter-pesos.py 955717e8-8726e21a.th ggml-model-htdemucs-4s-f16.bin
"""

import hashlib
import pickle
import struct
import sys

import torch


class _Vazio:
    def __init__(self, *a, **k):
        pass

    def __setstate__(self, state):
        pass


class _Unpickler(pickle.Unpickler):
    def find_class(self, module, name):
        if module.startswith("demucs"):
            return _Vazio
        return super().find_class(module, name)


class _Pickle:
    Unpickler = _Unpickler
    load = pickle.load


def main(origem, destino):
    dados = open(origem, "rb").read()
    print("sha256 de", origem, hashlib.sha256(dados).hexdigest())

    checkpoint = torch.load(origem, map_location="cpu", pickle_module=_Pickle, weights_only=False)
    estado = checkpoint["state"]

    with open(destino, "wb") as saida:
        saida.write(struct.pack("i", 0x646D6334))  # "dmc4": 4 fontes

        for nome, tensor in estado.items():
            dados = tensor.squeeze().numpy()
            nome_bytes = nome.encode("utf-8")
            saida.write(struct.pack("ii", len(dados.shape), len(nome_bytes)))

            for dim in dados.shape:
                saida.write(struct.pack("i", dim))

            saida.write(nome_bytes)
            dados.tofile(saida)

    print("sha256 de", destino, hashlib.sha256(open(destino, "rb").read()).hexdigest())


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)

    main(sys.argv[1], sys.argv[2])
