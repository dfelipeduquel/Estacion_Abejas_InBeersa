#!/usr/bin/env python3
"""
ota_tool.py - Llaves, paquete .bee firmado y subida OTA para la estación InBeersa.

Requiere:  pip install cryptography

Subcomandos:
  chequeo      Lista de verificación previa (secretos, llaves, binario, estación). No imprime ningún secreto.
  secretos     Genera y escribe en include/secrets.h las credenciales OTA que falten (las muestra UNA vez).
  estado       Muestra /api/info de la estación (versión, slot, estado de la imagen, seq).
  keygen       Genera el par ECDSA P-256 (privada cifrada FUERA del repo) y escribe include/ota_pubkey.h.
  empaquetar   firmware.bin  ->  InBeersa-<versión>.bee  (cabecera firmada + firmware; un solo archivo).
  verificar    Comprueba un .bee (formato, identidad, hash y firma) contra include/ota_pubkey.h.
  subir        Empaqueta (o usa --bee) y sube por HTTP al AP (POST /api/ota); verifica la versión nueva.

Formato .bee v1 (big-endian; ver include/ota.h):
  0 "BEE1" | 4 formato u16 | 6 reservado u16 | 8 proyecto[16] | 24 placa[16] | 40 versión[16] |
  56 seq u32 | 60 tamaño u32 | 64 sha256(payload)[32] | 96 firma r||s [64] | 160 payload (firmware.bin)
  Firma = ECDSA-P256 sobre SHA-256(bytes 0..95). seq = marca de tiempo UNIX (estrictamente creciente).

Secretos: nunca por argumento. Usuario/clave del panel: variables INBEERSA_OTA_USER / INBEERSA_OTA_PASS si existen; si no,
se leen de include/secrets.h (SECRET_OTA_USER / SECRET_OTA_PASS, y SECRET_AP_PASS si la OTA no tiene la suya); si no, se piden.
Passphrase de la llave privada: INBEERSA_OTA_KEY_PASS o prompt.

Ejemplos (PowerShell):
  python tools/ota_tool.py secretos
  python tools/ota_tool.py keygen
  python tools/ota_tool.py chequeo
  python tools/ota_tool.py subir
"""
import argparse
import base64
import getpass
import hashlib
import json
import os
import re
import secrets as _secrets
import stat
import sys
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

try:
    from cryptography.exceptions import InvalidSignature
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec, utils
except ImportError:  # pragma: no cover
    sys.exit("[ERROR] Falta la biblioteca 'cryptography'. Instale con:  pip install cryptography")

RAIZ_REPO = Path(__file__).resolve().parent.parent
RUTA_BIN_DEFECTO = RAIZ_REPO / ".pio" / "build" / "esp32dev" / "firmware.bin"
RUTA_CLAVE_DEFECTO = Path.home() / ".inbeersa" / "ota_signing_key.pem"
RUTA_PUBKEY_H = RAIZ_REPO / "include" / "ota_pubkey.h"
RUTA_OTA_H = RAIZ_REPO / "include" / "ota.h"
RUTA_SECRETS_H = RAIZ_REPO / "include" / "secrets.h"
RUTA_CONFIG_H = RAIZ_REPO / "include" / "config_pins.h"
CABECERA_CSRF = {"X-Requested-With": "InBeersa"}

MAGIC = b"BEE1"
FORMATO = 1
TAM_FIRMADO = 96
TAM_CABECERA = 160


def definicion_ota_h(nombre: str) -> str:
    """Lee un #define "valor" de include/ota.h (fuente única de verdad con el firmware)."""
    m = re.search(rf'#define\s+{nombre}\s+"([^"]+)"', RUTA_OTA_H.read_text(encoding="utf-8"))
    if not m:
        sys.exit(f"[ERROR] No se encontró {nombre} en {RUTA_OTA_H}.")
    return m.group(1)


# ----------------------------------------------------------------------------- secretos (secrets.h)
ALFABETO_CLAVE = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789"  # sin 0/O/1/l/I (se teclea en el celular)


