#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// 0 prevedeno (UTF-8 u text/len), 1 titl nije hrvatski, -1 greška.
int jezicar_translate(const char *path, int force, int cyrillic, uint8_t **text, size_t *len, size_t *replaced);
void jezicar_free(uint8_t *text, size_t len);
const char *jezicar_version(void);
#ifdef __cplusplus
}
#endif
