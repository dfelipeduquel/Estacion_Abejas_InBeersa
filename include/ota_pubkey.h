/**
 * @file ota_pubkey.h
 * @brief Llave PÚBLICA ECDSA P-256 que autoriza firmware OTA (punto sin comprimir: 0x04 || X || Y, 65 bytes).
 *
 * Es información pública (se puede versionar). La llave PRIVADA nunca vive en este repo.
 * Generar el par y este archivo con:   python tools/ota_tool.py keygen
 *
 * PLANTILLA: mientras `OTA_PUBKEY_CONFIGURADA` sea 0 la estación RECHAZA todo OTA (fail-closed).
 */

#ifndef OTA_PUBKEY_H
#define OTA_PUBKEY_H

#include <stdint.h>

#define OTA_PUBKEY_CONFIGURADA 0

static const uint8_t OTA_PUBKEY[65] = {0};

#endif // OTA_PUBKEY_H