def leer_define(texto: str, nombre: str):
    """Valor de un `#define NOMBRE "valor"` activo (no comentado) o None."""
    m = re.search(rf'^[ \t]*#define[ \t]+{nombre}[ \t]+"((?:[^"\\\n]|\\.)*)"', texto, re.MULTILINE)
    return m.group(1).replace('\\"', '"').replace("\\\\", "\\") if m else None


def generar_clave(grupos: int = 4, largo: int = 5) -> str:
    """Clave aleatoria criptográfica legible: p. ej. Xk7Rp-9mWqA-... (~100 bits con 4x5)."""
    return "-".join("".join(_secrets.choice(ALFABETO_CLAVE) for _ in range(largo)) for _ in range(grupos))


def texto_secrets(ruta: Path = None) -> str:
    ruta = ruta or RUTA_SECRETS_H
    return ruta.read_text(encoding="utf-8") if ruta.is_file() else ""


def cmd_secretos(a) -> int:
    ruta = Path(a.archivo) if a.archivo else RUTA_SECRETS_H
    if not ruta.is_file():
        sys.exit(f"[ERROR] No existe {ruta}. Cree el archivo desde la plantilla (copy include\\secrets.h.example "
                 "include\\secrets.h), complete su Wi-Fi/Ubidots y vuelva a ejecutar este comando.")
    texto = ruta.read_text(encoding="utf-8")
    nuevos, mostrar = [], []

    if leer_define(texto, "SECRET_OTA_USER") is None:
        nuevos.append('#define SECRET_OTA_USER        "inbeersa"')
        mostrar.append(("SECRET_OTA_USER", "inbeersa"))
    if leer_define(texto, "SECRET_OTA_PASS") is None:
        clave = generar_clave()
        nuevos.append(f'#define SECRET_OTA_PASS        "{clave}"')
        mostrar.append(("SECRET_OTA_PASS", clave))

    if nuevos:
        bloque = "\n// Administración remota y OTA (generado por tools/ota_tool.py secretos)\n" + "\n".join(nuevos) + "\n\n"
        i = texto.rfind("#endif")  # insertar dentro del include-guard, antes del último #endif
        if "#ifndef SECRETS_H" in texto and i != -1:
            texto = texto[:i] + bloque.lstrip("\n") + texto[i:]
        else:
            texto = texto.rstrip("\n") + "\n" + bloque
        ruta.write_text(texto, encoding="utf-8")
        print(f"[OK] Se añadieron {len(nuevos)} definición(es) a {ruta}:")
        for nombre, valor in mostrar:
            print(f"     {nombre} = {valor}")
        print("     ANOTE ESTOS VALORES AHORA en su gestor de contraseñas (esta es la única vez que se muestran).")
    else:
        print(f"[OK] {ruta} ya define SECRET_OTA_USER y SECRET_OTA_PASS; no se modificó nada.")

    ap = leer_define(texto, "SECRET_AP_PASS")
    if ap is None:
        print("[FALTA] SECRET_AP_PASS no está definido: defínalo a mano (frase de 12 a 63 caracteres).")
    else:
        estado = "OK" if 12 <= len(ap) <= 63 else ("AVISO: menos de 12" if 8 <= len(ap) < 12 else "ERROR: fuera de 8..63")
        print(f"[{'OK' if estado == 'OK' else 'AVISO'}] SECRET_AP_PASS tiene {len(ap)} caracteres ({estado}).")
        if ap == leer_define(texto, "SECRET_OTA_PASS"):
            print("[AVISO] La clave OTA es igual a la del AP: cámbiela por una distinta.")
    if a.sugerir_ap:
        print(f"[SUGERENCIA] Clave nueva para SECRET_AP_PASS (péguela usted a mano en secrets.h): {generar_clave(4, 5)}")
    return 0


