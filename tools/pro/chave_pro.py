"""Chaves da WHYNOT Pro (Android). Só biblioteca padrão.

  python tools/pro/chave_pro.py gerar-par         # uma vez: cria a chave privada (fora do git) e mostra a pública
  python tools/pro/chave_pro.py assinar <e-mail>  # gera a chave Pro do comprador
  python tools/pro/chave_pro.py testar            # autoteste com um par descartável

A chave privada fica em %USERPROFILE%/.whynot-pro/chave-privada.json. Guarde uma cópia: sem ela não
dá para gerar chaves que o app aceite. A chave Pro é RSA sem padding sobre "WNLPRO1|<e-mail>" em hex,
conferida pelo app em src/common/ProKey.cpp (o código é aberto: a trava protege só o APK oficial).
"""
import json
import secrets
import sys
from pathlib import Path

PREFIXO = "WNLPRO1|"
BITS = 1024
E = 65537
ARQUIVO = Path.home() / ".whynot-pro" / "chave-privada.json"


def primo_provavel(n: int) -> bool:
    if n < 4:
        return n in (2, 3)
    for p in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        if n % p == 0:
            return n == p
    d, s = n - 1, 0
    while d % 2 == 0:
        d //= 2
        s += 1
    for _ in range(40):
        x = pow(secrets.randbelow(n - 3) + 2, d, n)
        if x in (1, n - 1):
            continue
        for _ in range(s - 1):
            x = pow(x, 2, n)
            if x == n - 1:
                break
        else:
            return False
    return True


def primo(bits: int) -> int:
    while True:
        c = secrets.randbits(bits) | (1 << (bits - 1)) | (1 << (bits - 2)) | 1
        if primo_provavel(c) and (c - 1) % E != 0:
            return c


def novo_par() -> dict:
    while True:
        p, q = primo(BITS // 2), primo(BITS // 2)
        n = p * q
        if p != q and n.bit_length() == BITS:
            return {"n": format(n, "x"), "d": format(pow(E, -1, (p - 1) * (q - 1)), "x")}


def assinar(email: str, par: dict) -> str:
    email = email.strip().lower()
    m = int.from_bytes((PREFIXO + email).encode("utf-8"), "big")
    n = int(par["n"], 16)
    if not email or "|" in email or m >= n:
        raise SystemExit("e-mail inválido ou longo demais")
    return format(pow(m, int(par["d"], 16), n), "x")


def conferir(chave: str, n_hex: str) -> str:
    """O mesmo que o app faz; devolve o e-mail ou ''."""
    try:
        m = pow(int(chave.strip(), 16), E, int(n_hex, 16))
        texto = m.to_bytes((m.bit_length() + 7) // 8, "big").decode("utf-8")
    except (ValueError, UnicodeDecodeError):
        return ""
    return texto[len(PREFIXO):] if texto.startswith(PREFIXO) else ""


def main() -> None:
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "gerar-par":
        if ARQUIVO.exists():
            raise SystemExit(f"já existe {ARQUIVO}: não sobrescrevo (as chaves vendidas deixariam de valer)")
        par = novo_par()
        ARQUIVO.parent.mkdir(parents=True, exist_ok=True)
        ARQUIVO.write_text(json.dumps(par), encoding="utf-8")
        print(f"chave privada em {ARQUIVO} (faça uma cópia de segurança)")
        print(f"pública (vai em src/common/ProKey.cpp): {par['n']}")
    elif cmd == "assinar" and len(sys.argv) == 3:
        print(assinar(sys.argv[2], json.loads(ARQUIVO.read_text(encoding="utf-8"))))
    elif cmd == "testar":
        par = novo_par()
        chave = assinar("Teste@WhyNot.com", par)
        assert conferir(chave, par["n"]) == "teste@whynot.com"
        assert conferir(chave[:-1] + ("0" if chave[-1] != "0" else "1"), par["n"]) == ""
        assert conferir("zz", par["n"]) == ""
        print("ok")
        print(f"par de teste n={par['n']}")
        print(f"chave de teste={chave}")
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
