#ifndef ZEPHYRA_PACKAGE_PROTECTION_H
#define ZEPHYRA_PACKAGE_PROTECTION_H
#include "zephyra/core.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ZPKE 1: Monocypher 4.0.2 incremental XChaCha20-Poly1305, 64 KiB chunks.
 * Every chunk authenticates the header, sequence and exact total length.
 * No plaintext becomes mountable until the complete envelope authenticates. */
bool z_package_key_generate(uint8_t key[32]);
bool z_package_key_parse(uint8_t key[32],const char *hex);
bool z_package_key_load(uint8_t key[32],const char *path);
bool z_package_key_save(const uint8_t key[32],const char *path);
void z_package_key_clear(uint8_t key[32]);
bool z_package_temporary(char *path,size_t capacity);
bool z_package_seal(const char *plain,const char *sealed,const uint8_t key[32]);
bool z_package_open(const char *sealed,const uint8_t key[32],char *temporary,size_t capacity);
/* Explicit key APIs for hosts which supply a key without shipping a key file. */
bool z_pak_mount_key(const char *path,const uint8_t key[32]);
ZPakWriter *z_pak_begin_encrypted(const char *path,const uint8_t key[32]);
#ifdef __cplusplus
}
#endif
#endif