def credenciales_panel():
    """Usuario/clave del panel: entorno -> secrets.h (OTA, o AP si la OTA no existe) -> prompt."""
    usuario = os.environ.get("INBEERSA_OTA_USER")
    clave = os.environ.get("INBEERSA_OTA_PASS")
    txt = texto_secrets()
    if not usuario:
        usuario = leer_define(txt, "SECRET_OTA_USER")
    if not clave:
        clave = leer_define(txt, "SECRET_OTA_PASS") or leer_define(txt, "SECRET_AP_PASS")
    if not clave:
        clave = getpass.getpass("Clave del panel (SECRET_OTA_PASS): ")
    return usuario or "inbeersa", clave


# ----------------------------------------------------------------------------- llaves
def pedir_passphrase(confirmar: bool) -> bytes:
    env = os.environ.get("INBEERSA_OTA_KEY_PASS")
    if env:
        return env.encode()
    p1 = getpass.getpass("Passphrase de la llave privada OTA: ")
    if confirmar:
        if len(p1) < 12:
            sys.exit("[ERROR] Use una passphrase de al menos 12 caracteres.")
        if getpass.getpass("Repita la passphrase: ") != p1:
            sys.exit("[ERROR] Las passphrases no coinciden.")
    return p1.encode()


def cargar_clave(ruta: Path):
    if not ruta.is_file():
        sys.exit(f"[ERROR] No existe la llave privada {ruta}. Genere una con: python tools/ota_tool.py keygen")
    datos = ruta.read_bytes()
    pw = pedir_passphrase(False) if b"ENCRYPTED" in datos else None
    try:
        return serialization.load_pem_private_key(datos, password=pw)
    except (ValueError, TypeError) as e:
        sys.exit(f"[ERROR] No se pudo abrir la llave (¿passphrase incorrecta?): {e}")


def formatear_pubkey_h(pub65: bytes) -> str:
    filas = ["    " + ", ".join(f"0x{b:02x}" for b in pub65[i:i + 13]) for i in range(0, 65, 13)]
    cuerpo = ",\n".join(filas)
    return f"""/**
 * @file ota_pubkey.h
 * @brief Llave PÚBLICA ECDSA P-256 que autoriza firmware OTA (0x04 || X || Y, 65 bytes). GENERADO por tools/ota_tool.py.
 * Es pública (se puede versionar). La llave PRIVADA vive fuera del repo.
 */

#ifndef OTA_PUBKEY_H
#define OTA_PUBKEY_H

#include <stdint.h>

#define OTA_PUBKEY_CONFIGURADA 1

static const uint8_t OTA_PUBKEY[65] = {{
{cuerpo}
}};

#endif // OTA_PUBKEY_H
"""


def leer_pubkey_h() -> bytes:
    txt = RUTA_PUBKEY_H.read_text(encoding="utf-8")
    if "OTA_PUBKEY_CONFIGURADA 1" not in txt:
        sys.exit("[ERROR] include/ota_pubkey.h es la plantilla (sin llave). Ejecute: python tools/ota_tool.py keygen")
    bloque = txt[txt.index("OTA_PUBKEY[65]"):]
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", bloque))[:65]


def cmd_keygen(a) -> int:
    ruta = Path(a.clave).expanduser().resolve()
    if RAIZ_REPO in ruta.parents:
        sys.exit("[ERROR] La llave privada no puede estar dentro del repositorio.")
    if ruta.exists() and not a.forzar:
        sys.exit(f"[ERROR] Ya existe {ruta}. Use --forzar solo para ROTAR la llave (ver tools/README_OTA.md: "
                 "la rotación se hace por OTA firmando con la llave vieja el firmware que trae la pública nueva).")
    pw = pedir_passphrase(True)
    clave = ec.generate_private_key(ec.SECP256R1())
    pem = clave.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                              serialization.BestAvailableEncryption(pw))
    ruta.parent.mkdir(parents=True, exist_ok=True)
    ruta.write_bytes(pem)
    try:
        os.chmod(ruta, stat.S_IRUSR | stat.S_IWUSR)  # En Windows solo afecta el bit de solo-lectura
    except OSError:
        pass
    pub = clave.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
    RUTA_PUBKEY_H.write_text(formatear_pubkey_h(pub), encoding="utf-8")
    print(f"[OK] Llave privada cifrada: {ruta}  (RESPÁLDELA fuera de línea con su passphrase)")
    print(f"[OK] Llave pública escrita en {RUTA_PUBKEY_H}. Recompile y flashee por cable UNA vez para activarla.")
    return 0


# ----------------------------------------------------------------------------- paquete .bee
def version_del_binario(datos: bytes) -> str:
    if len(datos) < 100_000 or datos[0] != 0xE9:
        sys.exit("[ERROR] El archivo no parece una imagen de firmware ESP32 (cabecera 0xE9 / tamaño).")
    m = re.search(rb"BEEFW:([0-9A-Za-z.+\-]{1,15})\x00", datos)
    if not m:
        sys.exit("[ERROR] El binario no trae la marca BEEFW: no es firmware de la estación InBeersa (v2.4.0+). "
                 "¿Compiló con `pio run -e esp32dev`?")
    return m.group(1).decode()


def campo16(texto: str) -> bytes:
    b = texto.encode("ascii")
    if len(b) > 16:
        sys.exit(f"[ERROR] Campo demasiado largo (>16): {texto}")
    return b.ljust(16, b"\x00")


def construir_bee(ruta_bin: Path, clave) -> tuple:
    datos = ruta_bin.read_bytes()
    version = version_del_binario(datos)
    seq = int(time.time())
    firmado = (MAGIC + FORMATO.to_bytes(2, "big") + (0).to_bytes(2, "big")
               + campo16(definicion_ota_h("OTA_PROYECTO_ID")) + campo16(definicion_ota_h("OTA_PLACA_ID"))
               + campo16(version) + seq.to_bytes(4, "big") + len(datos).to_bytes(4, "big")
               + hashlib.sha256(datos).digest())
    assert len(firmado) == TAM_FIRMADO
    msg = hashlib.sha256(firmado).digest()
    r, s = utils.decode_dss_signature(clave.sign(msg, ec.ECDSA(utils.Prehashed(hashes.SHA256()))))
    firma = r.to_bytes(32, "big") + s.to_bytes(32, "big")
    return firmado + firma + datos, version, seq


def cmd_empaquetar(a) -> int:
    ruta_bin = Path(a.bin)
    if not ruta_bin.is_file():
        sys.exit(f"[ERROR] No existe {ruta_bin}. Compile con `pio run -e esp32dev`.")
    paquete, version, seq = construir_bee(ruta_bin, cargar_clave(Path(a.clave).expanduser()))
    salida = Path(a.salida) if a.salida else ruta_bin.with_name(f"{definicion_ota_h('OTA_PROYECTO_ID')}-{version}.bee")
    salida.write_bytes(paquete)
    print(f"[OK] Paquete {salida} ({len(paquete)} B) fw={version} seq={seq}")
    return 0


def verificar_bee(paquete: bytes) -> dict:
    if len(paquete) < TAM_CABECERA + 4096:
        sys.exit("[ERROR] Archivo demasiado pequeño para ser un .bee.")
    cab, payload = paquete[:TAM_CABECERA], paquete[TAM_CABECERA:]
    if cab[:4] != MAGIC or int.from_bytes(cab[4:6], "big") != FORMATO:
        sys.exit("[ERROR] Magic/formato .bee inválido.")
    tam, seq = int.from_bytes(cab[60:64], "big"), int.from_bytes(cab[56:60], "big")
    if tam != len(payload):
        sys.exit(f"[ERROR] Tamaño declarado {tam} != payload real {len(payload)}.")
    if hashlib.sha256(payload).digest() != cab[64:96]:
        sys.exit("[ERROR] El hash del payload no coincide con la cabecera.")
    pub = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), leer_pubkey_h())
    r, s = int.from_bytes(cab[96:128], "big"), int.from_bytes(cab[128:160], "big")
    try:
        pub.verify(utils.encode_dss_signature(r, s), hashlib.sha256(cab[:TAM_FIRMADO]).digest(),
                   ec.ECDSA(utils.Prehashed(hashes.SHA256())))
    except InvalidSignature:
        sys.exit("[ERROR] FIRMA INVÁLIDA para la llave pública de include/ota_pubkey.h.")
    return {"proyecto": cab[8:24].rstrip(b"\0").decode(), "placa": cab[24:40].rstrip(b"\0").decode(),
            "fw": cab[40:56].rstrip(b"\0").decode(), "seq": seq, "bytes": tam}


def cmd_verificar(a) -> int:
    info = verificar_bee(Path(a.bee).read_bytes())
    print(f"[OK] Paquete auténtico: {info}")
    return 0


# ----------------------------------------------------------------------------- subida
def obtener_info(host: str, timeout: float = 5.0):
    with urllib.request.urlopen(f"http://{host}/api/info", timeout=timeout) as r:
        return json.loads(r.read().decode())


def cmd_subir(a) -> int:
    usuario, clave_panel = credenciales_panel()

    try:
        antes = obtener_info(a.host)
    except Exception as e:  # noqa: BLE001
        sys.exit(f"[ERROR] La estación no responde en {a.host} (¿conectado a su Wi-Fi?): {e}")
    print(f"[OTA] Estado previo: fw={antes['fw']} slot={antes['slot']} imagen={antes['imagen']} seqOta={antes['seqOta']}")
    if not antes.get("firmaOtaConfigurada"):
        sys.exit("[ERROR] La estación no tiene llave pública de firma (ota_pubkey.h): requiere flasheo por cable.")

    if a.bee:
        paquete = Path(a.bee).read_bytes()
        info = verificar_bee(paquete)
        version, seq = info["fw"], info["seq"]
    else:
        ruta_bin = Path(a.bin)
        if not ruta_bin.is_file():
            sys.exit(f"[ERROR] No existe {ruta_bin}. Compile con `pio run -e esp32dev`.")
        paquete, version, seq = construir_bee(ruta_bin, cargar_clave(Path(a.clave).expanduser()))
    if len(paquete) - TAM_CABECERA > antes["libreSlotBytes"]:
        sys.exit("[ERROR] El firmware no cabe en la partición OTA libre de la estación.")
    if seq <= antes["seqOta"]:
        sys.exit(f"[ERROR] seq {seq} <= último aceptado {antes['seqOta']}: la estación lo rechazaría (re-empaquete).")

    limite = uuid.uuid4().hex
    cuerpo = (f'--{limite}\r\nContent-Disposition: form-data; name="firmware"; filename="InBeersa-{version}.bee"\r\n'
              "Content-Type: application/octet-stream\r\n\r\n").encode() + paquete + f"\r\n--{limite}--\r\n".encode()
    cab = {"Content-Type": f"multipart/form-data; boundary={limite}",
           "Authorization": "Basic " + base64.b64encode(f"{usuario}:{clave_panel}".encode()).decode(),
           **CABECERA_CSRF}
    req = urllib.request.Request(f"http://{a.host}/api/ota", data=cuerpo, method="POST", headers=cab)
    print(f"[OTA] Subiendo paquete .bee fw={version} ({len(paquete)} B, seq={seq}) a http://{a.host}/api/ota ...")
    try:
        with urllib.request.urlopen(req, timeout=180) as r:
            resp = json.loads(r.read().decode())
    except urllib.error.HTTPError as e:
        sys.exit(f"[ERROR] HTTP {e.code}: {e.read().decode(errors='replace') or e.reason}")
    print(f"[OTA] Respuesta: {resp}")
    if resp.get("status") != "ok":
        return 1

    print("[OTA] Esperando reinicio y arranque de la nueva imagen...")
    time.sleep(5)
    fin = time.time() + a.timeout_arranque
    while time.time() < fin:
        try:
            d = obtener_info(a.host, timeout=3)
            print(f"[OTA] Estado nuevo: fw={d['fw']} slot={d['slot']} imagen={d['imagen']} reset={d['resetMotivo']}")
            esperado = a.esperar_fw or version
            if d["fw"] != esperado:
                print(f"[ERROR] Versión {d['fw']} != esperada {esperado} (posible ROLLBACK).", file=sys.stderr)
                return 1
            print("[OK] Estación arriba. La imagen pasa a 'valid' tras ~30 s de operación sana (consulte /api/info).")
            return 0
        except Exception:  # noqa: BLE001
            time.sleep(2)
    print("[ERROR] La estación no volvió a responder a tiempo.", file=sys.stderr)
    return 1


def cmd_estado(a) -> int:
    try:
        d = obtener_info(a.host)
    except Exception as e:  # noqa: BLE001
        sys.exit(f"[ERROR] La estación no responde en {a.host} (¿conectado a su Wi-Fi?): {e}")
    for k in ("fw", "proyecto", "slot", "imagen", "validada", "resetMotivo", "uptime", "horasFunc", "segFunc",
              "arranques", "heapLibre", "libreSlotBytes", "firmaOtaConfigurada", "seqOta", "otaActivo"):
        print(f"  {k:22} {d.get(k)}")
    return 0


def cmd_chequeo(a) -> int:
    """Lista de verificación previa. NUNCA imprime valores secretos (solo sí/no y longitudes)."""
    fallas = 0

    def linea(nivel: str, texto: str):
        nonlocal fallas
        if nivel == "FALTA":
            fallas += 1
        print(f"[{nivel:5}] {texto}")

    ruta_sec = Path(a.secretos) if a.secretos else RUTA_SECRETS_H
    if not ruta_sec.is_file():
        linea("FALTA", f"No existe {ruta_sec} (copie include/secrets.h.example y complételo).")
    else:
        t = ruta_sec.read_text(encoding="utf-8")
        ap, op = leer_define(t, "SECRET_AP_PASS"), leer_define(t, "SECRET_OTA_PASS")
        if ap is None:
            linea("FALTA", "SECRET_AP_PASS no definido.")
        elif not 8 <= len(ap) <= 63:
            linea("FALTA", f"SECRET_AP_PASS tiene {len(ap)} caracteres: WPA2 exige 8 a 63.")
        elif len(ap) < 12:
            linea("AVISO", f"SECRET_AP_PASS tiene {len(ap)} caracteres: se recomiendan 12 o más.")
        else:
            linea("OK", f"SECRET_AP_PASS definido ({len(ap)} caracteres).")
        if op is None:
            linea("FALTA", "SECRET_OTA_PASS no definido (ejecute: python tools/ota_tool.py secretos).")
        elif op == ap:
            linea("AVISO", "SECRET_OTA_PASS es igual a la clave del AP: use una distinta.")
        else:
            linea("OK", f"SECRET_OTA_PASS definido y distinto de la clave del AP ({len(op)} caracteres).")
        linea("OK" if leer_define(t, "SECRET_OTA_USER") else "AVISO", "SECRET_OTA_USER " +
              ("definido." if leer_define(t, "SECRET_OTA_USER") else "no definido (se usará 'inbeersa')."))

    clave = Path(a.clave).expanduser()
    linea("OK" if clave.is_file() else "FALTA", f"Llave privada de firma {'encontrada' if clave.is_file() else 'NO encontrada'}: {clave}")
    pub_ok = RUTA_PUBKEY_H.is_file() and "OTA_PUBKEY_CONFIGURADA 1" in RUTA_PUBKEY_H.read_text(encoding="utf-8")
    linea("OK" if pub_ok else "FALTA", "include/ota_pubkey.h " + ("contiene la llave pública." if pub_ok else "es la plantilla (ejecute keygen)."))

    ver_cfg = None
    if RUTA_CONFIG_H.is_file():
        ver_cfg = leer_define(RUTA_CONFIG_H.read_text(encoding="utf-8"), "FIRMWARE_VERSION")
    ruta_bin = Path(a.bin)
    if not ruta_bin.is_file():
        linea("AVISO", f"No hay {ruta_bin}: compile con `pio run -e esp32dev`.")
    else:
        m = re.search(rb"BEEFW:([0-9A-Za-z.+\-]{1,15})\x00", ruta_bin.read_bytes())
        if not m:
            linea("FALTA", "El firmware.bin no trae la marca BEEFW: recompile con esta versión del código.")
        elif ver_cfg and m.group(1).decode() != ver_cfg:
            linea("AVISO", f"firmware.bin es v{m.group(1).decode()} pero config_pins.h dice v{ver_cfg}: recompile.")
        else:
            linea("OK", f"firmware.bin con marca BEEFW v{m.group(1).decode()}.")

    try:
        d = obtener_info(a.host, timeout=3)
        linea("OK", f"Estación alcanzable en {a.host}: fw={d['fw']} imagen={d['imagen']} seqOta={d['seqOta']}")
        linea("OK" if d.get("firmaOtaConfigurada") else "FALTA",
              "La estación " + ("tiene" if d.get("firmaOtaConfigurada") else "NO tiene") + " llave pública de firma.")
    except Exception:  # noqa: BLE001
        linea("AVISO", f"La estación no responde en {a.host}: conecte el PC a su Wi-Fi (normal antes del primer flasheo).")

    print("\n" + ("Listo para continuar." if fallas == 0 else f"{fallas} punto(s) FALTA por resolver antes de seguir."))
    return 1 if fallas else 0


def main() -> int:
    p = argparse.ArgumentParser(description="Llaves, paquete .bee y OTA firmada para InBeersa")
    sub = p.add_subparsers(dest="cmd", required=True)

    sc = sub.add_parser("secretos", help="Generar credenciales OTA en include/secrets.h")
    sc.add_argument("--archivo", help="Ruta alternativa de secrets.h (pruebas)")
    sc.add_argument("--sugerir-ap", action="store_true", help="Mostrar una clave fuerte candidata para el AP")
    sc.set_defaults(fn=cmd_secretos)

    ck = sub.add_parser("chequeo", help="Lista de verificación previa (sin imprimir secretos)")
    ck.add_argument("--host", default="192.168.4.1")
    ck.add_argument("--bin", default=str(RUTA_BIN_DEFECTO))
    ck.add_argument("--clave", default=str(RUTA_CLAVE_DEFECTO))
    ck.add_argument("--secretos", help="Ruta alternativa de secrets.h (pruebas)")
    ck.set_defaults(fn=cmd_chequeo)

    es = sub.add_parser("estado", help="Mostrar /api/info de la estación")
    es.add_argument("--host", default="192.168.4.1")
    es.set_defaults(fn=cmd_estado)

    comun = argparse.ArgumentParser(add_help=False)
    comun.add_argument("--clave", default=str(RUTA_CLAVE_DEFECTO), help="Ruta de la llave privada PEM (fuera del repo)")

    k = sub.add_parser("keygen", parents=[comun], help="Generar par de llaves y ota_pubkey.h")
    k.add_argument("--forzar", action="store_true", help="Sobrescribir una llave existente (rotación)")
    k.set_defaults(fn=cmd_keygen)

    e = sub.add_parser("empaquetar", parents=[comun], help="firmware.bin -> InBeersa-<ver>.bee")
    e.add_argument("--bin", default=str(RUTA_BIN_DEFECTO))
    e.add_argument("--salida", help="Ruta del .bee de salida (por defecto junto al .bin)")
    e.set_defaults(fn=cmd_empaquetar)

    v = sub.add_parser("verificar", help="Comprobar un .bee contra include/ota_pubkey.h")
    v.add_argument("bee")
    v.set_defaults(fn=cmd_verificar)

    s = sub.add_parser("subir", parents=[comun], help="Empaquetar (o usar --bee) y subir por HTTP al AP")
    s.add_argument("--host", default="192.168.4.1", help="IP de la estación en su AP (por defecto 192.168.4.1)")
    s.add_argument("--bin", default=str(RUTA_BIN_DEFECTO))
    s.add_argument("--bee", help="Subir un .bee ya empaquetado en lugar de firmar el .bin")
    s.add_argument("--esperar-fw", help="Versión esperada tras reiniciar (por defecto la del paquete)")
    s.add_argument("--timeout-arranque", type=int, default=90)
    s.set_defaults(fn=cmd_subir)

    a = p.parse_args()
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
